// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_WORKSPACE_SESSION_STORE_H_
#define ZITTER_CONTENT_WORKSPACE_SESSION_STORE_H_

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "chromium/prototype/browser_data.h"
#include "zitter/core/workspace_model.h"

class GURL;

namespace zitter::content_embedder {

inline constexpr std::array<std::string_view, 2> kWorkspaceIds = {
    "work", "personal"};
inline constexpr std::array<std::string_view, 2> kBuiltinProfileNames = {
    "Work", "Personal"};
inline constexpr size_t kMaxContentWorkspaces = 64;
inline constexpr size_t kMaxContentWindows = 16;
inline constexpr size_t kMaxContentProfiles = 32;

struct ContentProfileInfo {
  std::string id;
  std::string name;
  bool separate_network = false;
  std::string import_source = {};
  // Only the source ID travels. The receiving device owns the decision.
  std::string copy_from = {};
  std::string copy_state = {};  // Empty once handled, otherwise "new" or "review".
};
inline constexpr char kWorkspaceNetworkRoot[] = "NetworkProfiles";

bool IsPreparedContentWorkspace(const base::FilePath& root, std::string_view layout);
bool HasPendingFactoryReset(const base::FilePath& root);
bool ScheduleFactoryReset(const base::FilePath& root);
struct FactoryResetError {
  base::FilePath path;
  bool access_denied = false;
};
// Run while holding the workspace lock, before opening any profile stores.
// On failure, leaves the reset pending.
base::expected<bool, FactoryResetError> ApplyPendingFactoryReset(
    const base::FilePath& root,
    std::string_view replacement_layout = {},
    bool preserve_probe_key = false);
bool ValidProfileCopy(std::string_view target, std::string_view source);
bool IsContentWorkspaceName(std::string_view name);
std::optional<std::vector<ContentProfileInfo>> ReadContentProfiles(
    const base::DictValue& session);
std::optional<std::vector<Workspace>> ReadContentWorkspaces(
    const base::DictValue& session);

struct WorkspaceSplit {
  std::vector<size_t> tabs;
  std::vector<double> weights;
  bool vertical = false;
};

std::optional<WorkspaceSplit> ReadWorkspaceSplit(const base::DictValue& entry,
                                                 size_t tab_count);

std::optional<std::vector<prototype::PinnedItem>> ReadWorkspacePins(
    const base::DictValue& entry);
using ProfileFavorites = std::map<std::string, std::vector<prototype::PinnedItem>>;
std::optional<ProfileFavorites> ReadContentProfileFavorites(
    const base::DictValue& session, std::span<const Workspace> workspaces);
base::ListValue WriteWorkspacePins(const std::vector<prototype::PinnedItem>& pins);

bool CanRestoreWorkspaceURL(const GURL& url);
bool ValidateContentWorkspaceSession(const base::DictValue& session);
std::optional<base::DictValue> ReadContentWorkspaceSession(
    const base::FilePath& path);
bool WriteContentWorkspaceSession(const base::FilePath& path,
                                  const base::DictValue& session);
void CleanRemovedContentProfiles(
    const base::FilePath& session_path,
    const std::array<const char*, kWorkspaceIds.size()>& builtin_directories,
    base::DictValue& session);
// Fills each profile made by "Duplikuj profil" from its source profile.
// Run while holding the workspace lock, before opening any profile stores.
void ApplyPendingProfileCopies(
    const base::FilePath& session_path,
    const std::array<const char*, kWorkspaceIds.size()>& builtin_directories,
    base::DictValue& session);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_WORKSPACE_SESSION_STORE_H_
