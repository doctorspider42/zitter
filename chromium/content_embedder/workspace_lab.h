// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_WORKSPACE_LAB_H_
#define ZITTER_CONTENT_WORKSPACE_LAB_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_WIN)
#include "base/win/windows_types.h"
#include "system_toasts_win.h"
#endif
#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/memory_pressure_listener.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ptr_exclusion.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/process/process_handle.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/unguessable_token.h"
#include "base/values.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chromium/assistant/codex_setup.h"
#include "chromium/prototype/assistant_host.h"
#include "chromium/prototype/before_unload_batch.h"
#include "components/find_in_page/find_result_observer.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/web_contents_observer.h"
#include "extension_registry_probe.h"
#include "pdf/buildflags.h"
#include "printing/buildflags/buildflags.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/gfx/image/image.h"
#include "ui/views/views_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"
#include "zitter/application/workspace_controller.h"
#include "zitter/core/browser_state.h"
#include "zitter/core/workspace_model.h"
#include "zitter/ports/workspace_runtime.h"
#include "workspace_session_store.h"
#include "chromium/prototype/night_shift_config.h"

#include "ui/shell_dialogs/select_file_dialog.h"

namespace content {
class BrowserContext;
class NavigationHandle;
struct ContextMenuParams;
struct OpenURLParams;
}
namespace ui {
class ScopedSetSelectFileDialogFactory;
}
namespace views {
class BubbleDialogDelegate;
class DialogDelegate;
class LayoutProvider;
class Checkbox;
class Combobox;
class View;
class WebView;
class Widget;
class WidgetDelegate;
}
namespace gfx { class Image; }

namespace network { class SimpleURLLoader; }

namespace zitter::prototype {
struct ShellState;
struct BrowsingImportData;
struct BrowsingImportResult;
enum class PageCommand;
struct NavigationHistoryEntry;
struct PrintOptions;
class FingerprintToolbar;
class UserAgentToolbar;
struct UserAgentPanelState;
struct UserAgentSettings;
class ShieldButton;
class ShieldCard;
class AdBlockingRulesPanel;
class AssistantPanel;
class AdblockFilterLists;
class DownloadPanel;
class HistoryPanel;
class PasswordsPanel;
class WorkspaceShell;
struct PaletteResult;
struct TimelineStore;
}

namespace os_crypt_async { class OSCryptAsync; }

namespace extensions {
class Extension;
class PermissionSet;
}  // namespace extensions

class PrefService;

namespace zitter::content_embedder {

inline constexpr char kInteractiveImportProbe[] =
    "zitter-content-interactive-import-probe";
inline constexpr char kInteractiveImportKeychainProbe[] =
    "zitter-content-interactive-import-keychain-probe";

inline constexpr char kWorkspaceLab[] = "zitter-content-workspace";
inline constexpr char kWorkspaceKeychain[] = "zitter-content-workspace-keychain";
inline constexpr char kWorkspaceLegacyKeychain[] =
    "zitter-content-workspace-legacy-keychain";
inline constexpr char kWorkspaceProbe[] = "zitter-content-workspace-probe";
inline constexpr char kWorkspaceRoot[] = "zitter-content-workspace-root";
inline constexpr char kOpenPreparedWorkspace[] =
    "zitter-content-open-prepared-workspace";
inline constexpr char kWorkspaceSmokeTest[] =
    "zitter-content-workspace-smoke-test";
inline constexpr char kWorkspaceTlsProbe[] = "zitter-content-workspace-tls-probe";
inline constexpr char kWorkspaceTrustedTlsProbe[] =
    "zitter-content-workspace-trusted-tls-probe";
inline constexpr char kWorkspaceNativePasskeyPreflight[] =
    "zitter-content-workspace-native-passkey-preflight";
inline constexpr char kWorkspaceWebAuthnProbe[] =
    "zitter-content-workspace-webauthn-probe";
inline constexpr char kWorkspaceHistoryPanelProbe[] =
    "zitter-content-history-panel-smoke-test";
inline constexpr char kWorkspaceAddressHistoryProbe[] =
    "zitter-content-address-history-smoke-test";
inline constexpr char kWorkspacePasswordProbe[] =
    "zitter-content-workspace-password-probe";
inline constexpr char kWorkspaceClearDataProbe[] =
    "zitter-content-clear-data-smoke-test";

class LabViewsDelegate final : public views::ViewsDelegate {
#if BUILDFLAG(IS_MAC)
 public:
  ui::ContextFactory* GetContextFactory() override;
#elif BUILDFLAG(IS_WIN)
 public:
  // Gives bubbles and other parented popups their own top-level window, as
  // Chrome does, so they get a frameless native frame instead of views'
  // classic DefaultFrameView inside the parent window.
  void OnBeforeWidgetInit(views::Widget::InitParams* params,
                          views::internal::NativeWidgetDelegate* delegate) override;
  HICON GetDefaultWindowIcon() const override;
#endif
};

class UiAutomation;

class FactoryResetStartupDialog {
 public:
  FactoryResetStartupDialog(const FactoryResetError& error,
                            bool workspace_locked,
                            const base::FilePath& automation_root,
                            base::RepeatingClosure quit);
  ~FactoryResetStartupDialog();

 private:
  std::unique_ptr<UiAutomation> automation_;
  std::unique_ptr<views::LayoutProvider> layout_provider_;
  std::unique_ptr<LabViewsDelegate> views_delegate_;
  std::unique_ptr<views::DialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
};

class AdblockCacheProbe;
class WorkspaceDevTools;
class WorkspaceWebAuthnProbe;
class WorkspacePdfExport;
class WorkspacePdfPreview;
class ProfileContext;
class AssistantReloadNavigation;
class WorkspaceMediaAccess;
class ExtensionNavigationProbe;
class ManagedExtension;
class WorkspaceExtensionInstall;

class WorkspaceFaviconRefresh;
class WorkspacePasswordClear;
class WorkspacePasswordCsvImport;
class WorkspaceWebApps;

class WorkspaceLab final : private WorkspaceRuntime,
                           private prototype::AssistantHost,
                           private content::BrowsingDataRemover::Observer,
                           private content::WebContentsObserver,
                           private find_in_page::FindResultObserver,
                           private ui::AcceleratorTarget,
                           private ui::SelectFileDialog::Listener,
                           private views::WidgetObserver,
                           private base::MemoryPressureListener {
 public:
  WorkspaceLab(const base::FilePath& settings_path,
               const base::FilePath& temporary_root,
               base::FilePath session_path,
               base::DictValue session,
               std::unique_ptr<prototype::TimelineStore> timeline,
               GURL session_probe_url,
               ProfileContext* work,
               ProfileContext* personal,
               bool dark,
               bool smoke,
               WorkspaceLab* private_owner = nullptr,
               base::span<const std::unique_ptr<ProfileContext>> extra_profiles = {},
               os_crypt_async::OSCryptAsync* os_crypt = nullptr,
               base::FilePath user_download_directory = {},
               std::string download_safe_browsing_key = {},
               bool offer_startup_import = false,
               std::string startup_import_probe = {},
               bool allow_factory_reset = false,
               bool defer_timeline = false,
               WorkspaceLab* window_owner = nullptr);
  ~WorkspaceLab() override;

  void Start(base::OnceCallback<void(bool)> done,
             base::OnceClosure quit_from_app_for_testing = {});
  void RequestClose();
  void OpenExternalUrl(GURL url);
  // A command from another zitter.exe or the taskbar jump list:
  // "url:<http(s) URL or local page>", "space:<id>", "new_tab", "palette" or "focus".
  bool RunExternalCommand(std::string command);
  void SetApplicationVersion(std::string version);
  prototype::WorkspaceShell* shell() const override;
  base::span<const raw_ptr<ProfileContext>> profiles_for_shutdown() const {
    return contexts_;
  }
  bool HandleNativeMenuCommand(gfx::NativeWindow key,
                               gfx::NativeWindow main,
                               std::string command,
                               bool validate);
  // `target` names the window menu commands go to while macOS keeps the app
  // inactive behind another app; it returns whether the app is in front.
  void SetNativeMenuProbe(
      base::RepeatingCallback<bool(std::string)> activate,
      base::RepeatingCallback<bool(gfx::NativeWindow)> target = {});
  WorkspaceExtensionTab* CreateExtensionTab(content::BrowserContext& profile,
                                            const GURL& url, bool active);
  bool UpdateExtensionTab(WorkspaceExtensionTab& target, const GURL& url,
                          bool active, std::optional<bool> muted,
                          std::string_view extension_id);
  bool ReloadExtensionTab(WorkspaceExtensionTab& target, bool bypass_cache);
  WorkspaceExtensionTab* DuplicateExtensionTab(WorkspaceExtensionTab& target);
  WorkspaceExtensionTab* DiscardExtensionTab(content::BrowserContext& profile,
                                             WorkspaceExtensionTab* target);
  bool NavigateExtensionTabHistory(WorkspaceExtensionTab& target, bool forward);
  void RefreshExtensionActionAppearance();
  std::string RequestBridgeLastPassFill(content::WebContents* page);
  bool IsExtensionWindowFocused(content::BrowserContext& context) const;
  base::DictValue CreateExtensionDialog(content::BrowserContext& profile,
                                        const extensions::Extension& extension,
                                        const GURL& url, const base::DictValue& options);
  // Returns the caller's live dialog windows, optionally scoped to the sender.
  base::ListValue ExtensionDialogs(content::BrowserContext& profile,
                                   std::string_view owner,
                                   content::WebContents* sender = nullptr) const;
  bool CloseExtensionDialog(content::BrowserContext& profile, std::string_view owner, int id);
  // Brings the Workspace window forward when it shows `context`.
  bool FocusExtensionWindow(content::BrowserContext& context);
  // action.openPopup: shows the popup over the Workspace window for `context`.
  bool OpenExtensionActionPopup(content::BrowserContext& context, const std::string& id);
  base::ListValue GetExtensionCommands(content::BrowserContext& profile,
                                      const extensions::Extension& extension,
                                      bool manager_details = false) const;
  bool OpenExtensionOptionsTab(content::BrowserContext& profile,
                               const std::string& id);
  bool SetExtensionSidePanel(WorkspaceExtensionTab& tab,
                             const std::string& id, const GURL& url,
                             bool toggle = false);

  void PromptExtensionPermissions(content::BrowserContext& profile,
                                  const extensions::Extension& extension,
                                  const extensions::PermissionSet& permissions,
                                  content::WebContents* source,
                                  base::OnceCallback<void(bool)> answer);
  void RemoveExtensionTabs(base::span<WorkspaceExtensionTab* const> targets,
                           base::OnceCallback<void(bool)> done);
  bool MoveExtensionTabs(content::BrowserContext& profile,
                         base::span<WorkspaceExtensionTab* const> targets,
                         int index);

 private:
  struct TabPage;
  struct Tab;
  struct SharedState;
  const std::unique_ptr<SharedState> owned_state_;
  RAW_PTR_EXCLUSION SharedState& state_;

  // Regular windows show the same spaces and tabs. A tab that several of them
  // show has a page of its own in each. The first window (`Root`) also runs what the browser has
  // once: the session file, sync, filter lists, extensions and private windows.
  WorkspaceLab& Root() const;
  // Windows on screen, the most recently active first.
  std::vector<WorkspaceLab*> Windows() const;
  std::vector<WorkspaceLab*> Siblings() const;
  // Where a command, link or prompt without a window of its own goes.
  WorkspaceLab& FrontWindow() const;
  bool IsFrontWindow() const { return &FrontWindow() == this; }
  void BringToFront();
  bool HostsView(const views::View* view) const;
  // The window a page belongs to, or the front one for pages without one.
  using HostWindow = base::RepeatingCallback<WorkspaceLab*()>;
  WorkspaceLab* WindowForPage(content::WebContents* page) const;
  WorkspaceLab* WindowForKey(uint64_t key) const;
  HostWindow PageWindow(content::WebContents& page) const;
  HostWindow KeyWindow(uint64_t key) const;
  WorkspaceLab& ExtensionTabWindow(const WorkspaceExtensionTab& tab) const;
  // The window that shows the profile, for extension APIs that name none.
  WorkspaceLab& ExtensionWindow(content::BrowserContext& context) const;
  // Opens another window over the active space, showing `tab` when it is set.
  // `at` is where the pointer let go of a dragged tab, in screen coordinates.
  bool OpenWindow(std::optional<size_t> tab = std::nullopt,
                  std::optional<gfx::Point> at = std::nullopt);
  bool MoveTabToNewWindow(size_t index,
                          std::optional<gfx::Point> at = std::nullopt);
  WorkspaceLab* CreateSiblingWindow(base::DictValue placement);
  void RestoreSiblingWindows();
  base::ListValue CaptureSiblingWindows(const WorkspaceLab& main) const;
  void CloseSiblingWindow(WorkspaceLab* window);
  // Moves the page of the shown tab out of `from` when that is set.
  void ShowSpace(size_t workspace, WorkspaceLab* from);
  // Closes this window and leaves the others, with every tab still open.
  void CloseThisWindow();
  void CommitCloseThisWindow();
  void ParkWindow();
  // The assistant's panel is in one window at a time: panels share a file.
  void DropAssistant();
  void UnparkWindow(const gfx::Rect& bounds);
  // Runs what windows put off until the session file was written.
  void RunDeferredCloses();
  void AskToCloseWindow();
  // Keeps the other windows' selected tabs on the same tabs, or on a neighbour
  // of a tab that is gone, while a space's tab list changes.
  class TabListEdit {
   public:
    TabListEdit(WorkspaceLab& window, size_t workspace);
    TabListEdit(const TabListEdit&) = delete;
    TabListEdit& operator=(const TabListEdit&) = delete;
    ~TabListEdit();
    // Call once the list is complete and this window's own selection is right.
    void Finish();

   private:
    const raw_ref<WorkspaceLab> window_;
    const size_t workspace_;
    std::vector<uint64_t> before_;
    bool finished_ = false;
  };
  // Indices of the tabs the active space shows: one, or the panes of a split.
  std::vector<size_t> VisibleTabs() const;
  // This window's page of a tab, null when it has none.
  TabPage* OwnPage(Tab& tab) const;
  // The page this window lists for a tab: its own, else the shared one.
  TabPage& PageIn(Tab& tab) const;
  const TabPage& PageIn(const Tab& tab) const;
  TabPage* FindPage(content::WebContents* page) const;
  bool ShowsPage(const Tab& tab, const TabPage& page) const;
  // Gives this window a page of the tab: one that no window shows, or a copy.
  void ClaimPage(Tab& tab);
  TabPage CopyPage(const Tab& tab);
  // Makes this window's pages the ones that the session, sync and extensions
  // use for their tabs.
  void PreferOwnPages();
  bool ShownInOtherWindow(base::span<const size_t> indices) const;
  // Windows whose active space is `workspace`, this one first.
  std::vector<WorkspaceLab*> WindowsShowing(size_t workspace);
  // Empties the content area before the space's tabs are replaced.
  void ClearPanes();
  // Ends what this window does with the page it leaves for `page`.
  void PrepareToObserve(content::WebContents* page);
  void ForgetClosePlacements();
  void ReleasePage(const Tab& tab, TabPage& page);
  void ReleaseAllViews();
  // Takes a page's view out of the window that holds it.
  void DetachPageView(TabPage& page);
  void HideAndDetachPages(Tab& tab);
  void FocusSelectedTab();
  // Redraws the other windows after a change made in this one.
  void RefreshSiblings();
  void SyncWithSiblings();
  // Shows `fallback` when this window shows the space, which is going away.
  void MoveOffWorkspace(size_t index, const std::string& fallback);
  // Closes panels that belong to the space's profile.
  void CloseWorkspacePanels();
  void RestoreFullscreen();
  const base::FilePath settings_path_;
  const bool allow_factory_reset_;
  bool close_window_after_save_ = false;
  bool parked_ = false;
  // The window that gives its page away while this one shows the tab.
  raw_ptr<WorkspaceLab> take_from_ = nullptr;
  bool sibling_refresh_pending_ = false;
  bool syncing_with_siblings_ = false;
  std::vector<uint64_t> shown_tab_ids_;
  std::vector<std::unique_ptr<WorkspaceLab>> sibling_windows_;
  base::ListValue restored_windows_;

  bool Activate(std::string_view workspace_id,
                std::string_view profile_id) override;
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override;
  bool CanHandleAccelerators() const override;
  class ExtensionShortcutTarget;
  void RefreshExtensionShortcuts();
  bool DispatchExtensionShortcut(const ui::Accelerator& accelerator);

  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void DidStartNavigation(content::NavigationHandle* navigation) override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void DidStartLoading() override;
  void DidStopLoading() override;
  void TitleWasSet(content::NavigationEntry*) override;
  void ArmCloseHandler();
  void ConfirmDownloadShutdown();
  void OnDownloadShutdownAnswered(bool close);
  void CommitClose();
  void SaveSession(base::OnceCallback<void(bool)> done);
  void PersistWorkspaceChanges();
  void FlushPendingWorkspaceSave();
  void PinSessionSaved(bool crash_probe, bool ok);
  void SessionSaved(bool ok);
  base::DictValue CaptureWindowPlacement() const;
  struct SessionPayload;
  base::DictValue CaptureSession(SessionPayload* deferred = nullptr) const;
  base::DictValue CaptureWorkspaceSession(size_t workspace,
                                          SessionPayload* deferred = nullptr) const;
  std::vector<content::WebContents*> OpenPages() const;
  std::vector<content::WebContents*> WorkspacePages(size_t workspace) const;
  void CheckBeforeUnload(const std::vector<content::WebContents*>& pages,
                         base::OnceClosure action,
                         base::OnceClosure cancelled = {});
  void SelectWorkspace(std::string id);
  std::vector<prototype::PaletteResult> WorkspaceCommandResults(
      std::u16string query) const;
  void ActivateWorkspaceCommand(prototype::PaletteResult result);
  bool ActivateWorkspaceCommandForProbe(std::u16string query,
                                        std::string_view id);
  bool SleepWorkspace(std::string_view id);
  bool CommitWorkspaceSleep(size_t workspace);
  bool WorkspaceHasCapture(size_t workspace) const;
  void SelectTab(size_t index);
  // Ctrl+Tab: the switcher over the active workspace's tabs, most recently
  // used first (tab_switcher_view.h).
  void SwitchRecentTab(bool backwards, bool show_switcher);
  // Stamps the tab that was on screen when another one takes its place.
  void NoteActiveTab();
  // Keeps a picture of the tab's page for the switcher (asynchronously).
  void CaptureTabThumbnail(size_t index);
  bool DuplicateTab(size_t index);
  bool TabMuted(size_t index) const;
  void SetTabMuted(size_t index, bool muted);
  bool ActivateTabMuteMenuForTesting(size_t index, bool muted);
  std::optional<size_t> DuplicateWorkspaceTab(size_t workspace, size_t index);
  bool DuplicatePin(std::string id);
  bool MoveSidebarTab(size_t index, std::string target);
  bool CommitTabMove(size_t source_workspace, size_t index, size_t target);
  Tab DetachTab(size_t workspace, size_t index, bool show = true);
  std::vector<Tab> DetachTabs(size_t workspace, base::span<const size_t> indices,
                              bool show = true);
  void ReorderWorkspaceTab(size_t workspace, size_t index, size_t before);
  void CloseTab(size_t index);
  void RemoveTab(size_t index);
  void CommitExtensionTabRemoval(std::vector<std::pair<size_t, size_t>> tabs);
  void CompleteExtensionTabRemoval(bool success);
  std::optional<std::pair<size_t, size_t>> ExtensionTabPosition(
      const WorkspaceExtensionTab& target) const;
  TabPage* ExtensionPage(const WorkspaceExtensionTab& target) const;
  void NavigateExtensionTab(size_t workspace, TabPage& tab, const GURL& url);
  content::WebContents& EnsureHiddenTabPage(size_t workspace, TabPage& tab,
                                               const GURL& url);
  void ReloadWorkspacePage(content::WebContents& page, bool bypass_cache);
  struct ClosedTab {
    GURL url;
    std::u16string title;
    base::Time closed_at;
    uint64_t tab_id = 0;
  };
  ClosedTab RecordClosedTab(size_t workspace, size_t index);
  void UndoCloseOtherTabs(std::string workspace_id, std::string profile_id,
                          std::vector<std::pair<size_t, ClosedTab>> closed);
  std::optional<ClosedTab> HistoricalClosedTab() const;
  bool ReopenLastClosedTab();
  void OpenRecoveredTab(ClosedTab tab);
  void RecordTimeline(bool force);
  void PersistTimeline(base::OnceCallback<void(bool)> done = {});
  bool ClearTimeline();
  void ReplaceTimeline(std::unique_ptr<prototype::TimelineStore> replacement,
                       bool offer_undo);
  void TimelineReplacementSaved(
      std::unique_ptr<prototype::TimelineStore> previous,
      bool offer_undo,
      bool ok);
  void SetTimelineSettings(bool enabled, int days);
  void LoadDeferredTimeline();
  void TimelineLoaded(std::unique_ptr<prototype::TimelineStore> loaded);
  bool SaveTimelineSnapshot(std::string name);
  bool RestoreTimeline(int64_t time_ms, int64_t quantum_ms);
  bool ApplyTimelineLayout(size_t workspace,
                           base::DictValue layout,
                           std::u16string restore_time);
  void CommitTimelineLayout(size_t workspace,
                            base::DictValue layout,
                            std::u16string restore_time);
  std::optional<size_t> LastClosedTab() const;
  bool ReopenClosedTab(size_t newest);
  TabPage MakePage(size_t workspace, views::View* host);
  Tab MakeTab(size_t workspace, views::View* host);
  void AddTab(size_t workspace, GURL deferred_url = {},
              std::u16string deferred_title = {}, std::string pin = {});
  void OpenPin(std::string id);
  bool IsProfileFavorite(size_t workspace, const Tab& tab) const;
#if BUILDFLAG(IS_WIN)
  // Pinned pages of the spaces load one page at a time with a pause between
  // them. Creating a page holds the UI thread for tens of milliseconds, so a
  // burst of them froze the window right after startup and space switches.
  void QueueBackgroundProfileFavorites(size_t workspace, bool first);
  void ScheduleBackgroundPages(base::TimeDelta delay);
  void LoadNextBackgroundPage();
  std::deque<std::pair<std::string, uint64_t>> background_pages_;
  base::OneShotTimer background_page_timer_;
#endif
  bool PinTab(size_t index, std::string parent, std::string before);
  bool Unpin(std::string id, size_t before);
  bool MoveTab(size_t index, size_t before);
  bool MovePin(std::string id, std::string parent, std::string before);
  bool UpdatePinnedUrl(std::string workspace, std::string id, GURL url);
  bool ResetPinnedUrl(std::string id);
  bool CanEditWorkspace() const;
  bool CreatePinnedFolder(std::string workspace, std::string parent, std::string title);
  bool ConfigureGitHubFolder(std::string workspace, std::string folder,
                             std::string title, prototype::LiveFolderConfig config,
                             std::string token, bool remove_token);
  bool SaveGitHubFolder(std::string workspace, std::string profile,
                        std::optional<prototype::PinnedItem> previous,
                        prototype::PinnedItem folder);
  void RefreshGitHubFolder(std::string workspace, std::string folder);
  void ScheduleGitHubRefresh();
  void StartGitHubRefresh(std::string folder, bool manual);
  bool GitHubRefreshIsCurrent() const;
  void FetchGitHubResults(std::string token);
  void GitHubResultsReceived(std::string token, std::optional<std::string> body);
  void FinishGitHubRefresh(bool ok);
  bool RenamePinnedFolder(std::string workspace, std::string id, std::string title);
  bool SetPinnedFolderColor(std::string workspace, std::string id, uint32_t color);
  bool RemovePinnedFolder(std::string workspace, std::string id, bool contents);
  std::vector<prototype::PinnedItem> WorkspacePins(size_t workspace) const;
  std::vector<prototype::PinnedItem>& PinStorage(size_t workspace,
                                                 std::string_view id);
  // The synced pin an open tab shows, or null for an ordinary tab or a pin
  // that doesn't sync (folders, live folders and their items).
  prototype::PinnedItem* SyncedPinOfTab(size_t workspace, std::string_view id);
  // Moves names kept on open pins' tabs to their pins. Returns whether any moved.
  bool AdoptPinnedTabNames();
  bool PlacePin(std::vector<prototype::PinnedItem>& pins, prototype::PinnedItem pin,
                std::string parent, std::string before);
  // Puts the active space's selected tab on screen. A page that another window
  // shows stays there, and this one says so, unless `take` moves it here.
  void ShowTab();
  bool CanFullscreenPage(content::WebContents* page) const;
  bool ExitPageFullscreen();
  void SetPageFullscreen(content::WebContents* page, bool enter);
  void OnWidgetClosing(views::Widget* widget) override;
  void OnWidgetVisibilityOnScreenChanged(views::Widget* widget, bool visible) override;
  void OnWidgetShowStateChanged(views::Widget* widget) override;
  void OnWidgetThemeChanged(views::Widget* widget) override;
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  bool SplitShown() const;
  bool SplitTab(size_t index);
  void SplitPin(std::string id);
  bool RemoveSplitMember(size_t workspace, size_t index);
  void LeaveSplit(size_t index);
  void CloseSplitTabs(size_t index);
  void CommitCloseSplitTabs();
  std::vector<size_t> OtherUnpinnedTabs() const;
  bool CloseOtherTabs();
  void CommitCloseOtherTabs(std::vector<size_t> indices);
  void MoveSplitPane(size_t index, bool later);
  void UpdateSplitPresentation();
  void ClearSplit(size_t index);
  void FocusPane(size_t pane);
  void FocusVisibleView(views::WebView* view);
  void ResizeSplit(size_t divider, double ratio, bool done);
  void SetSplitVertical(bool vertical);
  GURL TabUrl(std::optional<size_t> tab, std::string_view pin) const;
  GURL WorkspaceTabUrl(size_t workspace, size_t index) const;
  bool OpenLink(const GURL& url, std::string source, bool new_tab, bool split);
  bool OpenPeek(const GURL& url, std::string source);
  bool PromotePeek(bool split);
  void ClosePeek();
  bool DeferPeekClose(base::OnceClosure follow_up);
  void DiscardPeek();
  content::WebContents* PeekPage() const;
  void UpdatePeekTitle(content::WebContents* page);
  bool SetLinkRule(const GURL& url, std::string workspace);
  bool RouteNavigation(content::NavigationHandle& navigation);
  void FinishRoutedNavigation(GURL url, std::string source, std::string destination,
                              base::WeakPtr<content::WebContents> page,
                              std::optional<uint64_t> popup_id, bool peek);
  content::WebContents* AdoptPage(content::WebContents* source,
                                  std::unique_ptr<content::WebContents> page,
                                  const GURL& target_url,
                                  WindowOpenDisposition disposition,
                                  bool user_gesture, bool shift_link);
  content::WebContents* OpenPageURL(
      content::WebContents* source, const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)> navigation_callback);
  void FinishOpeningPage(std::string workspace, uint64_t tab_id, bool background,
                         bool resume_requests, bool from_peek);
  void ClosePopup(content::WebContents* page);
  // Brings the window, workspace and tab that show `page` to the front.
  void ActivatePage(content::WebContents* page);
#if BUILDFLAG(IS_WIN)
  // Adds a site or extension notification to the in-app center and, as
  // `system_notifications_` says, mirrors it as a Windows toast.
  void PresentWebNotification(
      std::string profile, const std::string& id, std::u16string sender,
      std::u16string title, std::u16string body, base::RepeatingClosure click,
      std::vector<std::pair<std::u16string, base::RepeatingClosure>> actions,
      base::RepeatingClosure dismiss);
  void OnSystemToastShown(bool shown, SystemToastState state);
#endif
  std::optional<std::pair<size_t, size_t>> TabForPage(
      content::WebContents* page) const;
  void AttachPageServices(content::WebContents& page, size_t workspace);
  content::WebContents* PageForNavigationCommand();
  void RunPageCommandOn(content::WebContents& page, prototype::PageCommand command);
  std::vector<prototype::NavigationHistoryEntry> NavigationHistory(bool forward);
  void GoToHistoryOffset(int offset);
  bool OpenHistoryOffsetInNewTab(int offset);
  bool ShowPageMenu(content::RenderFrameHost& frame,
                    const content::ContextMenuParams& params);
  bool Navigate(const GURL& url, bool new_tab);
  bool RunShortcut(std::string id, bool show_tab_switcher = false);
  std::optional<size_t> WorkspaceIndex(std::string_view id) const;
  size_t WorkspaceProfileIndex(size_t workspace) const;
  bool HasProfile(std::string_view id) const;
  size_t ProfileCount() const;
  bool RemoveProfile(std::string id, std::optional<bool> from_cloud = std::nullopt);
  ProfileContext* WorkspaceProfile(size_t workspace) const;
  bool OpenNightShiftSettings(content::RenderFrameHost* document = nullptr,
                              bool quick_panel = false);
  void ApplyNightShiftSettings(base::DictValue value);
  void RefreshNightShiftButton(bool force = false);
  std::string_view WorkspaceProfileName(size_t workspace) const;
  void AppendWorkspace(Workspace workspace, const base::DictValue* session);
  bool AddWorkspace(std::string name, std::string profile_id,
                    base::OnceCallback<void(std::string)> committed = {});
  bool RemoveWorkspace(std::string id, std::optional<bool> from_cloud = std::nullopt);
  void ReorderWorkspace(std::string id, size_t destination);
  void CommitWorkspaceRemoval(std::string id, bool from_cloud);
  void EraseWorkspaceAt(size_t index);
  bool RestoreWorkspace(std::string id);
  bool UpdateWorkspace(std::string id, std::string name, std::string profile_id);
  void SaveWorkspaceUpdate(std::string id, std::string name,
                           std::string profile_id);
  void ReplaceWorkspaceProfile(size_t index, const std::string& epoch,
                               const base::DictValue* layout = nullptr);
  bool MoveProfileWorkspaces(std::string source, std::string destination);
  void SaveProfileWorkspaceMove(std::string source, std::string destination);
  bool RenameProfile(std::string id, std::string name);
  void SaveCatalogueChange(base::DictValue session,
                           base::OnceCallback<void(bool)> done);
  bool CreateProfile(std::string name, std::string workspace_id);
  // Adds a profile that gets a copy of `source_id`'s data at the next start.
  bool DuplicateProfile(std::string source_id);
  std::unique_ptr<ProfileContext> OpenNewProfile(const ContentProfileInfo& profile);
  void PublishProfile(ContentProfileInfo profile, std::unique_ptr<ProfileContext> context);
  void ConfigureProfileForWorkspace(ProfileContext& profile);
  bool CanImportBrowser() const;
  void ImportPasswordsCsv(gfx::NativeWindow owner,
                          base::OnceCallback<void(std::u16string)> done);
  void ShowWelcome(bool first_run);
  void CompleteStartupImport();
  void ConfigureBookmarkSync(std::string method);
  void ConnectBookmarks(std::string method);
  bool SyncOpenTabs() const;
  bool SyncUrlParameters() const;
  std::string sync_secret_;
  void StartBookmarkSync(std::string method);
  void RunBookmarkSync();
  void RunPeriodicBookmarkSync();
  void ScheduleBookmarkSync();
  void RunDebouncedBookmarkSync();
  bool CanDeleteSyncedScope(std::string_view scope) const;
  base::DictValue CaptureBookmarks();
  base::DictValue CaptureBookmarkScopes() const;
  GURL BookmarkTabUrl(size_t workspace, size_t tab) const;
  bool ApplyBookmarkTabs(const base::DictValue& collections);
  std::vector<Workspace> OrderedBookmarkWorkspaces() const;
  bool PrepareBookmarkScopes(const base::DictValue& ledger, const base::DictValue& collections,
                             base::OnceClosure resume = {}, bool restore = false);
  bool ApplyBookmarks(const base::DictValue& ledger, const base::DictValue& collections,
                      bool replace);
  void FinishBookmarkSync(base::DictValue snapshot, std::optional<base::DictValue> ledger);
  void ReviewBookmarkImport(base::DictValue ledger);
  void CommitBookmarkImport(base::DictValue ledger, bool replace, bool extensions);
  std::vector<std::pair<std::string, std::string>> BookmarkExtensionCandidates(
      const base::DictValue& ledger) const;
  void InstallNextBookmarkExtension();
  void SetSyncStatus(std::u16string message);
  base::OneShotTimer dropbox_login_timeout_;
  void ExchangeDropboxCode(std::string verifier, std::string code);
  void DropboxToken(std::string form, bool connecting);
  void DownloadDropboxBookmarks(base::DictValue snapshot, base::DictValue ledger);
  void FetchDropboxIndex();
  void FetchNextDropboxShard();
  void MergeDropboxShards();
  void UploadNextDropboxShard();
  void CompleteDropboxExchange(bool success);
  enum class DropboxWatchStep { kCursor, kWait, kChanges };
  void PumpDropboxWatch();
  void OnDropboxWatchResponse(DropboxWatchStep step,
                              std::optional<std::string> body);
  using DropboxReply = base::OnceCallback<void(int, std::string, std::string)>;
  void DropboxRequest(std::string endpoint, std::string argument, std::string body,
                      std::string mime, DropboxReply reply);
  RAW_PTR_EXCLUSION std::unique_ptr<PrefService>& sync_prefs_ = state_.sync_prefs;
  base::RepeatingTimer sync_timer_;
  base::OneShotTimer sync_batch_timer_;
  base::TimeTicks sync_last_success_;
  bool sync_followup_pending_ = false;
  RAW_PTR_EXCLUSION std::u16string& sync_status_ = state_.sync_status;
  RAW_PTR_EXCLUSION bool& sync_busy_ = state_.sync_busy;
  base::DictValue sync_sent_scopes_;
  base::DictValue folder_shard_cache_;
  std::vector<std::pair<std::string, std::string>> bookmark_extension_import_;
  std::string dropbox_access_;
  base::Time dropbox_expires_;
  base::Time sync_retry_after_;
  std::unique_ptr<network::SimpleURLLoader> sync_loader_;
  struct DropboxSyncExchange;
  std::unique_ptr<DropboxSyncExchange> dropbox_exchange_;
  base::DictValue dropbox_shard_cache_;
  std::unique_ptr<network::SimpleURLLoader> dropbox_watch_loader_;
  base::OneShotTimer dropbox_watch_timer_;
  DropboxWatchStep dropbox_watch_step_ = DropboxWatchStep::kCursor;
  std::string dropbox_watch_cursor_;
  std::string dropbox_synced_revision_;
  std::optional<std::string> dropbox_notified_revision_;
  base::TimeTicks dropbox_wait_after_;
  bool dropbox_watch_healthy_ = false;
  bool dropbox_watch_missing_scope_ = false;
  class SyncPicker;
  std::unique_ptr<SyncPicker> sync_picker_;
  void ImportFromWelcome(prototype::BrowserImportOptions options,
                         base::OnceCallback<void(bool, std::u16string)> done);
  void PreviewBrowserImport(prototype::BrowserImportOptions options);
  void InvalidateBrowserImport();
  void DismissBrowserImport();
  bool ApplyBrowserImport();
  void ImportDirectoriesReady(std::shared_ptr<prototype::BrowsingImportData> data);
  void ImportedBrowsingDataWritten(prototype::BrowsingImportResult result);
  void PublishBrowserImport();
  void FinishBrowserImport(bool ok, std::string error = {});
  void SleepOtherWorkspaces();
  bool OpenRss();
  bool OpenPreferencesTab();
  bool OpenHistory();
  bool OpenDownloads();
  // Puts the downloads page in the selected tab when it is zitter://downloads/.
  void MountSelectedDownloads();
  void DownloadCompleted(std::string guid, std::u16string name);
  void OpenSitePanel();
  void ShowClipboardReadPrompt(content::RenderFrameHost& frame,
                               base::OnceCallback<void(bool, bool)> answer);
  void ShowSitePermissionPrompt(content::RenderFrameHost& frame,
                                std::string_view key, bool offer_remember,
                                base::OnceCallback<void(bool, bool)> answer);
  void ShowNotificationPrompt(content::RenderFrameHost& frame,
                              base::OnceCallback<void(bool, bool)> answer);
  enum class PermissionPrompt { kClipboard, kNotification, kDeviceCapture, kTabCapture, kDesktopSource, kExtension, kLastPass };
  void ShowPermissionPrompt(std::u16string title, std::u16string text,
                            std::u16string allow, PermissionPrompt kind,
                            std::vector<std::u16string> choices,
                            size_t tab_count,
                            std::u16string audio_option,
                            base::OnceCallback<void(std::optional<size_t>, bool)> answer,
                            bool offer_remember = false);
  void CancelPermissionPrompt();
  void FinishPermissionPrompt(bool accepted);
  GURL SitePermissionProbeUrl() const;
  void LoadSitePermissionProbe();
  void CheckSitePermissionProbe();
  void ClickSitePermissionProbe(base::TimeTicks deadline);
  void CheckSwitchedMediaProbe(base::WeakPtr<content::WebContents> previous,
                              base::TimeTicks deadline);
  void RunClipboardPromptProbe();
  void RequestClipboardPromptProbe(base::TimeTicks deadline, bool activation_sent);
  void StartDownloadProbe();
  void StartDownloadProbeTransfers(bool folders_valid);
  void CheckDownloadCloseProbe(base::TimeTicks deadline);
  void CheckDownloadResumeProbe(base::TimeTicks deadline);
  void CheckDownloadDeleteProbe(base::TimeTicks deadline);
  void FinishDownloadDeleteProbe(bool deleted);
  void AdvanceDownloadProbe(std::string guid);
  void CheckDownloadHistoryProbe(size_t profile, bool expect_work_entry,
                                 base::TimeTicks deadline);
  bool OpenPasswords();
  void SearchAddress(std::u16string query);
  void StartWorkspace();
  void RebuildAdblockProfiles();
  base::DictValue ReadAdBlocking() const;
  std::string WriteAdBlocking(base::DictValue command);
  // User-Agent: the active site's key (its exception's host, or its own),
  // the panel's state, and Settings' read and write.
  std::string UserAgentSiteKey(const prototype::UserAgentSettings& settings) const;
  prototype::UserAgentPanelState BuildUserAgentPanelState() const;
  void ChooseUserAgentForSite(const std::string& id);
  void UpdateUserAgentToolbar();
  bool OpenUserAgentPanel();
  base::DictValue ReadUserAgent() const;
  std::string WriteUserAgent(base::DictValue command);
  void OpenAdBlockingRules();
  void RefreshAdBlockingRules();
  bool CanConfigureAssistant() const;
  void ShowLastPassPrompt(bool from_bridge, std::u16string origin,
                          std::vector<std::u16string> labels,
                          base::OnceCallback<void(std::optional<size_t>, bool)> answer,
                          bool offer_remember = true);
  bool CanRequestLastPassFill(content::WebContents* page, bool from_bridge) const;
  std::string RequestLastPassFill(content::WebContents* page, bool from_bridge);
  base::DictValue ReadAssistantSettings() const;
  void WriteAssistantSettings(base::DictValue command);
  bool WriteAssistantPreference(std::string_view key, bool value);
  void StoreAssistantSettings(prototype::AssistantSettings settings);
  void UpdateAssistantHostSettings();
  void ProbeAssistantProviders();
  void SaveAssistantApiKey(std::string key);
  void CheckAssistantProvider(size_t index, bool discover);
  void AssistantProviderChecked(size_t index, bool discover,
                                uint64_t generation, base::DictValue result);
  // Codex setup from the assistant settings: download the pinned Codex when
  // none is installed, then sign it in with a ChatGPT account.
  void DownloadCodex();
  void CodexDownloaded(base::FilePath archive);
  void CodexInstalled(bool ok);
  void SignInCodex();
  void OpenCodexSignInPage(GURL url);
  void CodexSignInFinished(assistant::CodexSignInResult result);
  void CancelCodexSetup();
  bool ShowAssistant(bool hover);
  // The Ask bar over the page (⌘E).
  bool ShowAssistantAsk();
  const prototype::AssistantSettings& assistant_settings() const override;
  void SetAssistantSettings(prototype::AssistantSettings settings) override;
  content::WebContents* AssistantCurrentPage() override;
  bool AssistantPageActionsAvailable() override;
  void RunAssistantPageAction(int command) override;
  content::BrowserContext* AssistantBrowserContext() const override;
  std::string AssistantProfileId() const override;
  base::DictValue AssistantContext(const prototype::AssistantPermissions&) override;
  void AssistantTool(std::string, base::DictValue, prototype::AssistantPermissions,
                     base::OnceCallback<void(base::Value)>, bool, std::string) override;
  void RunAssistantWorkspaceAction(
      std::string_view tool, const base::DictValue& args,
      const prototype::AssistantPermissions& permissions,
      base::OnceCallback<void(base::Value)> done);
  bool CanReadAssistantHistory(std::string_view profile,
                               uint64_t generation) const;
  void SearchAssistantHistory(std::string_view query,
                              base::OnceCallback<void(base::Value)> done);
  void ReadAssistantDownloads(std::string profile, uint64_t generation,
                              base::TimeTicks deadline,
                              base::OnceCallback<void(base::Value)> done);
  void NavigateAssistantTab(const GURL& url,
                            base::OnceCallback<void(base::Value)> done);
  void WaitForAssistantNavigation(
      base::WeakPtr<content::WebContents> page, std::string workspace,
      uint64_t generation, int entry_id, base::TimeTicks deadline,
      base::OnceCallback<void(base::Value)> done);
  bool SelectAssistantWorkspace(size_t workspace);
  base::Value OpenAssistantPin(std::string_view target);
  static std::string AssistantTabUrl(const Tab& tab);
  std::optional<std::pair<size_t, size_t>> FindAssistantTab(
      std::string_view target) const;
  bool CanInspectAssistantTab(content::WebContents* page,
                             std::string_view workspace,
                             uint64_t generation) const;
  bool CanActOnAssistantPage(content::WebContents* page) const;
  void PrepareNightShiftRepair(content::RenderFrameHost& document);
  void RunNightShiftAssistantTool(
      std::string_view tool, const base::DictValue& args, bool page_access,
      bool background, base::OnceCallback<void(base::Value)> done);
  void RunAssistantDebugTool(content::WebContents* page, std::string_view tool,
                             const base::DictValue& args, bool confirmed,
                             base::OnceCallback<void(base::Value)> done);
  void RunAssistantAdblockRules(content::WebContents* page,
                                const base::DictValue& args, bool confirmed,
                                base::OnceCallback<void(base::Value)> done);
  void RunAssistantAdblockDiagnosis(content::WebContents& page,
                                    base::OnceCallback<void(base::Value)> done);
  void ReadAssistantAdblockDiagnosis(
      base::WeakPtr<content::WebContents> page, content::WeakDocumentPtr document,
      GURL url, uint64_t generation, std::string nonce,
      base::OnceCallback<void(base::Value)> done);
  void SaveAssistantAdblockRules(content::WebContents* page,
                                 const base::DictValue& args,
                                 std::vector<std::string> rules,
                                 std::string site, bool confirmed,
                                 base::OnceCallback<void(base::Value)> done);
  void ClearAssistantAdblockPreview(bool invalidate = true);
  void WaitForAssistantReload(
      base::WeakPtr<content::WebContents> page, std::string workspace,
      uint64_t generation, std::unique_ptr<AssistantReloadNavigation> reload,
      base::TimeTicks deadline, base::OnceCallback<void(base::Value)> done);
  void ClickAssistantTab(content::WebContents* page, const base::DictValue& args,
                         prototype::AssistantPermissions permissions, bool user_confirmed,
                         base::OnceCallback<void(base::Value)> done);
  void PressAssistantPageKey(content::WebContents* page, const base::DictValue& args,
                             prototype::AssistantPermissions permissions, bool user_confirmed,
                             base::OnceCallback<void(base::Value)> done);
  std::optional<std::string> TakeAssistantPageApproval(content::WebContents* page,
      std::string_view tool, std::string_view target, std::string_view token);
  void EditAssistantPage(content::WebContents* page, std::string_view tool,
                         const base::DictValue& args,
                         base::OnceCallback<void(base::Value)> done);
  enum class AssistantInspection { kPage, kScreenshot, kAdblock };
  void InspectAssistantTab(base::WeakPtr<content::WebContents> page,
                           std::string workspace, AssistantInspection inspection,
                           uint64_t generation,
                        base::TimeTicks deadline,
                        base::OnceCallback<void(base::Value)> done);
  void WithAssistantApiKey(base::OnceCallback<void(std::string)>) override;
  bool AssistantStartBackground(const std::string&, const std::string&, const GURL&) override;
  // Hidden pages the Assistant works on in the background, by session key.
  struct AssistantBackgroundPage {
    std::unique_ptr<content::WebContents> page;
    base::ScopedClosureRunner rendering;
    size_t workspace = 0;
  };
  std::map<std::string, AssistantBackgroundPage> assistant_background_;
  bool IsAssistantBackgroundPage(const content::WebContents* page) const;
  bool AssistantHasBackground(const std::string&) const override;
  bool AssistantTakeOver(const std::string&) override;
  void AssistantDiscardBackground(const std::string&) override;
  void AssistantElementBounds(
      std::string, std::string,
      base::OnceCallback<void(std::optional<gfx::Rect>)>) override;
  void LoadAssistantSessions(
      base::OnceCallback<void(std::optional<base::DictValue>)>) override;
  void SaveAssistantSessions(base::DictValue) override;
  void AssistantStateChanged() override;
  bool NavigateFromBar(const GURL&, bool new_tab) override;
  void CheckAssistantPanelProbe(bool sent, int decisions, base::TimeTicks deadline);
  void CheckAssistantWorkspaceActions();
  void CheckAssistantSettingsProbe(int step, bool reopening, base::TimeTicks deadline);
  BrowserPreferences ReadPreferences() const;
  bool WritePreference(std::string key, int value);
  bool CleanAddressCopies() const {
    return private_owner_ ? private_owner_->clean_address_copies_
                          : clean_address_copies_;
  }
  void UpdateFingerprintToolbar();
  struct PrivateSession;
  struct ExtensionDnrNavigationProbe;
  bool OpenPrivateWindow();
  bool OpenPrivateWindowForProfile(size_t source);
  PrivateSession* PrivateSessionForProfile(size_t source) const;
  void InitializePrivateSession(size_t source,
                                std::unique_ptr<PrivateSession> session);
  void OpenPendingPrivateWindows(size_t source);
  void ClosePrivateWindow(size_t source, WorkspaceLab* window);
  prototype::AdblockFilterLists* AdblockLists() const;
  void UpdateAdblockShield();
  void RefreshAdblockCount();
  void RefreshAdblockShieldRequests();
  bool CheckAdblockShieldRequestsForProbe(bool filtered);
  void ToggleAdblockShield();
  void CloseAdblockShield();
  void DestroyAdblockShield();
  void RequestClearData(BrowsingDataSelection selection);
  void RequestFactoryReset();
  void ConfirmFactoryReset();
  void OpenClearDataDialog(views::Widget* parent);
  void ClearData(size_t profile, BrowsingDataSelection selection);
  void ContinueClearData(bool history, bool passwords, base::Time begin, uint64_t mask,
                         bool timeline_saved);
  void ClearHistoryAndStorage(bool history, base::Time begin, uint64_t mask);
  void ClearStorageData(base::Time begin, uint64_t mask);
  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override;
  void OpenDevTools(base::OnceClosure ready);
  void RunPageCommand(prototype::PageCommand command);
  bool StartFind();
#if BUILDFLAG(ENABLE_PRINTING)
  bool StartPdfExport(const prototype::PrintOptions& options,
                      const std::string& ranges,
                      bool from_preview,
                      bool system = false);
  void CheckPdfExportProbe(base::TimeTicks deadline);
#if BUILDFLAG(ENABLE_PDF)
  bool ShowPdfPrintSheet();
  void RequestScriptedPrint(content::RenderFrameHost& frame);
  void CheckScriptedPrintProbe(base::WeakPtr<content::WebContents> fixture,
                              bool reloading, base::TimeTicks deadline);
  void CheckPdfPreviewProbe(bool range_selected, base::TimeTicks deadline);
#endif
#endif
  void Find(std::u16string text, bool forward, bool match_case);
  void StopFind();
  gfx::Rect FindBounds() const;
  void OnFindResultAvailable(content::WebContents* contents) override;
  void OnFindTabHelperDestroyed(find_in_page::FindTabHelper* helper) override;
  void RefreshShell();
  // For page events that can arrive in bursts.
  void ScheduleShellRefresh();
  void PopulateSidebarState(size_t workspace, prototype::ShellState& state,
                            bool refresh_icons);
  void ReadCachedFavicons(prototype::ShellState& state, const std::set<GURL>& urls);
  // Looks up `url`'s icon in `profile`'s history into cached_favicons_.
  void FetchCachedFavicon(const std::string& profile, size_t workspace, const GURL& url);
  // Fills the cache for every space's tabs and pins once after startup, so a
  // space opens with its icons instead of loading them row by row.
  void PrefetchWorkspaceFavicons();
  bool RefreshWorkspaceFavicons();
  void PublishWorkspaceFavicon(const GURL& page, const GURL& icon,
                               const gfx::Image& image);
  void StoreWorkspaceFavicon(const std::string& profile, const GURL& page,
                             const GURL& icon, const gfx::Image& image);
  void PublishDeferredTabTitle(const std::string& profile, const GURL& page,
                               const std::u16string& title);
  void SwitchTo(size_t index);
  void CheckPresentation();
  bool CheckSessionProbeSetup() const;
  void CheckSessionProbePage();
  void AdvanceSessionProbe();
  void RunGitHubFolderProbe(std::string phase);
  void CheckGitHubFolderProbe(std::string phase, base::TimeTicks deadline);
  void CheckCommandCenterProbe(bool reopening, base::TimeTicks deadline);
  void CheckClosedTabProbe(size_t phase, base::TimeTicks deadline);
  void CheckFilterListsProbe(bool restart, size_t phase, base::TimeTicks deadline);
  void FinishAdblockHistoryProbe(base::TimeTicks deadline);
  void CheckPrivateAdblockProbe(int phase, base::TimeTicks deadline);
  void CheckPrivateWindowProbe(int phase, base::TimeTicks deadline);
  void CheckFindReloadProbe(int phase, base::TimeTicks deadline);
  void CheckRssProbe(bool reopening, bool subscribed, base::TimeTicks deadline);
  void RunBrowserImportProbe(bool repeating);
  void StartInteractiveImportProbe(std::string mode, base::TimeTicks deadline);
  void CheckInteractiveImportProbe(bool apply, bool repeat, base::TimeTicks deadline);
  void VerifyInteractiveImportedCookies();
  void FinishInteractiveImportProbe();
  void CheckExtraWorkspaceProbe(bool reopening, bool selected,
                                base::TimeTicks deadline);
  void CheckWorkspaceRenameProbe(int phase, base::WeakPtr<content::WebContents> page,
                                 base::TimeTicks deadline);
  void FinishExtraWorkspaceProbe();
  enum class ShiftPeekProbePhase {
    kSource, kHoverPlain, kPlain, kChild, kHoverBlank, kBlank
  };
  void CheckShiftPeekProbe(ShiftPeekProbePhase phase, bool restore,
                           base::TimeTicks deadline);
  enum class PeekProbePhase {
    kStart, kReloaded, kNext, kFullscreen, kRestored, kBack, kForward,
    kPromoted, kDirty, kDecline, kRetry, kAccept, kClosed, kSplitOpen,
    kSplitPromoted
  };
  void CheckPeekProbe(PeekProbePhase phase,
                      base::WeakPtr<content::WebContents> preview,
                      base::TimeTicks deadline);
  enum class PopupPolicyProbePhase {
    kAllowed, kEmbedded, kReset, kDefaultAllowed, kExplicitBlock, kOtherProfile
  };
  void CheckPopupPolicyProbe(PopupPolicyProbePhase phase, bool restore,
                              base::WeakPtr<content::WebContents> opener,
                              base::TimeTicks deadline);
  enum class PopupProbePhase {
    kBlocked, kBackground, kSameProfile, kClosed, kRule, kPostForm,
    kGetForm, kFormClosed, kRouted
  };
  void CheckPopupProbe(PopupProbePhase phase,
                       base::WeakPtr<content::WebContents> opener,
                       base::TimeTicks deadline);
  enum class LinkRoutingProbePhase { kSaveRule, kTyped, kRouted, kSplit, kRemoveRule };
  void CheckLinkRoutingProbe(LinkRoutingProbePhase phase,
                             base::WeakPtr<content::WebContents> source,
                             base::TimeTicks deadline);
  enum class SplitActionsProbePhase {
    kSource, kPaletteOpened, kPinOpened, kReordered, kThirdPane, kPaneRemoved,
    kDecline, kRetry, kAccept, kClosed, kReopened, kAcceptAll, kBlank,
    kOtherReady, kOtherDecline, kOtherRetry, kOtherAccept, kOtherClosed
  };
  void CheckSplitActionsProbe(SplitActionsProbePhase phase, size_t answers,
                              base::WeakPtr<content::WebContents> survivor,
                              base::TimeTicks deadline);
  enum class TabCommandProbePhase {
    kSource, kMuted, kUnmuted, kDuplicate, kSameProfileMove, kDeclineMove, kRetryMove,
    kAcceptMove, kCrossProfileMove, kDestination, kCopy
  };
  void CheckTabCommandsProbe(TabCommandProbePhase phase, std::string research,
                             base::WeakPtr<content::WebContents> duplicate,
                             base::TimeTicks deadline);
  void ExerciseSharedFavoritesProbe(std::string research);
  void CheckClosedFavoriteDuplicate(std::string research, base::TimeTicks deadline);
  void CheckWorkspaceReassignmentProbe(int phase, base::TimeTicks deadline);
  void CheckWorkspaceRemovalProbe(int phase, std::string extra,
                                  base::TimeTicks deadline);
  void CheckAdditionalProfileProbe(base::TimeTicks deadline);
  void CheckCreatedProfileProbe(base::TimeTicks deadline);
  void StartAdblockProfileProbe(bool restart);
  void CheckAdblockTrialProbe(bool cosmetic, int step,
                              base::TimeTicks deadline);
  void CheckAdblockProfileProbe(size_t workspace, int shield_step,
                                base::TimeTicks deadline);
  bool AcceptTimelineClearDialogForProbe();
  void CheckTimelineClearProbe(std::string mode, bool follow_up,
                               base::TimeTicks deadline);
  void CheckTimelinePanelProbe(size_t phase,
                               base::DictValue before,
                               base::TimeTicks deadline);
  void CheckTimelineProbe(GURL target, bool record_new_tab,
                          base::TimeTicks deadline);
  void CheckNavigationProbe(
      size_t step,
      std::array<base::WeakPtr<content::WebContents>, 2> pages,
      base::TimeTicks deadline);
  bool SubmitProbeCommand(std::u16string_view query,
                          std::string_view command,
                          std::string_view target = {});
  bool RunProbePaletteCommand(std::u16string_view query,
                              std::string_view command,
                              std::string_view target = {});
  void CheckSleepProbeDialog(bool confirm, bool answered, base::TimeTicks deadline);
  void FinishSleepProbe();
  bool ExercisePinEdits();
  bool ExerciseFolderEdits();
  ExtensionNavigationProbe* ExtensionProbeForProfile(const ProfileContext& profile) const;
  ManagedExtension* ManagedExtensionForProfile(const ProfileContext& profile,
                                              std::string_view id) const;
  void StartManagedExtensions(size_t owner);
  enum class ManagedProbePhase { kStart, kInitialEnable, kDisabled, kReenabled, kDone };
  bool PrepareManagedExtensionCacheForProbe(ProfileContext& owner,
                                            ProfileContext& peer);
  bool CheckManagedExtensionCacheEvictionForProbe();
  bool CheckManagedOffscreenForProbe(ManagedExtension& owner, ManagedExtension& peer);
  bool CheckManagedHttpAuthForProbe(ManagedExtension& owner, ManagedExtension& peer);
  bool CheckUserScriptExecutionForProbe(ManagedExtension& owner, ManagedExtension& peer);
  bool CheckExtensionRuleApiForProbe(ManagedExtension& owner);
  bool CheckExtensionRuleCacheForProbe(ManagedExtension& owner);
  bool CheckExtensionDnrNavigationForProbe(ProfileContext& owner,
                                          ProfileContext& peer);
  void CheckManagedExtensionsForProbe(ManagedProbePhase phase,
                                      base::TimeTicks deadline);
  bool OpenExtensionsManager();
  base::DictValue DispatchExtensionsManager(content::WebContents& page,
                                            const base::DictValue& request);
  views::Widget* ExtensionDialogOwner() const;
  void SetExtensionManagerStatus(std::u16string message, bool error = false);
  using ExtensionManagerIconKey = std::tuple<std::string, std::string, std::string>;
  std::map<ExtensionManagerIconKey, std::string> extension_manager_icons_;
  std::u16string extension_manager_status_;
  bool extension_manager_error_ = false;
  bool InstallFromWebStore(content::RenderFrameHost& frame,
                           const std::string& id,
                           base::OnceCallback<void(bool)> done);
  bool IsActiveWebStoreListing(const content::WeakDocumentPtr& document,
                               const std::string& id);
  void CheckWebStoreUpdates();
  void CheckNextWebStoreUpdate();
  void OnWebStoreUpdate(std::string profile_id, std::optional<base::DictValue> review);
  void OpenExtensionPackage();
  void OpenExtensionOptions(std::string id);
  void OpenExtensionPopup(std::string id);
  void OpenExtensionPopupAt(std::string id, gfx::Rect anchor);
  void ShowExtensionsToolbarMenu();
  bool SetExtensionToolbarPinned(std::string id, bool pinned);
  void CloseExtensionsToolbarMenu();
  void ReleaseClosedToolbarBubbles();
  void RunNightShiftThemeProbe(int phase);
  int night_shift_theme_probe_attempts_ = 0;
  content::WebContents* ShowExtensionBubble(ProfileContext& profile, const GURL& url,
                                             std::u16string title, gfx::Rect anchor);
  void CloseExtensionPopup();
  void CloseNightShiftSettings();
  void CheckActiveTabActionProbe(GURL target, GURL popup, base::TimeTicks deadline);
  void CheckExtensionPopup(GURL url, base::TimeTicks deadline);
  void CheckExtensionCommandGrant(GURL target, base::TimeTicks deadline);
  void CheckWebAccessibleExtensionResources(base::TimeTicks deadline);
  void ClickExtensionOptionsForProbe(std::string id, GURL url,
                                    base::TimeTicks deadline);
  void CheckExtensionOptionsPage(GURL url, base::TimeTicks deadline);
  void CheckRuntimeOptionsPage(GURL url, size_t tab_count, base::TimeTicks deadline);
  void ConfirmUninstallExtension(std::string id);
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;
  void OnExtensionReview(size_t profile, content::WeakDocumentPtr store_document,
                         std::string store_id, base::OnceCallback<void(bool)> done,
                         bool bookmark_import,
                         std::optional<base::DictValue> review);
  void InstallReviewedExtension(size_t profile, WorkspaceExtensionInstall& install,
                                bool is_update, base::OnceCallback<void(bool)> done = {});
  void OnInstalledExtension(size_t profile, std::string id, bool active);
  void CheckLiveExtensionInstall(const std::string& id,
                                 bool navigated,
                                 base::TimeTicks deadline);
  void CheckPublisherOverlayForProbe(const std::string& id, bool inserted,
                                     base::TimeTicks deadline);
  void CheckExtensionPermissionDecision(const std::string& id,
                                        int step,
                                        bool dialog_handled,
                                        base::TimeTicks deadline);
  void WakeInstalledExtensionForProbe(const std::string& id,
                                      base::UnguessableToken prior_worker);
  void CheckInstalledExtensionWake(const std::string& id,
                                   base::UnguessableToken prior_worker,
                                   base::TimeTicks deadline);
  void CheckTabMessageTarget(const std::string& id, size_t sender_tab,
                             base::TimeTicks deadline);
  void CheckTabMessageReply(const std::string& id, size_t target_tab, int tab_id,
                            base::TimeTicks deadline);
  void CheckRemovedTabEvent(const std::string& id,
                            base::UnguessableToken prior_worker,
                            base::TimeTicks deadline);
  void CheckExtensionTabDiscard(size_t source, int tab_id, bool sleeping,
                                base::TimeTicks deadline);
  bool ToggleExtensionFromSettingsForProbe(ProfileContext& owner, bool enabled,
                                           std::string_view id = {},
                                           bool user_scripts = false);
  void FinishExtensionProbe(bool success);
  void CheckHistoryPanelProbe(base::TimeTicks deadline);
  void CheckFaviconProbe(size_t profile, base::TimeTicks deadline, bool refresh_started = false);
  void OpenAddressHistoryProbe();
  void CheckAddressHistoryProbe(base::TimeTicks deadline);
  void ConfirmClearDataProbe();
  enum class PasswordManagerStep { kInitial, kAdded, kEdited, kConfirm, kDeleted, kPersonal };
  void CheckPasswordManager(PasswordManagerStep step, base::TimeTicks deadline);
  void StartPasswordProbe(std::string action);
  void CheckHttpAuthProbe(std::string action, int phase,
                          base::TimeTicks deadline);
  void AdvancePasswordProbe();
  void SubmitPasswordProbe();
  void TypePasswordProbeSuffix();
  void CheckPasswordPrompt(base::TimeTicks deadline);
  GURL PasswordProbePage() const;
  void FinishPasswordProbe(bool success);
  void EnablePasswordSavingProbe();
  bool CheckPasswordSavingToggle(std::optional<bool> expected);
  bool TogglePasswordSavingForProbe(bool enabled);
  void LoadFingerprintProbeStep();
  void CheckFingerprintProbePage();
  void CheckFingerprintPopup(base::WeakPtr<content::WebContents> opener,
                              std::string sample, base::TimeTicks deadline);
  void AdvanceFingerprintProbeSample(std::string sample);
  void Finish(bool success);

  const base::FilePath devtools_path_;
  const base::FilePath session_path_;
  const base::FilePath user_download_directory_;
  const std::string download_safe_browsing_key_;
  const scoped_refptr<base::SequencedTaskRunner> session_writer_;
  RAW_PTR_EXCLUSION std::unique_ptr<prototype::TimelineStore>& timeline_ = state_.timeline;
  std::optional<base::DictValue> deferred_timeline_session_;
  RAW_PTR_EXCLUSION bool& timeline_loading_ = state_.timeline_loading;
  RAW_PTR_EXCLUSION bool& timeline_read_failed_ = state_.timeline_read_failed;
  RAW_PTR_EXCLUSION bool& timeline_preferences_received_ = state_.timeline_preferences_received;
  RAW_PTR_EXCLUSION std::set<std::string>& timeline_invalidated_workspaces_ = state_.timeline_invalidated_workspaces;
  RAW_PTR_EXCLUSION bool& timeline_enabled_ = state_.timeline_enabled;
  RAW_PTR_EXCLUSION bool& timeline_settings_ready_ = state_.timeline_settings_ready;
  RAW_PTR_EXCLUSION int& timeline_days_ = state_.timeline_days;
  RAW_PTR_EXCLUSION bool& timeline_dirty_ = state_.timeline_dirty;
  // Accessed only by the sequenced writer, including queued saves on close.
  RAW_PTR_EXCLUSION std::shared_ptr<bool>& timeline_write_failed_ = state_.timeline_write_failed;
  RAW_PTR_EXCLUSION bool& replacing_timeline_ = state_.replacing_timeline;
  bool clear_data_failed_ = false;
  std::unique_ptr<WorkspacePasswordClear> password_clear_;
  std::unique_ptr<WorkspacePasswordCsvImport> password_csv_import_;
  const GURL session_probe_url_;
  GURL private_adblock_probe_url_;
  const bool dark_;
  const bool smoke_;
  GURL webauthn_probe_url_;
  std::unique_ptr<WorkspaceWebAuthnProbe> webauthn_probe_;
  std::unique_ptr<AdblockCacheProbe> adblock_cache_probe_;
  GURL tls_probe_url_;
  bool tls_probe_expect_trusted_ = false;
  std::optional<size_t> fingerprint_probe_step_;
  bool fingerprint_probe_reopen_ = false;
  bool fingerprint_popup_pending_ = false;
  GURL fingerprint_probe_url_;
  std::string password_probe_action_;
  base::OnceCallback<void(bool)> password_manager_auth_reply_;
  int password_manager_weak_count_ = 0;
  bool password_probe_submitted_ = false;
  bool password_probe_waiting_ = false;
  const raw_ptr<WorkspaceLab> private_owner_;
  // The first window, for the other regular windows.
  const raw_ptr<WorkspaceLab> window_owner_;
  RAW_PTR_EXCLUSION std::string& application_version_ = state_.application_version;
  const raw_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  RAW_PTR_EXCLUSION std::vector<std::unique_ptr<ProfileContext>>& runtime_profiles_ = state_.runtime_profiles;
  RAW_PTR_EXCLUSION std::vector<raw_ptr<ProfileContext>>& contexts_ = state_.contexts;
  RAW_PTR_EXCLUSION std::vector<ContentProfileInfo>& profiles_ = state_.profiles;
  RAW_PTR_EXCLUSION std::map<std::string, std::string>& imported_workspace_sources_ = state_.imported_workspace_sources;
  RAW_PTR_EXCLUSION base::DictValue& removed_workspaces_ = state_.removed_workspaces;
  RAW_PTR_EXCLUSION base::DictValue& removed_profiles_ = state_.removed_profiles;
  // New profile id -> source profile id, copied at the next start.
  RAW_PTR_EXCLUSION base::DictValue& pending_profile_copies_ = state_.pending_profile_copies;
  RAW_PTR_EXCLUSION base::DictValue& sync_deletions_ = state_.sync_deletions;
  RAW_PTR_EXCLUSION base::DictValue& timeline_epochs_ = state_.timeline_epochs;
  RAW_PTR_EXCLUSION base::DictValue& link_rules_ = state_.link_rules;
  struct RemovedWorkspace {
    Workspace workspace;
    base::DictValue session;
    std::string import_source;
    bool was_active;
    base::DictValue link_rules;
  };
  RAW_PTR_EXCLUSION std::optional<RemovedWorkspace>& removed_workspace_ = state_.removed_workspace;
  struct PendingBrowserImport;
  std::unique_ptr<PendingBrowserImport> browser_import_;
  std::optional<prototype::ArcImport> browser_import_preview_;
  size_t browser_import_generation_ = 0;
  RAW_PTR_EXCLUSION bool& startup_import_pending_ = state_.startup_import_pending;
  const std::string startup_import_probe_;
  base::OnceCallback<void(bool, std::u16string)> welcome_import_done_;
  std::map<size_t, std::unique_ptr<PrivateSession>> private_sessions_;
  std::map<size_t, size_t> pending_private_windows_;
  size_t private_source_index_ = 0;
  base::RepeatingCallback<bool(std::string)> native_menu_probe_;
  base::RepeatingCallback<bool(gfx::NativeWindow)> native_menu_target_;
  WorkspaceModel model_{state_.spaces};
  WorkspaceController controller_{model_, *this};
  std::unique_ptr<views::LayoutProvider> layout_provider_;
  std::unique_ptr<views::ViewsDelegate> views_delegate_;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  std::unique_ptr<prototype::WorkspaceShell> shell_;
  std::unique_ptr<ExtensionShortcutTarget> extension_shortcut_target_;
  std::set<ui::Accelerator> extension_shortcuts_;
  bool extension_command_probe_dispatched_ = false;
  bool extension_menu_probe_dispatched_ = false;

  std::unique_ptr<prototype::FingerprintToolbar> fingerprint_toolbar_;
  raw_ptr<views::View> fingerprint_button_ = nullptr;
  std::unique_ptr<prototype::UserAgentToolbar> user_agent_toolbar_;
  raw_ptr<views::View> user_agent_button_ = nullptr;
  raw_ptr<views::View> assistant_toolbar_button_ = nullptr;
  raw_ptr<views::View> extensions_toolbar_button_ = nullptr;
  raw_ptr<views::View> web_store_install_button_ = nullptr;
  // Installed web apps and their windows; the toolbar's install button.
  RAW_PTR_EXCLUSION std::unique_ptr<WorkspaceWebApps>& web_apps_ = state_.web_apps;
  raw_ptr<views::View> web_app_install_button_ = nullptr;
  std::unique_ptr<views::BubbleDialogDelegate> extensions_toolbar_menu_;
  std::unique_ptr<views::Widget> extensions_toolbar_menu_widget_;
  raw_ptr<views::View> night_shift_button_ = nullptr;
  base::WeakPtr<content::WebContents> night_shift_indicator_page_;
  std::string night_shift_indicator_key_;
  uint64_t night_shift_indicator_read_ = 0;
  std::unique_ptr<views::BubbleDialogDelegate> night_shift_panel_;
  std::unique_ptr<views::Widget> night_shift_widget_;
  raw_ptr<views::View> pinned_extension_toolbar_ = nullptr;
  raw_ptr<views::View> extension_toolbar_divider_ = nullptr;
  base::CallbackListSubscription private_fingerprint_subscription_;
  raw_ptr<prototype::ShieldButton> adblock_shield_button_ = nullptr;
  raw_ptr<prototype::ShieldCard> adblock_shield_card_ = nullptr;
  raw_ptr<views::View> adblock_shield_requests_ = nullptr;
  base::WeakPtr<content::WebContents> adblock_counted_page_;
  base::CallbackListSubscription adblock_count_subscription_;
  std::unique_ptr<views::BubbleDialogDelegate> adblock_shield_panel_;
  std::unique_ptr<views::Widget> adblock_shield_widget_;
  base::RepeatingCallback<content::WebContents*()> adblock_shield_page_;
  std::unique_ptr<WorkspaceDevTools> devtools_;
#if BUILDFLAG(ENABLE_PRINTING)
  std::unique_ptr<WorkspacePdfExport> pdf_export_;
  enum class SystemPrintProbe { kNone, kCancel, kFile };
  SystemPrintProbe system_print_probe_ = SystemPrintProbe::kNone;
#if BUILDFLAG(ENABLE_PDF)
  std::unique_ptr<WorkspacePdfPreview> pdf_preview_;
  base::TimeTicks last_scripted_print_;
#endif
  std::unique_ptr<ui::ScopedSetSelectFileDialogFactory> pdf_probe_picker_;
#endif
  base::WeakPtr<content::WebContents> find_page_;
  base::WeakPtr<content::WebContents> fullscreen_page_;
  bool window_was_fullscreen_ = false;
  bool restore_window_fullscreen_ = false;
  bool restore_window_maximized_ = false;
#if BUILDFLAG(IS_WIN)
  // Startup work that waits until the restored window is on screen.
  base::OnceClosure after_startup_reveal_;
#endif
  std::optional<base::DictValue> window_placement_at_close_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      fullscreen_observation_{this};
  base::ScopedObservation<find_in_page::FindTabHelper,
                          find_in_page::FindResultObserver>
      find_observation_{this};
  std::array<std::unique_ptr<ExtensionNavigationProbe>, 2> extension_probes_;
  RAW_PTR_EXCLUSION std::vector<std::unique_ptr<ManagedExtension>>& managed_extensions_ = state_.managed_extensions;
  scoped_refptr<ui::SelectFileDialog> extension_picker_;
  base::RepeatingTimer web_store_update_timer_;
  std::vector<std::pair<std::string, std::string>> web_store_updates_;
  std::unique_ptr<WorkspaceExtensionInstall> web_store_update_;
  std::unique_ptr<WorkspaceExtensionInstall> extension_install_;
  size_t extension_install_profile_ = 0;
  std::optional<size_t> extension_tab_close_answers_;
  size_t extension_tab_repost_answers_ = 0;
  std::optional<base::UnguessableToken> managed_owner_worker_;
  std::optional<base::UnguessableToken> managed_peer_worker_;
  std::unique_ptr<content::WebContents> managed_uninstall_probe_page_;
  std::array<std::unique_ptr<content::WebContents>, 2> offscreen_probe_pages_;
  std::array<bool, 2> offscreen_probe_complete_{};
  std::unique_ptr<ProfileContext> extension_http_auth_private_;
  std::array<std::unique_ptr<content::WebContents>, 4> extension_http_auth_pages_;
  base::WeakPtr<content::WebContents> publisher_overlay_probe_page_;
  bool extension_http_auth_verified_ = false;
  std::unique_ptr<ProfileContext> user_script_probe_private_;
  std::array<std::unique_ptr<content::WebContents>, 3> user_script_probe_pages_;
  enum class UserScriptProbePhase { kApproved, kRevoked, kDone };
  UserScriptProbePhase user_script_probe_phase_ = UserScriptProbePhase::kApproved;
  std::unique_ptr<content::WebContents> extension_rule_api_probe_page_;
  bool extension_rule_api_probe_complete_ = false;
  std::unique_ptr<content::WebContents> extension_rule_cache_probe_page_;
  size_t extension_rule_cache_probe_step_ = 0;
  std::unique_ptr<ExtensionDnrNavigationProbe> extension_dnr_navigation_probe_;
  bool extension_dnr_navigation_probe_complete_ = false;
  std::unique_ptr<views::View> managed_cache_probe_host_;
  std::array<raw_ptr<views::WebView>, 2> managed_cache_views_{};
  std::array<content::WeakDocumentPtr, 2> managed_cache_documents_;
  bool managed_cache_eviction_pending_ = false;
  size_t extension_probes_pending_ = 0;
  RAW_PTR_EXCLUSION std::unique_ptr<prototype::AdblockFilterLists>& adblock_filter_lists_ = state_.adblock_filter_lists;
  bool waiting_for_adblock_cache_ = false;
  bool ready_for_external_urls_ = false;
  std::vector<GURL> startup_external_urls_;
  std::unique_ptr<prototype::AdBlockingRulesPanel> ad_blocking_rules_panel_;
  std::unique_ptr<prototype::HistoryPanel> history_panel_;
  std::unique_ptr<prototype::DownloadPanel> downloads_;
  std::unique_ptr<prototype::PasswordsPanel> passwords_panel_;
  RAW_PTR_EXCLUSION std::unique_ptr<WorkspaceMediaAccess>& media_access_ = state_.media_access;
  struct ExtensionDialog {
    raw_ptr<content::BrowserContext> profile;
    std::string owner;
    std::unique_ptr<views::WidgetDelegate> delegate;
    std::unique_ptr<views::Widget> widget;
    raw_ptr<content::WebContents> page;
    base::DictValue Metadata(int id) const;
  };
  std::map<int, ExtensionDialog> extension_dialogs_;
  std::unique_ptr<views::BubbleDialogDelegate> extension_popup_delegate_;
  std::unique_ptr<views::Widget> extension_popup_widget_;
  raw_ptr<views::WebView> extension_popup_view_ = nullptr;
  bool extension_side_panel_probe_open_requested_ = false;
  bool extension_side_panel_probe_close_requested_ = false;
  std::unique_ptr<views::DialogDelegate> permission_prompt_delegate_;
  std::unique_ptr<views::Widget> permission_prompt_widget_;
  raw_ptr<views::Combobox> permission_prompt_choices_ = nullptr;
  raw_ptr<views::Checkbox> permission_prompt_audio_ = nullptr;
  // "Zawsze zezwalaj tej witrynie" on site prompts.
  raw_ptr<views::View> permission_prompt_remember_ = nullptr;
  base::OnceCallback<void(std::optional<size_t>, bool)> permission_prompt_answer_;
  bool permission_prompt_cancelled_ = false;
  struct CachedFavicon {
    base::CancelableTaskTracker::TaskId task = base::CancelableTaskTracker::kBadTaskId;
    std::shared_ptr<const std::vector<uint32_t>> pixels;
  };
  std::pair<std::string, std::string> favicon_refresh_scope_;
  class FaviconDecoderObserver;
  std::unique_ptr<content::WebContents> favicon_refresh_page_;
  std::unique_ptr<FaviconDecoderObserver> favicon_refresh_observer_;
  std::unique_ptr<WorkspaceFaviconRefresh> favicon_refresh_;
  void StartWorkspaceFaviconRefresh(std::map<GURL, GURL> pages, bool loaded);
  void FinishWorkspaceFaviconRefresh();

  std::map<std::string, std::set<GURL>> imported_favicon_urls_;
  std::unique_ptr<content::WebContents> imported_favicon_page_;
  std::unique_ptr<FaviconDecoderObserver> imported_favicon_observer_;
  std::unique_ptr<WorkspaceFaviconRefresh> imported_favicon_refresh_;
  void PumpImportedFavicons();
  void StartImportedFaviconRefresh(std::string profile, std::set<GURL> urls, bool loaded);
  void FinishImportedFaviconRefresh();
  std::string favicon_cache_profile_;
  std::map<std::string, std::map<GURL, CachedFavicon>> cached_favicons_;
  // The active space's icon URLs: only their lookups refresh the shell.
  std::set<GURL> active_icon_urls_;
  bool favicons_prefetched_ = false;
  base::CancelableTaskTracker favicon_tasks_;
  base::OneShotTimer favicon_refresh_timer_;
  base::CancelableTaskTracker address_history_tasks_;
  struct PinSearchText {
    std::string source_title;
    std::string source_url;
    std::u16string title;
    std::u16string folded_title;
    std::u16string folded_url;
  };
  std::vector<PinSearchText> pin_search_text_;
  base::CancelableTaskTracker assistant_history_tasks_;
  base::CancelableTaskTracker history_removal_tasks_;
  RAW_PTR_EXCLUSION std::optional<size_t>& clearing_profile_ = state_.clearing_profile;
  base::ScopedObservation<content::BrowsingDataRemover,
                          content::BrowsingDataRemover::Observer>
      data_remover_{this};
  bool clear_data_probe_pending_ = false;
  enum class DownloadCloseProbe { kNone, kWait, kQuit };
  DownloadCloseProbe download_close_probe_ = DownloadCloseProbe::kNone;
  base::OnceClosure quit_from_app_for_testing_;
  bool download_probe_active_ = false;
  std::string site_permission_probe_phase_;
  size_t site_permission_probe_profile_ = 0;
  bool site_permission_probe_changed_ = false;
  bool site_permission_prompt_shown_ = false;
  bool site_permission_media_started_ = false;
  enum class DownloadResumeProbe {
    kNone, kRetry, kSave, kInspect, kRestore, kReject, kAbandon
  };
  DownloadResumeProbe download_resume_probe_ = DownloadResumeProbe::kNone;
  enum class DownloadDeleteProbe { kNone, kCancel, kConfirm, kReject };
  DownloadDeleteProbe download_delete_probe_ = DownloadDeleteProbe::kNone;
  size_t pending_download_deletions_ = 0;
  bool close_after_download_deletions_ = false;
  std::string download_probe_work_guid_;
  // A live page and its view.
  struct TabPage {
    // Release the view reference before destroying its detached owner.
    std::unique_ptr<views::WebView> detached_view;
    raw_ptr<views::WebView> view;
    uint64_t key = 0;
    // The window that showed the page last, null before any did.
    raw_ptr<WorkspaceLab> window = nullptr;
    base::CallbackListSubscription focus_subscription;
    GURL deferred_url = {};
    std::u16string deferred_title = {};
    WorkspaceExtensionTabOwner extension_tab = {};
    std::unique_ptr<content::WebContents> discarded_page = {};
    bool native_muted = false;
    gfx::Image favicon_source = {};
    std::shared_ptr<const std::vector<uint32_t>> favicon_pixels = {};
  };
  // An entry of the tab list. Its own page is the one the most recently active
  // window uses; `copies` are the pages of other windows that show the tab.
  struct Tab : TabPage {
    uint64_t id = 0;
    std::string pin = {};
    std::optional<uint64_t> opener_id = std::nullopt;
    bool routing = false;
    GURL shift_peek_url = {};
    std::u16string custom_title = {};
    std::string sync_id = {};
#if BUILDFLAG(IS_WIN)
    uint64_t last_selection_order = 0;
#endif
    std::vector<TabPage> copies = {};

    // Every page of the tab, in the order they were made.
    std::vector<TabPage*> Pages();
    std::vector<const TabPage*> Pages() const;
    std::vector<content::WebContents*> Contents() const;
  };
  bool CanDiscardPage(const Tab& tab, const TabPage& candidate) const;
  void DiscardPage(TabPage& tab);
  void DiscardIdleTabs(base::TimeDelta idle);
  void OnMemoryPressure(base::MemoryPressureLevel level) override;
  void OnPageUnresponsive(content::WebContents* page, content::RenderWidgetHost* widget,
                          base::RepeatingClosure keep_waiting);
  void OnPageResponsive(content::WebContents* page);
  RAW_PTR_EXCLUSION bool& tab_sleep_ = state_.tab_sleep;
  // Only the first window runs these two, for the tabs of all windows.
  base::RepeatingTimer tab_sleep_timer_;
  std::optional<base::MemoryPressureListenerRegistration> memory_pressure_;
  base::OneShotTimer shell_refresh_timer_;
  base::WeakPtr<content::WebContents> unresponsive_page_;
  RAW_PTR_EXCLUSION bool& shift_click_peek_ = state_.shift_click_peek;
  RAW_PTR_EXCLUSION bool& clean_address_copies_ = state_.clean_address_copies;
#if BUILDFLAG(IS_WIN)
  RAW_PTR_EXCLUSION std::vector<std::pair<std::string, std::string>>& jump_list_spaces_ = state_.jump_list_spaces;
  RAW_PTR_EXCLUSION std::unique_ptr<PrefService>& ui_preferences_ = state_.ui_preferences;
#endif
  // App-wide: GPU use (applied at the next start) and secure DNS.
  RAW_PTR_EXCLUSION bool& hardware_acceleration_ = state_.hardware_acceleration;
  RAW_PTR_EXCLUSION bool& notifications_menu_visible_ = state_.notifications_menu_visible;
#if BUILDFLAG(IS_WIN)
  // SystemNotificationMode: when a notification also becomes a Windows toast.
  RAW_PTR_EXCLUSION int& system_notifications_ = state_.system_notifications;
  RAW_PTR_EXCLUSION bool& system_toast_warning_shown_ = state_.system_toast_warning_shown;
#endif
  RAW_PTR_EXCLUSION bool& middle_click_closes_tabs_ = state_.middle_click_closes_tabs;
  RAW_PTR_EXCLUSION bool& image_link_previews_ = state_.image_link_previews;
  base::OneShotTimer preconnect_timer_;
  void SchedulePreconnect(const std::u16string& query);
  void SchedulePreconnect(const GURL& url);
  // Off, automatic (encrypted when the system's resolver supports it), strict.
  static constexpr int kDefaultDnsMode = 1;
  RAW_PTR_EXCLUSION int& dns_mode_ = state_.dns_mode;
  RAW_PTR_EXCLUSION std::string& dns_templates_ = state_.dns_templates;
  void ApplySecureDns();
  RAW_PTR_EXCLUSION std::optional<prototype::AssistantSettings>& assistant_settings_ = state_.assistant_settings;
  std::array<std::string, 2> bridge_registration_;
  bool bridge_install_pending_ = false;
  std::u16string bridge_install_message_;
  bool claude_login_pending_ = false;
  enum class CodexSetup { kIdle, kDownloading, kInstalling, kSigningIn };
  CodexSetup codex_setup_ = CodexSetup::kIdle;
  int codex_download_percent_ = 0;
  std::unique_ptr<network::SimpleURLLoader> codex_download_;
  scoped_refptr<assistant::CodexSignIn> codex_sign_in_;
  // Cancels a running sign-in when it times out or the lab goes away.
  base::OneShotTimer codex_sign_in_timeout_;
  base::ScopedClosureRunner codex_sign_in_cancel_;
  RAW_PTR_EXCLUSION prototype::NightShiftConfig& night_shift_config_ = state_.night_shift_config;
  RAW_PTR_EXCLUSION prototype::AssistantSettings& assistant_host_settings_ = state_.assistant_host_settings;
  RAW_PTR_EXCLUSION std::array<base::DictValue, 4>& assistant_provider_status_ = state_.assistant_provider_status;
  RAW_PTR_EXCLUSION std::array<bool, 4>& assistant_provider_checking_ = state_.assistant_provider_checking;
  RAW_PTR_EXCLUSION std::array<bool, 4>& assistant_provider_available_ = state_.assistant_provider_available;
  struct AssistantPageApproval {
    content::WeakDocumentPtr document;
    GURL url;
    std::string tool;
    std::string target;
    std::string binding;
    std::string token;
    uint64_t settings_generation;
    base::ListValue adblock_selectors;
    bool adblock_preview_cleared = false;
  };
  std::optional<AssistantPageApproval> assistant_page_approval_;
  struct NightShiftRequest {
    content::WeakDocumentPtr document;
    GURL url;
    std::string id;
    base::ListValue candidates;
  };
  std::optional<NightShiftRequest> night_shift_request_;
  RAW_PTR_EXCLUSION uint64_t& assistant_provider_generation_ = state_.assistant_provider_generation;
  RAW_PTR_EXCLUSION uint64_t& assistant_key_write_generation_ = state_.assistant_key_write_generation;
  raw_ptr<prototype::AssistantPanel> assistant_ = nullptr;
  std::string assistant_profile_;
  bool assistant_probe_saw_live_answer_ = false;
  using GitHubFolderKey = std::pair<std::string, std::string>;
  // What all windows of one browser show and save. The first window owns it;
  // the others refer to it, so an edit in any window is an edit in all of them.
  // A window's own state (its panels, active space and selected tabs) stays in
  // its WorkspaceLab. A private window has a state of its own.
  struct SharedState {
    SharedState();
    ~SharedState();
    std::vector<Workspace> spaces;
    // Most recently active first. A closed first window stays in the list
    // while it is `parked_`.
    std::vector<raw_ptr<WorkspaceLab>> windows;
    std::unique_ptr<PrefService> sync_prefs;
    std::u16string sync_status;
    bool sync_busy = false;
    std::unique_ptr<prototype::TimelineStore> timeline;
    bool timeline_loading = false;
    bool timeline_read_failed = false;
    bool timeline_preferences_received = false;
    std::set<std::string> timeline_invalidated_workspaces;
    bool timeline_enabled = false;
    bool timeline_settings_ready = false;
    int timeline_days = 90;
    bool timeline_dirty = false;
    std::shared_ptr<bool> timeline_write_failed = std::make_shared<bool>(false);
    bool replacing_timeline = false;
    std::string application_version;
    std::vector<std::unique_ptr<ProfileContext>> runtime_profiles;
    std::vector<raw_ptr<ProfileContext>> contexts;
    std::vector<ContentProfileInfo> profiles;
    std::map<std::string, std::string> imported_workspace_sources;
    base::DictValue removed_workspaces;
    base::DictValue removed_profiles;
    base::DictValue pending_profile_copies;
    base::DictValue sync_deletions;
    base::DictValue timeline_epochs;
    base::DictValue link_rules;
    std::optional<RemovedWorkspace> removed_workspace;
    bool startup_import_pending = false;
    std::unique_ptr<WorkspaceWebApps> web_apps;
    std::vector<std::unique_ptr<ManagedExtension>> managed_extensions;
    std::unique_ptr<prototype::AdblockFilterLists> adblock_filter_lists;
    std::unique_ptr<WorkspaceMediaAccess> media_access;
    std::optional<size_t> clearing_profile;
    bool tab_sleep = true;
    bool shift_click_peek = true;
    bool clean_address_copies = true;
#if BUILDFLAG(IS_WIN)
    std::vector<std::pair<std::string, std::string>> jump_list_spaces;
    std::unique_ptr<PrefService> ui_preferences;
#endif
    bool hardware_acceleration = true;
    bool notifications_menu_visible = true;
#if BUILDFLAG(IS_WIN)
    int system_notifications = kDefaultSystemNotificationMode;
    bool system_toast_warning_shown = false;
#endif
    bool middle_click_closes_tabs = true;
    bool image_link_previews = false;
    int dns_mode = kDefaultDnsMode;
    std::string dns_templates;
    std::optional<prototype::AssistantSettings> assistant_settings;
    prototype::NightShiftConfig night_shift_config;
    prototype::AssistantSettings assistant_host_settings;
    std::array<base::DictValue, 4> assistant_provider_status;
    std::array<bool, 4> assistant_provider_checking{};
    std::array<bool, 4> assistant_provider_available{};
    uint64_t assistant_provider_generation = 0;
    uint64_t assistant_key_write_generation = 0;
    std::vector<std::vector<Tab>> tabs;
    std::vector<std::vector<ClosedTab>> closed_tabs;
    std::vector<std::vector<prototype::PinnedItem>> pins;
    std::map<GitHubFolderKey, base::TimeTicks> github_next_refresh;
    ProfileFavorites profile_favorites;
    std::vector<WorkspaceSplit> splits;
    std::vector<bool> sleeping;
    uint64_t next_tab_id = 1;
#if BUILDFLAG(IS_WIN)
    uint64_t tab_selection_order = 0;
#endif
    bool download_close_prompt_pending = false;
    bool saving_session = false;
    bool workspace_save_pending = false;
    size_t workspace_writes_in_flight = 0;
    bool saving_catalogue = false;
    bool pin_crash_save_pending = false;
    prototype::BeforeUnloadBatch before_unload_batch;
  };
  std::optional<Tab> peek_tab_;
  std::string peek_workspace_id_;
  RAW_PTR_EXCLUSION std::vector<std::vector<Tab>>& tabs_ = state_.tabs;
  RAW_PTR_EXCLUSION std::vector<std::vector<ClosedTab>>& closed_tabs_ = state_.closed_tabs;
  RAW_PTR_EXCLUSION std::vector<std::vector<prototype::PinnedItem>>& pins_ = state_.pins;
  struct GitHubRefresh;
  std::unique_ptr<GitHubRefresh> github_refresh_;
  base::OneShotTimer github_timer_;
  GitHubFolderKey github_scheduled_folder_;
  RAW_PTR_EXCLUSION std::map<GitHubFolderKey, base::TimeTicks>& github_next_refresh_ = state_.github_next_refresh;
  RAW_PTR_EXCLUSION ProfileFavorites& profile_favorites_ = state_.profile_favorites;
  RAW_PTR_EXCLUSION std::vector<WorkspaceSplit>& splits_ = state_.splits;
  std::vector<size_t> selected_;
  RAW_PTR_EXCLUSION std::vector<bool>& sleeping_ = state_.sleeping;
  RAW_PTR_EXCLUSION uint64_t& next_tab_id_ = state_.next_tab_id;
#if BUILDFLAG(IS_WIN)
  RAW_PTR_EXCLUSION uint64_t& tab_selection_order_ = state_.tab_selection_order;
#endif
  size_t restored_workspace_ = 0;
  RAW_PTR_EXCLUSION bool& download_close_prompt_pending_ = state_.download_close_prompt_pending;
  RAW_PTR_EXCLUSION bool& saving_session_ = state_.saving_session;
  RAW_PTR_EXCLUSION bool& workspace_save_pending_ = state_.workspace_save_pending;
  RAW_PTR_EXCLUSION size_t& workspace_writes_in_flight_ = state_.workspace_writes_in_flight;
  RAW_PTR_EXCLUSION bool& saving_catalogue_ = state_.saving_catalogue;
  bool close_after_catalogue_save_ = false;
  bool session_probe_advancing_ = false;
  bool pin_probe_opening_ = false;
  RAW_PTR_EXCLUSION bool& pin_crash_save_pending_ = state_.pin_crash_save_pending;
  size_t active_index_ = 0;
  bool updating_panes_ = false;
  bool tab_audio_refresh_pending_ = false;
  RAW_PTR_EXCLUSION prototype::BeforeUnloadBatch& before_unload_batch_ = state_.before_unload_batch;
  base::OnceCallback<void(bool)> pending_extension_tab_removal_;
  base::ProcessId work_renderer_ = base::kNullProcessId;
  base::OnceCallback<void(bool)> done_;
  // When each tab (by id) was last left, and the page as it looked then.
  std::map<uint64_t, base::Time> tab_left_at_;
  std::map<uint64_t, gfx::ImageSkia> tab_thumbnails_;
  uint64_t shown_tab_id_ = 0;
  base::WeakPtrFactory<WorkspaceLab> dropbox_login_{this};
  base::WeakPtrFactory<WorkspaceLab> sync_weak_{this};
  base::WeakPtrFactory<WorkspaceLab> weak_factory_{this};
};

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_WORKSPACE_LAB_H_
