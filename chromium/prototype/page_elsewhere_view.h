// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CHROMIUM_PROTOTYPE_PAGE_ELSEWHERE_VIEW_H_
#define ZITTER_CHROMIUM_PROTOTYPE_PAGE_ELSEWHERE_VIEW_H_

#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "ui/views/view.h"

namespace zitter::sidebar {
struct DesignPalette;
}

namespace zitter::prototype {

// Shown in place of a tab whose page is on screen in another window: windows
// share their tabs, but a page can be in one of them at a time. It matches
// CrashedPageView's card.
class PageElsewhereView final : public views::View {
  METADATA_HEADER(PageElsewhereView, views::View)

 public:
  PageElsewhereView(base::RepeatingCallback<sidebar::DesignPalette()> palette,
                    base::RepeatingClosure show_here);
  ~PageElsewhereView() override;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;
  void Layout(PassKey) override;
  void OnThemeChanged() override;
  void RequestFocus() override;

 private:
  class ShowButton;

  gfx::Rect CardBounds() const;

  base::RepeatingCallback<sidebar::DesignPalette()> palette_;
  const std::u16string title_;
  raw_ptr<ShowButton> show_ = nullptr;
};

}  // namespace zitter::prototype

#endif  // ZITTER_CHROMIUM_PROTOTYPE_PAGE_ELSEWHERE_VIEW_H_
