// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "workspace_timeline.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/strings/string_number_conversions.h"
#include "crypto/hash.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "chromium/prototype/workspace_session.h"
#include "chromium/prototype/workspace_urls.h"
#include "workspace_session_store.h"

namespace zitter::content_embedder {
namespace {

constexpr size_t kMaxTimelineFileBytes = 64 * 1024 * 1024;

bool LoadLine(sidebar::Timeline& timeline, sidebar::TimelineFrame& frame,
              std::string_view text,
              const std::vector<Workspace>& workspaces,
              const base::DictValue* removed, const base::DictValue* epochs) {
  const auto line = base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  if (!line)
    return false;
  const auto time = line->FindDouble("t");
  const auto* workspace = line->FindString("w");
  if (!time || *time < 0 || *time > 32503680000000.0 ||
      std::floor(*time) != *time || !workspace) {
    return false;
  }
  const auto owner = std::ranges::find(workspaces, *workspace, &Workspace::id);
  const bool deleted = owner == workspaces.end();
  const auto* profile_id = deleted ? (removed ? removed->FindString(*workspace)
                                              : nullptr)
                                   : &owner->profile_id;
  if (!profile_id)
    return false;
  const auto* epoch = line->FindString("e");
  const auto* expected_epoch = epochs ? epochs->FindString(*workspace) : nullptr;
  if (line->contains("e") &&
      (!epoch || !base::Uuid::ParseLowercase(*epoch).is_valid() || !expected_epoch)) {
    return false;
  }
  const bool stale = expected_epoch && (!epoch || *epoch != *expected_epoch);
  const size_t fields = line->size() - (epoch != nullptr);
  const auto milliseconds = static_cast<int64_t>(*time);
  if (const auto* name = line->FindString("m")) {
    return fields == 3 &&
           (deleted || stale || timeline.timeline_mark({milliseconds, *workspace, *name}));
  }
  const auto* profile = line->FindString("p");
  const auto active = line->FindInt("a");
  const auto* tabs = line->FindList("tabs");
  const auto replace = line->FindBool("r");
  if (!profile || (!stale && *profile != *profile_id) || !active || !tabs ||
      tabs->size() > prototype::kMaxWorkspaceSessionTabs ||
      *active < -1 || *active >= static_cast<int>(tabs->size()) ||
      fields != (replace ? 6u : 5u)) {
    return false;
  }
  // A tab switch often changes just the selected index. Reuse the previous
  // validated canonical URL only on an exact match within the same space.
  if (std::string_view(frame.workspace.data(), frame.workspace.size()) != *workspace ||
      std::string_view(frame.profile.data(), frame.profile.size()) != *profile) {
    frame.tabs.clear();
    frame.workspace = *workspace;
    frame.profile = *profile;
  }
  frame.t_ms = milliseconds;
  frame.active = *active;
  frame.tabs.truncate(tabs->size());
  frame.tabs.reserve(tabs->size());
  for (size_t i = 0; i < tabs->size(); ++i) {
    const auto& value = (*tabs)[i];
    const auto* pair = value.GetIfList();
    if (!pair || pair->size() != 2 || !(*pair)[0].is_string() ||
        !(*pair)[1].is_string()) {
      return false;
    }
    const auto& spec = (*pair)[0].GetString();
    const auto& title = (*pair)[1].GetString();
    if (spec.size() > 32768 || title.size() > 32768)
      return false;
    if (i < frame.tabs.size()) {
      auto& previous = frame.tabs[i];
      if (spec == std::string_view(previous.url.data(), previous.url.size())) {
        if (title != std::string_view(previous.title.data(), previous.title.size()))
          previous.title = title;
        continue;
      }
    }
    const GURL url(spec);
    // Settings tabs are part of the session (see RecordClosedTab).
    if (url.is_empty() ||
        (!CanRestoreWorkspaceURL(url) && !prototype::IsSettingsTabUrl(url)) ||
        url.spec().size() > 32768) {
      return false;
    }
    if (i < frame.tabs.size())
      frame.tabs[i] = {url.spec(), title};
    else
      frame.tabs.push_back({url.spec(), title});
  }
  return deleted || stale || timeline.timeline_load(frame, replace.value_or(false));
}

bool AppendLine(base::DictValue value, const base::DictValue& epochs,
                std::string& data) {
  if (const auto* epoch = epochs.FindString(*value.FindString("w")))
    value.Set("e", *epoch);
  const auto line = base::WriteJson(value);
  if (!line || line->size() >= kMaxTimelineFileBytes - data.size())
    return false;
  data.append(*line).push_back('\n');
  return true;
}

constexpr size_t kMaxDelta = 2 * 1024 * 1024;
constexpr size_t kTailBytes = 4096;

base::FilePath PendingPath(const base::FilePath& path) {
  return path.AddExtension(FILE_PATH_LITERAL("pending"));
}

std::string Fingerprint(std::string_view text) {
  return base::HexEncodeLower(crypto::hash::Sha256(text));
}

// A pending write contains the base length, a tail fingerprint, the digest
// of the delta and the delta itself. Never truncate an unrecognized file.
bool CompletePending(std::string_view pending, std::string& data) {
  const size_t split = pending.find('\n');
  size_t offset;
  if (split == std::string_view::npos ||
      !base::StringToSizeT(pending.substr(0, split), &offset) ||
      !offset || offset > data.size()) return false;
  pending.remove_prefix(split + 1);
  if (pending.size() <= 128) return false;
  const auto delta = pending.substr(128);
  const auto prefix = std::string_view(data).substr(0, offset);
  if (delta.size() > kMaxDelta || delta.size() > kMaxTimelineFileBytes - offset ||
      prefix.back() != '\n' || delta.back() != '\n' ||
      pending.substr(0, 64) != Fingerprint(prefix.substr(offset - std::min(offset, kTailBytes))) ||
      pending.substr(64, 64) != Fingerprint(delta) ||
      !delta.starts_with(std::string_view(data).substr(offset))) return false;
  data.append(delta.substr(data.size() - offset));
  return true;
}

bool AppendFrame(const sidebar::TimelineFrame& frame, bool replace,
                 const base::DictValue& epochs, std::string& data) {
  base::ListValue tabs;
  for (const auto& tab : frame.tabs) {
    tabs.Append(base::ListValue().Append(std::string(tab.url))
                                 .Append(std::string(tab.title)));
  }
  auto line = base::DictValue().Set("t", static_cast<double>(frame.t_ms))
                               .Set("w", std::string(frame.workspace))
                               .Set("p", std::string(frame.profile))
                               .Set("a", frame.active)
                               .Set("tabs", std::move(tabs));
  if (replace) line.Set("r", true);
  return AppendLine(std::move(line), epochs, data);
}

bool AppendDelta(const base::FilePath& path, const std::string& data) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ |
                        base::File::FLAG_APPEND);
  if (!file.IsValid()) return false;
  const int64_t length = file.GetLength();
  if (length <= 0 || static_cast<size_t>(length) > kMaxTimelineFileBytes / 2)
    return false;
  std::string tail(std::min<size_t>(length, kTailBytes), '\0');
  if (!file.ReadAndCheck(length - tail.size(), base::as_writable_byte_span(tail)) ||
      tail.back() != '\n') return false;
  const auto pending = PendingPath(path);
  const auto journal = base::NumberToString(length) + "\n" + Fingerprint(tail) +
                       Fingerprint(data) + data;
  return base::ImportantFileWriter::WriteFileAtomically(pending, journal) &&
         file.WriteAtCurrentPosAndCheck(base::as_byte_span(data)) &&
         file.Flush() && base::DeleteFile(pending);
}

}  // namespace

base::FilePath WorkspaceTimelinePath(const base::FilePath& session_path) {
  return session_path.ReplaceExtension(FILE_PATH_LITERAL(".timeline.jsonl"));
}

std::unique_ptr<prototype::TimelineStore> ReadWorkspaceTimeline(
    const base::FilePath& path, const base::DictValue& session) {
  if (base::IsLink(path))
    return nullptr;
  auto store = std::make_unique<prototype::TimelineStore>();
  const auto pending = PendingPath(path);
  if (base::IsLink(pending)) return nullptr;
  const bool recovering = base::PathExists(pending);
  if (!base::PathExists(path)) {
    if (recovering) return nullptr;
    return store;
  }
  const auto workspaces = ReadContentWorkspaces(session);
  if (!workspaces)
    return nullptr;
  std::string data;
  if (!base::ReadFileToStringWithMaxSize(path, &data, kMaxTimelineFileBytes))
    return nullptr;
  if (recovering) {
    std::string journal;
    if (!base::ReadFileToStringWithMaxSize(pending, &journal, kMaxDelta + 160) ||
        !CompletePending(journal, data)) return nullptr;
  }
  const auto* removed = session.FindDict("removed_workspaces");
  const auto* epochs = session.FindDict("timeline_epochs");
  sidebar::TimelineFrame frame{};
  std::string_view remaining(data);
  while (!remaining.empty()) {
    const size_t end = remaining.find('\n');
    const auto line = base::TrimWhitespaceASCII(remaining.substr(0, end),
                                                 base::TRIM_ALL);
    if (!line.empty() && !LoadLine(*store->current, frame, line, *workspaces, removed, epochs))
      return nullptr;
    if (end == std::string_view::npos)
      break;
    remaining.remove_prefix(end + 1);
  }
  if (recovering &&
      (!base::ImportantFileWriter::WriteFileAtomically(path, data) ||
       !base::DeleteFile(pending))) return nullptr;
  return store;
}

bool WriteWorkspaceTimeline(const base::FilePath& path,
                            rust::Box<sidebar::Timeline> snapshot,
                            const base::DictValue& epochs,
                            std::shared_ptr<bool> failed, bool force_full) {
  std::string data;
  const auto pending = PendingPath(path);
  const bool retry = std::exchange(*failed, true);
  if (base::IsLink(path) || base::IsLink(pending)) return false;
  if (!retry && !force_full && !base::PathExists(pending) && base::PathExists(path)) {
    for (const auto& change : snapshot->timeline_changes()) {
      if (!AppendFrame(change.frame, change.replace, epochs, data) ||
          data.size() > kMaxDelta) {
        data.clear();
        break;
      }
    }
    if (!data.empty() && AppendDelta(path, data)) {
      *failed = false;
      return true;
    }
    data.clear();
  }
  for (const auto& mark : snapshot->timeline_marks()) {
    if (!AppendLine(base::DictValue()
                        .Set("t", static_cast<double>(mark.t_ms))
                        .Set("w", std::string(mark.workspace))
                        .Set("m", std::string(mark.name)),
                    epochs, data)) {
      return false;
    }
  }
  for (const auto& frame : snapshot->timeline_frames()) {
    if (!AppendFrame(frame, false, epochs, data)) return false;
  }
  if (base::PathExists(pending)) {
    // Resolve a previous interrupted append before superseding its journal.
    std::string previous, journal;
    if (!base::ReadFileToStringWithMaxSize(path, &previous, kMaxTimelineFileBytes) ||
        !base::ReadFileToStringWithMaxSize(pending, &journal, kMaxDelta + 160) ||
        !CompletePending(journal, previous) ||
        !base::ImportantFileWriter::WriteFileAtomically(path, previous) ||
        !base::DeleteFile(pending)) return false;
  }
  *failed = !base::ImportantFileWriter::WriteFileAtomically(path, data);
  return !*failed;
}

}  // namespace zitter::content_embedder
