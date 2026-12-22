// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "workspace_session_store.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>

#include "base/base64.h"
#include "base/containers/heap_array.h"
#include "base/feature_list.h"
#include "base/features.h"
#include "base/files/file_enumerator.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/uuid.h"
#include "chromium/prototype/workspace_session.h"
#include "chromium/prototype/workspace_shell.h"
#include "chromium/prototype/workspace_urls.h"
#include "crypto/hash.h"
#include "sql/database.h"
#include "sql/statement.h"

namespace zitter::content_embedder {
namespace {

constexpr size_t kMaxSessionBytes = 16 * 1024 * 1024;
constexpr size_t kInlineFieldBytes = 128 * 1024;
constexpr size_t kMaxPartBytes = 128 * 1024 * 1024;
constexpr size_t kMaxExpandedBytes = 256 * 1024 * 1024;
constexpr char kPartsKey[] = "session_parts_v1";

std::string PartDigest(std::string_view bytes) {
  return base::HexEncode(crypto::hash::Sha256(bytes));
}

bool ValidPartDigest(std::string_view name) {
  return name.size() == 64 && std::ranges::all_of(name, [](char c) {
    return base::IsAsciiDigit(c) || (c >= 'A' && c <= 'F');
  });
}

bool ExpandSessionParts(const base::FilePath& path, base::DictValue& session) {
  auto parts = session.Extract(kPartsKey);
  if (!parts)
    return true;
  const auto dir = path.AddExtension(FILE_PATH_LITERAL("parts"));
  if (!parts->is_dict() || parts->GetDict().empty() ||
      parts->GetDict().size() > kMaxContentWorkspaces + 32 || base::IsLink(dir))
    return false;
  size_t remaining = kMaxExpandedBytes;
  for (const auto [field, digest] : parts->GetDict()) {
    if (field == kPartsKey || session.contains(field) || !digest.is_string() ||
        !ValidPartDigest(digest.GetString()))
      return false;
    const auto file = dir.AppendASCII(digest.GetString());
    std::string bytes;
    if (base::IsLink(file) ||
        !base::ReadFileToStringWithMaxSize(file, &bytes, std::min(kMaxPartBytes, remaining)) ||
        PartDigest(bytes) != digest.GetString())
      return false;
    remaining -= bytes.size();
    auto value = base::JSONReader::Read(bytes, base::JSON_PARSE_RFC);
    if (!value)
      return false;
    session.Set(field, std::move(*value));
  }
  return true;
}

// Avoid materializing another copy of a potentially 128 MiB part just to
// compare it. Check the length and every byte before reusing the file.
bool SameSessionPart(const base::FilePath& path, std::string_view expected) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!file.IsValid() || file.GetLength() != static_cast<int64_t>(expected.size()))
    return false;
  auto buffer = base::HeapArray<uint8_t>::Uninit(128 * 1024);
  auto remaining = base::as_byte_span(expected);
  while (!remaining.empty()) {
    const size_t count = std::min(buffer.size(), remaining.size());
    auto block = buffer.as_span().first(count);
    if (!file.ReadAndCheck(expected.size() - remaining.size(), block) ||
        block != remaining.first(count))
      return false;
    remaining = remaining.subspan(count);
  }
  return true;
}

// The workspace lock and sequenced writer serialize commits. A crash before
// the index replacement leaves the old graph intact. A later successful save
// also collects orphan parts from any interrupted commit.
bool WriteSessionParts(const base::FilePath& path, const base::DictValue& session) {
  const auto dir = path.AddExtension(FILE_PATH_LITERAL("parts"));
  if (base::IsLink(path) || base::IsLink(dir))
    return false;
  base::DictValue index;
  base::DictValue parts;
  std::set<std::string> keep;
  size_t remaining = kMaxExpandedBytes;
  for (const auto [field, value] : session) {
    const auto bytes = base::WriteJson(value);
    if (!bytes || bytes->size() > kMaxPartBytes)
      return false;
    if (bytes->size() <= kInlineFieldBytes) {
      index.Set(field, value.Clone());
      continue;
    }
    if (bytes->size() > remaining)
      return false;
    remaining -= bytes->size();
    if (keep.empty() && !base::CreateDirectory(dir))
      return false;
    auto digest = PartDigest(*bytes);
    const auto file = dir.AppendASCII(digest);
    if (base::IsLink(file))
      return false;
    if (base::PathExists(file)) {
      if (!SameSessionPart(file, *bytes))
        return false;
    } else if (!base::ImportantFileWriter::WriteFileAtomically(file, *bytes)) {
      return false;
    }
    keep.insert(digest);
    parts.Set(field, std::move(digest));
  }
  if (!parts.empty())
    index.Set(kPartsKey, std::move(parts));
  const auto json = base::WriteJson(index);
  if (!json || json->size() > kMaxSessionBytes ||
      !base::ImportantFileWriter::WriteFileAtomically(path, *json))
    return false;
  if (base::DirectoryExists(dir) && !base::IsLink(dir)) {
    base::FileEnumerator files(dir, false, base::FileEnumerator::FILES);
    for (auto file = files.Next(); !file.empty(); file = files.Next()) {
      const auto name = file.BaseName().MaybeAsASCII();
      if (ValidPartDigest(name) && !keep.contains(name) && !base::IsLink(file) &&
          !base::DeleteFile(file))
        LOG(WARNING) << "Could not remove an obsolete session part";
    }
  }
  return true;
}
constexpr char kFactoryResetMarker[] = "FactoryResetPending";
constexpr std::string_view kFactoryResetValue = "zitter-factory-reset-v1\n";

bool IsExtraProfileId(std::string_view id) {
  return id.starts_with("profile-") &&
         base::Uuid::ParseLowercase(id.substr(8)).is_valid();
}

std::optional<std::array<std::string, kWorkspaceIds.size()>> ReadBuiltinNames(
    const base::DictValue& session, std::string_view key) {
  std::array<std::string, kWorkspaceIds.size()> names;
  std::ranges::copy(kBuiltinProfileNames, names.begin());
  if (!session.contains(key))
    return names;
  const auto* overrides = session.FindDict(key);
  if (!overrides || overrides->empty())
    return std::nullopt;
  for (const auto [id, name] : *overrides) {
    const auto position = std::ranges::find(kWorkspaceIds, id);
    if (position == kWorkspaceIds.end() || !name.is_string() ||
        !IsContentWorkspaceName(name.GetString())) {
      return std::nullopt;
    }
    names[position - kWorkspaceIds.begin()] = name.GetString();
  }
  return names;
}

bool IsValidWindowPlacement(const base::DictValue& owner) {
  const auto* placement = owner.FindDict("window_placement");
  if (!placement || placement->size() != 6 ||
      !placement->FindBool("fullscreen") || !placement->FindBool("maximized") ||
      placement->FindInt("width").value_or(0) <= 0 ||
      placement->FindInt("height").value_or(0) <= 0) {
    return false;
  }
  return std::ranges::all_of(
      std::to_array<std::string_view>({"x", "y", "width", "height"}),
      [placement](std::string_view key) {
        const auto value = placement->FindInt(key);
        return value && *value >= -100000 && *value <= 100000;
      });
}

// The regular windows beside the one the top level describes. A space or tab
// that is gone since is no error: the window then shows what is left.
bool AreValidWindows(const base::DictValue& session) {
  const auto* windows = session.FindList("windows");
  return windows && !windows->empty() && windows->size() < kMaxContentWindows &&
         std::ranges::all_of(*windows, [](const base::Value& value) {
           const auto* window = value.GetIfDict();
           const auto* active = window ? window->FindString("active_workspace") : nullptr;
           const auto* selected = window ? window->FindDict("selected") : nullptr;
           const bool placed = window && window->contains("window_placement");
           return active && !active->empty() && selected &&
                  window->size() == 2u + placed &&
                  (!placed || IsValidWindowPlacement(*window)) &&
                  std::ranges::all_of(*selected, [](const auto& entry) {
                    return entry.second.is_int() && entry.second.GetInt() >= 0;
                  });
         });
}

bool IsValidSession(const base::DictValue& session) {
  const auto workspaces = ReadContentWorkspaces(session);
  if (!workspaces || session.size() != workspaces->size() + 1 +
                                         session.contains("extra_workspaces") +
                                         session.contains("extra_profiles") +
                                         session.contains("workspace_names") +
                                         session.contains("profile_names") +
                                         session.contains("removed_profiles") +
                                         session.contains("pending_profile_copies") +
                                         session.contains("removed_workspaces") +
                                         session.contains("sync_deletions") +
                                         session.contains("timeline_epochs") +
                                         session.contains("profile_favorites") +
                                         session.contains("link_rules") +
                                         session.contains("clean_address_copies") +
                                         session.contains("shift_click_peek") +
                                         session.contains("hardware_acceleration") +
                                         session.contains("notifications_menu_visible") +
                                         session.contains("system_notifications") +
                                         session.contains("middle_click_closes_tabs") +
                                         session.contains("image_link_previews") +
                                         session.contains("tab_sleep") +
                                         session.contains("dns_mode") +
                                         session.contains("dns_templates") +
                                         session.contains("assistant") +
                                         session.contains("night_shift") +
                                         session.contains("startup_import_pending") +
                                         session.contains("windows") +
                                         session.contains("window_placement")) {
    return false;
  }
  if (session.contains("startup_import_pending") &&
      !session.FindBool("startup_import_pending").value_or(false)) {
    return false;
  }
  if (session.contains("sync_deletions")) {
    const auto* entries = session.FindDict("sync_deletions");
    if (!entries || entries->empty()) return false;
    for (const auto [scope, device] : *entries) {
      const bool space = scope.starts_with("space/");
      if (!space && !scope.starts_with("profile/")) return false;
      const auto id = scope.substr(space ? 6 : 8);
      const auto* removed =
          session.FindDict(space ? "removed_workspaces" : "removed_profiles");
      if (!removed || !removed->contains(id) || !device.is_string() ||
          !base::Uuid::ParseLowercase(device.GetString()).is_valid()) return false;
    }
  }
  if (session.contains("window_placement") && !IsValidWindowPlacement(session))
    return false;
  if (session.contains("windows") && !AreValidWindows(session))
    return false;
  if (session.contains("pending_profile_copies")) {
    // Each new profile is filled from its source profile at the next start.
    // Either profile may have been deleted before that start.
    const auto* copies = session.FindDict("pending_profile_copies");
    const auto profiles = ReadContentProfiles(session);
    const auto* removed = session.FindDict("removed_profiles");
    if (!copies || copies->empty() || !profiles)
      return false;
    const auto known = [&](std::string_view id) {
      return std::ranges::contains(*profiles, id, &ContentProfileInfo::id) ||
             (removed && removed->contains(id));
    };
    for (const auto [target, source] : *copies) {
      if (!IsExtraProfileId(target) || !source.is_string() ||
          source.GetString() == target || !known(target) ||
          !known(source.GetString())) {
        return false;
      }
    }
  }
  if (session.contains("night_shift") && !session.FindDict("night_shift"))
    return false;
  if (session.contains("assistant") && !session.FindDict("assistant"))
    return false;
  if (session.contains("shift_click_peek") && !session.FindBool("shift_click_peek"))
    return false;
  if (session.contains("image_link_previews") && !session.FindBool("image_link_previews"))
    return false;
  if (session.contains("tab_sleep") && !session.FindBool("tab_sleep"))
    return false;
  if (session.contains("middle_click_closes_tabs") &&
      !session.FindBool("middle_click_closes_tabs"))
    return false;
  if (session.contains("notifications_menu_visible") &&
      !session.FindBool("notifications_menu_visible"))
    return false;
  if (session.contains("hardware_acceleration") &&
      !session.FindBool("hardware_acceleration")) {
    return false;
  }
  if (const auto* mode = session.Find("system_notifications");
      mode && (!mode->is_int() || mode->GetInt() < 0 || mode->GetInt() > 2)) {
    return false;
  }
  if (const auto* mode = session.Find("dns_mode");
      mode && (!mode->is_int() || mode->GetInt() < 0 || mode->GetInt() > 2)) {
    return false;
  }
  if (const auto* templates = session.Find("dns_templates");
      templates && (!templates->is_string() || templates->GetString().size() > 4096)) {
    return false;
  }
  if (session.contains("clean_address_copies") &&
      !session.FindBool("clean_address_copies")) {
    return false;
  }
  if (session.contains("timeline_epochs")) {
    const auto* epochs = session.FindDict("timeline_epochs");
    const auto* removed = session.FindDict("removed_workspaces");
    if (!epochs || epochs->empty())
      return false;
    for (const auto [id, epoch] : *epochs) {
      if (!epoch.is_string() ||
          !base::Uuid::ParseLowercase(epoch.GetString()).is_valid() ||
          (!std::ranges::contains(*workspaces, id, &Workspace::id) &&
           (!removed || !removed->contains(id)))) {
        return false;
      }
    }
  }
  if (session.contains("link_rules")) {
    const auto* rules = session.FindDict("link_rules");
    if (!rules || rules->empty())
      return false;
    for (const auto [host, target] : *rules) {
      const GURL url("https://" + std::string(host) + "/");
      if (!url.is_valid() || host.empty() || url.host() != host ||
          url.has_username() || url.has_password() || !target.is_string() ||
          !std::ranges::contains(*workspaces, target.GetString(), &Workspace::id)) {
        return false;
      }
    }
  }
  const auto favorites = ReadContentProfileFavorites(session, *workspaces);
  if (!favorites)
    return false;
  const auto* active = session.FindString("active_workspace");
  if (!active || !std::ranges::contains(*workspaces, *active, &Workspace::id))
    return false;
  for (const auto& workspace : *workspaces) {
    const auto& id = workspace.id;
    const auto& profile_id = workspace.profile_id;
    const auto* entry = session.FindDict(id);
    if (!entry ||
        entry->size() != 3u + entry->contains("split") + entry->contains("pins") +
                             entry->contains("sleeping")) {
      return false;
    }
    if (entry->contains("sleeping")) {
      const auto sleeping = entry->FindBool("sleeping");
      if (!sleeping || (*sleeping && id == *active))
        return false;
    }
    auto tabs = prototype::ReadWorkspaceSessionTabs(*entry, profile_id);
    const auto selected = entry->FindInt("active");
    auto pins = ReadWorkspacePins(*entry);
    if (!tabs || !pins || !selected || *selected < 0 ||
        static_cast<size_t>(*selected) >= tabs->size() ||
        !ReadWorkspaceSplit(*entry, tabs->size()) ||
        !std::ranges::all_of(*tabs, [](const auto& tab) {
          return (CanRestoreWorkspaceURL(tab.url) || prototype::IsSettingsTabUrl(tab.url)) && tab.title;
        })) {
      return false;
    }
    const auto profile_favorites = favorites->find(profile_id);
    if (profile_favorites != favorites->end() &&
        std::ranges::any_of(*pins, [&](const auto& pin) {
          return !pin.profile_pin && std::ranges::contains(
              profile_favorites->second, pin.id, &prototype::PinnedItem::id);
        })) {
      return false;
    }
    std::set<std::string_view> opened;
    const auto& raw_tabs = *entry->FindList("tabs");
    for (size_t i = 0; i < tabs->size(); ++i) {
      const auto& tab = (*tabs)[i];
      if (raw_tabs[i].GetDict().size() !=
          (2u + tab.pin.has_value() + tab.custom_title.has_value() + tab.sync_id.has_value()))
        return false;
      if (!tab.pin)
        continue;
      const auto pin = std::ranges::find(*pins, *tab.pin, &prototype::PinnedItem::id);
      const bool shared = profile_favorites != favorites->end() &&
          std::ranges::contains(profile_favorites->second, *tab.pin,
                                &prototype::PinnedItem::id);
      if ((!shared && (pin == pins->end() || pin->folder)) ||
          !opened.insert(*tab.pin).second) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

bool ValidProfileCopy(std::string_view target, std::string_view source) {
  return IsExtraProfileId(target) && target != source &&
         (IsExtraProfileId(source) || std::ranges::contains(kWorkspaceIds, source));
}

bool IsContentWorkspaceName(std::string_view name) {
  return !name.empty() && name.size() <= 256 && base::IsStringUTF8(name) &&
         name.find_first_of("\r\n\t") == std::string_view::npos &&
         name.find('\0') == std::string_view::npos;
}

std::optional<std::vector<Workspace>> ReadContentWorkspaces(
    const base::DictValue& session) {
  const auto profiles = ReadContentProfiles(session);
  const auto names = ReadBuiltinNames(session, "workspace_names");
  if (!profiles || !names)
    return std::nullopt;
  const auto* removed = session.FindDict("removed_workspaces");
  const auto* removed_profiles = session.FindDict("removed_profiles");
  if (session.contains("removed_workspaces") && (!removed || removed->empty()))
    return std::nullopt;
  if (removed) {
    for (const auto [id, profile] : *removed) {
      const bool builtin = std::ranges::contains(kWorkspaceIds, id);
      if ((!builtin && (!id.starts_with("space-") ||
                        !base::Uuid::ParseLowercase(id.substr(6)).is_valid())) ||
          session.contains(id) || !profile.is_string() ||
          (!std::ranges::contains(*profiles, profile.GetString(),
                                  &ContentProfileInfo::id) &&
           (!removed_profiles || !removed_profiles->contains(profile.GetString())))) {
        return std::nullopt;
      }
    }
  }
  const auto* epochs = session.FindDict("timeline_epochs");
  std::vector<Workspace> workspaces;
  for (size_t i = 0; i < kWorkspaceIds.size(); ++i) {
    if (removed && removed->contains(kWorkspaceIds[i])) {
      if (const auto* overrides = session.FindDict("workspace_names");
          overrides && overrides->contains(kWorkspaceIds[i])) {
        return std::nullopt;
      }
      continue;
    }
    const auto id = kWorkspaceIds[i];
    const auto* entry = session.FindDict(id);
    const auto* profile = entry ? entry->FindString("profile_id") : nullptr;
    if (!entry && !std::ranges::contains(*profiles, id, &ContentProfileInfo::id))
      return std::nullopt;
    if (entry &&
        (!profile || !std::ranges::contains(*profiles, *profile, &ContentProfileInfo::id) ||
         (*profile != id && (!epochs || !epochs->contains(id))))) {
      return std::nullopt;
    }
    workspaces.push_back({std::string(id), profile ? *profile : std::string(id),
                          (*names)[i]});
  }
  if (!session.contains("extra_workspaces"))
    return workspaces;
  const auto* extras = session.FindList("extra_workspaces");
  if (!extras || extras->empty() || extras->size() > kMaxContentWorkspaces - workspaces.size())
    return std::nullopt;
  std::set<std::string_view> ids;
  std::set<std::string_view> sources;
  for (const auto& value : *extras) {
    const auto* metadata = value.GetIfDict();
    const auto* id = metadata ? metadata->FindString("id") : nullptr;
    const auto* name = metadata ? metadata->FindString("name") : nullptr;
    const auto* source = metadata ? metadata->FindString("import_source") : nullptr;
    const auto* entry = id ? session.FindDict(*id) : nullptr;
    const auto* profile = entry ? entry->FindString("profile_id") : nullptr;
    if (!id || !id->starts_with("space-") ||
        !base::Uuid::ParseLowercase(std::string_view(*id).substr(6)).is_valid() ||
        (removed && removed->contains(*id)) || !ids.insert(*id).second || !name || !IsContentWorkspaceName(*name) ||
        metadata->size() != 2u + (source != nullptr) ||
        (source && (!IsContentWorkspaceName(*source) ||
                    !sources.insert(*source).second)) || !profile ||
        !std::ranges::contains(*profiles, *profile, &ContentProfileInfo::id)) {
      return std::nullopt;
    }
    workspaces.push_back({*id, *profile, *name});
  }
  return workspaces;
}

std::optional<std::vector<ContentProfileInfo>> ReadContentProfiles(
    const base::DictValue& session) {
  const auto names = ReadBuiltinNames(session, "profile_names");
  if (!names)
    return std::nullopt;
  const auto* removed = session.FindDict("removed_profiles");
  if (session.contains("removed_profiles") && (!removed || removed->empty()))
    return std::nullopt;
  if (removed) {
    const auto* overrides = session.FindDict("profile_names");
    for (const auto [id, pending] : *removed) {
      if ((!std::ranges::contains(kWorkspaceIds, id) && !IsExtraProfileId(id)) ||
          !pending.is_bool() || (overrides && overrides->contains(id)))
        return std::nullopt;
    }
  }
  std::vector<ContentProfileInfo> profiles;
  for (size_t i = 0; i < kWorkspaceIds.size(); ++i) {
    if (removed && removed->contains(kWorkspaceIds[i]))
      continue;
    profiles.push_back({std::string(kWorkspaceIds[i]),
                        (*names)[i]});
  }
  if (!session.contains("extra_profiles"))
    return profiles;
  const auto* extras = session.FindList("extra_profiles");
  if (!extras || extras->empty() ||
      extras->size() > kMaxContentProfiles - profiles.size()) {
    return std::nullopt;
  }
  std::set<std::string_view> ids;
  std::set<std::string_view> sources;
  for (const auto& value : *extras) {
    const auto* entry = value.GetIfDict();
    const auto* id = entry ? entry->FindString("id") : nullptr;
    const auto* name = entry ? entry->FindString("name") : nullptr;
    const auto* source = entry ? entry->FindString("import_source") : nullptr;
    const auto* origin = entry ? entry->FindString("copy_from") : nullptr;
    const auto* state = entry ? entry->FindString("copy_state") : nullptr;
    const auto separate_network = entry ? entry->FindBool("separate_network")
                                        : std::nullopt;
    if (!id || !IsExtraProfileId(*id) || (removed && removed->contains(*id)) ||
        !ids.insert(*id).second || !name || !IsContentWorkspaceName(*name) ||
        entry->size() != 2u + separate_network.has_value() + (source != nullptr) +
                             (origin != nullptr) + (state != nullptr) ||
        (origin && !ValidProfileCopy(*id, *origin)) ||
        (state && (!origin || (*state != "new" && *state != "review"))) ||
        (source && (!IsContentWorkspaceName(*source) ||
                    !sources.insert(*source).second))) {
      return std::nullopt;
    }
    profiles.push_back({*id, *name, separate_network.value_or(false),
                        source ? *source : std::string(), origin ? *origin : std::string(),
                        state ? *state : std::string()});
  }
  return profiles;
}

std::optional<WorkspaceSplit> ReadWorkspaceSplit(const base::DictValue& entry,
                                                 size_t tab_count) {
  WorkspaceSplit result;
  if (!entry.contains("split"))
    return result;
  const auto* split = entry.FindDict("split");
  if (!split || split->size() != 3)
    return std::nullopt;
  const auto* tabs = split->FindList("tabs");
  const auto* weights = split->FindList("weights");
  const auto vertical = split->FindBool("vertical");
  if (!tabs || !weights || !vertical || tabs->size() < 2 ||
      tabs->size() > prototype::kMaxSplitPanes || weights->size() != tabs->size()) {
    return std::nullopt;
  }
  for (const auto& tab : *tabs) {
    if (!tab.is_int() || tab.GetInt() < 0 ||
        static_cast<size_t>(tab.GetInt()) >= tab_count ||
        std::ranges::contains(result.tabs, static_cast<size_t>(tab.GetInt()))) {
      return std::nullopt;
    }
    result.tabs.push_back(tab.GetInt());
  }
  double total = 0;
  for (const auto& weight : *weights) {
    if ((!weight.is_double() && !weight.is_int()) ||
        !std::isfinite(weight.GetDouble()) || weight.GetDouble() <= 0) {
      return std::nullopt;
    }
    result.weights.push_back(weight.GetDouble());
    total += weight.GetDouble();
  }
  if (!std::isfinite(total))
    return std::nullopt;
  result.vertical = *vertical;
  return result;
}

namespace {

std::optional<std::vector<prototype::PinnedItem>> ReadPins(
    const base::ListValue& list) {
  std::vector<prototype::PinnedItem> pins;
  if (list.size() > prototype::kMaxWorkspaceSessionTabs)
    return std::nullopt;
  pins.reserve(list.size());
  std::set<std::string_view> seen;
  std::set<std::string_view> folders;
  for (const auto& value : list) {
    const auto* pin = value.GetIfDict();
    if (!pin || pin->size() != 6u + pin->contains("github") + pin->contains("custom_title") +
                                   pin->contains("color"))
      return std::nullopt;
    const auto* id = pin->FindString("id");
    const auto* title = pin->FindString("title");
    const auto* url = pin->FindString("url");
    const auto* parent = pin->FindString("parent_id");
    const auto folder = pin->FindBool("folder");
    const auto profile_pin = pin->FindBool("profile_pin");
    if (!id || id->empty() || id->size() > 256 ||
        !std::ranges::all_of(*id, [](char c) { return c >= '!' && c <= '~'; }) ||
        !seen.insert(*id).second || !title || title->size() > 32768 || !url ||
        url->size() > 32768 || !parent ||
        (!parent->empty() && !folders.contains(*parent)) ||
        !folder || !profile_pin || (*profile_pin && (*folder || !parent->empty()))) {
      return std::nullopt;
    }
    GURL target(*url);
    if (*folder ? !url->empty() : url->empty() || !CanRestoreWorkspaceURL(target))
      return std::nullopt;
    if (*folder)
      folders.insert(*id);
    prototype::PinnedItem item{*id, *parent, *title, std::move(target), *folder, *profile_pin};
    if (pin->contains("custom_title")) {
      const auto* custom = pin->FindString("custom_title");
      if (!custom || custom->size() > 1024 || *folder)
        return std::nullopt;
      item.custom_title = *custom;
    }
    if (pin->contains("color")) {
      // A folder's own color as "#rrggbb"; without it the folder follows its workspace.
      const auto* color = pin->FindString("color");
      uint32_t rgb = 0;
      if (!*folder || !color || color->size() != 7 || (*color)[0] != '#' ||
          !std::ranges::all_of(color->substr(1), base::IsHexDigit<char>) ||
          !base::HexStringToUInt(color->substr(1), &rgb))
        return std::nullopt;
      item.color = 0xFF000000u | rgb;
    }
    if (pin->contains("github")) {
      const auto* github = pin->FindDict("github");
      if (!*folder || !github || github->size() != 3)
        return std::nullopt;
      const auto* login = github->FindString("login");
      const auto* repository = github->FindString("repository");
      const auto* token = github->FindString("encrypted_token");
      std::string ciphertext;
      if (!login || login->size() > 39 || !repository ||
          repository->size() > 140 || !token || token->size() > 4096 ||
          (!token->empty() && !base::Base64Decode(*token, &ciphertext))) {
        return std::nullopt;
      }
      item.live_folder = prototype::LiveFolderConfig{*login, *repository, *token};
    }
    pins.push_back(std::move(item));
  }
  return pins;
}

}  // namespace

std::optional<std::vector<prototype::PinnedItem>> ReadWorkspacePins(
    const base::DictValue& entry) {
  if (!entry.contains("pins"))
    return std::vector<prototype::PinnedItem>();
  const auto* list = entry.FindList("pins");
  return list ? ReadPins(*list) : std::nullopt;
}

std::optional<ProfileFavorites> ReadContentProfileFavorites(
    const base::DictValue& session, std::span<const Workspace> workspaces) {
  ProfileFavorites favorites;
  const auto* shared = session.FindDict("profile_favorites");
  if (session.contains("profile_favorites")) {
    const auto profiles = ReadContentProfiles(session);
    if (!profiles || !shared || shared->empty())
      return std::nullopt;
    for (const auto [id, value] : *shared) {
      const auto* list = value.GetIfList();
      auto pins = list ? ReadPins(*list) : std::nullopt;
      if (!pins || pins->empty() ||
          !std::ranges::contains(*profiles, id, &ContentProfileInfo::id) ||
          !std::ranges::all_of(*pins, &prototype::PinnedItem::profile_pin)) {
        return std::nullopt;
      }
      favorites.emplace(id, std::move(*pins));
    }
  }

  // Older sessions stored profile favorites among each workspace's pins.
  for (const auto& workspace : workspaces) {
    const auto* entry = session.FindDict(workspace.id);
    if (!entry)
      continue;
    // Current sessions store favorites separately. IsValidSession still
    // decodes and validates every local pin. Avoid doing that a second time
    // here unless the workspace includes legacy profile favorites.
    if (const auto* list = entry->FindList("pins");
        list && std::ranges::all_of(*list, [](const auto& value) {
          return value.is_dict() && value.GetDict().FindBool("profile_pin") == false;
        })) {
      continue;
    }
    auto pins = ReadWorkspacePins(*entry);
    if (!pins)
      return std::nullopt;
    for (auto& pin : *pins) {
      if (!pin.profile_pin)
        continue;
      if (shared && shared->contains(workspace.profile_id))
        return std::nullopt;
      auto& profile = favorites[workspace.profile_id];
      const auto existing = std::ranges::find(profile, pin.id, &prototype::PinnedItem::id);
      if (existing != profile.end()) {
        if (*existing != pin)
          return std::nullopt;
      } else {
        if (profile.size() >= prototype::kMaxWorkspaceSessionTabs)
          return std::nullopt;
        profile.push_back(std::move(pin));
      }
    }
  }
  return favorites;
}

base::ListValue WriteWorkspacePins(const std::vector<prototype::PinnedItem>& pins) {
  base::ListValue result;
  result.reserve(pins.size());
  for (const auto& pin : pins) {
    auto item = base::DictValue()
                    .Set("id", pin.id)
                    .Set("parent_id", pin.parent_id)
                    .Set("title", pin.title)
                    .Set("url", pin.url.spec())
                    .Set("folder", pin.folder)
                    .Set("profile_pin", pin.profile_pin);
    if (!pin.custom_title.empty())
      item.Set("custom_title", pin.custom_title);
    if (pin.folder && pin.color)
      item.Set("color", base::StringPrintf("#%06x", pin.color & 0xFFFFFFu));
    if (pin.live_folder) {
      item.Set("github", base::DictValue()
                             .Set("login", pin.live_folder->account)
                             .Set("repository", pin.live_folder->filter)
                             .Set("encrypted_token", pin.live_folder->encrypted_token));
    }
    result.Append(std::move(item));
  }
  return result;
}

bool CanRestoreWorkspaceURL(const GURL& url) {
  if (url.is_valid() && url.SchemeIsHTTPOrHTTPS())
    return !url.has_username() && !url.has_password();
  return url.is_empty() || prototype::IsNativePageTabUrl(url) ||
         url == GURL(prototype::kExtensionsTabUrl);
}

bool ValidateContentWorkspaceSession(const base::DictValue& session) {
  return IsValidSession(session);
}

bool WriteContentWorkspaceSession(const base::FilePath& path,
                                  const base::DictValue& session) {
  if (!IsValidSession(session))
    return false;
  return WriteSessionParts(path, session);
}

void CleanRemovedContentProfiles(
    const base::FilePath& session_path,
    const std::array<const char*, kWorkspaceIds.size()>& builtin_directories,
    base::DictValue& session) {
  // The caller has validated the catalogue and holds the workspace lock.
  const auto* removed = session.FindDict("removed_profiles");
  if (!removed)
    return;
  auto cleaned = removed->Clone();
  const auto root = session_path.DirName();
  const auto network_root = root.AppendASCII(kWorkspaceNetworkRoot);
  for (const auto [id, pending] : *removed) {
    if (!pending.GetBool())
      continue;
    const auto builtin = std::ranges::find(kWorkspaceIds, id);
    const bool extra = builtin == kWorkspaceIds.end();
    const auto path = root.AppendASCII(
        extra ? id : builtin_directories[builtin - kWorkspaceIds.begin()]);
    if (base::IsLink(path) || !base::DeletePathRecursively(path) ||
        (extra && (base::IsLink(network_root) ||
                   !base::DeletePathRecursively(network_root.AppendASCII(id))))) {
      LOG(WARNING) << "Could not clean up a removed Content profile";
      continue;
    }
    cleaned.Set(id, false);
  }
  if (cleaned == *removed)
    return;
  auto candidate = session.Clone();
  candidate.Set("removed_profiles", std::move(cleaned));
  if (WriteContentWorkspaceSession(session_path, candidate))
    session = std::move(candidate);
}

namespace {

// Chromium creates empty databases even for profiles never used for browsing.
// An unreadable database is not evidence that the profile is empty.
bool HasProfileRows(const base::FilePath& path, sql::Database::Tag tag,
                    base::cstring_view query) {
  if (!base::PathExists(path)) return false;
  sql::Database db(sql::DatabaseOptions().set_read_only(true), tag);
  db.set_error_callback(base::DoNothing());
  if (base::IsLink(path) || !db.Open(path)) return true;
  sql::Statement rows(db.GetUniqueStatement(query));
  return !rows.is_valid() || rows.Step() || !rows.Succeeded();
}

// Caches are rebuilt on demand; NetworkBootstrap must start empty.
constexpr auto kUncopiedProfileEntries = std::to_array<std::string_view>({
    "Cache", "Code Cache", "GPUCache", "GrShaderCache", "ShaderCache",
    "GraphiteDawnCache", "DawnGraphiteCache", "DawnWebGPUCache",
    "NetworkBootstrap", "ProfileCopyComplete"});

// Copies the entries of `from` into a new directory `to`.
bool CopyProfileEntries(const base::FilePath& from,
                        const base::FilePath& to,
                        bool skip_network) {
  if (base::IsLink(from) || !base::DirectoryExists(from) ||
      !base::CreateDirectory(to)) {
    return false;
  }
  int types = base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES;
#if BUILDFLAG(IS_POSIX) || BUILDFLAG(IS_FUCHSIA)
  types |= base::FileEnumerator::SHOW_SYM_LINKS;
#endif
  base::FileEnumerator entries(from, /*recursive=*/false, types, {},
      base::FileEnumerator::FolderSearchPolicy::MATCH_ONLY,
      base::FileEnumerator::ErrorPolicy::STOP_ENUMERATION);
  for (auto path = entries.Next(); !path.empty(); path = entries.Next()) {
    const auto name = path.BaseName().AsUTF8Unsafe();
    if (std::ranges::contains(kUncopiedProfileEntries, name) ||
        (skip_network && name == "Network") || base::IsLink(path)) {
      continue;
    }
    const auto target = to.Append(path.BaseName());
    if (entries.GetInfo().IsDirectory()
            ? !base::CopyDirectory(path, target, /*recursive=*/true)
            : !base::CopyFile(path, target)) {
      return false;
    }
  }
  return entries.GetError() == base::File::FILE_OK;
}

}  // namespace

void ApplyPendingProfileCopies(
    const base::FilePath& session_path,
    const std::array<const char*, kWorkspaceIds.size()>& builtin_directories,
    base::DictValue& session) {
  // The caller holds the workspace lock and no profile store is open yet, so
  // every database is copied in a consistent state.
  const auto* requested = session.FindDict("pending_profile_copies");
  auto pending = requested ? requested->Clone() : base::DictValue();
  const auto profiles = ReadContentProfiles(session);
  if (!profiles) return;
  if (!requested && std::ranges::none_of(*profiles, [](const auto& profile) {
        return profile.copy_state == "new";
      })) return;
  auto candidate = session.Clone();
  auto set_state = [&](std::string_view id, bool review) {
    for (auto& item : *candidate.FindList("extra_profiles")) {
      auto& entry = item.GetDict();
      if (*entry.FindString("id") != id) continue;
      if (review && entry.contains("copy_from")) entry.Set("copy_state", "review");
      else entry.Remove("copy_state");
      return;
    }
  };
  const auto root = session_path.DirName();
  const auto network_root = root.AppendASCII(kWorkspaceNetworkRoot);
  const auto directory = [&](std::string_view id) {
    const auto builtin = std::ranges::find(kWorkspaceIds, id);
    return builtin == kWorkspaceIds.end()
               ? root.AppendASCII(id)
               : root.AppendASCII(builtin_directories[builtin - kWorkspaceIds.begin()]);
  };
  const auto network = [&](const ContentProfileInfo& profile) {
    return profile.separate_network ? network_root.AppendASCII(profile.id)
                                    : directory(profile.id).AppendASCII("Network");
  };
  for (const auto& profile : *profiles) {
    if (profile.copy_state != "new" || pending.contains(profile.id)) continue;
    // A synchronized placeholder can be used before its first restart.
    const auto path = directory(profile.id);
    if (base::PathExists(path.AppendASCII("ProfileCopyComplete"))) {
      set_state(profile.id, false);
      continue;
    }
    if (base::IsLink(path) || base::IsLink(network(profile)) ||
        HasProfileRows(path.AppendASCII("History"), "History", "SELECT 1 FROM visits LIMIT 1") ||
        HasProfileRows(path.AppendASCII("Login Data"), "Passwords", "SELECT 1 FROM logins LIMIT 1") ||
        base::PathExists(network(profile).AppendASCII("Cookies")) ||
        base::PathExists(path.AppendASCII("Extensions")) ||
        base::PathExists(path.AppendASCII("IndexedDB")) ||
        base::PathExists(path.AppendASCII("Service Worker")) ||
        base::PathExists(path.AppendASCII("Content Site Permissions"))) {
      set_state(profile.id, true);
      continue;
    }
    pending.Set(profile.id, profile.copy_from);
  }
  candidate.Remove("pending_profile_copies");
  for (const auto [target_id, source_id] : pending) {
    const auto target = std::ranges::find(*profiles, target_id, &ContentProfileInfo::id);
    const auto source = std::ranges::find(*profiles, source_id.GetString(), &ContentProfileInfo::id);
    if (target == profiles->end()) continue;
    if (source == profiles->end() || !source->copy_state.empty() ||
        pending.contains(source->id)) {
      // A late source or a chain can become ready on a subsequent start.
      if (target->copy_state.empty() && source != profiles->end())
        candidate.EnsureDict("pending_profile_copies")->Set(target_id, source_id.Clone());
      continue;
    }
    // The session write can fail after the directory swap. Never replay a
    // successful copy over data the target saved in the meantime.
    if (base::PathExists(directory(target_id).AppendASCII("ProfileCopyComplete"))) {
      set_state(target_id, false);
      continue;
    }
    const auto staging = root.AppendASCII(std::string(target_id) + ".copy");
    const auto staging_network =
        target->separate_network
            ? network_root.AppendASCII(std::string(target_id) + ".copy")
            : staging.AppendASCII("Network");
    if (base::IsLink(network_root) || base::IsLink(staging) ||
        base::IsLink(staging_network) || base::IsLink(directory(target_id)) ||
        base::IsLink(network(*target))) {
      set_state(target_id, true);
      continue;
    }
    (void)base::DeletePathRecursively(staging);
    if (target->separate_network)
      (void)base::DeletePathRecursively(staging_network);
    const auto source_network = network(*source);
    bool copied =
        CopyProfileEntries(directory(source->id), staging, /*skip_network=*/true) &&
        (base::DirectoryExists(source_network)
             ? CopyProfileEntries(source_network, staging_network, false)
             : base::CreateDirectory(staging_network)) &&
        (target->separate_network ||
         base::CreateDirectory(staging.AppendASCII("NetworkBootstrap"))) &&
        base::WriteFile(staging.AppendASCII("ProfileCopyComplete"), target_id);
    if (copied) {
      // Set the destination aside and restore it if either move fails.
      std::vector<std::pair<base::FilePath, base::FilePath>> moves = {
          {staging, directory(target->id)}};
      if (target->separate_network)
        moves.emplace_back(staging_network, network(*target));
      size_t aside = 0, placed = 0;
      for (const auto& [from, into] : moves) {
        (void)base::DeletePathRecursively(into.AddExtensionASCII("old"));
        if (!base::Move(into, into.AddExtensionASCII("old")))
          break;
        ++aside;
      }
      if (aside == moves.size()) {
        for (const auto& [from, into] : moves) {
          if (!base::Move(from, into))
            break;
          ++placed;
        }
      }
      copied = placed == moves.size();
      for (size_t i = 0; i < moves.size(); ++i) {
        const auto& into = moves[i].second;
        if (copied) {
          (void)base::DeletePathRecursively(into.AddExtensionASCII("old"));
        } else if (i < aside) {
          if (i < placed)
            (void)base::DeletePathRecursively(into);
          (void)base::Move(into.AddExtensionASCII("old"), into);
        }
      }
    }
    if (!copied) {
      LOG(WARNING) << "Could not copy a Content profile; original data retained";
      (void)base::DeletePathRecursively(staging);
      if (target->separate_network)
        (void)base::DeletePathRecursively(staging_network);
    }
    if (!target->copy_from.empty()) set_state(target_id, !copied);
  }
  if (candidate == session) return;
  if (!WriteContentWorkspaceSession(session_path, candidate))
    LOG(WARNING) << "Could not record finished Content profile copies";
  session = std::move(candidate);
}

bool IsPreparedContentWorkspace(const base::FilePath& root,
                                std::string_view layout) {
  base::FilePath normalized;
  if (!root.IsAbsolute() || root.ReferencesParent() || base::IsLink(root) ||
      !base::NormalizeFilePath(root, &normalized) ||
      normalized != root.NormalizePathSeparators() ||
      !base::DirectoryExists(normalized)) {
    return false;
  }
  for (auto directory = normalized;; directory = directory.DirName()) {
    for (const char* name : {"ZitterWorkspaces.json", "Local State"}) {
      const auto path = directory.AppendASCII(name);
      if (base::PathExists(path) || base::IsLink(path))
        return false;
    }
    if (directory.DirName() == directory)
      break;
  }
  const auto marker = root.AppendASCII("ContentWorkspaceLayout");
  const std::string expected =
      "zitter-content-workspace-v1 " + std::string(layout) + "\n";
  base::File::Info info;
  std::string value;
  return !base::IsLink(marker) && base::GetFileInfo(marker, &info) &&
         !info.is_directory &&
         info.size == static_cast<int64_t>(expected.size()) &&
         base::ReadFileToStringWithMaxSize(marker, &value, expected.size()) &&
         value == expected;
}

bool HasPendingFactoryReset(const base::FilePath& root) {
  const auto marker = root.AppendASCII(kFactoryResetMarker);
  base::File::Info info;
  std::string data;
  return !base::IsLink(marker) && base::GetFileInfo(marker, &info) &&
         !info.is_directory &&
         info.size == static_cast<int64_t>(kFactoryResetValue.size()) &&
         base::ReadFileToStringWithMaxSize(marker, &data, kFactoryResetValue.size()) &&
         data == kFactoryResetValue;
}

bool ScheduleFactoryReset(const base::FilePath& root) {
  const auto marker = root.AppendASCII(kFactoryResetMarker);
  return !base::IsLink(marker) &&
         base::ImportantFileWriter::WriteFileAtomically(marker, kFactoryResetValue);
}

base::expected<bool, FactoryResetError> ApplyPendingFactoryReset(
    const base::FilePath& root,
    std::string_view replacement_layout,
    bool preserve_probe_key) {
  if (!HasPendingFactoryReset(root))
    return false;
#if BUILDFLAG(IS_WIN)
  if (base::FeatureList::GetInstance() &&
      !base::FeatureList::IsEnabled(base::features::kPreventReparsePointTraversal))
    return base::unexpected(FactoryResetError{root});
#endif
  base::FileEnumerator entries(root, false, base::FileEnumerator::NAMES_ONLY,
      {}, base::FileEnumerator::FolderSearchPolicy::MATCH_ONLY,
      base::FileEnumerator::ErrorPolicy::STOP_ENUMERATION);
  const auto marker = root.AppendASCII(kFactoryResetMarker);
  const auto lock = root.AppendASCII("WorkspaceLock");
  const auto layout = root.AppendASCII("ContentWorkspaceLayout");
  const auto probe_key = root.AppendASCII("probe-cookie-key");
  std::vector<base::FilePath> data;
  for (auto entry = entries.Next(); !entry.empty(); entry = entries.Next()) {
    if (entry != marker && entry != layout &&
        !base::FilePath::CompareEqualIgnoreCase(entry.value(), lock.value()) &&
        (!preserve_probe_key || entry != probe_key))
      data.push_back(std::move(entry));
  }
  if (entries.GetError() != base::File::FILE_OK)
    return base::unexpected(FactoryResetError{
        root, entries.GetError() == base::File::FILE_ERROR_ACCESS_DENIED});
  for (const auto& entry : data) {
    if (!base::DeletePathRecursively(entry))
      return base::unexpected(FactoryResetError{
          entry, base::File::GetLastFileError() == base::File::FILE_ERROR_ACCESS_DENIED});
  }
  if (!replacement_layout.empty() &&
      !base::ImportantFileWriter::WriteFileAtomically(
          layout,
          "zitter-content-workspace-v1 " + std::string(replacement_layout) + "\n")) {
    return base::unexpected(FactoryResetError{layout});
  }
  if (!base::DeleteFile(marker))
    return base::unexpected(FactoryResetError{
        marker, base::File::GetLastFileError() == base::File::FILE_ERROR_ACCESS_DENIED});
  return true;
}

std::optional<base::DictValue> ReadContentWorkspaceSession(
    const base::FilePath& path) {
  if (base::IsLink(path))
    return std::nullopt;
  if (!base::PathExists(path))
    return base::DictValue();
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(path, &json, kMaxSessionBytes))
    return std::nullopt;
  auto session = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!session || !ExpandSessionParts(path, *session) || !IsValidSession(*session))
    return std::nullopt;
  return session;
}

}  // namespace zitter::content_embedder
