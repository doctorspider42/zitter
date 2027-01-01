#ifndef ZITTER_CHROMIUM_PROTOTYPE_WORKSPACE_SHELL_H_
#define ZITTER_CHROMIUM_PROTOTYPE_WORKSPACE_SHELL_H_

#include <array>
#include <cstdint>
#include <memory>
#include <cstdint>
#include <map>
#include <set>
#include "ui/gfx/image/image.h"
#include "zitter/core/workspace_model.h"
#include "chromium/prototype/browser_data.h"
#include "chromium/prototype/editor_control.h"
#include "chromium/prototype/sidebar_tree.h"
#include "chromium/prototype/sidebar_layout.h"
#include "chromium/prototype/browser_tools.h"
#include "chromium/prototype/print_options.h"
#include "chromium/prototype/tab_switcher_view.h"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/timer/timer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/events/event_handler.h"
#include "ui/views/context_menu_controller.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/native_theme/native_theme_observer.h"
#include "ui/views/view_tracker.h"
#include "url/gurl.h"
#include "build/build_config.h"

class PrefService;

namespace network { class SimpleURLLoader; }

namespace content {
class BrowserContext;
class RenderFrameHost;
struct ContextMenuParams;
}

namespace zitter::sidebar { struct Item; struct Timeline; struct SidebarPinTree; struct PreferenceCatalogue; struct WorkspaceMenuState; struct FolderMenuState; struct ProfileControls; enum class FormCommand : uint32_t; struct FormCommandBinding; }
namespace ui { class AcceleratorTarget; class KeyEvent; }
namespace gfx { class Canvas; }
namespace views {
class ImageView;
class DialogDelegate;
class EventMonitor;
class Button;
class Combobox;
class Checkbox;
class ToggleButton;
class MdTextButton;
class Label;
class MenuRunner;
class Textfield;
class Throbber;
class View;
class Widget;
}

namespace zitter::prototype { class DCompSlide; }
namespace zitter::prototype {

inline constexpr std::array kWorkspaceZoomPercentages = {75, 90, 100, 110, 125, 150, 175, 200};
class WorkspaceSwipeState;
class PanelViewport;
class ProfileFormState;
class WorkspaceFormState;
class PreferencesFormState;
class ToolsFormState;
class PreferenceChromeState;
class ImportFormState;
class SidebarNodeGraphState;
class TimeMachineView;
class SitePanelPresses;
class NavigationHistoryMenu;

// Top band above the sidebar; the native traffic lights and the page commands
// are centered on its middle line.
inline constexpr int kShellHeaderHeight = 38;
// Split View shows at most this many pages side by side.
inline constexpr size_t kMaxSplitPanes = 4;

enum class ThemeMode { kSystem, kLight, kDark };
enum class SearchEngine { kDuckDuckGo, kGoogle, kBing };

enum class PageCommand { kBack, kForward, kReload };
struct PageMenuItem {
  std::u16string title;
  base::RepeatingClosure run;
  std::vector<PageMenuItem> children;
  bool enabled = true;
  bool separator = false;
  std::optional<bool> checked;
  bool radio = false;
  std::optional<ui::Accelerator> accelerator;
};
// A page in the active tab's history, `offset` steps from the current one.
struct NavigationHistoryEntry {
  std::u16string title;
  GURL url;
  gfx::Image favicon;
  int offset = 0;
};
struct PageMenuNavigation {
  GURL url;
  bool can_go_back = false;
  bool can_go_forward = false;
  bool can_reload = false;
  base::RepeatingCallback<void(PageCommand)> run;
  base::RepeatingClosure save_link;
  base::RepeatingClosure copy_image;
  GURL image_url;
  std::vector<PageMenuItem> editing_items;
  std::vector<PageMenuItem> extension_items;
  base::RepeatingClosure copy_selection;
};

base::RepeatingClosure MakeCopyImageAction(
    content::RenderFrameHost& frame, const content::ContextMenuParams& params);
GURL PageMenuImageUrl(const content::ContextMenuParams& params);

// A file the sidebar inbox lists under „Pobierane” (design: Skrzynka).
struct InboxDownload {
  std::string guid;
  std::u16string name, extension, state, meta;
  int tone = 0;  // 0 muted, 1 ok, 2 warn, 3 danger.
  double fraction = -1;
  bool active = false, paused = false, can_pause = false, can_resume = false,
       can_cancel = false, can_open = false, can_reveal = false, can_retry = false;
};
// What an inbox download row asks of the list.
enum class InboxDownloadAction { kPauseResume, kCancel, kReveal, kOpen, kRetry };

struct ShellTab {
  std::u16string title;
  GURL url;
  size_t index = 0;
  std::string pin_id;
  std::array<uint64_t,2> identity{};  // Opaque 128-bit row token, independent of lazy WebContents.
  bool audible = false;  // Playing sound: the row shows a speaker.
  // Capturing (design: Kamera i mikrofon): 0 none, 1 microphone, 2 camera, 3 screen.
  int capture = 0;
  bool custom_title = false;
  bool muted = false;
  bool operator==(const ShellTab&) const = default;
};

struct ShellState {
  std::string workspace_id;
  std::string profile_id;
  std::vector<Workspace> workspaces;
  bool configuration_ready = false;
  bool onboarding_complete = true;
  bool profiles_busy = false;
  std::vector<ProfileInfo> profiles;
  std::map<std::string, std::u16string> copy_status;
  std::map<std::string, std::u16string> copy_review;
  std::vector<LinkRule> link_rules;
  std::set<std::string> sleeping_workspaces;
  std::vector<PinnedItem> pins;
  std::string active_pin;
  std::set<std::string> departed_pins;
  std::map<std::string, std::u16string> pin_page_titles;
  std::map<std::string, ShellTab> open_profile_pin_tabs;
  std::u16string workspace_name;
  std::u16string profile_name;
  GURL url;
  std::vector<ShellTab> tabs;
  std::map<std::string, std::shared_ptr<const std::vector<uint32_t>>> favicons;
  size_t active_tab = 0;
  bool split = false;          // A group exists, even while another tab is shown.
  bool split_visible = false;  // The group is on screen.
  bool split_vertical = false;
  size_t active_pane = 0;      // Focused pane of a visible group.
  std::vector<size_t> split_tabs;  // Group members in pane order.
  bool can_go_back = false;
  bool can_go_forward = false;
  bool loading = false;
};

class SidebarMetal;

// Native interaction tree with optional Rust/Metal card rendering.
// No Profile, BrowserContext or WebContents dependencies.
class WorkspaceShell final : public ui::EventHandler,
                             public views::WidgetObserver,
                             public views::ContextMenuController,
                             public ui::SimpleMenuModel::Delegate,
                             public ui::NativeThemeObserver {
 public:
  struct Callbacks {
    struct Dictionary {
      std::u16string code;
      std::u16string name;
      bool added;
    };
    struct Spelling {
      std::vector<Dictionary> dictionaries;
      std::u16string selected;
      bool enabled = true;
    };
    base::RepeatingCallback<Spelling()> read_spelling;
    base::RepeatingCallback<std::vector<gfx::Range>(std::u16string_view)> check_spelling;
    base::RepeatingCallback<bool(std::u16string, bool)> change_dictionary;
    base::RepeatingCallback<bool(std::u16string)> select_dictionary;
    bool private_mode = false;
    bool can_create_profile = true;
    bool can_reassign_workspace = true;
    bool can_export_pdf = false;
    bool can_preview_pdf = false;
    bool show_extension_enablement = false;
    base::RepeatingClosure install_extension;
    base::RepeatingClosure open_extensions_manager;
    base::RepeatingCallback<void(std::string)> uninstall_extension;
    base::RepeatingCallback<void(std::string)> open_extension_options;
    base::RepeatingCallback<void(std::string)> open_extension_popup;
    std::vector<std::pair<std::string, std::u16string>> extension_preferences;
    raw_ptr<PrefService> locale_preferences = nullptr;
    // Site permission categories this browser does not offer.
    std::vector<std::string> hidden_site_categories;
    // Settings rows (preference keys) this browser does not offer.
    std::vector<std::string> hidden_preferences;
    Callbacks();
    Callbacks(Callbacks&&);
    Callbacks& operator=(Callbacks&&);
    ~Callbacks();
    base::RepeatingCallback<void(std::string)> select_workspace;
    base::RepeatingCallback<ShellState(std::string_view)> workspace_preview;
    // Adds a space with a name and a profile. `committed` gets the new space's
    // id once it is saved, or an empty id when saving fails.
    base::RepeatingCallback<bool(std::string, std::string,
                                 base::OnceCallback<void(std::string)>)>
        add_workspace;
    base::RepeatingCallback<bool(std::string, std::string)> edit_workspace;
    base::RepeatingCallback<bool(std::string)> remove_workspace;
    base::RepeatingCallback<void(std::string, size_t)> reorder_workspace;
    base::RepeatingCallback<bool(std::string, std::string)> create_profile;
    // Adds a profile that gets a copy of the given profile's data at the next start.
    base::RepeatingCallback<bool(std::string)> duplicate_profile;
    base::RepeatingCallback<void(std::string)> accept_profile_copy;
    base::RepeatingCallback<bool(std::string, std::string)> rename_profile;
    base::RepeatingCallback<bool(std::string, std::string)> assign_profile;
    base::RepeatingCallback<bool(std::string)> remove_profile;
    base::RepeatingCallback<bool(std::string, std::string)> move_profile_workspaces;
    base::RepeatingCallback<void(BrowserImportOptions)> preview_import;
    base::RepeatingClosure invalidate_import;
    base::RepeatingCallback<bool()> apply_import;
    base::RepeatingClosure dismiss_import;
    base::RepeatingCallback<void(std::string)> open_pin;
    base::RepeatingCallback<bool(const GURL&, bool)> navigate;
    base::RepeatingCallback<void(size_t)> select_tab;
    base::RepeatingCallback<void(size_t)> close_tab;
    base::RepeatingCallback<bool(size_t)> tab_muted;
    base::RepeatingCallback<void(size_t, bool)> set_tab_muted;
    base::RepeatingCallback<bool(size_t)> duplicate_tab;
    base::RepeatingCallback<bool(std::string)> duplicate_pin;
    base::RepeatingCallback<bool(size_t, std::string)> move_tab_to_workspace;
    // Opens the tab in another window: a new one, or the one at the point where
    // a dragged tab was dropped (screen coordinates).
    base::RepeatingCallback<bool(size_t, std::optional<gfx::Point>)> move_tab_to_window;
    // Appearance, general settings or tools changed; other windows adopt them.
    base::RepeatingClosure settings_changed;
    base::RepeatingCallback<void(PageCommand)> page_command;
    // Pages behind (or, with `forward`, ahead of) the current one, nearest first.
    base::RepeatingCallback<std::vector<NavigationHistoryEntry>(bool forward)> navigation_history;
    base::RepeatingCallback<void(int)> go_to_offset;
    // Middle-click: that page in a new background tab.
    base::RepeatingCallback<void(int)> open_offset_in_new_tab;
    base::RepeatingCallback<bool()> open_preferences_tab;
    base::RepeatingCallback<GURL(std::optional<size_t>, std::string_view)> tab_menu_url;
    base::RepeatingCallback<bool()> clean_address_copies;
    base::RepeatingCallback<void(std::u16string)> search;
    // The address field completed the typed prefix to this site; Enter opens it.
    base::RepeatingCallback<void(const GURL&)> address_completed;
    // A typed address in a scheme a site handles (navigator.registerProtocolHandler:
    // mailto:, web+…): the handler page, or an empty URL.
    base::RepeatingCallback<GURL(const GURL&)> protocol_handler_url;
    base::RepeatingCallback<content::BrowserContext*()> search_context;
    base::RepeatingCallback<void(PaletteResult)> activate_result;
    base::RepeatingCallback<std::vector<PaletteResult>(std::u16string)> commands;
    base::RepeatingClosure passwords;
    base::RepeatingClosure downloads;
    base::RepeatingCallback<void(std::string, InboxDownloadAction)> download_action;
    base::RepeatingCallback<bool(std::string, std::string, std::string)> create_folder, rename_folder;
    // A folder's own color (opaque ARGB), or 0 to follow its workspace.
    base::RepeatingCallback<bool(std::string, std::string, uint32_t)> set_folder_color;
    base::RepeatingCallback<bool(std::string, std::string, std::string,
                                 LiveFolderConfig, std::string, bool, bool)> configure_live_folder;
    base::RepeatingCallback<void(std::string, std::string)> refresh_live_folder;
    bool github_live_folders_only = false;
    base::RepeatingCallback<bool(std::string, std::string, bool)> delete_folder;
    base::RepeatingCallback<bool(std::string, std::vector<PinnedItem>)> restore_pins;
    base::RepeatingCallback<bool(std::string)> restore_workspace;
    base::RepeatingCallback<bool()> operation_pending;
    // Time Machine (timeline.rs): the window owns the timeline and its file.
    base::RepeatingCallback<const sidebar::Timeline*()> timeline;
    base::RepeatingCallback<base::Time()> timeline_now;
    base::RepeatingClosure record_timeline;
    base::RepeatingCallback<bool(int64_t, int64_t)> restore_timeline;
    base::RepeatingCallback<void(bool, int)> timeline_settings;
    base::RepeatingCallback<bool()> clear_timeline;
    base::RepeatingClosure factory_reset;
    base::RepeatingCallback<bool(std::string)> run_shortcut;
    base::RepeatingCallback<void(std::string)> bookmark_sync_action;
    base::RepeatingClosure bookmark_sync_appearance_changed;
    base::RepeatingCallback<std::u16string()> bookmark_sync_status;
    base::RepeatingCallback<bool()> bookmark_sync_enabled;
    base::RepeatingCallback<BrowserPreferences()> read_preferences;
    base::RepeatingCallback<std::u16string()> download_directory;
    base::RepeatingClosure choose_download_directory;
    base::RepeatingCallback<bool(std::string, int)> write_preference;
    // Settings → Asystent AI: backends with their status and the model list.
    base::RepeatingCallback<base::DictValue()> read_assistant;
    base::RepeatingCallback<void(base::DictValue)> write_assistant;
    // Settings → Blokowanie reklam: lists, allowed sites and the profile's
    // own rules; a write answers with an error to show, or nothing.
    base::RepeatingCallback<base::DictValue()> read_ad_blocking;
    base::RepeatingCallback<std::string(base::DictValue)> write_ad_blocking;
    base::RepeatingClosure open_ad_blocking_rules;
    // Settings → User-Agent: mode, catalogue, site exceptions and own agents;
    // a write answers with an error to show, or nothing.
    base::RepeatingCallback<base::DictValue()> read_user_agent;
    base::RepeatingCallback<std::string(base::DictValue)> write_user_agent;
    base::RepeatingCallback<bool(std::string, std::string)> write_text_preference;
    base::RepeatingCallback<std::vector<SitePreferenceRule>()> read_site_preferences;
    base::RepeatingCallback<bool(std::string, std::string, int)> write_site_preference;
    base::RepeatingCallback<bool(SitePreferenceRule)> remove_site_preference;
    base::RepeatingCallback<void(BrowsingDataSelection)> clear_browsing_data;
    // Clears at once: the Clear browsing data dialog has asked already.
    base::RepeatingCallback<void(BrowsingDataSelection)> clear_browsing_data_now;
    // The site panel (design: Zitter dostępy stron): the window answers with ShowSitePanel().
    base::RepeatingClosure site_panel;
    base::RepeatingCallback<void(bool)> system_settings;
    base::RepeatingClosure close_peek;
    base::RepeatingCallback<bool(bool)> promote_peek;
    base::RepeatingCallback<bool(const GURL&, std::string)> peek;
    base::RepeatingCallback<bool(const GURL&, std::string)> set_link_rule;
    base::RepeatingCallback<bool(const GURL&, std::string, bool, bool)> open_link;
    base::RepeatingClosure toggle_split;
    base::RepeatingCallback<void(size_t)> focus_pane;
    // Divider index, ratio of its two neighbouring panes, drag finished.
    base::RepeatingCallback<void(size_t, double, bool)> split_ratio;
    base::RepeatingCallback<bool(size_t)> split_tab;
    // Separates the whole group, keeping the given tab on screen.
    base::RepeatingCallback<void(size_t)> unsplit;
    // Takes one tab out of the group.
    base::RepeatingCallback<void(size_t)> leave_split;
    // Closes every tab of the group the given tab belongs to.
    base::RepeatingCallback<void(size_t)> close_split_tabs;
    base::RepeatingCallback<void(size_t, bool)> move_split_pane;
    base::RepeatingClosure swap_split;
    base::RepeatingCallback<void(bool)> split_vertical;
    base::RepeatingCallback<void(std::string)> split_pin;
    // Sidebar drag and drop: reorder tabs and pins, pinning across sections.
    base::RepeatingCallback<bool(size_t, size_t)> move_tab;
    base::RepeatingCallback<bool(size_t, std::string, std::string)> pin_tab;
    base::RepeatingCallback<bool(std::string, size_t)> unpin;
    base::RepeatingCallback<bool(std::string, std::string, GURL)> update_pinned_url;
    base::RepeatingCallback<bool(std::string)> reset_pinned_url;
    base::RepeatingCallback<bool(std::optional<size_t>, std::string,
                                 std::u16string)> rename_sidebar_tab;
    base::RepeatingCallback<bool(std::string, std::string, std::string)> move_pin;
  };

  WorkspaceShell(base::FilePath settings_path, Callbacks callbacks);
  ~WorkspaceShell() override;
  // Client view that turns empty frame/header space into a window drag area.
  static views::WidgetDelegate::ClientViewFactory ClientViewFactory();
  std::unique_ptr<views::View> Build();
  views::View* content_host() const { return content_host_; }
  void SetAssistantView(views::View* view);
  // Docked (pinned) or floating; `compact` is the Ask bar over the page's bottom.
  void LayoutAssistant(bool pinned, bool compact = false);
  void SetAssistantActivity(bool active);
  views::View* assistant_activity_for_testing() const;
  // Settings → Asystent AI: off hides the panel and the right-edge opener.
  void SetAssistantAllowed(bool allowed);
  // A background task waits for consent: the right-edge opener turns amber.
  void SetAssistantAttention(bool attention);
  // Page control overlays, both browser chrome: the status capsule with its
  // actions, and a consent bubble beside the element (screen coordinates).
  void SetAssistantCapsule(std::unique_ptr<views::View> capsule);
  void SetAssistantConsent(std::unique_ptr<views::View> bubble, std::optional<gfx::Rect> anchor);
  bool AssistantConsentContains(const gfx::Point& screen_point) const;
  views::View* assistant_capsule_for_testing() const;
  views::View* assistant_consent_for_testing() const;
  bool assistant_edge_visible_for_testing() const;
  void RefreshAssistantPreferences();
  void OpenAssistantSettings();
  void ShowAssistantKeyDialog(views::Widget* owner = nullptr);
  void OpenAdBlockingSettings();
  void OpenUserAgentSettings();
  void RefreshUserAgentPreferences();
  views::View* user_agent_sites_for_testing() const { return user_agent_sites_; }
  // Lists, sites or rules changed: the Settings card rebuilds after the click
  // that changed them has finished.
  void RefreshAdBlockingPreferences();
  views::View* ad_blocking_list_for_testing() const { return ad_blocking_list_; }
  views::View* ad_blocking_rules_for_testing() const { return ad_blocking_rules_; }
  views::View* assistant_models_for_testing() const { return assistant_models_list_; }
  EditorControl* assistant_add_model_for_testing() const { return assistant_add_model_; }
  views::View* assistant_add_button_for_testing() const { return assistant_add_button_; }
  // A view at the right end of the header band, owned by the window's root
  // (design: Extensions). Its preferred width is honored up to the page commands.
  views::View* SetHeaderTrailing(std::unique_ptr<views::View> view);
  // The color of the space on screen, which tints the window and its popovers.
  SkColor active_workspace_color() const { return workspace_color(state_.workspace_id); }
  void Attach(views::Widget* widget, ui::AcceleratorTarget* target);
  // Pages in pane order; fewer than two show the first page alone.
  void SetPanes(std::vector<views::View*> panes, std::vector<double> weights, bool vertical = false);
  // Header buttons above each pane of a visible split.
  void ShowSplitPaneMenu(size_t pane, gfx::Point screen_point);
  void CloseSplitPane(size_t pane);
  // Right-click on Back or Forward: up to 12 pages in that direction.
  void ShowNavigationHistory(bool forward);
  ui::SimpleMenuModel* navigation_history_menu_for_testing() const;
  views::View* split_pane_button(size_t pane, bool close) const;
  views::View* peek_host() const { return peek_host_; }
  views::Widget* peek_widget() const { return peek_widget_.get(); }
  views::View* peek_toolbar_for_testing() const{return peek_toolbar_;}
  views::View* peek_title_for_testing() const{return peek_title_;}
  views::View* peek_action_for_testing(size_t index) const{constexpr std::array<size_t,5> positions={0,1,3,4,5};return peek_toolbar_&&index<positions.size()&&peek_toolbar_->children().size()==6?peek_toolbar_->children()[positions[index]].get():nullptr;}
  bool peek_toolbar_metal_visible_for_testing() const;
  bool peek_toolbar_contains_text_for_testing(std::string_view text) const;
  gfx::Rect peek_toolbar_scene_bounds_for_testing() const;
  void ShowPeek(std::u16string title);
  void SetPeekTitle(std::u16string title);
  void HidePeek();
  void BuildLinkMenu(GURL url, std::string source_workspace,
                     const PageMenuNavigation* page = nullptr);
  void ShowLinkMenu(GURL url, std::string source_workspace, gfx::Point point,
                    base::RepeatingClosure inspect = {},
                    std::optional<PageMenuNavigation> navigation = std::nullopt);
  void ShowLinkMenu(GURL url, std::string source_workspace, gfx::Point point,
                    base::RepeatingClosure inspect,
                    std::optional<PageMenuNavigation> navigation, bool from_address);
  void ShowPageZoomLevel(int percent, gfx::Rect page_bounds);
  void SetDeveloperPage(GURL url, bool allowed = true, bool compare = true);
  void SetDeveloperMode(std::string mode);
  void ShowDeveloperMenu();
  ui::SimpleMenuModel* developer_menu_for_testing() const { return developer_menu_.get(); }
  views::View* developer_control_for_testing() const { return developer_button_; }
  ui::SimpleMenuModel* link_menu() const { return link_menu_.get(); }
  void Detach();
  void Update(ShellState state);
  std::optional<uint32_t> favicon_pixel_for_testing(const std::string& url) const {
    auto it = state_.favicons.find(url);
    if (it == state_.favicons.end() || !it->second)
      return std::nullopt;
    return it->second->front();
  }
  void OpenAddress(bool new_tab);
  void OpenCommandPalette();
  // `complete` is false for the quick first answer (tabs, pins); the loader
  // stays until the history answer arrives.
  void SetSearchResults(std::u16string query, std::string profile_id, std::vector<PaletteResult> results, bool complete = true);
  bool palette_loading_for_testing() const;
  const std::vector<PaletteResult>& search_results() const { return search_results_; }
  const std::vector<PaletteResult>& suggestions() const { return suggestions_; }
  void ShowSidebar();
  void SetContentFullscreen(views::View* page);
  // Window fullscreen (F11) hides the sidebar and window chrome; splits stay.
  void SetWindowFullscreen(bool fullscreen);
  // Shows the panel windows again if macOS left them behind with full screen.
  void RestoreChildWindows();
  void AnimateReload();
  bool reload_animating_for_testing() const { return reload_timer_.IsRunning(); }
  views::View* copy_url_button_for_testing() const { return copy_url_button_; }
  void ToggleSidebar();
  // The header's sidebar button pins and unpins the panel.
  void TogglePinned();
  // Asks before removing a space; accepting removes it with an undo toast.
  void RequestRemoveWorkspace(std::string id);
  // Closing the window would cancel |count| downloads; |answer| gets whether
  // to quit anyway. Outside macOS, where AppController asks.
  void ConfirmQuitWithDownloads(int count, base::OnceCallback<void(bool)> answer);
  views::Widget* quit_dialog_for_testing() const { return quit_dialog_.get(); }
  // A destructive confirmation over `parent` (design: Dialog): `detail` muted,
  // `warning` in `danger`, `action` the danger button; waiting is the default.
  void ConfirmDanger(views::Widget* parent, std::u16string title, std::u16string detail, std::u16string warning,
                     std::u16string action, base::OnceCallback<void(bool)> answer);
  // An information sheet with one OK button, in the Dialog design.
  void ShowNotice(views::Widget* parent, std::u16string title, std::u16string detail);
  bool HasDangerDialog() const { return !!danger_dialog_; }
  views::Widget* danger_dialog_for_testing() const { return danger_dialog_.get(); }
  views::View* install_extension_for_testing() const { return install_extension_button_; }
  views::View* extension_popup_for_testing(const std::string& id) const {
    return extension_popup_buttons_.at("extension_popup." + id);
  }
  views::View* extension_options_for_testing(const std::string& id) const {
    return extension_options_buttons_.at("extension_options." + id);
  }
  views::View* extension_remove_for_testing(const std::string& key) const {
    return extension_remove_buttons_.at(key);
  }
  // Design: Wyczyść dane przeglądania — a period, the basic kinds and, under
  // „Zaawansowane”, downloads, passwords (in danger), forms, site settings and
  // Time Machine. `profile` names whose data it is.
  void ShowClearDataDialog(
      views::Widget* parent, std::u16string profile,
      base::RepeatingCallback<void(BrowsingDataSelection)> basic_clear = {},
      bool allow_time_machine = false, bool allow_site_settings = false,
      bool allow_download_history = false, bool allow_passwords = false);
  views::Widget* clear_data_dialog_for_testing() const { return clear_dialog_.get(); }
  // 0 history, 1 cookies, 2 cache, 3 downloads, 4 passwords, 5 forms, 6 site settings, 7 Time Machine.
  void SetClearDataChoiceForTesting(size_t kind, bool checked);
  void SetClearDataPeriodForTesting(size_t index);
  void SetClearDataAdvancedForTesting(bool advanced) { SetClearDataAdvanced(advanced); }
  void ShowAbout(std::string version = {});
  void ShowUpdateReady(std::string version, base::RepeatingClosure install = {},
                       bool notify_again = true);
  using UpdateCheckDone =
      base::OnceCallback<void(std::u16string, GURL)>;
  // Takes over the settings that windows share from another window's shell.
  void AdoptSettings(const WorkspaceShell& source);
  // `follower` shows this shell's update status and passes on its commands.
  void AddUpdateFollower(WorkspaceShell& follower);
  void SetUpdateCheckCallback(base::RepeatingCallback<void(UpdateCheckDone)> check,
                              base::RepeatingCallback<void(bool, bool)> configure = {});
  void DownloadUpdate(base::OnceCallback<void(UpdateCheckDone)> download);
  void SetUpdateDownloadPending(bool pending, std::string version = {});
  // The installer download's progress, 0–1; negative while the size is unknown.
  void SetUpdateDownloadProgress(double fraction);
  void ShowUpdateOffer(std::string version, std::u16string message,
                       std::u16string label, base::RepeatingClosure action,
                       bool notify_again = false);
  // Find in page (design: Find & Print): the bar over the active page's top
  // right. `find` gets the text, the direction and case matching; `closed`
  // runs when the bar hides.
  using FindRequest = base::RepeatingCallback<void(std::u16string, bool, bool)>;
  void ShowFind(base::RepeatingCallback<gfx::Rect()> page_bounds, FindRequest find, base::RepeatingClosure closed);
  void SetFindResult(int active, int count);
  void HideFind();
  // Hides the bar and forgets its text (another page became active).
  void ResetFind();
  bool find_visible() const;
  std::u16string find_count_for_testing() const;
  views::Textfield* find_field_for_testing() const;
  // The print sheet (design: Print sheet) on the dimmed window.
  struct PrintHandlers {
    base::RepeatingCallback<void(PrintOptions)> preview;
    base::RepeatingCallback<void(PrintOptions)> print;
    base::RepeatingClosure system_dialog;
    base::RepeatingClosure closed;
  };
  void ShowPrint(PrintHandlers handlers);
  void SetPrinters(std::vector<PrinterChoice> printers);
  void SetPrintPreview(std::vector<gfx::ImageSkia> pages, bool failed);
  // An empty error closes the sheet; otherwise it shows under the settings.
  void PrintFinished(std::u16string error);
  void HidePrint();
  bool print_visible() const;
  views::View* print_sheet_for_testing() const;
  std::u16string print_sheets_for_testing() const;
  size_t print_preview_pages_for_testing() const;
  bool print_ready_for_testing() const;
  // `printer` indexes the printers, then Save as PDF; `pages` is All, Current or Range.
  void PrintChooseForTesting(size_t printer, size_t pages, std::u16string range, bool landscape);
  void PrintNowForTesting();
  views::Widget* workspace_remove_dialog() const { return remove_dialog_.get(); }
  std::optional<size_t> split_drop_slot_for_testing() const { return split_drop_slot_; }
  bool drag_hover_split_for_testing() const { return drag_hover_split_; }
  std::optional<size_t> SplitDropSlotForTesting(gfx::Point point) const { return SplitDropSlot(point); }
  void DropIntoSplitForTesting(size_t tab, size_t slot) { QueueSplit(tab, {}, slot); }
  const std::vector<size_t>& split_tabs_for_testing() const { return state_.split_tabs; }
  size_t active_pane_for_testing() const { return state_.active_pane; }
  void PaneDragForTesting(size_t pane, std::optional<gfx::Point> point, bool drop) { HandlePaneDrag(pane, point, drop); }
  // The footer's „+”: a new tab, folder or space.
  void ShowAddMenu();
  void SetPinned(bool pinned);
  // Drag delta from the sidebar's right-edge handle; persisted when done.
  void ResizeSidebar(int amount, bool done);
  int sidebar_width() const { return sidebar_width_; }
  bool CloseOverlays(bool keep_sidebar = false);
  bool CancelWorkspaceReorder();
  // With `query`, the list opens filtered to it.
  void OpenGeneralSettings(std::u16string_view query = {});
  bool DismissPreferencesTab();
  bool FocusPreferencesTab();
  bool ExtensionActionAppearanceForTesting(const std::string& id,
                                           std::u16string_view badge) const;
  void SetExtensionActionAppearance(const std::string& id,
                                    gfx::Image icon,
                                    std::u16string badge, SkColor color);
  void AddExtensionPreference(const std::string& key,
                              const std::u16string& title);
  // The |z⟩ menu (design: Menu Zitter): the macOS menu bar's commands on
  // Windows, below |anchor|.
  void ShowAppMenu(views::View* anchor);
  bool app_menu_running_for_testing() const;
  ui::SimpleMenuModel* app_menu_for_testing() const { return app_menu_.get(); }
  // Preferences on the Privacy category (fingerprint protection).
  void OpenPrivacySettings();
  // Preferences on the Search category, where search engines are edited.
  void OpenSearchSettings();
  void OpenExtensionsSettings();
  void RevealProfileFavorite(std::string_view id);
  void OpenTools(int page, bool return_to_settings = false);  // 0: Time Machine, 1: shortcuts.
  void SyncShortcuts() { RefreshKeyRegistrations(); }
  bool CaptureShortcut(const ui::Accelerator& accelerator);
  std::string ShortcutFor(const ui::Accelerator& accelerator) const;
  bool SetShortcut(std::string id, std::string chord);
  void SetMouseGesturesEnabled(bool enabled);
  bool SetMouseGesture(std::string_view direction, std::string command);
  bool UpsertSearchProvider(SearchProvider provider, std::string previous = {});
  bool RemoveSearchProvider(std::string keyword);
  bool SetDefaultSearchProvider(std::string keyword);
  GURL ResolveInput(std::string text, std::u16string* provider_name = nullptr,
                   std::string* search_terms = nullptr,
                   SearchProvider* search_provider = nullptr) const;
  const BrowserTools& browser_tools() const { return tools_; }
  void RankCommandResults(std::vector<PaletteResult>& results) const;
  void RecordCommandUse(std::string id, std::string target);
  bool tools_ready() const { return tools_ready_; }
  views::Widget* tools_widget() const { return tools_widget_.get(); }
  PanelViewport* tools_viewport_for_testing() const{return tools_scroll_;}
  EditorControl* shortcut_search_for_testing() const { return shortcut_search_; }
  EditorControl* shortcut_input() const { return shortcut_chord_; }
  // Keyboard shortcuts window: a row's chord button, a filter chip ("all",
  // a category, "changed", "keys"), a tab ("keyboard", "gestures"), the
  // footer's reset action and a gesture's action picker ("L", "UD", ...).
  views::View* shortcut_keycaps_for_testing(std::string_view id) const;
  views::View* shortcut_chip_for_testing(std::string_view key) const;
  views::View* tools_tab_for_testing(std::string_view key) const;
  views::View* tools_footer_action_for_testing() const { return tools_footer_action_; }
  views::View* gesture_picker_for_testing(std::string_view direction) const;
  const std::string& shortcut_recording_for_testing() const { return shortcut_recording_; }
  bool shortcut_conflict_for_testing() const { return shortcut_conflict_.has_value(); }
  const std::u16string& shortcut_error_for_testing() const { return shortcut_error_; }
  bool tools_gestures_for_testing() const { return tools_gestures_; }
  size_t shortcut_rows_for_testing() const { return shortcut_keycaps_.size(); }
  views::View* tools_selection() const { return tools_picker_; }
  views::View* tools_choice_for_testing(std::string_view key) const;
  size_t tools_choice_count_for_testing(std::string_view key) const;
  std::optional<size_t> tools_choice_selection_for_testing(std::string_view key) const;
  std::u16string tools_choice_label_for_testing(std::string_view key, size_t index) const;
  bool tools_choice_metal_visible_for_testing(std::string_view key) const;
  gfx::Rect tools_choice_metal_bounds_for_testing(std::string_view key) const;
  void ActivateToolsChoiceForTesting(std::string_view key, size_t index);
  bool tools_action_metal_visible_for_testing(views::View* button) const;
  gfx::Rect tools_action_metal_bounds_for_testing(views::View* button) const;
  bool tools_actions_contains_scene_text_for_testing(std::string_view text) const;
  size_t tools_action_groups_for_testing() const;
  views::View* tools_body_for_testing() const{return tools_body_;}
  views::View* tools_close_for_testing() const{return tools_close_;}
  bool tools_close_metal_visible_for_testing() const;
  bool tools_chrome_visible_for_testing() const{return ToolsChromeVisible();}
  bool tools_chrome_contains_text_for_testing(std::string_view text) const;
  bool tools_chrome_excludes_for_testing(views::View* view) const;
  bool tools_chrome_order_correct_for_testing() const;
  std::string tools_chrome_debug_for_testing() const;
  void SetThemeMode(ThemeMode mode);
  ThemeMode theme_mode() const { return theme_mode_; }
  void SetSearchEngine(SearchEngine engine);
  SearchEngine search_engine() const { return search_engine_; }
  void SetWorkspaceAnimations(bool enabled);
  // Time Machine recording (Preferences → Wygląd): on/off and 7, 30 or 90 days.
  void SetTimeMachine(bool enabled, int days);
  bool time_machine_enabled() const { return time_machine_enabled_; }
  // The full-window Time Machine view of the active workspace.
  void OpenTimeMachine();
  // Ctrl+Tab: a switch over `cards` (the current tab first, then the most
  // recently used) starting at `selected`. `done` gets the chosen tab id, or
  // nullopt when the switch was dismissed.
  void OpenTabSwitcher(std::vector<TabSwitcherView::Card> cards, int selected,
                       base::OnceCallback<void(std::optional<uint64_t>)> done);
  void StepTabSwitcher(bool backwards);
  void SetTabSwitcherThumbnail(uint64_t id, const gfx::ImageSkia& image);
  bool tab_switcher_active() const;
  TabSwitcherView* tab_switcher_for_testing() const { return tab_switcher_; }
  views::Widget* tab_switcher_widget_for_testing() const { return tab_switcher_widget_.get(); }
  bool time_machine_visible() const;
  TimeMachineView* time_machine_for_testing() const { return time_machine_; }
  void SetWorkspaceNames(bool shown);
  void SetPinnedFoldersCollapsed(bool collapsed);
  void SetUiLanguageChoice(size_t index);
  // The same without saving the preference (tests that predate the default).
  void SetPinnedFoldersCollapsedForTesting(bool collapsed) { ApplyPinnedFoldersCollapsed(collapsed); }
  bool workspace_animations() const { return workspace_animations_; }
  bool workspace_names() const { return workspace_names_; }
  bool pinned_folders_collapsed() const { return folders_collapsed_; }
  void AnimateWorkspaceSwitch(std::string_view previous);
  bool workspace_animation_running() const;
  bool workspace_animation_pending() const { return workspace_animation_pending_; }
  bool workspace_switch_metal_visible() const;
  bool workspace_switch_contains_scene_text(std::string_view text) const;
  bool workspace_swipe_visible() const { return swipe_overlay_ != nullptr; }
  double workspace_swipe_position() const;
  size_t workspace_swipe_preview_count() const;
  bool workspace_swipe_metal_visible() const;
  size_t workspace_swipe_native_capture_count() const;
  size_t workspace_swipe_metal_frame_count() const;
  bool workspace_swipe_contains_scene_text(std::string_view text) const;
  views::Widget* general_widget() const { return general_widget_.get(); }
  views::Widget* about_widget_for_testing() const { return about_dialog_.get(); }
  void RefreshBookmarkSync();
  struct BookmarkImportPreview {
    size_t profiles = 0;
    size_t workspaces = 0;
    size_t tabs = 0;
    size_t bookmarks = 0;
    size_t extensions = 0;
    std::vector<std::u16string> workspace_names;
  };
  void SetupSyncKey(std::string generated,
                    base::OnceCallback<void(std::string, bool, bool)> done);
  void ReviewSyncRemoval(views::Widget* owner,
                         base::OnceCallback<void(std::optional<bool>)> done);
  void ReviewBookmarkImport(BookmarkImportPreview preview, bool has_local_data,
                            base::OnceCallback<void(std::optional<bool>, bool)> done);
  bool SuspendWelcomeForLogin();
  void ResumeWelcomeAfterLogin();
  void SetPreferencesStatus(std::u16string text, bool error = false);
  // Rust forms own outcome copy/tone; `native` is the Views fallback text.
  // outcome is sidebar::PreferenceOutcome; general updates only the settings status.
  void ReportPreferenceOutcome(int outcome, const std::string& key, bool ok, std::u16string native);
  void SetOperationStatus(std::u16string text);
  // Guarded page-lifecycle operations; wording comes from Rust in Rust mode.
  enum class OperationStatusEvent { kChecking, kCancelled, kDone, kStopCapture };
  void SetOperationStatus(OperationStatusEvent event);
  void SetBrowsingDataBusy(bool busy);
  EditorControl* preference_textfield(std::string key) const { return preference_textfields_.at(key); }
  views::View* preference_picker(std::string key) const { return preference_pickers_.at(key); }
  EditorControl* site_origin_input() const { return site_origin_; }
  EditorControl* preferences_search() const { return preferences_search_; }
  views::View* preference_toggle(std::string key) const { return preference_toggles_.at(key); }
  std::map<std::string, raw_ptr<views::View>> unavailable_preferences_;
  bool preference_chrome_contains_text_for_testing(std::string_view text) const;
  bool preference_chrome_order_correct_for_testing() const;
  std::string preference_chrome_debug_for_testing() const;
  bool preference_chrome_excludes_for_testing(views::View* view) const;
  bool preference_chrome_visible_for_testing() const{return PreferenceChromeVisible();}
  size_t preference_category_for_testing() const;
  views::View* preference_navigation_for_testing(size_t category) const;
  std::vector<views::View*> preference_rows_for_testing(size_t category) const{std::vector<views::View*> rows;for(const auto& row:preference_sections_.at(category).rows)rows.push_back(row.view);return rows;}
  PanelViewport* preference_viewport_for_testing() const{return general_scroll_;}
  views::View* preference_close_for_testing() const{return preferences_close_;}
  bool preference_navigation_metal_visible_for_testing() const;
  size_t preference_navigation_frame_count_for_testing() const;
  bool preference_navigation_selected_for_testing(size_t category) const;
  bool preference_navigation_contains_text_for_testing(std::string_view text) const;
  bool preference_close_metal_visible_for_testing() const;
  views::View* preference_save_button_for_testing(std::string key) const{return preference_save_buttons_.at(key);}
  bool preference_action_metal_visible_for_testing(views::View* button) const;
  bool preference_actions_contains_scene_text_for_testing(std::string_view text) const;
  views::View* preference_switch_for_testing(std::string_view key) const;
  bool preference_switch_checked_for_testing(std::string_view key) const;
  bool preference_switch_metal_visible_for_testing(std::string_view key) const;
  bool preference_switch_timer_running_for_testing(std::string_view key) const;
  views::View* clear_checkbox_for_testing(size_t index) const;
  bool clear_choices_metal_visible_for_testing() const;
  views::View* theme_picker() const { return theme_picker_; }
  views::View* preference_choice_for_testing(std::string_view key) const;
  std::optional<size_t> preference_choice_selection_for_testing(std::string_view key) const;
  size_t preference_choice_count_for_testing(std::string_view key) const;
  std::u16string preference_choice_label_for_testing(std::string_view key,size_t index) const;
  bool preference_choice_metal_visible_for_testing(std::string_view key) const;
  gfx::Rect preference_choice_metal_bounds_for_testing(std::string_view key) const;
  void ActivatePreferenceChoiceForTesting(std::string_view key,size_t index);

  bool address_visible() const;
  bool sidebar_visible() const;
  bool metal_palette_chrome_visible(size_t index) const;
  size_t metal_palette_chrome_frame_count_for_testing(size_t index) const;
  bool metal_palette_chrome_contains_text_for_testing(size_t index,std::string_view text) const;
  gfx::Rect metal_palette_chrome_screen_bounds_for_testing(size_t index) const;
  views::View* palette_chrome_view_for_testing(size_t index) const{return index<palette_chrome_views_.size()?palette_chrome_views_[index].get():nullptr;}
  bool metal_palette_visible() const;
  bool metal_palette_contains_text_for_testing(std::string_view text) const;
  gfx::Rect metal_palette_screen_bounds_for_testing() const;
  size_t palette_selection_for_testing() const;
  views::View* palette_results_view() const{return suggestion_list_;}
  PanelViewport* palette_viewport() const{return suggestion_scroll_;}
  PanelViewport* workspace_viewport() const{return workspace_scroll_;}
  bool metal_sidebar_visible() const;
  bool metal_sidebar_grip_visible() const;
  // 0 untyped/retired, 1 checkbox, 2 switch, 3 selector, 4 workspace, 6 palette row, 7 site-rule row, 8 form command, 9 tab row, 10 pin row; local graph model diagnostics.
  views::View* site_rule_results_for_testing() const{return site_rules_list_;}
  void RefreshSiteRulesForTesting(bool reload=true){RefreshSitePreferences(reload);}
  uint32_t control_model_kind_for_testing(views::View* view) const;
  uint64_t scene_parent_id_for_testing(views::View* view) const;
  views::View* header_action_for_testing(size_t index) const;
  views::View* sidebar_address_for_testing() const { return url_pill_.get(); }
  views::View* footer_action_for_testing(size_t index) const{return index==0?add_button_.get():index==1?downloads_button_.get():nullptr;}
  ui::SimpleMenuModel* add_menu_for_testing() const{return add_menu_.get();}
  std::unique_ptr<views::View> CreateWorkspaceActionForTesting(base::RepeatingClosure callback) const;
  views::View* sidebar_grip_for_testing() const;
  views::View* split_divider_for_testing() const;
  bool metal_split_visible(size_t index) const;
  bool metal_split_contains_text_for_testing(size_t index,std::string_view text) const;
  gfx::Rect metal_split_screen_bounds_for_testing(size_t index) const;
  bool metal_header_visible() const;
  size_t metal_header_frame_count() const;
  gfx::Rect metal_header_screen_bounds_for_testing() const;
  // GPU submissions are separate from native subtree paint passes skipped/run.
  size_t metal_sidebar_frame_count() const;
  bool metal_sidebar_contains_text_for_testing(std::string_view text) const;
  gfx::Rect metal_sidebar_screen_bounds_for_testing() const;
  bool metal_sidebar_contains_rect_for_testing(gfx::RectF bounds, gfx::RectF clip) const;
  size_t native_sidebar_paint_count() const;
  size_t metal_sidebar_paint_count() const;
  size_t CycleSidebarTab(size_t current, size_t count, bool backwards) const;

  void OpenWorkspaceSettings();
  bool settings_visible() const;
  void SetConfigurationError(bool error);
  void CancelPendingWorkspaceRemoval() { pending_removal_.reset(); }
  void ReportWorkspaceNameSaved(bool saved);
  void OpenProfiles(std::string profile_id = {}, std::string workspace_id = {});
  void CloseProfiles();
  void OpenImport(std::optional<ImportBrowser> browser = std::nullopt);
  // The welcome wizard can also be opened after initial setup.
  struct WelcomeSetup {
    // Browsers found on this computer, in the import step.
    struct Source {
      ImportBrowser browser;
      SkBitmap icon;
    };
    base::RepeatingCallback<void(views::View*)> build_bookmark_sync;
    std::vector<Source> sources;
    std::u16string space_name;
    SkColor space_color = 0;
    bool first_run = true;
    base::RepeatingCallback<bool(std::string_view)> validate_space_name;
    bool assistant_enabled = false;
    base::RepeatingCallback<void(bool)> set_assistant_enabled;
    base::RepeatingCallback<void(views::View*, std::string)> build_assistant_backends;
    // Passwords from a CSV export; reports the line to show under the source.
    base::RepeatingCallback<void(gfx::NativeWindow, base::OnceCallback<void(std::u16string)>)> import_passwords;
    base::RepeatingCallback<void(BrowserImportOptions, base::OnceCallback<void(bool, std::u16string)>)> import_browser;
  };
  struct WelcomeResult {
    std::optional<std::u16string> space_name;
    std::optional<SkColor> space_color;
  };
  void ShowWelcome(WelcomeSetup setup, base::OnceCallback<void(WelcomeResult)> done);
  void ImportFromWelcomeForTesting(ImportBrowser browser);
  views::Widget* welcome_widget_for_testing() const { return welcome_widget_.get(); }
  // Import service stage/counts; wording comes from Rust (or the Views formatter).
  struct ImportStatusReport {
    enum class Stage { kReading, kPreview, kImporting, kSavingBrowsingData, kFinished };
    Stage stage = Stage::kPreview;
    std::u16string browser;
    std::string error;
    size_t profiles = 0, spaces = 0, folders = 0, tabs = 0, skipped = 0;
    bool ok = false;
    size_t added_profiles = 0, added_spaces = 0;
    bool browsing_data = false;
    size_t history = 0, cookies = 0, data_skipped = 0;
    bool data_failed = false;
  };
  void SetImportStatus(const ImportStatusReport& report, bool can_import, bool busy = false, bool applying = false);
  void SetImportStatus(std::u16string message, bool can_import, bool busy = false, bool applying = false);
  void BeginImportPreview(const BrowserImportOptions& options);
  bool import_panel_contains_scene_text(std::string_view text) const;
  bool import_choices_metal_visible() const;
  void SelectImportBrowserForTesting(size_t index);
  void SubmitImportForTesting() { SubmitImport(); }
  bool import_source_metal_visible() const;
  void SetImportOptionCheckedForTesting(size_t option,bool checked);
  views::View* import_panel_for_testing() const{return import_root_;}
  bool import_visible() const;
  BrowserImportOptions import_options() const;
  views::View* import_browser_picker() const { return import_browser_picker_; }
  views::View* import_bookmarks() const { return import_bookmarks_; }
  views::View* import_close() const { return dismiss_import_; }
  bool import_close_metal_visible_for_testing() const;
  views::View* import_history() const { return import_history_; }
  views::View* import_cookies() const { return import_cookies_; }
  views::View* import_profiles() const { return import_profiles_; }
  views::Widget* import_widget() const { return import_widget_.get(); }
  // Profile service outcomes; wording comes from Rust (or the Views table).
  enum class ProfileStatusEvent { kDuplicateName, kCreating, kCreateFailed, kCreated, kCreateNotSaved, kRenamed, kRenameFailed, kDeleting, kDeleted, kDeleteNotSaved, kLoadFailed, kDuplicated };
  // Browsing-data removal outcomes and confirmation copy (Rust in Rust mode).
  enum class ClearDataEvent { kBusy, kNothingSelected, kHistoryForbidden, kClearing, kCleared, kFailed };
  void ReportClearData(ClearDataEvent event, const std::u16string& profile);
  struct ClearDataCopy { bool valid = false; std::u16string title, description, confirm, cancel; };
  ClearDataCopy ClearDataConfirmCopy(const std::u16string& profile, int period,
                                     bool history, bool cookies, bool cache,
                                     bool time_machine = false) const;
  void SetProfileStatus(ProfileStatusEvent event);
  void SetProfileStatus(std::u16string message);
  views::Widget* profiles_widget() const { return profiles_widget_.get(); }
  EditorControl* profile_name_input() const { return profile_name_input_; }
  bool SubmitProfileCreationForTesting() { return SubmitRustProfileAction(0); }
  void StartProfileRenameForTesting(std::string id) { StartProfileRename(std::move(id)); }
  bool SubmitProfileRenameForTesting() { return SubmitRustProfileAction(1); }
  views::View* managed_profile_picker() const { return profile_list_; }
  EditorControl* profile_rename_input() const { return profile_rename_input_; }
  std::optional<size_t> profile_picker_selection(bool managed) const;
  size_t profile_picker_count() const;
  void SetProfilePickerSelectionForTesting(bool managed,size_t index);
  void ActivateProfilePickerSelectionForTesting(bool managed,size_t index);
  bool profile_picker_metal_visible(bool managed) const;
  bool profile_panel_contains_scene_text(std::string_view text) const;
  bool workspace_panel_contains_scene_text(std::string_view text) const;
  views::View* workspace_panel_for_testing() const{return settings_root_;}
  views::View* profile_panel_for_testing() const{return profiles_root_;}
  // An undoable event: "lead" + bold "noun", with its button running `undo`.
  // `action` names the button („Cofnij” when empty).
  void ShowToast(std::u16string lead, std::u16string noun, base::OnceClosure undo, std::u16string action = {},
                 base::TimeDelta duration = base::Seconds(6));
  void HideToast();
  void ShowWebNotification(std::string profile, std::string id, std::u16string origin,
                           std::u16string title, std::u16string body,
                           base::RepeatingClosure click,
                           std::vector<std::pair<std::u16string, base::RepeatingClosure>> actions,
                           base::RepeatingClosure dismiss);
  void SetNotificationsMenuVisible(bool visible);
  void SetMiddleClickClosesTabs(bool enabled) { middle_click_closes_tabs_ = enabled; }
  void RemoveWebNotification(const std::string& profile, const std::string& id);
  // Whether a new notification of `profile` opens a banner in a visible,
  // restored window (the window may still sit behind other apps).
  bool ShowsWebNotificationBanner(const std::string& profile) const;
  // The address pill trembles once (a copied address).
  void TremorAddress();
  // Downloads (design: Downloads). The footer's Downloads icon turns into a ring
  // showing how much of the files in progress has arrived (`fraction` < 0: an
  // unknown size) and how many there are. `newest` names the latest.
  void SetDownloadProgress(int active, double fraction, std::u16string newest);
  // A transfer began: an arrow flies from the pointer (or the page) to the ring.
  // With the sidebar slid away it lands in a pill in the page's lower left
  // corner instead, which stays a moment and opens the list when clicked.
  void DownloadStarted(std::u16string name);
  // A transfer finished: the ring trembles once and shows ✓ for a moment.
  void DownloadFinished();
  // Clear the active profile's transient download UI before changing profiles.
  void ResetDownloadPresentation();
  // The inbox's „Pobierane” (design: Skrzynka): arriving and lately finished files.
  void SetInboxDownloads(std::vector<InboxDownload> downloads);
  bool inbox_visible_for_testing() const { return web_drawer_; }
  // Where the downloads list opens from: the ring or the pill (empty: neither).
  gfx::Rect downloads_anchor_in_screen() const;
  // Design: Monit o zapisanie hasła — the address pill the save offer opens
  // under (empty while the sidebar is away), and its key once the offer folds.
  gfx::Rect password_anchor_in_screen() const;
  void SetPasswordOffer(bool pending, bool folded, std::u16string site, base::RepeatingClosure reopen);
  views::View* password_key_for_testing() const { return password_key_; }
  // Design: Prośba o dostęp — the pill's icon for a pending (or folded) request.
  void SetPermissionOffer(bool pending, bool folded, int kind, std::u16string site, base::RepeatingClosure reopen);
  // The active page's live camera, microphone or screen capture: a red icon in
  // the address row whose click toggles the page's stop card.
  void SetCaptureIndicator(bool active, bool camera, bool microphone, bool screen,
                           std::u16string site, base::RepeatingClosure open);
  // Design W1/W2: the page's permissions and data under its address pill.
  struct SiteHandlers {
    SiteHandlers();
    SiteHandlers(SiteHandlers&&);
    SiteHandlers& operator=(SiteHandlers&&);
    ~SiteHandlers();
    base::RepeatingCallback<bool(std::string, int)> set_permission;
    base::RepeatingClosure reset_permissions;
    base::RepeatingCallback<SiteSummary(bool)> read;
    base::RepeatingCallback<void(base::RepeatingCallback<void(const SiteDataFacts&)>)> measure;
    base::RepeatingCallback<void(SiteClearChoice)> clear;
    base::RepeatingCallback<void(SiteCookie)> delete_cookie;
    std::u16string profile_name;
    // The site whose data clear_storage removes, with all its subdomains.
    std::u16string data_domain;
    base::RepeatingCallback<void(base::OnceCallback<void(bool)>)> clear_storage;
  };
  void ToggleSitePanel();
  void ShowSitePanel(SiteSummary summary, SiteHandlers handlers, bool full = false);
  void CloseSitePanel();
  // The panel's data page (design C), or back to its permissions.
  void ShowSiteData(bool data);
  void ClearSiteNow();
  views::Widget* site_panel_for_testing() const { return site_panel_.get(); }
  int site_page_for_testing() const { return site_page_; }
  size_t site_rows_for_testing() const { return site_rows_.size(); }
  // `choice` as the row's menu gives it: 1 allow, 2 block, 3 ask, 10 forget the site.
  void SetSitePermissionForTesting(size_t row, int choice);
  views::View* permission_chip_for_testing() const { return permission_chip_; }
  views::View* capture_chip_for_testing() const { return capture_chip_; }
  views::Widget* download_cue_widget_for_testing() const { return download_cue_widget_.get(); }
  bool download_cue_is_pill_for_testing() const;
  void UndoToast();
  views::Widget* toast_widget() const { return toast_widget_.get(); }
  std::u16string toast_text_for_testing() const;
  views::View* toast_undo_for_testing() const;
  bool appearance_metal_visible(bool emoji) const;
  bool form_actions_contains_scene_text(bool profiles,std::string_view text) const;
  size_t form_action_canvases_visible_for_testing(bool profiles) const;
  bool appearance_contains_scene_text(std::string_view text) const;
  gfx::Rect appearance_scene_bounds_for_testing(bool emoji) const;
  views::Widget* settings_widget() const { return settings_widget_.get(); }
  PanelViewport* workspace_viewport_for_testing() const{return settings_scroll_;}
  PanelViewport* import_viewport_for_testing() const{return import_scroll_;}
  bool pinned() const { return pinned_; }
  void SetWorkspaceColor(std::string_view id, SkColor color);
  SkColor workspace_color(std::string_view id) const;
  // One emoji grapheme shown instead of the workspace dot; empty clears it.
  void SetWorkspaceEmoji(std::string_view id, std::u16string emoji);
  std::u16string workspace_emoji(std::string_view id) const;
  std::pair<SkColor, std::u16string> WorkspaceDraftAppearance() const;
  EditorControl* emoji_input() const { return emoji_input_; }
  bool appearance_ready() const { return appearance_ready_; }
  bool appearance_saved() const { return pending_writes_ == 0 && !search_save_timer_.IsRunning(); }
  bool browsing_data_busy_for_testing() const { return browsing_data_busy_; }
  views::Widget* address_widget() const { return address_widget_.get(); }
  views::Widget* scrim_widget_for_testing() const { return scrim_widget_.get(); }
  views::View* tab_button(size_t index) const;
  views::View* pin_button(std::string_view id) const;
  bool row_has_favicon_for_testing(views::View* row) const;
  views::View* row_audio_button_for_testing(views::View* row) const;
  std::u16string row_monogram_for_testing(views::View* row) const;
  bool sidebar_heading_visible_for_testing() const;
  uint64_t sidebar_node_id_for_testing(views::View* row) const;
  // Rust split pair node: {id, parent id, visible}; zeros without a Rust graph.
  std::array<uint64_t, 3> sidebar_pair_for_testing() const;
  // The widget that hosts the sidebar now: its own panel window, or on
  // Windows the floating sidebar's child widget inside the main window.
  views::Widget* sidebar_widget() const { return sidebar_widget_.get(); }
  EditorControl* workspace_input() const { return workspace_input_; }
  EditorControl* new_profile_input() const { return new_profile_input_; }
  views::View* workspace_profile_row(size_t index) const { return index < workspace_profile_rows_.size() ? workspace_profile_rows_[index].get() : nullptr; }
  size_t workspace_profile_row_count() const { return workspace_profile_rows_.size(); }
  bool workspace_saved_visible() const;
  void SaveWorkspaceForTesting(){SubmitWorkspace(false);}
  void StartWorkspaceCreationForTesting(){if(!creating_workspace_)ToggleWorkspaceCreation();}
  bool creating_workspace_for_testing() const{return creating_workspace_;}
  views::View* new_profile_import_for_testing() const{return new_profile_import_;}
  views::View* workspace_button(std::string_view id) const;
  size_t pinned_list_build_count() const { return pinned_list_build_count_; }
  // The active workspace's pinned list ends with the line before its tabs.
  bool pinned_divider_last_for_testing() const;
  size_t sidebar_context_visit_count() const { return sidebar_context_visit_count_; }
  size_t pin_visibility_update_count() const { return pin_visibility_update_count_; }
  views::View* tab_scroll_view() const { return tab_scroll_?tab_scroll_->view():nullptr; }
  PanelViewport* tab_viewport() const { return tab_scroll_; }
  void BuildWorkspaceMenu(std::string id);
  void BuildFolderMenu(std::string parent = {});
  void BuildTabMenu(std::optional<size_t> tab,std::string pin = {});
  ui::SimpleMenuModel* page_context_menu_for_testing() const { return link_menu_.get(); }
  ui::SimpleMenuModel* tab_context_menu_for_testing() const {return workspace_menu_.get();}
  void RequestNewFolder(std::string workspace, std::string parent = {});
  void RequestLiveFolder(std::string workspace, std::string folder, LiveFolderProvider provider);
  void ConfigureWorkspaceLiveFolder(std::string workspace, LiveFolderProvider provider);
  void RequestRenameFolder(std::string workspace, std::string folder);
  void RequestEditPinnedUrl(std::string workspace, std::string pin);
  EditorControl* sidebar_rename_editor_for_testing() const {
    return sidebar_rename_editor_;
  }
  views::Widget* pin_url_dialog() const { return pin_url_dialog_.get(); }
  EditorControl* pin_url_editor_for_testing() const { return pin_url_editor_; }
  void RequestDeleteFolder(std::string workspace, std::string folder);
  void ShowFolderSaveError();
  views::View* folder_form_for_testing() const;
  EditorControl* folder_editor_for_testing() const;
  bool folder_form_metal_visible() const;
  bool folder_form_contains_scene_text(std::string_view text) const;
  std::u16string folder_form_error_for_testing() const;
  views::View* folder_notice_for_testing() const;
  bool folder_notice_metal_visible() const;
  bool folder_notice_contains_scene_text(std::string_view text) const;
  std::u16string folder_notice_error_for_testing() const;
  size_t folder_notice_line_count_for_testing() const;
  void WarmWorkspaceSidebars(std::map<std::string, std::vector<PinnedItem>> pins);
  bool sidebars_warmed() const { return sidebar_warm_queue_.empty() && !sidebar_warm_timer_.IsRunning(); }
  void OnScrollEvent(ui::ScrollEvent* event) override;
  void OnMouseEvent(ui::MouseEvent* event) override;
  views::Widget* folder_dialog() const { return folder_dialog_.get(); }
  views::View* sidebar_view() const { return sidebar_root_; }
  views::View* tab_list_view() const { return tab_list_; }
  ui::SimpleMenuModel* workspace_menu() const { return workspace_menu_.get(); }
  bool workspace_context_menu_running_for_testing() const;
  void CancelContextMenuForTesting();
  bool add_menu_running_for_testing() const;
  views::View* profile_picker() const { return profile_picker_; }
  views::View* color_presets() const { return color_presets_; }
  views::View* color_wheel_for_testing(size_t index) const { return color_wheel_[index]; }
  EditorControl* address_input() const { return address_; }
  // Application key policy; the platform input method owns composing keys.
  bool HandleAddressKey(const ui::KeyEvent& event);
  views::View* navigation_button_for_testing(PageCommand command) const {
    return nav_buttons_[static_cast<size_t>(command)];
  }
  bool HandlePreferenceEditorKey(EditorControl* sender,const ui::KeyEvent& event);
  bool HandleToolsEditorKey(EditorControl* sender,const ui::KeyEvent& event);

 private:
  using Suggestion = PaletteResult;

  void CreatePanelWidget(std::unique_ptr<views::View> contents,
                         std::unique_ptr<views::WidgetDelegate>& delegate,
                         std::unique_ptr<views::Widget>& panel,
                         std::u16string title,
                         bool activatable = true);
  void CreateTimeMachinePanel();
  void CreateTabSwitcherPanel();
  void FinishTabSwitcher(std::optional<uint64_t> id);
  void CreateToolsPanel();
  void PositionPanels();
  // A window move keeps every panel's offset from the shell, so dragging only
  // translates the panel windows; the full layout runs once the move settles.
  void MovePanelsBy(const gfx::Vector2d& delta);
  void PositionPreferencesTab();
  void SyncPreferencesTab();
  void EnsurePreferencesTab();
  void ApplySidebarWidth(int width,bool done);
  void FitInitialSidebarWidth();
  void HideMetalSidebarGrip();
  // Views-painted sidebar (not macOS): paints rows that scrolled near the viewport.
  void RepaintCulledSidebarRows();
  void ScheduleMetalSplit();
  void UpdateMetalSplit();
  void ScheduleMetalHeader();
  void UpdateMetalHeader();
  void ScheduleMetalPalette();
  void UpdateMetalPalette();
  void UpdateMetalPaletteChrome();
  void SetPaletteErrorText(std::u16string text);
  std::array<std::unique_ptr<SidebarMetal>,4> metal_palette_chrome_;
  std::array<raw_ptr<views::View>,4> palette_chrome_views_={};
  std::unique_ptr<SidebarMetal> metal_palette_;
  bool metal_palette_pending_=false;
  void SyncSceneRowInput();
  void WatchSceneRowInput(views::View* row,base::RepeatingClosure sync);
  std::map<views::View*,base::RepeatingClosure> scene_row_input_;
  void ScheduleMetalSidebar();
  void UpdateMetalSidebar();
  std::array<std::unique_ptr<SidebarMetal>,2*kMaxSplitPanes-1> metal_split_;
  bool metal_split_pending_=false;
  std::unique_ptr<SidebarMetal> metal_sidebar_grip_;
  std::unique_ptr<SidebarMetal> metal_header_;
  bool metal_header_pending_=false;
  raw_ptr<views::View> header_view_=nullptr;
  raw_ptr<views::View> header_sidebar_button_=nullptr;
  std::unique_ptr<SidebarMetal> metal_sidebar_;
  bool metal_sidebar_pending_ = false;
  int ToolsPage() const;
  bool ToolsRecording() const;
  // status is sidebar::ToolsStatus; Rust owns the copy when the tools form exists.
  std::u16string ToolsStatusText(int status) const;
  void ResetToolsForm();
  void RefreshTools();
  void BuildRustToolsForm();
  // Keyboard shortcuts window (tools page 1): a Keyboard tab with one row per
  // action, whose chord records in place, and a Mouse gestures tab.
  struct ShortcutConflict { std::string id; std::vector<std::pair<std::string, ui::Accelerator>> chords; std::string other; };
  void BuildShortcutsPage();
  void BuildShortcutRows();
  void BuildGesturesTab();
  // Runs `change` after the event that asked for it, then rebuilds the page.
  void PostShortcutsChange(base::OnceClosure change);
  void RecordShortcutKey(const std::string& id, const ui::KeyEvent& event);
  void SetShortcutsSearch(std::u16string query);
  std::vector<std::string> ShortcutRowIds(const std::string& id) const;
  bool ShortcutModified(const std::string& id) const;
  std::u16string ShortcutRowTitle(const std::string& id) const;
  raw_ptr<EditorControl> shortcut_search_ = nullptr;
  raw_ptr<views::View> shortcut_list_ = nullptr;
  raw_ptr<views::View> tools_tabs_ = nullptr;
  raw_ptr<views::View> tools_toolbar_ = nullptr;
  raw_ptr<views::View> tools_footer_ = nullptr;
  raw_ptr<views::View> tools_footer_action_ = nullptr;
  std::map<std::string, raw_ptr<views::View>> shortcut_keycaps_, shortcut_chips_, gesture_pickers_;
  std::vector<std::string> gesture_commands_;
  bool tools_gestures_ = false;
  bool tools_return_to_settings_ = false;
  bool shortcut_key_search_ = false;
  std::string shortcut_filter_ = "all";
  std::u16string shortcut_query_;
  std::string shortcut_recording_;
  // The row (or "@search") that takes focus after the page rebuilds.
  std::string shortcut_focus_;
  std::u16string shortcut_error_;
  std::optional<ShortcutConflict> shortcut_conflict_;
  std::string gesture_hit_;
  bool gesture_tried_ = false;
  void BuildRustPreferenceRows(const sidebar::PreferenceCatalogue& catalogue);
  void RefreshToolsViewport();
  void RefreshKeyRegistrations();
  bool UpdateSearchProvider(SearchProvider provider, std::string previous);
  void SaveTools();
  void ToolsAction(int action,std::optional<std::string> choice_key=std::nullopt);
  BrowserTools tools_;
  bool tools_ready_ = false;
  bool command_usage_dirty_ = false;
  std::vector<std::pair<std::pair<std::string, std::string>, base::Time>> pending_command_uses_;
  bool keys_dirty_ = false, gestures_dirty_ = false, engines_dirty_ = false;
  raw_ptr<ui::AcceleratorTarget> accelerator_target_ = nullptr;
  raw_ptr<views::View> tools_root_ = nullptr;
  raw_ptr<views::View> tools_body_ = nullptr;
  raw_ptr<views::View> tools_close_ = nullptr;
  raw_ptr<views::View> tools_title_ = nullptr;
  raw_ptr<views::View> tools_status_ = nullptr;
  raw_ptr<EditorControl> shortcut_chord_ = nullptr;
  raw_ptr<views::View> tools_picker_ = nullptr;
  raw_ptr<PanelViewport> tools_scroll_ = nullptr;
  bool browsing_data_busy_ = false;
  uint64_t tools_generation_ = 0;
  void PostToolsAction(int action);
  void RefreshToolsChoiceFields();
  void SetShortcutRecording(bool recording);
  std::unique_ptr<views::WidgetDelegate> tools_delegate_;
  std::unique_ptr<views::WidgetDelegate> zoom_feedback_delegate_;
  std::unique_ptr<views::Widget> zoom_feedback_widget_;
  raw_ptr<views::Label> zoom_feedback_label_ = nullptr;
  base::OneShotTimer zoom_feedback_timer_;
  std::unique_ptr<views::WidgetDelegate> toast_delegate_;
  std::unique_ptr<views::Widget> toast_widget_;
  std::unique_ptr<views::WidgetDelegate> scrim_delegate_;
  std::unique_ptr<views::Widget> scrim_widget_;
  raw_ptr<views::View> install_extension_button_ = nullptr;
  raw_ptr<views::View> toast_ = nullptr;  // ToastView
  base::OnceClosure toast_undo_;
  base::OneShotTimer toast_timer_;
  base::TimeDelta toast_duration_ = base::Seconds(6);
  // The toast on screen speaks for the updater (it gives way to the sidebar card).
  bool update_toast_ = false;
  base::RepeatingTimer toast_tremor_timer_;
  int toast_tremor_step_ = 0;
  std::unique_ptr<views::Widget> tools_widget_;
  void RequestFolderName(std::string workspace, std::string parent, std::string renamed);
  // `refresh_controls` false only repaints: a new workspace color must not rebind
  // or cancel the general settings controls.
  void ApplyTheme(bool refresh_controls = true);
  void RefreshGeneralControls();
  void BuildSpellingPreferences(views::View* parent);
  void RefreshSpellingPreferences();
  void RefreshSpellingPreview();
  raw_ptr<views::View> spelling_rows_ = nullptr;
  raw_ptr<views::View> spelling_library_ = nullptr;
  raw_ptr<views::View> spelling_results_ = nullptr;
  raw_ptr<views::View> spelling_feedback_ = nullptr;
  raw_ptr<views::Textfield> spelling_preview_ = nullptr;
  raw_ptr<views::Label> spelling_preview_mode_ = nullptr;
  bool spelling_preview_initialized_ = false;
  raw_ptr<views::View> spelling_add_ = nullptr;
  raw_ptr<EditorControl> spelling_search_ = nullptr;
  std::string spelling_profile_;
  std::u16string removed_dictionary_;
  std::u16string removed_dictionary_name_;
  bool removed_dictionary_was_selected_ = false;
  void RefreshPreferenceViewport();
  void RefreshFormViewports();
  void FilterPreferences();
  void SelectPreferenceCategory(size_t category);
  void WritePreference(std::string key, int value);
  void SaveTextPreference(std::string key);
  void PreferenceTextEdited(const std::string& key);
  void PreferenceTextSaved(const std::string& key, bool ok);
  bool SyncPreferenceText(const std::string& key, bool present, bool editable, bool composing, bool profile_changed);
  void ResetPreferenceRuleLimit();
  void MorePreferenceRules();
  size_t PreferenceRuleLimit() const;
  void PostRemoveSiteRule(SitePreferenceRule rule,std::string profile_id);
  void RefreshSitePreferences(bool reload = true);
  void BuildAssistantPreferences();
  void BuildAssistantBackendCards(views::View* list, const base::DictValue& data,
                                  std::string_view only_provider = {});
  void ShowAssistantBackendInput(views::Widget* owner, std::string provider, std::u16string value);
  void BuildAdBlockingPreferences();
  void BuildUserAgentPreferences();
  void SaveSitePreference();
  void SaveGeneralPatch(std::optional<ThemeMode> theme, std::optional<SearchEngine> search, std::optional<bool> animations, std::optional<bool> workspace_names = std::nullopt, std::optional<bool> folders_collapsed = std::nullopt, std::optional<std::pair<bool, int>> time_machine = std::nullopt, std::optional<std::pair<bool, bool>> updates = std::nullopt, std::optional<bool> online_search_suggestions = std::nullopt);
  void OnNativeThemeUpdated(ui::NativeTheme* observed_theme) override;
  void RebuildTabs(std::string_view previous, bool catalogue_changed);
  void StopWorkspaceAnimation();
  std::vector<sidebar::Item> CaptureWorkspaceScene(std::string_view id,gfx::Size size,int offset,bool source);
  void ConfigureSidebarContextMenus(views::View* root);
  struct TabListCache {
    std::shared_ptr<SidebarNodeGraphState> node_graph;
    raw_ptr<views::View> root = nullptr;
    raw_ptr<views::View> pins_root = nullptr;
    raw_ptr<views::View> tabs_root = nullptr;
    std::vector<PinnedItem> pins;
    std::vector<ShellTab> tabs;
    SidebarTabPlan tab_plan;
    std::vector<size_t> split_tabs;
    bool split = false;
    std::map<std::string, raw_ptr<views::View>> pin_buttons;
    std::map<size_t, raw_ptr<views::View>> tab_buttons;
    raw_ptr<views::View> pin_pair = nullptr;  // A split placed among the pins.
    raw_ptr<views::View> root_pair = nullptr;  // A split placed among the tabs.
    uint64_t pair_id = 0;  // Rust sidebar.pair node the native pair adapter projects.
    std::string active_pin;
  };
  struct PinProjection;
  bool PatchPinnedItems(TabListCache& cache, const sidebar::SidebarPinTree& previous);
  void ReconcileSidebarNodes(TabListCache& cache, std::string_view workspace, const std::vector<PinnedItem>& pins, const std::vector<ShellTab>& tabs,
                             const std::vector<size_t>& split_tabs = {}, bool split = false);
  void ApplyPinnedFoldersCollapsed(bool collapsed);
  void PositionToast();
  void ToggleWebNotifications();
  void RenderWebNotifications();
  void HideWebNotifications();
  void PositionWebNotifications();
  struct WebNotification {
    std::string profile;
    std::string id;
    std::u16string origin;
    std::u16string title;
    std::u16string body;
    base::RepeatingClosure click;
    std::vector<std::pair<std::u16string, base::RepeatingClosure>> actions;
    base::RepeatingClosure dismiss;
    base::Time received;
    bool unread = true;
  };
  void UpdateNotificationBadge();
  void OpenWebNotification(const std::string& id);
  // One notification (`id`) or all of the profile's.
  void MarkWebNotificationsRead(std::optional<std::string> id);
  void DismissWebNotifications(std::optional<std::string> id);
  bool notifications_menu_visible_ = true;
  bool middle_click_closes_tabs_ = true;
  raw_ptr<views::View> notifications_button_ = nullptr;
  raw_ptr<views::View> notification_slot_ = nullptr;
  void CloseSidebarTabByMiddleClick(std::string workspace,
                                    std::array<uint64_t, 2> identity,
                                    std::string pin);
  std::vector<WebNotification> web_notifications_;
  std::optional<std::string> web_banner_;
  bool web_drawer_ = false;
  // The footer shows one inbox button: the bell while nothing arrives and
  // notifications are on, else the Downloads ring.
  void UpdateInboxButton();
  bool InboxBellAllowed() const;
  void RunInboxDownloadAction(std::string guid, InboxDownloadAction action);
  void OpenAllDownloads();
  std::vector<InboxDownload> inbox_downloads_;
  std::map<std::string, raw_ptr<views::View>> inbox_rows_;  // By guid, while the inbox is open.
  raw_ptr<views::View> web_notification_contents_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> web_notification_delegate_;
  std::unique_ptr<views::Widget> web_notification_widget_;
  base::OneShotTimer web_notification_timer_;
  void PositionFind();
  void PositionPrint();
  void TremorToast();
  void SetPaletteLoading(bool loading);
  void ShowWorkspaceRemovedToast(std::string id, std::u16string name);
  std::optional<std::pair<std::string, std::u16string>> pending_removal_;  // Waiting on a page's unload answer.
  void RefreshFolderPeek(std::string workspace, const std::string& folder, views::View* group, bool collapsed);
  void AppendPinnedItems(views::View* root, const std::vector<PinnedItem>& pins,
                         TabListCache& cache, const std::string& workspace,
                         std::map<std::string,std::unique_ptr<views::View>>* retained=nullptr,
                         std::map<uint64_t,std::unique_ptr<views::View>>* retained_groups=nullptr,
                         std::map<std::string,std::unique_ptr<views::View>>* retained_holders=nullptr,
                         PinProjection* projection=nullptr);
  void ReconcileChromeNodes();
  void RebuildWorkspaceDots();
  void ShowContextMenuForViewImpl(views::View*, const gfx::Point&, ui::mojom::MenuSourceType) override;
  bool IsCommandIdChecked(int command_id) const override;
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;
  bool GetAcceleratorForCommandId(int command_id, ui::Accelerator* accelerator) const override;
  void RenameSelectedProfile();
  sidebar::WorkspaceMenuState RustWorkspaceMenuState() const;
  sidebar::FolderMenuState RustFolderMenuState() const;
  bool ShowRustFolderNotice(std::string workspace,std::string folder,std::string title,bool error_only);
  void QueueSplit(std::optional<size_t> tab, std::string pin, std::optional<size_t> slot = std::nullopt);
  std::optional<size_t> SplitDropSlot(gfx::Point point) const;
  // `others`: panes besides the dropped one (default: the shown split).
  void ShowSplitDrop(std::optional<size_t> slot, std::u16string title, std::optional<size_t> others = std::nullopt);
  // A split pane's bar dragged: within the page it moves, onto the sidebar it leaves.
  void HandlePaneDrag(size_t pane, std::optional<gfx::Point> point, bool drop);
  void CreateSplitDrop();
  struct ResolvedRowTarget { bool valid; std::optional<size_t> tab; std::string pin; };
  std::u16string SidebarRenameTitle(const ResolvedRowTarget& target) const;
  bool SidebarHasCustomTitle(const ResolvedRowTarget& target) const;
  void BeginSidebarRename(std::string workspace,
                          std::array<uint64_t, 2> identity, std::string pin);
  void FinishSidebarRename(bool save);
  void PositionSidebarRename();
  void ConfigureSidebarTabActions(views::View* row, const std::string& pin,
                                  bool favorite);
  ResolvedRowTarget ResolveSidebarTarget(std::string_view workspace,std::array<uint64_t,2> identity,std::string_view pin) const;
  void HandleSidebarDrop(std::string workspace,std::array<uint64_t,2> identity,std::string pin,gfx::Point point);
  // Where a row dragged within the sidebar would land, in screen coordinates.
  struct SidebarReorder {
    gfx::Rect indicator;
    bool into_folder = false;
    bool profile_slot = false;
    std::optional<size_t> profile_index;
    bool pinned = false;
    std::string parent, before_pin;  // Pinned target: folder and next sibling ("" appends).
    size_t before_tab = 0;           // Tab target: host tab index (or count to append).
  };
  std::optional<SidebarReorder> SidebarReorderAt(gfx::Point screen_point,
                                               bool allow_profile = true) const;
  std::optional<SidebarReorder> FolderReorderAt(gfx::Point point, const std::string& folder) const;
  void DropPinnedFolder(std::string workspace, std::string folder, gfx::Point point);
  void SetSidebarReorder(std::optional<SidebarReorder> reorder);
  views::View* ProfileFavoritesView() const;
  void SetProfileDropSlotVisible(bool visible);
  void StepProfileDropPreview();
  void UpdateSidebarDragOverlay();
  sidebar::Item ProfileDropPreview(gfx::RectF bounds, gfx::RectF clip) const;
  // Live drag feedback for `row`, grabbed at `grab` (row-local); nullopt ends the drag.
  void HandleSidebarDrag(views::View* row, gfx::Point grab, std::optional<gfx::Point> screen_point);
  std::optional<SidebarReorder> sidebar_reorder_;
  views::ViewTracker profile_drop_slot_;
  views::ViewTracker profile_drop_grid_;
  views::ViewTracker empty_profile_drop_slot_;
  base::TimeTicks profile_drop_preview_start_;
  base::RepeatingTimer profile_drop_preview_timer_;
  // The dragged row follows the pointer as a lifted copy; the original dims.
  views::ViewTracker drag_row_;
  gfx::Point drag_grab_;
  std::optional<gfx::Point> drag_point_;
  // Compositor raster: the native rows paint themselves, so an overlay above
  // the sidebar draws the lifted copy, the faded slot and the drop target.
  raw_ptr<views::View> drag_overlay_ = nullptr;
  void PaintSidebarDrag(gfx::Canvas* canvas, views::View* overlay);
 public:
  const views::View* sidebar_drag_row_for_testing() const { return drag_row_.view(); }
  bool sidebar_drop_target_for_testing() const { return sidebar_reorder_.has_value(); }
  views::View* sidebar_drag_overlay_for_testing() const { return drag_overlay_; }
  const views::View* profile_drop_slot_for_testing() const { return profile_drop_slot_.view(); }
  bool DragTabToProfileForTesting(size_t tab);
 private:
  void OpenPalette(bool commands);
  void QueueTabCommand(int command);
  bool RustTabCommandEnabled(int command) const;
  // Menu for context_tab_/context_pin_, at a screen point.
  void ShowTabMenu(gfx::Point point, ui::mojom::MenuSourceType source_type);
  std::string ContextPinId() const;
  std::unique_ptr<views::DialogDelegate> pin_url_dialog_delegate_;
  std::unique_ptr<views::Widget> pin_url_dialog_;
  raw_ptr<EditorControl> pin_url_editor_ = nullptr;
  std::optional<size_t> context_tab_;
  std::array<uint64_t,2> context_tab_identity_{};
  std::string context_pin_;
  void BindFormCommand(views::View* view,sidebar::FormCommand command,std::string key={});
  void BindAppearancePreset(views::View* view,bool emoji,size_t index);
  void BindPreferenceCategory(views::View* view,size_t category);
  void DispatchFormCommand(views::View* source,const sidebar::FormCommandBinding& command);
  void SubmitWorkspace(bool add);
  void ImportSelectionChanged();
  void RefreshRustImportControls();
  void DispatchImportPreview(uint64_t epoch);
  void SubmitImport();
  base::OneShotTimer import_preview_timer_;
  void ConfirmRemoveWorkspace(std::string id);
  bool creating_workspace_ = false;
  raw_ptr<views::View> workspace_appearance_ = nullptr;
  raw_ptr<views::View> workspace_more_ = nullptr;
  void RefreshWorkspaceSettings();
  void ToggleWorkspaceCreation();
  // The space whose color and icon the panel edits: the draft while creating one.
  std::string EditedWorkspaceId() const;
  void RebuildWorkspaceProfileRows();
  void PickWorkspaceProfile(std::string profile_id);
  // The copy action of a profile row in the space settings.
  void DuplicateWorkspaceProfile(std::string profile_id);
  void SaveWorkspaceName();
  void RefreshWorkspaceDanger();
  void RefreshRustWorkspacePresentation();
  void ShowWorkspaceAppearanceError(unsigned kind);
  std::unique_ptr<WorkspaceFormState> workspace_form_;
  std::unique_ptr<PreferencesFormState> preferences_form_;
  std::unique_ptr<ToolsFormState> tools_form_;
  std::unique_ptr<PreferenceChromeState> preferences_chrome_;
  std::unique_ptr<PreferenceChromeState> tools_chrome_;
  void ScheduleToolsChrome();
  bool ToolsChromeVisible() const;
  views::View* AddToolsCopy(views::View* parent,std::u16string text,SkColor tone,int delta,int weight,bool multiline);
  void SchedulePreferenceChrome();
  bool PreferenceChromeVisible() const;
  views::View* AddPreferenceCopy(views::View* parent,std::u16string text,SkColor tone,int delta,int weight,bool multiline);
  void BuildSearchEngines(views::View* parent);
  void RefreshSearchEngines();
  void RefreshSearchProbe();
  void EditSearchEngine(std::optional<std::string> keyword);
  void SyncSearchEngineDraft();
  std::string DefaultSearchKeyword() const;
  void SetPreferenceCopyTone(views::View* view,SkColor tone);
  void RefreshProfileControls();
  sidebar::ProfileControls CurrentProfileControls();
  void RebuildProfileRows();
  void ReviewProfileCopy(std::string id);
  void LayoutProfileStrips();
  void SelectManagedProfile(std::string profile_id);
  void StartProfileRename(std::string profile_id);
  // The copy is added at once; its data follows at the next start.
  void DuplicateManagedProfile(std::string profile_id);
  void RequestProfileDelete(std::string profile_id);
  void ReviewProfileWorkspaces(std::string profile_id);
  void CancelProfileRow();
  bool HandleProfileEditorKey(bool rename,const ui::KeyEvent& event);
  void OpenEmojiPicker();
  bool SubmitRustProfileAction(unsigned action);
  void SubmitProfile();
  void DeleteSelectedProfile();
  void RebuildSuggestions();
  std::u16string AddressQuery() const;
  bool HasInlineCompletion() const;
  void ShowInlineCompletion(std::u16string suffix, GURL url);
  void UpdateInlineCompletion(bool allow_online = false);
  void RequestSearch();
  void ResetOnlineSuggestions();
  std::string OnlineSuggestionQuery(SearchProvider* provider = nullptr) const;
  void FetchOnlineSuggestions(std::string query);
  void OnOnlineSuggestions(std::string query, std::optional<std::string> body);
  void AddressEdited();
  void ApplyAppearance(bool refresh_theme = true);
  SkColor WorkspaceSidebarBackground(SkColor base, SkColor card, SkColor accent) const;
  void SetWorkspaceSidebarBackground(SkColor color);
#if BUILDFLAG(IS_WIN)
  void UpdateWindowsSidebarMaterial();
  // The unpinned sidebar lives in a child widget of the main window, so the
  // compositor blurs the page behind it and the blur slides with it. The
  // pinned one keeps its own window and the system's Acrylic.
  void CreateFloatingSidebarWidget();
  views::Widget* PreferredSidebarHost() const;
  // Moves the sidebar to PreferredSidebarHost(); a visible sidebar stays
  // visible, without a slide.
  void UpdateSidebarHost();
  bool sidebar_in_window() const;
  void SetSidebarBounds(const gfx::Rect& screen_bounds);
  void StackSidebar();
#endif
#if BUILDFLAG(IS_WIN)
  bool sidebar_translucent_ = false;
  // Click/shortcut space switches slide through DirectComposition, so DWM
  // keeps the display's frame rate however busy the UI thread is.
  bool StartDCompWorkspaceSwitch(double offset, int duration_ms);
  // Commits the overlay prepared by StartDCompWorkspaceSwitch().
  void ShowDCompWorkspaceSwitch(size_t generation);
  void FinishDCompWorkspaceSwitch(size_t generation);
  void WarmDCompSlide();
  bool dcomp_slide_pending_ = false;
  bool dcomp_list_hidden_ = false;
  std::unique_ptr<DCompSlide> dcomp_slide_;
  uintptr_t dcomp_slide_window_ = 0;  // The overlay's HWND.
  // The next overlay, waiting for the frame that hides the list.
  struct DCompSwitch {
    gfx::Rect frame;
    SkBitmap backdrop;
    SkBitmap content;
    float from_x = 0;
    base::TimeDelta duration;
  };
  std::optional<DCompSwitch> dcomp_next_switch_;
  bool dcomp_slide_unavailable_ = false;
  base::OneShotTimer dcomp_slide_timer_;
#endif
  bool HandleAppearanceEditorKey(bool emoji,const ui::KeyEvent& event);
  void RefreshWorkspaceHeading();
  void RestorePageFocus(std::optional<size_t> pane = std::nullopt);
  void RunSuggestion(size_t index);
  void ShowAddressError();
  void OnWidgetBoundsChanged(views::Widget*, const gfx::Rect&) override;
  void OnWidgetActivationChanged(views::Widget*, bool active) override;
  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override;

  base::FilePath settings_path_;
  Callbacks callbacks_;
  scoped_refptr<base::SequencedTaskRunner> io_runner_;
  raw_ptr<views::Widget> widget_ = nullptr;
  raw_ptr<views::View> root_ = nullptr;
  GURL developer_url_;
  bool developer_allowed_ = true, developer_compare_ = true;
  bool developer_dirty_ = false;
  raw_ptr<views::View> developer_button_ = nullptr;
  base::RepeatingClosure inspect_element_;
  std::unique_ptr<ui::SimpleMenuModel> developer_menu_;
  std::unique_ptr<views::MenuRunner> developer_menu_runner_;
  raw_ptr<views::View> content_host_ = nullptr;
  raw_ptr<views::View> edge_ = nullptr;
  raw_ptr<views::View> general_root_ = nullptr;
  raw_ptr<PanelViewport> general_scroll_ = nullptr;
  raw_ptr<views::View> theme_picker_ = nullptr;
  // The page title: the category's name, or "Preferencje" while searching.
  raw_ptr<views::View> preferences_title_ = nullptr;
  // Privacy tiles' icons by preference key; lit while the switch is on.
  std::map<std::string, raw_ptr<views::View>> preference_tile_icons_;
  // Preferences › Search: the probe field, the engine tiles and the editor
  // of the selected engine (design: Search).
  raw_ptr<EditorControl> search_probe_ = nullptr;
  raw_ptr<views::View> search_probe_line_ = nullptr;
  raw_ptr<views::View> search_engines_grid_ = nullptr;
  raw_ptr<views::View> search_engine_editor_ = nullptr;
  raw_ptr<EditorControl> search_edit_name_ = nullptr;
  raw_ptr<EditorControl> search_edit_keyword_ = nullptr;
  raw_ptr<EditorControl> search_edit_url_ = nullptr;
  raw_ptr<views::View> search_edit_problem_ = nullptr;
  raw_ptr<views::View> search_edit_make_default_ = nullptr;
  raw_ptr<views::View> search_edit_default_ = nullptr;
  raw_ptr<views::View> search_edit_remove_ = nullptr;
  // The keyword of the engine in the editor; empty while a new one is unsaved.
  std::optional<std::string> search_editing_;
  raw_ptr<views::View> sidebar_check_ = nullptr;
  raw_ptr<views::View> workspace_names_check_ = nullptr;
  raw_ptr<views::View> folders_collapsed_check_ = nullptr;
  raw_ptr<views::View> language_picker_ = nullptr;
  raw_ptr<views::View> animations_check_ = nullptr;
  raw_ptr<EditorControl> preferences_search_ = nullptr;
  raw_ptr<views::View> preferences_profile_ = nullptr;
  raw_ptr<views::View> download_directory_label_ = nullptr;
  raw_ptr<views::View> download_directory_button_ = nullptr;
  raw_ptr<views::View> preferences_empty_ = nullptr;
  raw_ptr<views::View> preferences_body_ = nullptr;
  raw_ptr<views::View> preferences_navigation_ = nullptr;
  raw_ptr<views::View> theme_preview_row_ = nullptr;
  std::vector<std::pair<raw_ptr<views::View>, raw_ptr<views::View>>> theme_previews_;
  raw_ptr<views::View> preferences_close_ = nullptr;
  raw_ptr<views::View> preferences_category_picker_ = nullptr;
  struct PreferenceRow {
    raw_ptr<views::View> view;
    std::u16string keywords;
  };
  struct PreferenceSection {
    raw_ptr<views::View> view;
    raw_ptr<views::View> navigation;
    std::vector<PreferenceRow> rows;
    raw_ptr<views::View> title = nullptr;
    std::u16string name;
  };
  std::vector<PreferenceSection> preference_sections_;
  // Rows that share one card (Asystent AI: permissions, safeguards); a card is
  // hidden when search hides all of its rows.
  struct PreferenceGroup { raw_ptr<views::View> card; std::vector<raw_ptr<views::View>> rows; };
  std::vector<PreferenceGroup> preference_groups_;
  std::map<std::string, raw_ptr<views::View>> preference_toggles_;
  std::map<std::string, raw_ptr<views::View>> extension_remove_buttons_;
  std::map<std::string, raw_ptr<views::View>> extension_options_buttons_;
  std::map<std::string, raw_ptr<views::View>> extension_pin_buttons_;
  std::map<std::string, raw_ptr<views::View>> extension_popup_buttons_;
  struct ExtensionActionAppearance {
    gfx::Image icon;
    std::u16string badge;
    SkColor color;
  };
  std::map<std::string, ExtensionActionAppearance> extension_action_appearance_;
  std::map<std::string, raw_ptr<views::ImageView>> extension_action_icons_;
  std::map<std::string, raw_ptr<views::Label>> extension_action_badges_;

  std::map<std::string, raw_ptr<views::View>> preference_pickers_;
  std::map<std::string, raw_ptr<EditorControl>> preference_textfields_;
  std::map<std::string, raw_ptr<views::View>> preference_save_buttons_;
  std::set<std::string> preference_text_dirty_;
  raw_ptr<EditorControl> site_origin_ = nullptr;
  raw_ptr<views::View> site_type_ = nullptr;
  raw_ptr<views::View> site_policy_ = nullptr;
  std::shared_ptr<SidebarNodeGraphState> site_rule_node_graph_;
  raw_ptr<views::View> site_rules_list_ = nullptr;
  raw_ptr<views::View> assistant_backends_list_ = nullptr, assistant_models_list_ = nullptr;
  raw_ptr<views::View> assistant_add_backend_ = nullptr, assistant_add_button_ = nullptr;
  raw_ptr<EditorControl> assistant_add_model_ = nullptr;
  std::vector<std::string> assistant_add_providers_;
  std::array<views::ViewTracker, 2> bridge_install_buttons_;
  views::ViewTracker bridge_install_feedback_;
  views::ViewTracker lastpass_site_picker_, lastpass_site_revoke_;
  std::string assistant_preferences_snapshot_;
  void BuildBookmarkSync(views::View* parent, bool welcome);
  struct SyncControls {
    views::ViewTracker status, folder, dropbox, sync_now, disable;
  };
  std::array<SyncControls, 2> sync_controls_;
  views::ViewTracker welcome_assistant_backends_;
  std::string welcome_assistant_snapshot_;
  std::string welcome_assistant_provider_;
  bool assistant_refresh_pending_ = false;
  // Ad blocking cards: the lists, the sites without blocking, the rules summary.
  raw_ptr<views::View> ad_blocking_list_ = nullptr;
  raw_ptr<views::View> ad_blocking_sites_ = nullptr;
  raw_ptr<views::View> ad_blocking_rules_ = nullptr;
  raw_ptr<views::View> ad_blocking_update_ = nullptr;
  bool ad_blocking_sources_open_ = false;
  std::string ad_blocking_snapshot_;
  bool ad_blocking_refresh_pending_ = false;
  // User-Agent cards: the mode, the catalogue, the exceptions, own agents.
  raw_ptr<views::View> user_agent_mode_ = nullptr;
  raw_ptr<views::View> user_agent_catalog_ = nullptr;
  raw_ptr<views::View> user_agent_sites_ = nullptr;
  raw_ptr<views::View> user_agent_custom_ = nullptr;
  raw_ptr<EditorControl> user_agent_site_field_ = nullptr;
  raw_ptr<views::View> user_agent_site_picker_ = nullptr;
  raw_ptr<EditorControl> user_agent_name_field_ = nullptr;
  raw_ptr<EditorControl> user_agent_ua_field_ = nullptr;
  // The own agent open in the editor, by name.
  std::string user_agent_editing_;
  std::u16string user_agent_error_;
  bool user_agent_error_in_sites_ = false;
  std::string user_agent_snapshot_;
  bool user_agent_refresh_pending_ = false;
  raw_ptr<views::View> site_rules_card_ = nullptr;
  std::vector<SitePreferenceRule> site_preference_rules_;
  size_t site_rules_limit_ = 50;
  raw_ptr<views::View> clear_data_period_ = nullptr;
  raw_ptr<views::View> clear_history_ = nullptr;
  raw_ptr<views::View> clear_cookies_ = nullptr;
  raw_ptr<views::View> clear_cache_ = nullptr;
  raw_ptr<views::View> clear_data_button_ = nullptr;
  raw_ptr<views::View> general_status_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> general_delegate_;
  std::unique_ptr<views::Widget> general_widget_;
  ThemeMode theme_mode_ = ThemeMode::kSystem;
  SearchEngine search_engine_ = SearchEngine::kDuckDuckGo;
  bool workspace_animations_ = true;
  bool time_machine_enabled_ = true;
  int time_machine_days_ = 30;
  raw_ptr<views::View> time_machine_check_ = nullptr;
  raw_ptr<views::View> time_machine_days_picker_ = nullptr;
  raw_ptr<TimeMachineView> time_machine_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> time_machine_delegate_;
  std::unique_ptr<views::Widget> time_machine_widget_;
  raw_ptr<TabSwitcherView> tab_switcher_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> tab_switcher_delegate_;
  std::unique_ptr<views::Widget> tab_switcher_widget_;
  base::OnceCallback<void(std::optional<uint64_t>)> tab_switcher_done_;
  bool workspace_names_ = true;
  bool folders_collapsed_ = true;
  std::set<std::string> general_dirty_;
  bool applying_theme_ = false;
  raw_ptr<views::View> peek_host_ = nullptr;
  raw_ptr<views::View> peek_title_ = nullptr;
  raw_ptr<views::View> peek_toolbar_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> peek_delegate_;
  std::unique_ptr<views::Widget> peek_widget_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> extension_page_menus_;
  std::map<int, base::RepeatingClosure> page_menu_actions_;
  std::set<int> checked_page_menu_commands_;
  std::map<int, ui::Accelerator> page_menu_accelerators_;
  std::unique_ptr<ui::SimpleMenuModel> link_menu_;
  std::unique_ptr<ui::SimpleMenuModel> route_menu_;
  std::unique_ptr<views::MenuRunner> link_menu_runner_;
  // Right-click on Back or Forward: the tab's history in that direction.
  std::unique_ptr<NavigationHistoryMenu> history_menu_;
  std::unique_ptr<views::MenuRunner> history_menu_runner_;
  GURL context_url_;
  GURL page_menu_url_;
  base::RepeatingClosure page_menu_save_link_;
  base::RepeatingClosure page_menu_copy_image_;
  GURL page_menu_image_url_;
  std::string link_source_workspace_;
  std::vector<Workspace> route_workspaces_;
  std::unique_ptr<views::DialogDelegate> rust_folder_dialog_delegate_;
  // Removing a space asks first (design: Dialog), then removes with an undo toast.
  std::unique_ptr<views::DialogDelegate> remove_dialog_delegate_;
  std::unique_ptr<views::Widget> remove_dialog_;
  class AboutView;
  std::unique_ptr<views::DialogDelegate> about_delegate_;
  std::unique_ptr<views::Widget> about_dialog_;
  raw_ptr<AboutView> about_view_ = nullptr;
  std::unique_ptr<views::DialogDelegate> quit_dialog_delegate_;
  std::unique_ptr<views::Widget> quit_dialog_;
  std::unique_ptr<views::DialogDelegate> danger_dialog_delegate_;
  std::unique_ptr<views::DialogDelegate> clear_dialog_delegate_;
  std::unique_ptr<views::Widget> clear_dialog_;
  raw_ptr<views::View> clear_period_ = nullptr, clear_advanced_ = nullptr, clear_warning_ = nullptr;
  std::array<raw_ptr<views::View>, 8> clear_checks_ = {};
  std::array<raw_ptr<views::View>, 2> clear_tabs_ = {};
  void SetClearDataAdvanced(bool advanced);
  void RefreshClearData();
  BrowsingDataSelection ClearDataSelection() const;
  std::unique_ptr<views::Widget> danger_dialog_;
  std::unique_ptr<views::WidgetDelegate> welcome_delegate_;
  std::unique_ptr<views::Widget> welcome_widget_;
  std::unique_ptr<views::WidgetDelegate> find_delegate_;
  std::unique_ptr<views::Widget> find_widget_;
  raw_ptr<views::View> find_view_ = nullptr;
  base::RepeatingCallback<gfx::Rect()> find_page_bounds_;
  FindRequest find_request_;
  base::RepeatingClosure find_closed_;
  std::unique_ptr<views::WidgetDelegate> print_delegate_;
  std::unique_ptr<views::Widget> print_widget_;
  raw_ptr<views::View> print_view_ = nullptr;
  base::RepeatingClosure print_closed_;
  // A tab dragged over the page: where it lands in the split, shown on a panel.
  std::unique_ptr<views::WidgetDelegate> drop_delegate_;
  std::unique_ptr<views::Widget> drop_widget_;
  raw_ptr<views::View> drop_view_ = nullptr;
  std::optional<size_t> split_drop_slot_;
  // Dragging a tab over another tab's row: after a moment that tab takes focus
  // and the drop joins its split, on the right.
  base::OneShotTimer drag_hover_timer_;
  std::optional<std::array<uint64_t,2>> drag_hover_tab_;
  bool drag_hover_split_ = false;
  void DragHoverSettled();
  std::unique_ptr<views::Widget> rust_folder_dialog_;
  base::WeakPtr<views::Widget> folder_dialog_;
  std::string folder_parent_id_;
  raw_ptr<views::View> sidebar_root_ = nullptr;
  raw_ptr<views::View> palette_root_ = nullptr;
  raw_ptr<PanelViewport> settings_scroll_ = nullptr;
  raw_ptr<views::View> settings_root_ = nullptr;
  raw_ptr<views::View> settings_title_ = nullptr;
  raw_ptr<views::View> tab_list_ = nullptr;
  raw_ptr<PanelViewport> tab_scroll_ = nullptr;
  raw_ptr<views::View> suggestion_list_ = nullptr;
  raw_ptr<PanelViewport> suggestion_scroll_ = nullptr;
  raw_ptr<views::View> url_pill_ = nullptr;
  raw_ptr<views::View> workspace_name_ = nullptr;
  raw_ptr<views::View> profile_name_ = nullptr;
  std::shared_ptr<SidebarNodeGraphState> chrome_node_graph_;
  std::array<raw_ptr<views::View>, 3> nav_buttons_ = {};
  raw_ptr<views::View> copy_url_button_ = nullptr;
  raw_ptr<views::View> password_key_ = nullptr;  // The folded save offer.
  raw_ptr<views::View> permission_chip_ = nullptr;  // A site's permission request.
  void BuildSitePage();
  void PlaceSitePanel();
  void SwitchSiteSettings(bool full);
  void ConfirmSiteStorageClear();
  raw_ptr<views::View> site_settings_page_ = nullptr;
  void ApplySiteFacts(const SiteDataFacts& facts);
  void OpenSitePermissionMenu(size_t row);
  void ChooseSitePermission(size_t row, int choice);
  void RemoveSiteCookie(SiteCookie cookie);
  std::unique_ptr<views::DialogDelegate> site_panel_delegate_;
  std::unique_ptr<views::Widget> site_panel_;
  raw_ptr<views::View> site_body_ = nullptr;
  raw_ptr<views::View> site_header_ = nullptr;
  raw_ptr<views::View> site_data_row_ = nullptr;
  std::vector<raw_ptr<views::View>> site_rows_;
  std::unique_ptr<ui::SimpleMenuModel> site_menu_;
  std::unique_ptr<views::MenuRunner> site_menu_runner_;
  // A press outside the panel closes it (the sidebar never takes activation
  // from it). Declared so the monitor goes before its observer.
  std::unique_ptr<SitePanelPresses> site_press_observer_;
  std::unique_ptr<views::EventMonitor> site_press_monitor_;
  void OnSitePanelPress();
  SiteHandlers site_handlers_;
  SiteSummary site_summary_;
  SiteDataFacts site_facts_;
  int site_page_ = 0;
  uint64_t site_generation_ = 0;  // Facts from an older panel are dropped.
  base::RepeatingClosure permission_reopen_;
  raw_ptr<views::View> capture_chip_ = nullptr;  // The active page is capturing.
  base::RepeatingClosure capture_open_;
  base::RepeatingClosure password_reopen_;
  raw_ptr<views::View> sidebar_footer_=nullptr;
  raw_ptr<PanelViewport> workspace_scroll_=nullptr;
  raw_ptr<views::View> workspace_dots_ = nullptr;
  raw_ptr<views::View> add_button_ = nullptr;  // The footer's „+”: tab, folder or space.
  raw_ptr<views::View> downloads_button_ = nullptr;  // The footer's Downloads ring.
  int downloads_active_ = 0;
  double downloads_fraction_ = 0;
  std::u16string downloads_newest_;
  bool downloads_done_ = false;  // ✓ after a finish, until the timer clears it.
  base::OneShotTimer downloads_done_timer_;
  base::RepeatingTimer downloads_tremor_timer_;
  int downloads_tremor_step_ = 0;
  base::RepeatingTimer downloads_spin_timer_;  // An unknown size spins the arc.
  int downloads_spin_ = 0;
  // The start cue: a flying arrow, then (sidebar away) a pill in the corner.
  std::unique_ptr<views::WidgetDelegate> download_cue_delegate_;
  std::unique_ptr<views::Widget> download_cue_widget_;
  raw_ptr<views::View> download_cue_ = nullptr;  // DownloadCueView
  base::RepeatingTimer download_cue_timer_;
  base::OneShotTimer download_cue_hide_timer_;
  base::TimeTicks download_cue_start_;
  gfx::Point download_cue_from_;
  bool download_cue_to_pill_ = false;
  void UpdateDownloadsButton();
  void StepDownloadCue();
  void LandDownloadCue();
  void HideDownloadCue();
  void TremorDownloads();
  gfx::Rect DownloadPillBounds() const;
  gfx::Point DownloadCueTarget() const;
  std::unique_ptr<ui::SimpleMenuModel> add_menu_;
  std::unique_ptr<views::MenuRunner> add_menu_runner_;
  std::map<std::string, raw_ptr<views::View>> workspace_buttons_;
  std::unique_ptr<ui::SimpleMenuModel> move_tab_menu_;
  std::vector<std::string> move_tab_workspaces_;
  std::string context_workspace_id_;
  std::string new_profile_workspace_id_;
  bool profiles_from_workspace_ = false;
  bool profiles_from_preferences_ = false;
  std::vector<ProfileInfo> menu_profiles_;
  std::unique_ptr<ui::SimpleMenuModel> workspace_menu_;
  std::unique_ptr<ui::SimpleMenuModel> profile_menu_;
  std::unique_ptr<ui::SimpleMenuModel> live_folders_menu_;
  std::unique_ptr<ui::SimpleMenuModel> color_menu_;
  std::unique_ptr<ui::SimpleMenuModel> folder_color_menu_;
  void AddFolderColorMenu();
  std::unique_ptr<ui::SimpleMenuModel> emoji_menu_;
  std::unique_ptr<views::MenuRunner> workspace_menu_runner_;
  std::unique_ptr<ui::SimpleMenuModel::Delegate> app_menu_delegate_;
  std::unique_ptr<ui::SimpleMenuModel> app_menu_;
  std::unique_ptr<views::MenuRunner> app_menu_runner_;
  std::map<std::string, TabListCache> tab_lists_;
  void WarmNextSidebar();
  std::vector<std::pair<std::string, std::vector<PinnedItem>>> sidebar_warm_queue_;
  base::OneShotTimer sidebar_warm_timer_;
  bool HandleWorkspaceScroll(float x, float y, bool began, bool ended, bool momentum, base::TimeTicks time, bool phase_less = false);
  std::unique_ptr<WorkspaceSwipeState> workspace_swipe_;
  bool swipe_committing_ = false;
  std::string swipe_source_, swipe_commit_target_;
  std::vector<std::string> swipe_workspace_ids_;
  raw_ptr<views::View> swipe_overlay_ = nullptr;
  base::OneShotTimer swipe_idle_timer_;
  base::RepeatingTimer swipe_settle_timer_;
  std::optional<SkColor> swipe_frame_color_, swipe_sidebar_color_;
  void UpdateWorkspaceSwipePreview();
  void PaintWorkspaceSwipe(double position);
  void FinishWorkspaceSwipe();
  void CommitWorkspaceSwipe();
  void CancelWorkspaceSwipe(bool reset_state = true);
  size_t workspace_animation_generation_ = 0;
  bool workspace_animation_pending_ = false;
  raw_ptr<views::View> workspace_switch_overlay_ = nullptr;
  base::TimeTicks swipe_last_time_;
  base::TimeTicks last_native_scroll_time_;
  size_t pinned_list_build_count_ = 0;
  size_t sidebar_context_visit_count_ = 0;
  std::string update_version_;
  base::RepeatingClosure install_update_;
  void CheckForUpdates();
  void FinishUpdateCheck(std::u16string message, GURL release_url);
  void RunUpdateAction();
  // Slides the sidebar in, pulses its update card and, when nobody reaches for
  // it, slides it back out.
  void PeekUpdate();
  void ShowUpdateCard();
  void ShowUpdateToast(std::u16string message, base::OnceClosure action = {},
                       std::u16string label = {},
                       base::TimeDelta duration = base::Seconds(6));
  base::OneShotTimer update_peek_timer_;
  void RefreshUpdateControls();
  void CopyUpdateState(const WorkspaceShell& source);
  // Where update messages appear: the active window, or one that is on screen.
  WorkspaceShell& UpdateWindow();
  std::vector<base::WeakPtr<WorkspaceShell>> update_followers_;
  base::WeakPtr<WorkspaceShell> update_leader_;
  void RefreshSidebarUpdate();
  void SetAutomaticUpdates();
  bool UpdatePreferencesVisible() const;
  std::u16string UpdateStatus() const;
  std::u16string UpdateActionLabel() const;
  base::RepeatingCallback<void(UpdateCheckDone)> check_update_;
  base::RepeatingCallback<void(bool, bool)> configure_updates_;
  bool auto_update_check_ = true;
  bool auto_update_download_ = BUILDFLAG(IS_WIN);
  std::u16string update_check_message_;
  std::u16string update_offer_message_;
  std::u16string update_offer_label_;
  raw_ptr<views::View> sidebar_update_ = nullptr;
  raw_ptr<views::View> update_preferences_status_ = nullptr;
  raw_ptr<views::Throbber> update_preferences_spinner_ = nullptr;
  raw_ptr<views::View> update_preferences_progress_ = nullptr;
  double update_download_progress_ = -1;
  raw_ptr<views::View> update_preferences_check_ = nullptr;
  raw_ptr<views::View> update_preferences_action_ = nullptr;
  raw_ptr<views::View> auto_update_check_toggle_ = nullptr;
  raw_ptr<views::View> auto_update_download_toggle_ = nullptr;
  GURL update_release_url_;
  bool update_check_pending_ = false;
  bool update_download_pending_ = false;
  size_t pin_visibility_update_count_ = 0;
  raw_ptr<views::View> profile_picker_ = nullptr;
  raw_ptr<EditorControl> workspace_input_ = nullptr;
  // Space panel (design: space settings): the name saves itself, profiles are a
  // list of rows, a new space may make its profile on the spot.
  raw_ptr<views::View> workspace_saved_ = nullptr;
  raw_ptr<views::View> workspace_profile_list_ = nullptr;
  std::vector<raw_ptr<views::View>> workspace_profile_rows_;
  std::vector<std::string> workspace_profile_row_ids_;  // "" is „Nowy profil”.
  raw_ptr<views::View> new_profile_strip_ = nullptr;
  raw_ptr<EditorControl> new_profile_input_ = nullptr;
  raw_ptr<views::View> new_profile_import_ = nullptr;
  raw_ptr<views::View> workspace_actions_ = nullptr;
  raw_ptr<views::View> workspace_danger_text_ = nullptr;
  bool new_profile_choice_ = false;
  base::OneShotTimer workspace_name_timer_;
  raw_ptr<views::View> add_workspace_ = nullptr;
  raw_ptr<views::View> edit_workspace_ = nullptr;
  raw_ptr<views::View> remove_workspace_ = nullptr;
  raw_ptr<views::View> configuration_error_ = nullptr;
  raw_ptr<PanelViewport> import_scroll_ = nullptr;
  raw_ptr<views::View> import_root_ = nullptr;
  raw_ptr<views::View> import_status_ = nullptr;
  std::unique_ptr<ImportFormState> import_form_;
  raw_ptr<views::View> import_browser_picker_ = nullptr;
  raw_ptr<views::View> import_bookmarks_ = nullptr;
  raw_ptr<views::View> import_profiles_ = nullptr;
  raw_ptr<views::View> import_history_ = nullptr;
  raw_ptr<views::View> import_cookies_ = nullptr;
  raw_ptr<views::View> apply_import_ = nullptr;
  raw_ptr<views::View> dismiss_import_ = nullptr;
  bool import_can_apply_ = false;
  bool import_busy_ = false;
  bool import_applying_ = false;
  SidebarTree sidebar_tree_;
  raw_ptr<views::View> profiles_root_ = nullptr;
  raw_ptr<views::View> profile_list_ = nullptr;
  std::vector<raw_ptr<views::View>> profile_rows_;
  std::vector<std::string> profile_row_ids_;
  raw_ptr<views::View> profile_rename_strip_ = nullptr;
  raw_ptr<EditorControl> profile_rename_input_ = nullptr;
  raw_ptr<views::View> profile_confirm_strip_ = nullptr;
  raw_ptr<views::View> profile_confirm_text_ = nullptr;
  raw_ptr<views::View> profile_create_status_ = nullptr;
  std::string renaming_profile_id_;
  // 0: the last profile action came from the new-profile field; else a row.
  unsigned last_profile_action_ = 1;
  raw_ptr<EditorControl> profile_name_input_ = nullptr;
  raw_ptr<views::View> create_profile_ = nullptr;
  raw_ptr<views::View> rename_profile_ = nullptr;
  raw_ptr<views::View> delete_profile_ = nullptr;
  raw_ptr<views::View> profile_status_ = nullptr;
  std::unique_ptr<ProfileFormState> profile_form_;
  raw_ptr<EditorControl> address_ = nullptr;
  raw_ptr<views::View> color_presets_ = nullptr;
  // The panel header's icon tile.
  raw_ptr<views::View> settings_icon_ = nullptr;
  raw_ptr<EditorControl> emoji_input_ = nullptr;
  raw_ptr<views::View> address_error_ = nullptr;
  raw_ptr<views::View> color_error_ = nullptr;
  // Workspace color wheel: the hue ring, then the saturation x tone field.
  std::array<raw_ptr<views::View>, 2> color_wheel_{};
  std::unique_ptr<views::WidgetDelegate> import_delegate_;
  std::unique_ptr<views::Widget> import_widget_;
  std::unique_ptr<views::WidgetDelegate> profiles_delegate_;
  std::unique_ptr<views::Widget> profiles_widget_;
  bool sidebar_rename_position_pending_ = false;
  views::ViewTracker sidebar_rename_row_;
  std::string sidebar_rename_workspace_;
  std::string sidebar_rename_pin_;
  std::array<uint64_t, 2> sidebar_rename_identity_{};
  std::unique_ptr<views::WidgetDelegate> sidebar_rename_delegate_;
  std::unique_ptr<views::Widget> sidebar_rename_widget_;
  raw_ptr<EditorControl> sidebar_rename_editor_ = nullptr;
  std::unique_ptr<views::WidgetDelegate> sidebar_delegate_;
  std::unique_ptr<views::WidgetDelegate> address_delegate_;
  std::unique_ptr<views::WidgetDelegate> settings_delegate_;
  // Owns the sidebar's own window; `sidebar_widget_` is the current host.
  std::unique_ptr<views::Widget> sidebar_panel_widget_;
  raw_ptr<views::Widget> sidebar_widget_ = nullptr;
#if BUILDFLAG(IS_WIN)
  std::unique_ptr<views::WidgetDelegate> sidebar_float_delegate_;
  std::unique_ptr<views::Widget> sidebar_float_widget_;
  // The hosts' contents views; the sidebar moves between them.
  raw_ptr<views::View> sidebar_panel_host_ = nullptr;
  raw_ptr<views::View> sidebar_float_host_ = nullptr;
#endif
  std::unique_ptr<views::Widget> address_widget_;
  std::unique_ptr<views::Widget> settings_widget_;
  ShellState state_;
  std::vector<Suggestion> suggestions_;
  std::shared_ptr<SidebarNodeGraphState> palette_node_graph_;
  std::vector<PaletteResult> search_results_;
  std::u16string search_query_;
  std::u16string inline_prefix_;
  std::u16string inline_text_;
  GURL inline_url_;
  bool inline_suppressed_ = false;
  bool address_deleting_ = false;
  base::OneShotTimer search_timer_;
  bool online_search_suggestions_ = false;
  base::OneShotTimer online_suggestions_timer_;
  std::unique_ptr<network::SimpleURLLoader> online_suggestions_loader_;
  std::vector<std::u16string> online_suggestions_;
  int online_suggestions_min_height_ = 0;
  bool command_palette_ = false;
  std::u16string suggestions_text_;
  // Violet and mint (design.rs WorkspaceColor::PRESETS); any stored hex is kept.
  std::map<std::string, SkColor> colors_ = {{"work", 0xFF928FD4}, {"personal", 0xFF4FAC8F}};
  std::set<std::string> color_dirty_;
  std::map<std::string, std::u16string> emoji_;
  std::set<std::string> emoji_dirty_;
  bool pin_dirty_ = false;
  int sidebar_width_ = 248;
  int sidebar_resize_start_ = 248;
  bool sidebar_resizing_ = false;
  void HideSidebar();
  void PollSidebar();
  void AnimateSidebar(bool show);
  void StepSidebarAnimation();
  // Off macOS the sidebar is a composited layer: its slide runs on the
  // compositor, starting once the panel's first frame is on screen.
  void AnimateSidebarOnCompositor(bool show);
  void SlideSidebarLayer(size_t generation, bool show);
  void FinishSidebarSlide(size_t generation);
  base::RepeatingTimer sidebar_hover_timer_;
  base::RepeatingTimer sidebar_slide_timer_;
  gfx::Rect shell_bounds_;
  base::OneShotTimer panel_position_timer_;
  base::TimeTicks sidebar_left_at_;
  base::TimeTicks sidebar_slide_started_;
  double sidebar_slide_from_ = 0;
  double sidebar_slide_value_ = 0;
  bool sidebar_slide_show_ = false;
  size_t sidebar_slide_generation_ = 0;
  bool sidebar_hover_armed_ = false;
  bool content_fullscreen_ = false;
  bool window_fullscreen_ = false;
  bool restore_child_windows_ = false;
  raw_ptr<views::View> content_fullscreen_page_ = nullptr;
  base::RepeatingTimer reload_timer_;
  base::TimeTicks reload_started_;
  void StepReloadAnimation();
  bool sidebar_width_dirty_ = false;
  bool sidebar_width_initialized_ = false;
  bool pinned_ = true;
  bool new_tab_ = false;
  bool appearance_ready_ = false;
  base::OneShotTimer search_save_timer_;
  int pending_writes_ = 0;
#if BUILDFLAG(IS_WIN)
  gfx::ImageSkia sidebar_backdrop_;
#endif
  base::WeakPtrFactory<WorkspaceShell> weak_factory_{this};
};
}
#endif
