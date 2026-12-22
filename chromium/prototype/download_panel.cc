#include "chromium/prototype/download_panel.h"
#include "chromium/prototype/browser_data.h"
#include "chromium/prototype/i18n.h"
#include "chromium/prototype/preview_files.h"
#include "chromium/prototype/sidebar_metal.h"
#include "chromium/prototype/sidebar_layout.h"
#include "build/build_config.h"
#include "chromium/prototype/sidebar_scene.rs.h"
#if BUILDFLAG(IS_MAC)
#include "chromium/prototype/workspace_keyboard_mac.h"
#endif

#include <algorithm>
#include "base/files/file_util.h"
#include "base/no_destructor.h"
#include "ui/gfx/font_list.h"
#include "base/strings/string_util.h"
#include "base/functional/callback_helpers.h"
#include "chromium/prototype/editor_control.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "base/byte_size.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "components/vector_icons/vector_icons.h"
#include "chromium/prototype/zitter_icons.h"
#include "base/task/single_thread_task_runner.h"
#include "content/public/browser/browser_context.h"
#include "net/base/filename_util.h"
#include "ui/base/text/bytes_formatting.h"
#include "ui/display/screen.h"
#include "ui/display/display.h"
#include "ui/events/event.h"
#include "ui/views/border.h"
#include "ui/views/background.h"
#include "ui/color/color_provider_key.h"
#include "cc/paint/paint_flags.h"
#include "ui/gfx/canvas.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/window/dialog_delegate.h"
#include "ui/views/widget/widget.h"

namespace zitter::prototype {
namespace {
using Item = download::DownloadItem;
class DownloadListView final : public views::View {
  METADATA_HEADER(DownloadListView,views::View)
 public:
  void ContentsChanged(){InvalidateLayout();PreferredSizeChanged();}
};
BEGIN_METADATA(DownloadListView)
END_METADATA

// Design: Pobrane jako karta — a file's row lights up in `bg-hover` under the
// pointer and in `accent-soft` once chosen. A click on the name opens the file
// (the name reads as a link on hover); a double click anywhere does too.
class DownloadRowView final : public views::View {
  METADATA_HEADER(DownloadRowView, views::View)
 public:
  DownloadRowView(base::RepeatingCallback<bool(bool)> pressed,
                  base::RepeatingCallback<void(bool)> hovered)
      : pressed_(std::move(pressed)), hovered_(std::move(hovered)) {
    SetNotifyEnterExitOnChild(true);
  }
  void SetTitle(views::View* title) { title_ = title; }
  // 0 at rest, 1 under the pointer, 2 chosen.
  void SetLook(int look) {
    if (look_ == look) return;
    look_ = look;
    SchedulePaint();
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!event.IsOnlyLeftMouseButton())
      return false;
    bool on_title = false;
    if (title_ && title_->GetVisible()) {
      gfx::Point point = event.location();
      views::View::ConvertPointToTarget(this, title_, &point);
      on_title = title_->HitTestPoint(point);
    }
    // Views only forwards the double-click flag to the first press's handler.
    auto pressed = pressed_;
    return pressed.Run(on_title || event.GetClickCount() == 2);
  }
  void OnMouseEntered(const ui::MouseEvent&) override { hovered_.Run(true); }
  void OnMouseExited(const ui::MouseEvent&) override { hovered_.Run(false); }
  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    if (!look_ || !GetWidget()) return;
    const bool dark = GetWidget()->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark;
    const auto palette = sidebar::design_palette(dark, WorkspaceColorForView(this));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(look_ == 2 ? palette.accent_soft : palette.bg_hover);
    canvas->DrawRoundRect(GetLocalBounds(), 8, flags);
  }

 private:
  base::RepeatingCallback<bool(bool)> pressed_;
  base::RepeatingCallback<void(bool)> hovered_;
  raw_ptr<views::View> title_ = nullptr;
  int look_ = 0;
};
BEGIN_METADATA(DownloadRowView)
END_METADATA
// The page in a tab: `bg-raised` like every internal page, the list in one
// centred column at most 760 px wide plus its gutters.
class DownloadPageRoot final : public views::View {
  METADATA_HEADER(DownloadPageRoot, views::View)
 public:
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    if (!GetWidget()) return;
    SetBackground(views::CreateRoundedRectBackground(sidebar::design_palette(
        GetWidget()->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark, 0).bg_raised, 10));
  }
  void Layout(PassKey) override {
    if (children().empty()) return;
    const int width = std::min(this->width(), 824);
    children().front()->SetBounds((this->width() - width) / 2, 0, width, height());
  }
};
BEGIN_METADATA(DownloadPageRoot)
END_METADATA

std::u16string Bytes(int64_t value) { return ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(std::max<int64_t>(0, value)))); }
bool Unsafe(Item* item) { return item->IsDangerous() || item->IsInsecure(); }
// Polish picks the plural by the count: „1 plik”, „3 pliki”, „5 plików”.
std::u16string Count(size_t n, std::u16string_view one, std::u16string_view few, std::u16string_view many) {
  const size_t tens = n % 100, ones = n % 10;
  const auto word = n == 1 ? one : (ones >= 2 && ones <= 4 && (tens < 12 || tens > 14)) ? few : many;
  return base::NumberToString16(n) + u" " + std::u16string(word);
}
std::u16string Files(size_t n) { return Count(n, T(u"plik"), T(u"pliki"), T(u"plików")); }
std::string Utf8Extension(Item* item) { return base::FilePath(item->GetFileNameToReportUser().Extension()).AsUTF8Unsafe(); }
bool Active(Item* item) { return item->GetState() == Item::IN_PROGRESS; }
bool Failed(Item* item) { return item->GetState() == Item::INTERRUPTED || item->GetState() == Item::CANCELLED; }
// Zitter refused the download before it had a file name.
bool Refused(Item* item) { return item->GetState() == Item::INTERRUPTED && item->GetLastReason() == download::DOWNLOAD_INTERRUPT_REASON_FILE_BLOCKED; }
// The name a row shows: the file's, or for a refused download the name the
// server offered, so the row never stays „Przygotowywanie pliku…”.
base::FilePath DisplayName(Item* item) {
  auto file = item->GetFileNameToReportUser();
  if (file.empty() && Failed(item))
    file = net::GenerateFileName(item->GetURL(), item->GetContentDisposition(), "", item->GetSuggestedFilename(), item->GetMimeType(), "download");
  return file;
}
bool OnDisk(Item* item) { return item->GetState() == Item::COMPLETE && !item->GetFileExternallyRemoved(); }
std::u16string RevealLabel() {
#if BUILDFLAG(IS_WIN)
  return T(u"Pokaż w folderze");
#else
  return T(u"Pokaż w Finderze");
#endif
}
// The day group a file starts in: „Dziś”, „Wczoraj”, „28 października”.
std::u16string DayLabel(base::Time start) {
  const auto now = base::Time::Now();
  const int days = std::max(0, static_cast<int>(std::lround((now.LocalMidnight() - start.LocalMidnight()).InSecondsF() / 86400)));
  base::Time::Exploded day, today; start.LocalExplode(&day); now.LocalExplode(&today);
  return base::UTF8ToUTF16(std::string(sidebar::download_day_label(days, day.day_of_month, day.month, day.year, day.year == today.year)));
}
// „Wyczyść”: clearing the whole list stands out in `body-strong`.
class ClearMenuModel final : public ui::SimpleMenuModel {
 public:
  using ui::SimpleMenuModel::SimpleMenuModel;
  void SetStrong(int command_id) { strong_ = command_id; }
  const gfx::FontList* GetLabelFontListAt(size_t index) const override {
    static const base::NoDestructor<gfx::FontList> strong(std::vector<std::string>{std::string(sidebar::design_font_family(2))}, gfx::Font::NORMAL, 13, gfx::Font::Weight::SEMIBOLD);
    return GetCommandIdAt(index) == strong_ ? strong.get() : ui::SimpleMenuModel::GetLabelFontListAt(index);
  }
 private:
  int strong_ = -1;
};
// Menu commands: a file's menu, the type menu (100 + filter) and „Wyczyść” (200 + Clear).
enum : int { kRowOpen = 1, kRowReveal, kRowCopy, kRowRetry, kRowRemove, kRowDelete, kRowPreview, kTypeBase = 100, kClearBase = 200 };
// Facts for the Rust status wording; byte formatting stays with the locale service.
sidebar::DownloadRow RustRow(Item* item) {
  sidebar::DownloadFacts facts{};
  facts.phase = item->GetState() == Item::COMPLETE ? sidebar::DownloadPhase::Complete : item->GetState() == Item::CANCELLED ? sidebar::DownloadPhase::Cancelled :
      item->GetState() == Item::INTERRUPTED ? sidebar::DownloadPhase::Interrupted : sidebar::DownloadPhase::InProgress;
  facts.blocked = Unsafe(item); facts.refused = Refused(item); facts.removed = item->GetFileExternallyRemoved(); facts.can_resume = item->CanResume(); facts.paused = item->IsPaused();
  facts.received = base::UTF16ToUTF8(Bytes(item->GetReceivedBytes()));
  if (item->GetTotalBytes() > 0) facts.total = base::UTF16ToUTF8(Bytes(item->GetTotalBytes()));
  if (item->CurrentSpeed() > 0) facts.speed = base::UTF16ToUTF8(Bytes(item->CurrentSpeed()));
  base::TimeDelta remaining; facts.remaining_seconds = item->TimeRemaining(&remaining) ? std::max<int64_t>(0, remaining.InSeconds()) : -1;
  facts.host = std::string(item->GetURL().host());
  return sidebar::download_row(facts);
}
}  // namespace
// Design: Okno Pobrane — a 32 px extension tile (a checkbox while choosing),
// the name in `body`, the state as a symbol and word in its tone beside the
// `url` facts, a 3 px bar, icon actions and the file's „⋯” menu.
struct DownloadPanel::Row {
  std::string guid;
  raw_ptr<views::View> tile, title, state, meta;
  raw_ptr<views::View> progress;
  raw_ptr<views::View> pause, cancel, reveal, retry, more;
  raw_ptr<views::View> box;
};
DownloadPanel::DownloadPanel() = default;
DownloadPanel::~DownloadPanel() { Disconnect(); }
void DownloadPanel::Disconnect() {
  CloseUI();
  CommitRemoval();
  model_weak_factory_.InvalidateWeakPtrs();
  for (auto& [guid, item] : items_) item->RemoveObserver(this);
  items_.clear(); in_progress_.clear(); initialized_ = false; chosen_.clear(); choosing_ = false;
  if (manager_) manager_->RemoveObserver(this);
  manager_ = nullptr;
  profile_name_.clear();
  query_.clear();
  state_ = StateFilter::kAll;
  category_ = 0;
  get_folder_.Reset();
  open_folder_.Reset();
  file_actions_ = FileActions::kNone;
}
void DownloadPanel::CloseUI(){
  weak_factory_.InvalidateWeakPtrs();timer_.Stop();refresh_pending_=false;menu_runner_.reset();menu_model_.reset();
  scene_.reset();rows_.clear();layout_.clear();list_=nullptr;count_=nullptr;scroll_=nullptr;choose_=nullptr;folder_=nullptr;choosing_actions_=nullptr;choose_all_=nullptr;
  search_=nullptr;chips_={};type_=nullptr;footer_=nullptr;clear_=nullptr;path_=nullptr;bulk_=nullptr;bulk_size_=nullptr;bulk_delete_=nullptr;
  widget_.reset();delegate_.reset();
  hover_.clear();
  auto* page = content_.view();
  content_.SetView(nullptr);
  content_.SetIsDeletingCallback({});
  if(page&&page->parent())page->parent()->RemoveChildViewT(page);
}
bool DownloadPanel::ui_open() const{return (widget_&&!widget_->IsClosed())||content_;}
views::Widget* DownloadPanel::HostWidget(){return widget_?widget_.get():content_?content_.view()->GetWidget():nullptr;}
bool DownloadPanel::ui_visible_for_testing() const{return (widget_&&widget_->IsVisible())||(content_&&content_.view()->IsDrawn());}
views::View* DownloadPanel::ShowIn(views::View* parent){
  if(!manager_||!parent)return nullptr;
  if (auto* page = content_.view(); page && page->parent() == parent) {
    Refresh();
    return page;
  }
  CloseUI();
  auto root=std::make_unique<DownloadPageRoot>();
  root->AddChildView(BuildContent(true));
  auto* page = parent->AddChildView(std::move(root));
  // Stop the renderer and refresh timer before the tab destroys their views.
  content_.SetTrackEntireViewHierarchy(true);
  content_.SetView(page);
  content_.SetIsDeletingCallback(
      base::BindOnce(&DownloadPanel::CloseUI, weak_factory_.GetWeakPtr()));
  page->SetBoundsRect(parent->GetLocalBounds());
  Refresh();scene_->Schedule();
  timer_.Start(FROM_HERE, base::Seconds(1), base::BindRepeating(&DownloadPanel::Refresh, weak_factory_.GetWeakPtr()));
  return page;
}
void DownloadPanel::Unmount(views::View* parent) {
  if (content_ && content_.view()->parent() == parent)
    CloseUI();
}
views::View* DownloadPanel::MakeLabel(views::View* parent,std::u16string text){return parent->AddChildView(scene_->MakeText(std::move(text),true,false,0));}
views::View* DownloadPanel::MakeLine(views::View* parent,uint32_t style,int tone){auto* line=parent->AddChildView(scene_->MakeText(u"",false,false,0));scene_->SetTextStyle(line,style,static_cast<PanelScene::Tone>(tone));return line;}
void DownloadPanel::SetText(views::View* view,std::u16string text){scene_->SetText(view,std::move(text));}
bool DownloadPanel::scene_visible_for_testing() const{return scene_&&scene_->visible();}
bool DownloadPanel::scene_contains_text_for_testing(std::string_view text) const{return scene_&&scene_->contains_text(text);}
bool DownloadPanel::scene_animating_for_testing() const{return scene_&&scene_->animating();}
bool DownloadPanel::scene_order_correct_for_testing() const{return scene_&&scene_->order_correct();}
void DownloadPanel::SetSource(
    content::DownloadManager* manager,
    std::u16string profile_name,
    base::RepeatingCallback<base::FilePath()> folder,
    base::RepeatingClosure open_folder,
    base::OnceClosure initialize_history,
    FileActions file_actions) {
  if (manager_ == manager) {
    profile_name_ = std::move(profile_name);
    return;
  }
  Disconnect();
  if (!manager) return;
  manager_ = manager;
  profile_name_ = std::move(profile_name);
  get_folder_ = std::move(folder);
  open_folder_ = std::move(open_folder);
  file_actions_ = file_actions;
  manager_->AddObserver(this);
  if (initialize_history)
    std::move(initialize_history).Run();
  content::DownloadManager::DownloadVector items;
  manager_->GetAllDownloads(&items);
  for (auto item : items) Observe(item.get());
  initialized_ = manager_->IsManagerInitialized();
  ReportProgress();
}
std::unique_ptr<views::View> DownloadPanel::BuildContent(bool page) {
  auto content = std::make_unique<views::View>();
  scene_=CreatePanelScene(content.get());
  auto weak = weak_factory_.GetWeakPtr();
  auto icon = [&](views::View* parent, std::u16string name, const gfx::VectorIcon& vector, base::RepeatingClosure pressed) {
    return scene_->AddIconAction(parent, std::move(pressed), std::move(name), &vector);
  };
  // `zt-pagetitle`: italic „Pobrane”, the count in `url`, then choosing and the folder.
  auto* heading=content->AddChildView(std::make_unique<views::View>());
  auto* title=MakeLine(heading,2,static_cast<int>(PanelScene::Tone::kInk));scene_->SetText(title,T(u"Pobrane"));
  count_=MakeLine(heading,8,static_cast<int>(PanelScene::Tone::kMuted));
  choose_=icon(heading,T(u"Zaznacz pliki"),zitter_icons::kChecklistIcon,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel)panel->SetChoosing(true);},weak));
  folder_=icon(heading,T(u"Otwórz folder Pobrane"),zitter_icons::kFolderOpenIcon,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel)panel->OpenFolder();},weak));
  choosing_actions_=heading->AddChildView(scene_->MakeActions(4));
  choose_all_=scene_->AddAction(choosing_actions_,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){
    if(!panel)return;const auto ids=panel->visible_guids();const bool all=std::all_of(ids.begin(),ids.end(),[&](const auto& id){return panel->chosen_.contains(id);});
    for(const auto& id:ids)panel->Choose(id,!all);},weak),T(u"Zaznacz wszystkie"));
  scene_->SetActionKind(choose_all_,3);
  auto* done=scene_->AddAction(choosing_actions_,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel)panel->SetChoosing(false);},weak),T(u"Gotowe"));
  scene_->SetActionKind(done,2);
  SetSidebarPanelLayout(heading,false,gfx::Insets(),8,count_,true);
  // Search by name or site, then the state chips and the type chip.
  search_=scene_->AddSearch(content.get(),T(u"Szukaj po nazwie lub stronie"),T(u"Szukaj w pobranych"));
  search_->SetCallbacks(base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel&&panel->search_&&!panel->search_->IsIMEComposing())panel->SetQuery(std::u16string(panel->search_->GetText()));},weak),
      base::BindRepeating([](base::WeakPtr<DownloadPanel> panel,const ui::KeyEvent& event){
        if(!panel||event.type()!=ui::EventType::kKeyPressed||event.key_code()!=ui::VKEY_ESCAPE||panel->query_.empty())return false;
        panel->search_->SetText(u"");panel->SetQuery(u"");return true;},weak));
  search_->SetText(query_);
  auto* filters=content->AddChildView(std::make_unique<views::View>());
  auto* states=filters->AddChildView(scene_->MakeActions(6));
  for(size_t i=0;i<chips_.size();++i){
    chips_[i]=scene_->AddAction(states,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel,StateFilter filter){if(panel)panel->SetStateFilter(filter);},weak,static_cast<StateFilter>(i)),u"");
    chips_[i]->GetViewAccessibility().SetRole(ax::mojom::Role::kTab);
  }
  auto* kinds=filters->AddChildView(scene_->MakeActions(0));
  type_=scene_->AddAction(kinds,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel&&panel->type_)panel->ShowTypeMenu(panel->type_);},weak),T(u"Typ"));
  SetSidebarPanelLayout(filters,false,gfx::Insets(),6,states);
  // The list scrolls between the filters and the footer.
  PanelViewport* viewport=nullptr;
  auto scroll_host=CreatePanelViewport(&viewport,scene_->ViewportChangedCallback(),{100,page?100000:480,false,!page,true});scroll_=viewport;
  auto* scroll=content->AddChildView(std::move(scroll_host));
  auto list = std::make_unique<DownloadListView>();
  SetSidebarPanelLayout(list.get(),true,gfx::Insets(),2);
  list_=list.get();viewport->SetPanelContents(std::move(list));
  // Footer: „Wyczyść” and the downloads folder; while choosing, the chosen
  // files' size and what to do with them.
  footer_=content->AddChildView(std::make_unique<views::View>());
  auto* clear_group=footer_->AddChildView(scene_->MakeActions(0));
  clear_=scene_->AddAction(clear_group,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel&&panel->clear_)panel->ShowClearMenu(panel->clear_);},weak),T(u"Wyczyść…"));
  scene_->SetActionKind(clear_,3);
  path_=MakeLine(footer_,8,static_cast<int>(PanelScene::Tone::kMuted));
  auto* change_group=footer_->AddChildView(scene_->MakeActions(0));
  auto* change=scene_->AddAction(change_group,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel&&panel->change_folder_)panel->change_folder_.Run();},weak),T(u"Zmień"));
  scene_->SetActionKind(change,3);change->GetViewAccessibility().SetName(T(u"Zmień folder pobierania"));
  change_group->SetVisible(!!change_folder_);
  SetSidebarPanelLayout(footer_,false,gfx::Insets(),8,path_,true);
  bulk_=content->AddChildView(std::make_unique<views::View>());
  bulk_size_=MakeLine(bulk_,8,static_cast<int>(PanelScene::Tone::kMuted));
  auto* bulk_actions=bulk_->AddChildView(scene_->MakeActions(8));
  auto* remove=scene_->AddAction(bulk_actions,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel)panel->RemoveChosen();},weak),T(u"Usuń z listy"));
  scene_->SetActionKind(remove,2);
  bulk_delete_=scene_->AddAction(bulk_actions,base::BindRepeating([](base::WeakPtr<DownloadPanel> panel){if(panel)panel->DeleteChosen();},weak),T(u"Usuń z dysku…"));
  scene_->SetActionKind(bulk_delete_,5);
  bulk_delete_->SetVisible(file_actions_ == FileActions::kOpenRevealAndDelete);
  SetSidebarPanelLayout(bulk_,false,gfx::Insets(),8,bulk_size_,true);
  SetSidebarPanelLayout(content.get(),true,page?gfx::Insets::TLBR(40,32,20,32):gfx::Insets::TLBR(16,16,12,16),page?14:10,scroll);
  if(!page)content->SetPreferredSize(gfx::Size(440, 640));
  return content;
}
void DownloadPanel::Show(views::Widget* parent, gfx::Rect anchor) {
  if (!manager_ || !parent) return;
  if((widget_&&widget_->IsClosed())||content_)CloseUI();
  // Above the ring: its left edge 16 px before the ring, 8 px over it.
  auto place = [&](views::Widget* widget) {
    const auto area = display::Screen::Get()->GetDisplayNearestWindow(parent->GetNativeWindow()).work_area();
    gfx::Rect bounds(0, 0, std::min(460, area.width()), std::min(660, area.height()));
    if (anchor.IsEmpty()) bounds.set_origin(gfx::Point(parent->GetWindowBoundsInScreen().CenterPoint().x() - bounds.width()/2,
                                                      parent->GetWindowBoundsInScreen().CenterPoint().y() - bounds.height()/2));
    else bounds.set_origin(gfx::Point(anchor.x() - 16, anchor.y() - 8 - bounds.height()));
    bounds.AdjustToFit(area); widget->SetBounds(bounds);
  };
  if (widget_) { place(widget_.get()); widget_->Show(); widget_->Activate(); Refresh(); return; }
  auto delegate = std::make_unique<views::DialogDelegate>();
  delegate->SetOwnershipOfNewWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
  delegate->SetTitle(TF(u"Pobrania · {}", {profile_name_}));
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetCanResize(true);
  delegate->set_use_custom_frame(false);
  delegate->set_draggable(true);
  auto content = BuildContent(false);
  delegate->SetContentsView(std::move(content));
  delegate_=std::move(delegate);auto* widget=views::DialogDelegate::CreateDialogWidget(delegate_.get(),parent->GetNativeWindow(),parent->GetNativeView());widget_.reset(widget);
  widget->MakeCloseSynchronous(base::BindOnce([](base::WeakPtr<DownloadPanel> panel,views::Widget::ClosedReason){if(panel)panel->CloseUI();},weak_factory_.GetWeakPtr()));
  widget->SetColorModeOverride(parent->color_mode_override());
#if BUILDFLAG(IS_MAC)
  InstallWorkspaceKeyboardRouting(widget,true);
#endif
  place(widget);
  Refresh(); widget->Show();scene_->Schedule();
  timer_.Start(FROM_HERE, base::Seconds(1), base::BindRepeating(&DownloadPanel::Refresh, weak_factory_.GetWeakPtr()));
}
std::vector<DownloadPanel::InboxItem> DownloadPanel::InboxItems() const {
  const auto now = base::Time::Now();
  std::vector<Item*> recent;
  for (const auto& [guid, raw] : items_) {
    Item* item = raw.get();
    if (item->IsTransient() || hidden_.contains(guid) || IsHistoryOnly(*item)) continue;
    const bool lately = !item->GetEndTime().is_null() && now - item->GetEndTime() < base::Minutes(30);
    if (Active(item) || (lately && (item->GetState() == Item::COMPLETE || Failed(item)))) recent.push_back(item);
  }
  std::sort(recent.begin(), recent.end(), [](Item* a, Item* b) {
    return a->GetStartTime() != b->GetStartTime() ? a->GetStartTime() > b->GetStartTime() : a->GetGuid() < b->GetGuid();
  });
  if (recent.size() > 5) recent.resize(5);
  std::vector<InboxItem> result;
  for (Item* item : recent) {
    InboxItem row;
    row.guid = item->GetGuid();
    const auto file = DisplayName(item);
    row.name = file.LossyDisplayName();
    if (row.name.empty()) row.name = T(u"Przygotowywanie pliku…");
    if (!file.Extension().empty()) row.extension = base::FilePath(file.Extension()).AsUTF16Unsafe().substr(1);
    const auto rust = RustRow(item);
    row.tone = rust.tone;
    row.state = base::UTF8ToUTF16(std::string(rust.state));
    row.meta = base::UTF8ToUTF16(std::string(rust.meta));
    row.active = Active(item);
    row.paused = item->IsPaused();
    row.fraction = item->PercentComplete() < 0 ? -1.0 : item->PercentComplete() / 100.0;
    const bool safe = !Unsafe(item);
    row.can_pause = safe && row.active && !row.paused;
    row.can_resume = safe && (row.paused || item->GetState() == Item::INTERRUPTED) && item->CanResume();
    row.can_cancel = row.active || item->GetState() == Item::INTERRUPTED;
    row.can_open = file_actions_ != FileActions::kNone && safe && OnDisk(item);
    row.can_reveal = row.can_open;
    row.can_retry = safe && !row.active && !item->CanResume() && Failed(item) && redownload_;
    result.push_back(std::move(row));
  }
  return result;
}
void DownloadPanel::ReportProgress() {
  if (inbox_) inbox_.Run(InboxItems());
  if (!progress_) return;
  int active = 0; int64_t received = 0, total = 0; bool unknown = false;
  Item* newest = nullptr;
  for (const auto& [guid, item] : items_) {
    // A file removed from the list leaves the footer ring at once.
    if (item->GetState() != Item::IN_PROGRESS || item->IsTransient() || hidden_.contains(guid)) continue;
    ++active; received += std::max<int64_t>(0, item->GetReceivedBytes());
    if (item->GetTotalBytes() > 0) total += item->GetTotalBytes(); else unknown = true;
    if (!newest || item->GetStartTime() > newest->GetStartTime()) newest = item;
  }
  const double fraction = active == 0 ? 1.0 : unknown || total <= 0 ? -1.0 : std::min(1.0, static_cast<double>(received) / total);
  progress_.Run(active, fraction, newest ? newest->GetFileNameToReportUser().LossyDisplayName() : std::u16string());
}
void DownloadPanel::Observe(Item* item) {
  if (!items_.emplace(item->GetGuid(), item).second) return;
  item->AddObserver(this);
  if (item->GetState() == Item::IN_PROGRESS) in_progress_.insert(item->GetGuid());
}
bool DownloadPanel::Passes(Item* item, bool state, bool category) const {
  if (item->IsTransient() || hidden_.contains(item->GetGuid())) return false;
  if (state && state_ != StateFilter::kAll &&
      !(state_ == StateFilter::kActive ? Active(item) : state_ == StateFilter::kDone ? item->GetState() == Item::COMPLETE : Failed(item))) return false;
  if (category && category_ && sidebar::download_category(Utf8Extension(item)) + 1 != category_) return false;
  if (query_.empty()) return true;
  return sidebar::download_matches(item->GetFileNameToReportUser().BaseName().AsUTF8Unsafe(), std::string(item->GetURL().host()), base::UTF16ToUTF8(query_));
}
// Newest first; history beyond the 200 newest finished files stays out.
std::vector<Item*> DownloadPanel::Listed() const {
  std::vector<Item*> items;
  for (const auto& [guid,item] : items_) if (Passes(item, true, true)) items.push_back(item);
  std::sort(items.begin(), items.end(), [](auto* a, auto* b) {
    return a->GetStartTime() != b->GetStartTime() ? a->GetStartTime() > b->GetStartTime() : a->GetGuid() < b->GetGuid();
  });
  std::vector<Item*> result;size_t history = 0;
  for (auto* item : items) if (Active(item) || history++ < 200) result.push_back(item);
  return result;
}
std::vector<std::string> DownloadPanel::visible_guids() const {
  std::vector<std::string> result;
  for (auto* item : Listed()) result.push_back(item->GetGuid());
  return result;
}
int DownloadPanel::count_for_testing(StateFilter filter) const {
  int n = 0;
  for (const auto& [guid, item] : items_) if (Passes(item, false, true) && (filter == StateFilter::kAll || (filter == StateFilter::kActive ? Active(item) : filter == StateFilter::kDone ? item->GetState() == Item::COMPLETE : Failed(item)))) ++n;
  return n;
}
std::u16string DownloadPanel::folder_for_testing() const { return path_ ? static_cast<std::u16string>(path_->GetViewAccessibility().GetCachedName()) : std::u16string(); }
void DownloadPanel::SetQuery(std::u16string query) {
  query = std::u16string(base::TrimWhitespace(query, base::TRIM_ALL));
  if (query_ == query) return;
  query_ = std::move(query); ScheduleRefresh();
}
void DownloadPanel::SetStateFilter(StateFilter filter) { if (state_ == filter) return; state_ = filter; ScheduleRefresh(); }
void DownloadPanel::SetCategory(uint32_t category) { if (category_ == category) return; category_ = category; ScheduleRefresh(); }
void DownloadPanel::SetChoosing(bool choosing) {
  if (choosing_ == choosing) return;
  choosing_ = choosing; chosen_.clear(); layout_.clear(); ScheduleRefresh();
}
void DownloadPanel::Choose(const std::string& guid, bool chosen) {
  if (!items_.contains(guid)) return;
  if (chosen) chosen_.insert(guid); else chosen_.erase(guid);
  ScheduleRefresh();
}
void DownloadPanel::Refresh() {
  refresh_pending_ = false;
  if (!ui_open()) { timer_.Stop(); rows_.clear(); layout_.clear(); list_ = nullptr; return; }
  const auto listed = Listed();
  // Rows sit under their day: rebuilt only when the groups or files change.
  std::vector<std::string> layout;std::u16string day;
  for (auto* item : listed) { const auto label = DayLabel(item->GetStartTime()); if (label != day) { day = label; layout.push_back("#" + base::UTF16ToUTF8(label)); } layout.push_back(item->GetGuid()); }
  if (layout.empty()) layout.push_back(items_.empty() ? "~none" : "~filtered");
  if (layout != layout_ || list_->children().empty()) {
    layout_ = layout; rows_.clear(); list_->RemoveAllChildViews();
    auto weak = weak_factory_.GetWeakPtr();
    if (listed.empty()) {
      // Design: Brak wyników — „Nic tu nie ma” and a way back to every file.
      auto* empty = list_->AddChildView(std::make_unique<views::View>());
      if (items_.empty()) MakeLabel(empty, T(u"Nie ma jeszcze pobrań w tym profilu."));
      else {
        auto* title = MakeLine(empty, 2, static_cast<int>(PanelScene::Tone::kInk)); SetText(title, T(u"Nic tu nie ma"));
        MakeLabel(empty, query_.empty() ? T(u"Żaden plik nie pasuje do tych filtrów.") : TF(u"Żaden plik nie pasuje do „{}” w tych filtrach.", {query_}));
        auto* actions = empty->AddChildView(scene_->MakeActions(8));
        if (state_ != StateFilter::kAll || category_) {
          auto* all = scene_->AddAction(actions, base::BindRepeating([](base::WeakPtr<DownloadPanel> panel) { if (panel) { panel->state_ = StateFilter::kAll; panel->category_ = 0; panel->ScheduleRefresh(); } }, weak), T(u"Pokaż we wszystkich"));
          scene_->SetActionKind(all, 0);
        }
        auto* reset = scene_->AddAction(actions, base::BindRepeating([](base::WeakPtr<DownloadPanel> panel) {
          if (!panel) return; panel->state_ = StateFilter::kAll; panel->category_ = 0; panel->query_.clear(); if (panel->search_) panel->search_->SetText(u""); panel->ScheduleRefresh(); }, weak), T(u"Wyczyść filtry"));
        scene_->SetActionKind(reset, 2);
      }
      SetSidebarPanelLayout(empty, true, gfx::Insets::VH(48, 24), 12);
    }
    for (const auto& key : layout) {
      if (key.starts_with("~")) continue;
      if (key.starts_with("#")) { auto* label = MakeLine(list_, 7, static_cast<int>(PanelScene::Tone::kMuted)); SetText(label, base::UTF8ToUTF16(key.substr(1))); label->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(12, 12, 4, 12))); continue; }
      const auto& guid = key;
      auto* box = list_->AddChildView(std::make_unique<DownloadRowView>(
          base::BindRepeating([](base::WeakPtr<DownloadPanel> panel,
                                 const std::string& guid, bool open) {
            if (!panel || panel->choosing_) return false;
            if (open) panel->Act(guid, Action::kOpen);
            return true;
          }, weak, guid),
          base::BindRepeating([](base::WeakPtr<DownloadPanel> panel,
                                 const std::string& guid, bool hot) {
            if (!panel) return;
            if (hot) panel->hover_ = guid;
            else if (panel->hover_ == guid) panel->hover_.clear();
            else return;
            panel->ScheduleRefresh();
          }, weak, guid)));
      Row row; row.guid = guid; row.box = box;
      row.tile=box->AddChildView(scene_->MakeFileTile());
      auto* column=box->AddChildView(std::make_unique<views::View>());
      row.title=MakeLine(column,5,static_cast<int>(PanelScene::Tone::kInk));
      box->SetTitle(row.title);
      // Static copies skip event targeting by default; the filename keeps its
      // original full-path tooltip through the native hit-testing adapter.
      row.title->SetCanProcessEventsWithinSubtree(true);
      auto* facts=column->AddChildView(std::make_unique<views::View>());
      row.state=MakeLine(facts,6,static_cast<int>(PanelScene::Tone::kMuted));row.meta=MakeLine(facts,8,static_cast<int>(PanelScene::Tone::kMuted));
      SetSidebarPanelLayout(facts,false,gfx::Insets(),8,row.meta);
      row.progress=column->AddChildView(scene_->MakeProgress());
      SetSidebarPanelLayout(column,true,gfx::Insets(),4);
      auto* buttons=box->AddChildView(std::make_unique<views::View>());
      auto button=[&](std::u16string text,const gfx::VectorIcon& icon,Action action)->views::View*{
        auto callback=base::BindRepeating([](base::WeakPtr<DownloadPanel> panel,std::string guid,Action action){if(panel)panel->Act(std::move(guid),action);},weak,guid,action);
        return scene_->AddIconAction(buttons,std::move(callback),std::move(text),&icon);
      };
      row.pause = button(T(u"Wstrzymaj"), zitter_icons::kPauseIcon, Action::kPauseResume);
      row.cancel = button(T(u"Anuluj"), zitter_icons::kCloseSmallIcon, Action::kCancel);
      row.retry = button(T(u"Pobierz ponownie"), zitter_icons::kReplayIcon, Action::kRetry);
      row.reveal = button(RevealLabel(), zitter_icons::kFolderOpenIcon, Action::kReveal);
      row.more = scene_->AddMoreAction(buttons, base::BindRepeating([](base::WeakPtr<DownloadPanel> panel, std::string guid, views::View* anchor) {
        if (panel) panel->ShowRowMenu(std::move(guid), anchor); }, weak, guid, nullptr), T(u"Więcej"));
      SetSidebarPanelLayout(buttons,false,gfx::Insets(),2);
      SetSidebarPanelLayout(box,false,gfx::Insets::VH(8,12),12,column);
      rows_.push_back(row);
    }
  }
  auto weak = weak_factory_.GetWeakPtr();
  for (auto& row : rows_) {
    auto* item = items_.at(row.guid).get();
    const auto file = DisplayName(item);
    auto name = file.LossyDisplayName();
    std::u16string extension = file.Extension().empty() ? std::u16string() : base::FilePath(file.Extension()).AsUTF16Unsafe().substr(1);
    scene_->SetFileTile(row.tile, extension.empty() ? u"—" : extension);
    // Under the pointer the tile turns into its checkbox: a click starts choosing.
    const bool hot = hover_ == row.guid && !choosing_;
    const bool chosen = chosen_.contains(row.guid);
    scene_->SetFileTileChoice(row.tile, choosing_ || hot, chosen, base::BindRepeating([](base::WeakPtr<DownloadPanel> panel, std::string guid) {
      if (!panel) return;
      if (!panel->choosing_) panel->SetChoosing(true);
      panel->Choose(guid, !panel->chosen_.contains(guid)); }, weak, row.guid));
    static_cast<DownloadRowView*>(row.box.get())->SetLook(chosen ? 2 : hot ? 1 : 0);
    SetText(row.title,name.empty()?T(u"Przygotowywanie pliku…"):name);
    row.title->SetTooltipText(item->GetTargetFilePath().LossyDisplayName());
    const auto rust = RustRow(item);
    const auto tone = rust.tone == 1 ? PanelScene::Tone::kOk : rust.tone == 2 ? PanelScene::Tone::kWarn : rust.tone == 3 ? PanelScene::Tone::kDanger : PanelScene::Tone::kMuted;
    scene_->SetTextStyle(row.state, 6, tone);
    SetText(row.state, base::UTF8ToUTF16(std::string(rust.state)));
    row.state->SetVisible(!rust.state.empty());
    SetText(row.meta, base::UTF8ToUTF16(std::string(rust.meta)));
    const bool active = Active(item);
    const bool safe = !Unsafe(item);
    const bool history_only = IsHistoryOnly(*item);
    // A file that opens reads as a link under the pointer.
    scene_->SetTextStyle(row.title, 5, hot && file_actions_ != FileActions::kNone && safe && !history_only && OnDisk(item) ? PanelScene::Tone::kAccent : PanelScene::Tone::kInk);
    row.progress->GetViewAccessibility().SetName(TF(u"Postęp pobierania: {}", {name}));
    row.progress->SetVisible(active);
    scene_->SetProgressPaused(row.progress, item->IsPaused());
    const double value=item->PercentComplete()<0?-1.0:item->PercentComplete()/100.0;scene_->SetProgress(row.progress,value);
    // While choosing, the checkbox is the row's only control.
    row.pause->SetVisible(!choosing_ && !history_only && safe && (active || item->CanResume()));
    const bool resume = item->IsPaused() || item->GetState() == Item::INTERRUPTED;
    scene_->SetIconAction(row.pause, resume ? T(u"Wznów") : T(u"Wstrzymaj"), resume ? &zitter_icons::kPlayArrowIcon : &zitter_icons::kPauseIcon);
    row.pause->SetEnabled((active && !item->IsPaused()) || item->CanResume());
    row.cancel->SetVisible(!choosing_ && !history_only && (active || item->GetState() == Item::INTERRUPTED));
    row.reveal->SetVisible(!choosing_ && !history_only && file_actions_ != FileActions::kNone && safe && OnDisk(item));
    row.retry->SetVisible(!choosing_ && !history_only && safe && !active && !item->CanResume() && (Failed(item) || item->GetFileExternallyRemoved()));
    row.more->SetVisible(!choosing_);
  }
  RefreshChrome(listed.size(), items_.size());
  static_cast<DownloadListView*>(list_.get())->ContentsChanged();scene_->Schedule();
}
void DownloadPanel::RefreshChrome(size_t shown, size_t total) {
  int64_t bytes = 0, chosen_bytes = 0; size_t all = 0;
  for (const auto& [guid, item] : items_) {
    if (item->IsTransient() || hidden_.contains(guid)) continue;
    ++all; const int64_t size = std::max<int64_t>(0, item->GetTotalBytes() > 0 ? item->GetTotalBytes() : item->GetReceivedBytes());
    bytes += size; if (chosen_.contains(guid)) chosen_bytes += size;
  }
  const bool filtered = !query_.empty() || state_ != StateFilter::kAll || category_;
  // „24 pliki · 3,1 GB”, „4 z 24” while filtered, „3 zaznaczone” while choosing.
  SetText(count_, choosing_ ? Count(chosen_.size(), T(u"zaznaczony"), T(u"zaznaczone"), T(u"zaznaczonych"))
                            : filtered ? TF(u"{} z {}", {base::NumberToString16(shown), base::NumberToString16(all)})
                            : all ? Files(all) + u" · " + Bytes(bytes) : std::u16string());
  scene_->SetTextStyle(count_, 8, choosing_ ? PanelScene::Tone::kInk : PanelScene::Tone::kMuted);
  choose_->SetVisible(!choosing_); folder_->SetVisible(!choosing_ && !!open_folder_); choosing_actions_->SetVisible(choosing_);
  const std::array<std::u16string, 4> states = {T(u"Wszystkie"), T(u"W toku"), T(u"Gotowe"), T(u"Przerwane")};
  for (size_t i = 0; i < chips_.size(); ++i) {
    const auto filter = static_cast<StateFilter>(i);
    scene_->SetActionText(chips_[i], states[i] + u" " + base::NumberToString16(count_for_testing(filter)));
    scene_->SetActionKind(chips_[i], state_ == filter ? 7 : 6);
    chips_[i]->GetViewAccessibility().SetIsSelected(state_ == filter);
  }
  const std::array<std::u16string, 6> kinds = {T(u"Typ"), T(u"Inne"), T(u"Dokumenty"), T(u"Obrazy i wideo"), T(u"Archiwa"), T(u"Aplikacje")};
  const auto& kind = kinds[std::min<size_t>(category_, 5)];
  scene_->SetActionText(type_, kind);
  scene_->SetActionKind(type_, category_ ? 7 : 6);
  type_->GetViewAccessibility().SetName(TF(u"Typ pliku: {}", {category_ ? kind : T(u"wszystkie")}));
  scene_->RefreshSearch(search_);
  footer_->SetVisible(!choosing_); bulk_->SetVisible(choosing_);
  SetText(bulk_size_, chosen_.empty() ? T(u"Zaznacz pliki na liście") : Bytes(chosen_bytes));
  bulk_delete_->SetEnabled(std::ranges::any_of(chosen_, [this](const auto& guid) {
    auto item = items_.find(guid);
    return item != items_.end() && CanDelete(*item->second);
  }));
  // The folder with the home directory as „~”.
  if (get_folder_) {
    auto folder = get_folder_.Run();
    base::FilePath relative;
    const auto home = base::GetHomeDir();
    std::u16string text = home.AppendRelativePath(folder, &relative) ? u"~/" + relative.LossyDisplayName() : folder.LossyDisplayName();
    SetText(path_, text); path_->GetViewAccessibility().SetName(text);
  }
  (void)total;
}
void DownloadPanel::ShowMenu(std::unique_ptr<ui::SimpleMenuModel> model, views::View* anchor) {
  if (!HostWidget() || !anchor) return;
  menu_model_ = std::move(model);
  menu_runner_ = std::make_unique<views::MenuRunner>(menu_model_.get(), views::MenuRunner::NO_FLAGS);
  menu_runner_->RunMenuAt(HostWidget(), nullptr, anchor->GetBoundsInScreen(), views::MenuAnchorPosition::kTopRight,
                          ui::mojom::MenuSourceType::kMouse, gfx::NativeView(), gfx::RoundedCornersF(12));
}
// Design: Okno Pobrane, menu wiersza — what a file allows, then the two removals.
void DownloadPanel::ShowRowMenu(std::string guid, views::View* anchor) {
  if (!items_.contains(guid)) return;
  menu_guid_ = guid;
  if (!anchor) for (const auto& row : rows_) if (row.guid == guid) anchor = row.more;
  auto model = std::make_unique<ui::SimpleMenuModel>(this);
  const bool history_only = IsHistoryOnly(*items_.at(guid));
  if (!history_only && file_actions_ != FileActions::kNone) {
    model->AddItem(kRowOpen, T(u"Otwórz"));
    if (preview_ && OpensInTab(items_.at(guid)->GetTargetFilePath()))
      model->AddItem(kRowPreview, T(u"Otwórz w nowej karcie"));
    model->AddItem(kRowReveal, RevealLabel());
  }
  model->AddItem(kRowCopy, T(u"Kopiuj adres pliku"));
  if (!history_only)
    model->AddItem(kRowRetry, T(u"Pobierz ponownie"));
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItem(kRowRemove, T(u"Usuń z listy"));
  if (CanDelete(*items_.at(guid)))
    model->AddItem(kRowDelete, T(u"Usuń z dysku…"));
  ShowMenu(std::move(model), anchor);
}
void DownloadPanel::ShowTypeMenu(views::View* anchor) {
  // The kinds with how many files each has under the search and state filter.
  std::array<int, 6> counts = {};
  for (const auto& [guid, item] : items_) if (Passes(item, true, false)) { ++counts[0]; ++counts[sidebar::download_category(Utf8Extension(item)) + 1]; }
  auto model = std::make_unique<ui::SimpleMenuModel>(this);
  const std::array<std::pair<uint32_t, std::u16string>, 6> kinds = {{{0, T(u"Wszystkie typy")}, {2, T(u"Dokumenty")}, {3, T(u"Obrazy i wideo")}, {4, T(u"Archiwa")}, {5, T(u"Aplikacje")}, {1, T(u"Inne")}}};
  for (const auto& [kind, label] : kinds) model->AddCheckItem(kTypeBase + static_cast<int>(kind), label + u" · " + base::NumberToString16(counts[kind]));
  ShowMenu(std::move(model), anchor);
}
void DownloadPanel::ShowClearMenu(views::View* anchor) {
  const auto cutoff = base::Time::Now() - base::Days(30);
  std::array<int, 5> counts = {};
  for (const auto& [guid, item] : items_) {
    if (item->IsTransient() || hidden_.contains(guid) || Active(item)) continue;
    counts[0] += item->GetState() == Item::COMPLETE; counts[1] += Failed(item); counts[2] += item->GetStartTime() < cutoff;
    counts[3] += item->GetState() == Item::COMPLETE && item->GetFileExternallyRemoved(); ++counts[4];
  }
  auto model = std::make_unique<ClearMenuModel>(this);
  auto add = [&](Clear what, std::u16string label) { const int n = counts[static_cast<size_t>(what)]; model->AddItem(kClearBase + static_cast<int>(what), label + u" · " + base::NumberToString16(n)); };
  add(Clear::kDone, T(u"Wyczyść wszystkie gotowe"));
  add(Clear::kFailed, T(u"Usuń przerwane i anulowane"));
  add(Clear::kOlderThan30Days, T(u"Usuń starsze niż 30 dni"));
  add(Clear::kMissing, T(u"Usuń te, których nie ma na dysku"));
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  add(Clear::kAll, T(u"Wyczyść całą listę"));
  model->SetStrong(kClearBase + static_cast<int>(Clear::kAll));
  ShowMenu(std::move(model), anchor);
}
bool DownloadPanel::IsCommandIdChecked(int id) const { return id >= kTypeBase && id < kClearBase && static_cast<uint32_t>(id - kTypeBase) == category_; }
bool DownloadPanel::IsCommandIdEnabled(int id) const {
  if (id >= kClearBase || id >= kTypeBase) return true;
  auto found = items_.find(menu_guid_);
  if (found == items_.end()) return false;
  Item* item = found->second;
  const bool safe = !Unsafe(item);
  switch (id) {
    case kRowOpen: case kRowReveal: case kRowPreview: return !IsHistoryOnly(*item) && file_actions_ != FileActions::kNone && safe && OnDisk(item);
    case kRowCopy: return item->GetURL().is_valid();
    case kRowRetry: return !IsHistoryOnly(*item) && safe && !Active(item) && (item->CanResume() || Failed(item) || item->GetFileExternallyRemoved());
    case kRowRemove: return true;
    case kRowDelete: return CanDelete(*item);
  }
  return false;
}
void DownloadPanel::ExecuteCommand(int id, int) {
  if (id >= kClearBase) { ClearList(static_cast<Clear>(id - kClearBase)); return; }
  if (id >= kTypeBase) { SetCategory(static_cast<uint32_t>(id - kTypeBase)); return; }
  static constexpr std::array<Action, 6> kActions = {Action::kOpen, Action::kReveal, Action::kCopyLink, Action::kRetry, Action::kRemove, Action::kDelete};
  if (id == kRowPreview) Act(menu_guid_, Action::kPreview);
  else if (id >= kRowOpen && id <= kRowDelete) Act(menu_guid_, kActions[id - kRowOpen]);
}
void DownloadPanel::OpenFolder() {
  if (open_folder_)
    open_folder_.Run();
}
void DownloadPanel::RemoveChosen() {
  std::vector<std::string> guids;
  for (const auto& guid : chosen_) if (items_.contains(guid)) guids.push_back(guid);
  if (guids.empty()) return;
  SetChoosing(false); RemoveLater(std::move(guids));
}
void DownloadPanel::SetFileDeletionPolicy(CanDeleteFile can_delete,
                                          DeleteFile delete_file) {
  can_delete_file_ = std::move(can_delete);
  delete_file_ = std::move(delete_file);
}
void DownloadPanel::SetHistoryOnlyPolicy(
    base::RepeatingCallback<bool(const download::DownloadItem&)> history_only) {
  history_only_ = std::move(history_only);
}

bool DownloadPanel::IsHistoryOnly(const download::DownloadItem& item) const {
  return history_only_ && history_only_.Run(item);
}

bool DownloadPanel::CanDelete(const Item& item) const {
  return file_actions_ == FileActions::kOpenRevealAndDelete &&
         (!can_delete_file_ || can_delete_file_.Run(item));
}
void DownloadPanel::DeleteChosen() {
  std::vector<std::string> guids(chosen_.begin(), chosen_.end());
  std::erase_if(guids, [this](const auto& guid) {
    auto item = items_.find(guid);
    return item == items_.end() || !CanDelete(*item->second);
  });
  if (guids.empty() || !confirm_) return;
  // Design: Potwierdzenie — no way back is offered, so the warning says so.
  std::vector<std::u16string> names;
  for (const auto& guid : guids) names.push_back(items_.at(guid)->GetFileNameToReportUser().LossyDisplayName());
  std::u16string detail = names.front();
  if (names.size() == 2) detail = TF(u"{} i {}", {names[0], names[1]});
  else if (names.size() > 2) detail = TF(u"{}, {} i {}", {names[0], names[1], Count(names.size() - 2, T(u"inny"), T(u"inne"), T(u"innych"))});
  const bool one = guids.size() == 1;
  confirm_.Run(HostWidget(), one ? T(u"Usunąć plik z dysku?") : TF(u"Usunąć {} z dysku?", {Files(guids.size())}), std::move(detail),
      one ? T(u"Ten plik zniknie z dysku i z tej listy.") : T(u"Te pliki znikną z dysku i z tej listy."), T(u"Usuń z dysku"),
      base::BindOnce([](base::WeakPtr<DownloadPanel> panel, std::vector<std::string> guids, bool yes) {
        if (!panel || !yes) return; panel->SetChoosing(false); panel->Delete(std::move(guids)); }, model_weak_factory_.GetWeakPtr(), std::move(guids)));
}
void DownloadPanel::ClearList(Clear what) {
  const auto cutoff = base::Time::Now() - base::Days(30);
  std::vector<std::string> guids;
  for (const auto& [guid, item] : items_) {
    if (item->IsTransient() || hidden_.contains(guid) || Active(item)) continue;
    const bool take = what == Clear::kAll || (what == Clear::kDone && item->GetState() == Item::COMPLETE) || (what == Clear::kFailed && Failed(item)) ||
        (what == Clear::kOlderThan30Days && item->GetStartTime() < cutoff) || (what == Clear::kMissing && item->GetState() == Item::COMPLETE && item->GetFileExternallyRemoved());
    if (take) guids.push_back(guid);
  }
  if (!guids.empty()) RemoveLater(std::move(guids));
}
// Removal from the list is undoable for as long as its toast stays (6 s). A
// file still arriving, or cut off midway, then goes from the disk too:
// Chromium's Remove() discards the partial file with the transfer.
void DownloadPanel::RemoveLater(std::vector<std::string> guids) {
  CommitRemoval();
  hidden_.insert(guids.begin(), guids.end());
  for (const auto& guid : guids) chosen_.erase(guid);
  const uint64_t batch = ++removal_batch_;
  removal_timer_.Start(FROM_HERE, base::Seconds(7), base::BindOnce(&DownloadPanel::CommitRemoval, model_weak_factory_.GetWeakPtr()));
  if (removed_) removed_.Run(static_cast<int>(guids.size()), base::BindOnce(&DownloadPanel::UndoRemoval, model_weak_factory_.GetWeakPtr(), batch));
  ScheduleRefresh(); ReportProgress();
}
void DownloadPanel::CommitRemoval() {
  removal_timer_.Stop();
  const auto hidden = std::move(hidden_); hidden_.clear();
  for (const auto& guid : hidden) if (auto found = items_.find(guid); found != items_.end()) found->second->Remove();
}
void DownloadPanel::UndoRemoval(uint64_t batch) {
  if (batch != removal_batch_ || hidden_.empty()) return;
  removal_timer_.Stop(); hidden_.clear(); layout_.clear(); ScheduleRefresh();
}
void DownloadPanel::Delete(std::vector<std::string> guids) {
  for (const auto& guid : guids) {
    auto found = items_.find(guid);
    if (found == items_.end()) continue;
    Item* item = found->second;
    if (!CanDelete(*item))
      continue;
    if (delete_file_ || (OnDisk(item) && !Unsafe(item))) {
      // The user already confirmed this deletion. Complete it in its owning
      // context even if the panel has since switched to another profile.
      auto done = base::BindOnce(
          [](base::WeakPtr<content::BrowserContext> context,
             const std::string& guid, const base::FilePath& path, bool deleted) {
            if (!deleted || !context || context->ShutdownStarted())
              return;
            auto* item = context->GetDownloadManager()->GetDownloadByGuid(guid);
            if (item && (item->GetFullPath() == path ||
                         item->GetFileExternallyRemoved()))
              item->Remove();
          }, manager_->GetBrowserContext()->GetWeakPtr(), guid, item->GetFullPath());
      if (delete_file_)
        delete_file_.Run(*item, std::move(done));
      else
        item->DeleteFile(std::move(done));
      continue;
    }
    // A partial file goes with its transfer; one already gone only leaves the list.
    if (Active(item) || item->GetState() == Item::INTERRUPTED) item->Cancel(true);
    if (items_.contains(guid)) items_.at(guid)->Remove();
  }
}
bool DownloadPanel::Act(std::string guid, Action action) {
  auto found = items_.find(guid);
  if (found == items_.end()) return false;
  auto* item = found->second.get();
  switch (action) {
    case Action::kCancel:
      if (IsHistoryOnly(*item) || (!Active(item) && item->GetState() != Item::INTERRUPTED)) return false;
      item->Cancel(true); break;
    case Action::kPauseResume:
      if (IsHistoryOnly(*item) || Unsafe(item)) return false;
      if (item->IsPaused() || item->GetState() == Item::INTERRUPTED) {
        if (!item->CanResume()) return false;
        item->Resume(true);
      } else if (Active(item)) item->Pause();
      else return false;
      break;
    case Action::kReveal: case Action::kOpen: case Action::kPreview:
      if (file_actions_ == FileActions::kNone || IsHistoryOnly(*item) || Unsafe(item) || !OnDisk(item)) return false;
      if (action == Action::kReveal) item->ShowDownloadInShell();
      else if (action == Action::kOpen) item->OpenDownload();
      else if (preview_ && OpensInTab(item->GetTargetFilePath())) preview_.Run(net::FilePathToFileURL(item->GetTargetFilePath()));
      else return false;
      break;
    case Action::kCopyLink:
      if (!item->GetURL().is_valid()) return false;
      ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste).WriteText(base::UTF8ToUTF16(item->GetURL().spec()));
      break;
    case Action::kRetry:
      if (IsHistoryOnly(*item) || Unsafe(item) || Active(item)) return false;
      if (item->CanResume()) { item->Resume(true); break; }
      if (!redownload_ || !(Failed(item) || item->GetFileExternallyRemoved())) return false;
      redownload_.Run(item->GetURL()); break;
    case Action::kRemove:
      RemoveLater({guid}); break;
    case Action::kDelete: {
      if (!CanDelete(*item) || !confirm_) return false;
      chosen_ = {guid}; DeleteChosen(); chosen_.clear(); break;
    }
  }
  ScheduleRefresh(); return true;
}
void DownloadPanel::ScheduleRefresh() {
  if (refresh_pending_ || !ui_open()) return;
  refresh_pending_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE, base::BindOnce(&DownloadPanel::Refresh, weak_factory_.GetWeakPtr()));
}
void DownloadPanel::OnDownloadCreated(content::DownloadManager*, Item* item) {
  Observe(item);
  if (initialized_ && started_ && item->GetState() == Item::IN_PROGRESS && !item->IsTransient())
    started_.Run(item->GetFileNameToReportUser().LossyDisplayName());
  ReportProgress(); ScheduleRefresh();
}
void DownloadPanel::OnManagerInitialized() { initialized_ = true; ReportProgress(); ScheduleRefresh(); }
void DownloadPanel::ManagerGoingDown(content::DownloadManager*) { Disconnect(); }
void DownloadPanel::OnDownloadUpdated(Item* item) {
  const auto guid = item->GetGuid();
  bool finished = false;
  if (item->GetState() == Item::IN_PROGRESS) in_progress_.insert(guid);
  else finished = in_progress_.erase(guid) && item->GetState() == Item::COMPLETE && !Unsafe(item);
  ReportProgress();
  if (finished && completed_) completed_.Run(guid, item->GetFileNameToReportUser().LossyDisplayName());
  ScheduleRefresh();
}
void DownloadPanel::OnDownloadRemoved(Item* item) { item->RemoveObserver(this); items_.erase(item->GetGuid()); in_progress_.erase(item->GetGuid()); chosen_.erase(item->GetGuid()); hidden_.erase(item->GetGuid()); ReportProgress(); ScheduleRefresh(); }
void DownloadPanel::OnDownloadDestroyed(Item* item) { OnDownloadRemoved(item); }
}  // namespace zitter::prototype
