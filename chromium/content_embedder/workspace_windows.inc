// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

// Several regular windows over the same spaces and tabs. Included by
// workspace_lab.cc, whose WorkspaceWebView it uses.

WorkspaceLab::SharedState::SharedState() = default;
WorkspaceLab::SharedState::~SharedState() = default;

WorkspaceLab::TabListEdit::TabListEdit(WorkspaceLab& window, size_t workspace)
    : window_(window), workspace_(workspace) {
  for (const auto& tab : window.tabs_[workspace])
    before_.push_back(tab.id);
}

WorkspaceLab::TabListEdit::~TabListEdit() { Finish(); }

void WorkspaceLab::TabListEdit::Finish() {
  if (std::exchange(finished_, true))
    return;
  const auto& tabs = window_->tabs_[workspace_];
  CHECK(!tabs.empty());
  for (auto* sibling : window_->Siblings()) {
    const size_t selected = sibling->selected_[workspace_];
    const auto find = [&](size_t index) -> std::optional<size_t> {
      const auto tab = std::ranges::find(tabs, before_[index], &Tab::id);
      if (tab == tabs.end())
        return std::nullopt;
      return tab - tabs.begin();
    };
    std::optional<size_t> next;
    for (size_t index = selected; index < before_.size() && !next; ++index)
      next = find(index);
    for (size_t index = std::min(selected, before_.size()); index > 0 && !next; --index)
      next = find(index - 1);
    sibling->selected_[workspace_] =
        next.value_or(std::min(window_->selected_[workspace_], tabs.size() - 1));
  }
}

WorkspaceLab& WorkspaceLab::Root() const {
  return window_owner_ ? *window_owner_ : const_cast<WorkspaceLab&>(*this);
}

std::vector<WorkspaceLab*> WorkspaceLab::Windows() const {
  std::vector<WorkspaceLab*> windows;
  for (WorkspaceLab* window : state_.windows) {
    if (window->done_ && !window->parked_)
      windows.push_back(window);
  }
  return windows;
}

std::vector<WorkspaceLab*> WorkspaceLab::Siblings() const {
  std::vector<WorkspaceLab*> windows;
  for (WorkspaceLab* window : state_.windows) {
    if (window != this)
      windows.push_back(window);
  }
  return windows;
}

WorkspaceLab& WorkspaceLab::FrontWindow() const {
  const auto windows = Windows();
  return windows.empty() ? const_cast<WorkspaceLab&>(*this) : *windows.front();
}

WorkspaceLab& WorkspaceLab::ExtensionWindow(content::BrowserContext& context) const {
  for (auto* window : Windows()) {
    if (window->model_.active() &&
        window->WorkspaceProfile(window->active_index_) == &context) {
      return *window;
    }
  }
  return FrontWindow();
}

void WorkspaceLab::BringToFront() {
  auto& windows = state_.windows;
  if (windows.front() == this)
    return;
  const auto position = std::ranges::find(windows, this);
  std::rotate(windows.begin(), position, position + 1);
  // The front window decides which tab is active for extensions.
  if (!syncing_with_siblings_)
    RefreshShell();
}

bool WorkspaceLab::HostsView(const views::View* view) const {
  return shell_ && view && view->parent() && view->parent() == shell_->content_host();
}

WorkspaceLab* WorkspaceLab::WindowForTab(uint64_t id) const {
  for (WorkspaceLab* window : state_.windows) {
    if (window->peek_tab_ && window->peek_tab_->id == id)
      return window;
  }
  for (size_t workspace = 0; workspace < tabs_.size(); ++workspace) {
    const auto tab = std::ranges::find(tabs_[workspace], id, &Tab::id);
    if (tab == tabs_[workspace].end())
      continue;
    // The window that shows the page, else one that shows its space.
    WorkspaceLab* near = nullptr;
    for (auto* window : Windows()) {
      if (window->active_index_ != workspace)
        continue;
      if (window->HostsView(tab->view))
        return window;
      if (!near)
        near = window;
    }
    return near ? near : &FrontWindow();
  }
  return &FrontWindow();
}

WorkspaceLab* WorkspaceLab::WindowForPage(content::WebContents* page) const {
  if (page) {
    for (WorkspaceLab* window : state_.windows) {
      if (window->PeekPage() == page)
        return window;
    }
    if (const auto position = TabForPage(page))
      return WindowForTab(tabs_[position->first][position->second].id);
  }
  return &FrontWindow();
}

WorkspaceLab::HostWindow WorkspaceLab::PageWindow(content::WebContents& page) const {
  return base::BindRepeating(
      [](base::WeakPtr<WorkspaceLab> root, base::WeakPtr<content::WebContents> page) -> WorkspaceLab* {
        return root ? root->WindowForPage(page.get()) : nullptr;
      }, Root().weak_factory_.GetWeakPtr(), page.GetWeakPtr());
}

WorkspaceLab::HostWindow WorkspaceLab::TabWindow(uint64_t id) const {
  return base::BindRepeating(
      [](base::WeakPtr<WorkspaceLab> root, uint64_t id) -> WorkspaceLab* {
        return root ? root->WindowForTab(id) : nullptr;
      }, Root().weak_factory_.GetWeakPtr(), id);
}

WorkspaceLab& WorkspaceLab::ExtensionTabWindow(const WorkspaceExtensionTab& tab) const {
  const auto position = ExtensionTabPosition(tab);
  return position ? *WindowForTab(tabs_[position->first][position->second].id)
                  : FrontWindow();
}

std::vector<size_t> WorkspaceLab::VisibleTabs() const {
  return SplitShown() ? splits_[active_index_].tabs
                      : std::vector<size_t>{selected_[active_index_]};
}

bool WorkspaceLab::ShowsPage(const Tab& tab) const {
  return !parked_ && !tab_elsewhere_ && HostsView(tab.view) &&
         std::ranges::contains(shown_tab_ids_, tab.id);
}

bool WorkspaceLab::ShownInOtherWindow(base::span<const size_t> indices) const {
  const auto& tabs = tabs_[active_index_];
  return std::ranges::any_of(Siblings(), [&](const WorkspaceLab* sibling) {
    return sibling->active_index_ == active_index_ &&
           std::ranges::any_of(indices, [&](size_t index) {
             return sibling->ShowsPage(tabs[index]);
           });
  });
}

std::vector<WorkspaceLab*> WorkspaceLab::WindowsShowing(size_t workspace) {
  std::vector<WorkspaceLab*> windows;
  for (WorkspaceLab* window : state_.windows) {
    if (window->parked_ || !window->model_.active() || window->active_index_ != workspace)
      continue;
    windows.insert(window == this ? windows.begin() : windows.end(), window);
  }
  return windows;
}

void WorkspaceLab::ClearPanes() {
  base::AutoReset<bool> updating(&updating_panes_, true);
  CancelPermissionPrompt();
  devtools_.reset();
  Observe(nullptr);
  shell_->SetPanes({}, {});
}

void WorkspaceLab::PrepareToObserve(content::WebContents* page) {
  if (web_contents() == page)
    return;
  ClearAssistantAdblockPreview();
#if BUILDFLAG(ENABLE_PRINTING)
  shell_->HidePrint();
  pdf_export_.reset();
#endif
  shell_->ResetFind();
  find_page_.reset();
  std::vector<content::BrowserContext*> shown{page->GetBrowserContext()};
  for (WorkspaceLab* sibling : Siblings()) {
    if (!sibling->parked_)
      shown.push_back(WorkspaceProfile(sibling->active_index_));
  }
  media_access_->CancelPending(web_contents());
  media_access_->StopOutside(shown);
}

void WorkspaceLab::ShowElsewhereView(content::WebContents* page) {
  PrepareToObserve(page);
  devtools_.reset();
  if (!elsewhere_view_) {
    elsewhere_view_ = shell_->content_host()->AddChildView(
        std::make_unique<prototype::PageElsewhereView>(
            base::BindRepeating([](WorkspaceLab* lab) {
              const bool dark =
                  lab->widget_->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark;
              // Neutral surfaces with the space's accent, as a crashed page.
              auto palette = sidebar::design_palette(dark, 0);
              const auto space =
                  sidebar::design_palette(dark, lab->shell_->active_workspace_color());
              palette.accent = space.accent;
              palette.on_accent = space.on_accent;
              palette.accent_soft = space.accent_soft;
              palette.accent_ink = space.accent_ink;
              return palette;
            }, base::Unretained(this)),
            base::BindRepeating(&WorkspaceLab::ShowTabHere,
                                weak_factory_.GetWeakPtr())));
  }
  shell_->SetPanes({elsewhere_view_.get()}, {});
  shell_->content_host()->DeprecatedLayoutImmediately();
  elsewhere_view_->SetVisible(true);
  Observe(page);
}

void WorkspaceLab::ForgetClosePlacements() {
  for (WorkspaceLab* window : state_.windows)
    window->window_placement_at_close_.reset();
}

void WorkspaceLab::DetachTabView(Tab& tab) {
  if (!tab.view->parent())
    return;
  static_cast<WorkspaceWebView*>(tab.view.get())->UnmountDownloads();
  tab.detached_view = tab.view->parent()->RemoveChildViewT(tab.view.get());
}

void WorkspaceLab::ReleaseTabs(size_t workspace, base::span<const size_t> indices) {
  auto& tabs = tabs_[workspace];
  if (std::ranges::none_of(indices, [&](size_t index) {
        return HostsView(tabs[index].view);
      })) {
    return;
  }
  // Leaving fullscreen lays the page out here again, so it comes first.
  if (fullscreen_page_ && std::ranges::any_of(indices, [&](size_t index) {
        return tabs[index].view->web_contents() == fullscreen_page_.get();
      })) {
    ExitPageFullscreen();
  }
  base::AutoReset<bool> updating(&updating_panes_, true);
  const bool on_screen = std::ranges::any_of(indices, [&](size_t index) {
    return ShowsPage(tabs[index]);
  });
  if (on_screen) {
    CancelPermissionPrompt();
    devtools_.reset();
#if BUILDFLAG(ENABLE_PRINTING)
    shell_->HidePrint();
    pdf_export_.reset();
#endif
    shell_->ResetFind();
    find_page_.reset();
    shell_->SetPanes({}, {});
    media_access_->CancelPending(web_contents());
  }
  for (size_t index : indices) {
    if (!HostsView(tabs[index].view))
      continue;
    // The next window shows the page at once, so it does not become hidden.
    DetachTabView(tabs[index]);
  }
}

void WorkspaceLab::ReleaseAllViews() {
  shell_->SetPanes({}, {});
  for (auto& tabs : tabs_) {
    for (auto& tab : tabs) {
      if (!HostsView(tab.view))
        continue;
      HideTabView(*tab.view);
      DetachTabView(tab);
    }
  }
}

void WorkspaceLab::ShowTabHere() {
  if (!tab_elsewhere_ || saving_session_ || before_unload_batch_.pending())
    return;
  ShowTab(/*take=*/true);
  MountSelectedDownloads();
  RefreshShell();
  FocusSelectedTab();
}

void WorkspaceLab::FocusSelectedTab() {
  if (parked_)
    return;
  if (tab_elsewhere_)
    elsewhere_view_->RequestFocus();
  else
    tabs_[active_index_][selected_[active_index_]].view->RequestFocus();
}

void WorkspaceLab::RefreshSiblings() {
  if (syncing_with_siblings_)
    return;
  for (auto* sibling : Siblings()) {
    if (sibling->parked_ || std::exchange(sibling->sibling_refresh_pending_, true))
      continue;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([](base::WeakPtr<WorkspaceLab> lab) {
          if (!lab)
            return;
          lab->sibling_refresh_pending_ = false;
          lab->SyncWithSiblings();
        }, sibling->weak_factory_.GetWeakPtr()));
  }
}

void WorkspaceLab::SyncWithSiblings() {
  if (parked_ || !done_ || !model_.active() || shown_tab_ids_.empty())
    return;
  base::AutoReset<bool> syncing(&syncing_with_siblings_, true);
  const auto visible = VisibleTabs();
  std::vector<uint64_t> ids;
  for (size_t index : visible)
    ids.push_back(tabs_[active_index_][index].id);
  if (ids != shown_tab_ids_ || tab_elsewhere_ != ShownInOtherWindow(visible)) {
    ShowTab();
    MountSelectedDownloads();
  }
  RefreshShell();
}

void WorkspaceLab::MoveOffWorkspace(size_t index, const std::string& fallback) {
  if (peek_workspace_id_ == model_.workspaces()[index].id)
    DiscardPeek();
  if (model_.active() && active_index_ == index)
    CHECK(controller_.Activate(fallback));
}

WorkspaceLab* WorkspaceLab::CreateSiblingWindow(base::DictValue placement) {
  CHECK(!window_owner_);
  base::DictValue session;
  if (!placement.empty())
    session.Set("window_placement", std::move(placement));
  auto window = std::make_unique<WorkspaceLab>(
      settings_path_, devtools_path_.DirName(), session_path_, std::move(session),
      nullptr, GURL(), nullptr, nullptr, dark_, smoke_, /*private_owner=*/nullptr,
      base::span<const std::unique_ptr<ProfileContext>>(), os_crypt_,
      user_download_directory_, download_safe_browsing_key_,
      /*offer_startup_import=*/false, std::string(), allow_factory_reset_,
      /*defer_timeline=*/false, this);
  auto* sibling = window.get();
  sibling_windows_.push_back(std::move(window));
  sibling->Start(base::BindOnce(
      [](base::WeakPtr<WorkspaceLab> root, WorkspaceLab* window, bool) {
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&WorkspaceLab::CloseSiblingWindow, root, window));
      }, weak_factory_.GetWeakPtr(), sibling));
  return sibling;
}

void WorkspaceLab::CloseSiblingWindow(WorkspaceLab* window) {
  std::erase_if(sibling_windows_,
                [window](const auto& entry) { return entry.get() == window; });
}

void WorkspaceLab::ShowSpace(size_t workspace, bool take) {
  shown_tab_ids_.clear();
  if (model_.active() && active_index_ == workspace)
    ShowTab(take);
  else if (controller_.Activate(model_.workspaces()[workspace].id) && take)
    ShowTab(/*take=*/true);
  MountSelectedDownloads();
  RefreshShell();
}

bool WorkspaceLab::OpenWindow(std::optional<size_t> tab, std::optional<gfx::Point> at) {
  if (private_owner_)
    return private_owner_->FrontWindow().OpenWindow();
  auto& root = Root();
  if (smoke_ || !done_ || !model_.active() || !CanEditWorkspace() ||
      Windows().size() >= kMaxContentWindows) {
    return false;
  }
  // Cascade from this window, or put the title bar under the pointer.
  auto bounds = widget_->GetRestoredBounds();
  bounds.Offset(28, 28);
  if (at)
    bounds.set_origin(*at - gfx::Vector2d(80, 20));
  auto placement = base::DictValue()
      .Set("x", bounds.x()).Set("y", bounds.y())
      .Set("width", bounds.width()).Set("height", bounds.height())
      .Set("maximized", false).Set("fullscreen", false);
  auto selected = selected_;
  if (tab)
    selected[active_index_] = *tab;
  WorkspaceLab* window = &root;
  if (root.parked_) {
    bounds.AdjustToFit(display::Screen::Get()->GetDisplayMatching(bounds).work_area());
    root.UnparkWindow(bounds);
  } else {
    window = root.CreateSiblingWindow(std::move(placement));
  }
  window->selected_ = std::move(selected);
  window->ShowSpace(active_index_, tab.has_value());
  window->BringToFront();
  if (!tab)
    window->shell_->OpenAddress(/*new_tab=*/true);
  else
    window->FocusSelectedTab();
  root.PersistWorkspaceChanges();
  return true;
}

bool WorkspaceLab::MoveTabToNewWindow(size_t index, std::optional<gfx::Point> at) {
  const auto& tabs = tabs_[active_index_];
  if (smoke_ || private_owner_ || !CanEditWorkspace() || PeekPage() ||
      index >= tabs.size()) {
    return false;
  }
  // Dropped on another window, the tab opens there.
  WorkspaceLab* target = nullptr;
  if (at) {
    for (auto* window : Windows()) {
      if (window != this && !window->widget_->IsMinimized() &&
          window->widget_->GetWindowBoundsInScreen().Contains(*at)) {
        target = window;
        break;
      }
    }
  }
  if (target) {
    if (target->PeekPage())
      return false;
    target->selected_[active_index_] = index;
    target->ShowSpace(active_index_, /*take=*/true);
    if (!UiAutomationBlocksActivation())
      target->widget_->Activate();
    target->BringToFront();
    target->FocusSelectedTab();
  } else if (!OpenWindow(index, at)) {
    return false;
  }
  // This window goes on with the nearest tab that no window shows. The list is
  // common, so the moved tab stays in it.
  if (tab_elsewhere_ || std::ranges::contains(VisibleTabs(), index)) {
    for (size_t distance = 1; distance < tabs.size(); ++distance) {
      std::optional<size_t> next;
      for (size_t candidate : {index + distance, index - distance}) {
        const auto indices = base::span_from_ref(candidate);
        if (candidate < tabs.size() && !ShownInOtherWindow(indices) &&
            !std::ranges::contains(splits_[active_index_].tabs, candidate)) {
          next = candidate;
          break;
        }
      }
      if (next) {
        selected_[active_index_] = *next;
        break;
      }
    }
  }
  ShowTab();
  MountSelectedDownloads();
  RefreshShell();
  Root().PersistWorkspaceChanges();
  return true;
}

void WorkspaceLab::RestoreSiblingWindows() {
  for (auto& entry : std::exchange(restored_windows_, {})) {
    auto& saved = entry.GetDict();
    const size_t workspace =
        WorkspaceIndex(*saved.FindString("active_workspace")).value_or(active_index_);
    auto placement = saved.Extract("window_placement");
    auto* window = CreateSiblingWindow(
        placement ? std::move(*placement).TakeDict() : base::DictValue());
    if (const auto* selected = saved.FindDict("selected")) {
      for (const auto [id, index] : *selected) {
        if (const auto space = WorkspaceIndex(id)) {
          window->selected_[*space] =
              std::min<size_t>(index.GetInt(), tabs_[*space].size() - 1);
        }
      }
    }
    window->ShowSpace(workspace, /*take=*/false);
  }
  // This window took over from the one that was in front.
  BringToFront();
  if (!UiAutomationBlocksActivation() && !sibling_windows_.empty())
    widget_->Activate();
}

base::ListValue WorkspaceLab::CaptureSiblingWindows(const WorkspaceLab& main) const {
  base::ListValue windows;
  for (const auto* open : Windows()) {
    const auto& window = *open;
    if (&window == &main || !window.model_.active())
      continue;
    base::DictValue selected;
    for (size_t space = 0; space < tabs_.size(); ++space)
      selected.Set(model_.workspaces()[space].id, static_cast<int>(window.selected_[space]));
    auto entry = base::DictValue()
                     .Set("active_workspace", window.model_.active()->id)
                     .Set("selected", std::move(selected));
    auto placement = window.window_placement_at_close_
                         ? window.window_placement_at_close_->Clone()
                         : window.CaptureWindowPlacement();
    if (!placement.empty())
      entry.Set("window_placement", std::move(placement));
    windows.Append(std::move(entry));
  }
  return windows;
}

void WorkspaceLab::AskToCloseWindow() {
  if (private_owner_)
    RequestClose();
  else
    CloseThisWindow();
}

void WorkspaceLab::RunDeferredCloses() {
  const std::vector<raw_ptr<WorkspaceLab>> windows = state_.windows;
  for (WorkspaceLab* window : windows) {
    if (std::exchange(window->close_window_after_save_, false))
      window->CloseThisWindow();
  }
  if (std::exchange(Root().close_after_catalogue_save_, false))
    Root().RequestClose();
}

void WorkspaceLab::CloseWorkspacePanels() {
  preconnect_timer_.Stop();
  address_history_tasks_.TryCancelAll();
  shell_->CloseOverlays(true);
  ad_blocking_rules_panel_.reset();
  history_panel_.reset();
  passwords_panel_.reset();
}

void WorkspaceLab::RestoreFullscreen() {
  if (!std::exchange(restore_window_fullscreen_, false))
    return;
  // AppKit needs the main window and its content to be ready before
  // entering a full-screen space during launch.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce([](base::WeakPtr<WorkspaceLab> lab) {
        if (lab && lab->widget_->IsVisible() && !lab->saving_session_)
          lab->widget_->SetFullscreen(true);
      }, weak_factory_.GetWeakPtr()));
}

void WorkspaceLab::CloseThisWindow() {
  if (!done_ || parked_)
    return;
  if (Windows().size() < 2) {
    Root().RequestClose();
    return;
  }
  ExitPageFullscreen();
  if (saving_catalogue_) {
    close_window_after_save_ = true;
    return;
  }
  if (pending_download_deletions_) {
    close_after_download_deletions_ = true;
    close_window_after_save_ = true;
    return;
  }
  if (saving_session_ || before_unload_batch_.pending() || clearing_profile_ ||
      replacing_timeline_ || download_close_prompt_pending_) {
    return;
  }
  if (DeferPeekClose(base::BindOnce(&WorkspaceLab::CloseThisWindow,
                                    weak_factory_.GetWeakPtr()))) {
    return;
  }
  DiscardPeek();
  CancelPermissionPrompt();
  devtools_.reset();
  Observe(nullptr);
  ReleaseAllViews();
  if (window_owner_) {
    widget_->Hide();
    Finish(true);
  } else {
    ParkWindow();
  }
  auto& front = FrontWindow();
  front.SyncWithSiblings();
  Root().PersistWorkspaceChanges();
}

void WorkspaceLab::ParkWindow() {
  // Sync, filter lists, extensions and private windows live in the first
  // window's object, so it stays while any other window is open.
  parked_ = true;
  tab_elsewhere_ = false;
  shown_tab_ids_.clear();
  CloseWorkspacePanels();
  DropAssistant();
  if (widget_->IsFullscreen())
    widget_->SetFullscreen(false);
  widget_->Hide();
}

void WorkspaceLab::DropAssistant() {
  if (!assistant_)
    return;
  assistant_ = nullptr;
  shell_->SetAssistantView(nullptr);
}

void WorkspaceLab::UnparkWindow(const gfx::Rect& bounds) {
  parked_ = false;
  widget_->SetBounds(bounds);
  if (UiAutomationBlocksActivation())
    widget_->ShowInactive();
  else
    widget_->Show();
}
