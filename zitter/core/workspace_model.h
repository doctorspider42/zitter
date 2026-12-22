#ifndef ZITTER_CORE_WORKSPACE_MODEL_H_
#define ZITTER_CORE_WORKSPACE_MODEL_H_

#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace zitter {

enum class LiveFolderProvider { kGitHub, kGitLab, kJira };
inline constexpr auto kLiveFolderProviders = std::to_array({
    LiveFolderProvider::kGitHub, LiveFolderProvider::kGitLab,
    LiveFolderProvider::kJira});

struct Workspace {
  std::string id;
  std::string profile_id;
  std::string name;
  std::array<bool, kLiveFolderProviders.size()> live_folders_enabled{true, true, true};

  bool LiveFoldersEnabled(LiveFolderProvider provider) const {
    return live_folders_enabled[static_cast<std::size_t>(provider)];
  }
};

// Product metadata only. Chromium owns profiles and live page state.
// Each window has its own model: the workspaces are common to all of them, the
// active workspace belongs to the window.
class WorkspaceModel {
 public:
  WorkspaceModel();
  // Uses workspaces that several models share and that outlive them, with none
  // active yet.
  explicit WorkspaceModel(std::vector<Workspace>& shared);
  WorkspaceModel(const WorkspaceModel&) = delete;
  WorkspaceModel& operator=(const WorkspaceModel&) = delete;
  ~WorkspaceModel();
  bool Add(Workspace workspace);
  bool Remove(std::string_view id);
  bool Update(std::string_view id, std::string name, std::string profile_id);
  bool SetLiveFoldersEnabled(std::string_view id, LiveFolderProvider provider, bool enabled);
  const Workspace* Find(std::string_view id) const;
  const Workspace* active() const;
  bool SetActive(std::string_view id);
  const std::vector<Workspace>& workspaces() const { return workspaces_; }

 private:
  std::vector<Workspace> own_workspaces_;
  std::reference_wrapper<std::vector<Workspace>> workspaces_;
  std::string active_id_;
};

}  // namespace zitter
#endif
