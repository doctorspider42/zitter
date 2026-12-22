// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "chromium/prototype/page_elsewhere_view.h"

#include <algorithm>
#include <utility>

#include "chromium/prototype/i18n.h"
#include "chromium/prototype/sidebar_scene.rs.h"
#include "chromium/prototype/toolbar_menu.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"

namespace zitter::prototype {

namespace {

constexpr int kCardWidth = 480;
constexpr int kPadding = 32;
constexpr int kRadius = 20;
constexpr int kSymbol = 44;
constexpr int kButtonHeight = 32;
// Two overlapping windows, 16 × 16.
constexpr char kWindowsIcon[] =
    "M2 3.33H9.33V8.67H2ZM12 6.67H14V12.67H6V11.33";
constexpr char kShowIcon[] = "M12.67 3.33L4 12M4 6V12H10";

gfx::FontList TitleFont() { return DesignFont(2, 26, 600); }
gfx::FontList ButtonFont() { return DesignFont(2, 13, 600); }

int TextHeight(const std::u16string& text, const gfx::FontList& font, int width) {
  int w = width, h = 0;
  gfx::Canvas::SizeStringInt(text, font, &w, &h, 0, gfx::Canvas::MULTI_LINE);
  return h;
}

}  // namespace

// The view's one action: a primary pill (design: Button, zt-btn-primary).
class PageElsewhereView::ShowButton final : public views::Button {
  METADATA_HEADER(ShowButton, views::Button)

 public:
  ShowButton(PressedCallback callback, PageElsewhereView* owner)
      : views::Button(std::move(callback)), owner_(owner) {
    text_ = T(u"Pokaż tutaj");
    GetViewAccessibility().SetName(text_);
    SetPreferredSize(gfx::Size(
        gfx::GetStringWidth(text_, ButtonFont()) + 16 + 8 + 2 * 16, kButtonHeight));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const auto palette = owner_->palette_.Run();
    const gfx::RectF box(GetLocalBounds());
    FillRound(canvas, box, box.height() / 2, palette.accent);
    if (HasFocus() || GetState() == STATE_HOVERED || GetState() == STATE_PRESSED)
      FillRound(canvas, box, box.height() / 2, SkColorSetA(palette.on_accent, 0x1F));
    StrokeIcon(canvas, kShowIcon, gfx::RectF(16, (height() - 16) / 2.f, 16, 16),
               palette.on_accent);
    canvas->DrawStringRectWithFlags(text_, ButtonFont(), palette.on_accent,
                                    gfx::Rect(40, 0, width() - 40, height()),
                                    gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void OnFocus() override { views::Button::OnFocus(); SchedulePaint(); }
  void OnBlur() override { views::Button::OnBlur(); SchedulePaint(); }

 private:
  raw_ptr<PageElsewhereView> owner_;
  std::u16string text_;
};

BEGIN_METADATA(PageElsewhereView, ShowButton)
END_METADATA

PageElsewhereView::PageElsewhereView(
    base::RepeatingCallback<sidebar::DesignPalette()> palette,
    base::RepeatingClosure show_here)
    : palette_(std::move(palette)), title_(T(u"Ta karta jest w innym oknie")) {
  show_ = AddChildView(std::make_unique<ShowButton>(
      base::BindRepeating([](base::RepeatingClosure show, const ui::Event&) {
        show.Run();
      }, std::move(show_here)),
      this));
  GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
  GetViewAccessibility().SetName(title_);
}

PageElsewhereView::~PageElsewhereView() = default;

void PageElsewhereView::RequestFocus() {
  show_->RequestFocus();
}

gfx::Rect PageElsewhereView::CardBounds() const {
  const int width = std::min(kCardWidth, std::max(0, this->width() - 2 * 24));
  const int inner = std::max(0, width - 2 * kPadding);
  const int height = kPadding + kSymbol + 20 + TextHeight(title_, TitleFont(), inner) +
                     24 + kButtonHeight + kPadding;
  return gfx::Rect((this->width() - width) / 2,
                   std::max(0, (this->height() - height) / 2), width, height);
}

void PageElsewhereView::Layout(PassKey) {
  const gfx::Rect card = CardBounds();
  const int inner = std::max(0, card.width() - 2 * kPadding);
  const gfx::Size button = show_->GetPreferredSize();
  show_->SetBounds(card.x() + kPadding, card.bottom() - kPadding - button.height(),
                   std::min(button.width(), inner), button.height());
}

void PageElsewhereView::OnThemeChanged() {
  views::View::OnThemeChanged();
  SchedulePaint();
}

void PageElsewhereView::OnPaint(gfx::Canvas* canvas) {
  const auto palette = palette_.Run();
  canvas->DrawColor(palette.bg_base);
  const gfx::Rect card = CardBounds();
  FillRound(canvas, gfx::RectF(card), kRadius, palette.line);
  gfx::RectF inside(card);
  inside.Inset(1);
  FillRound(canvas, inside, kRadius - 1, palette.bg_raised);

  const int x = card.x() + kPadding;
  const int y = card.y() + kPadding;
  const int inner = std::max(0, card.width() - 2 * kPadding);
  FillRound(canvas, gfx::RectF(x, y, kSymbol, kSymbol), 13, palette.accent_soft);
  StrokeIcon(canvas, kWindowsIcon, gfx::RectF(x + 12, y + 12, 20, 20), palette.accent_ink);
  canvas->DrawStringRectWithFlags(
      title_, TitleFont(), palette.ink,
      gfx::Rect(x, y + kSymbol + 20, inner, TextHeight(title_, TitleFont(), inner)),
      gfx::Canvas::MULTI_LINE | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

BEGIN_METADATA(PageElsewhereView)
END_METADATA

}  // namespace zitter::prototype
