// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#ifndef ZITTER_CHROMIUM_PROTOTYPE_DCOMP_SLIDE_WIN_H_
#define ZITTER_CHROMIUM_PROTOTYPE_DCOMP_SLIDE_WIN_H_

#include <windows.h>

#include <memory>

#include "base/time/time.h"
#include "ui/gfx/geometry/rect.h"

class SkBitmap;

namespace zitter::prototype {

// Slides a snapshot across a window region with a DirectComposition animation.
// DWM runs the animation at the display's refresh rate, so a busy browser UI
// thread cannot drop its frames. The visual tree sits above the window's
// Chromium child window (a topmost composition target on the top-level HWND).
//
// `backdrop` covers `frame` and stays put; `content` starts `from_x` pixels
// to the side and eases out to rest, clipped to `frame`. Both bitmaps are N32
// premultiplied, sized in physical pixels; `frame` is in client pixels.
class DCompSlide {
 public:
  // Null when the device or the window's composition target is unavailable.
  static std::unique_ptr<DCompSlide> Create(HWND window);
  virtual ~DCompSlide() = default;

  virtual bool Show(const gfx::Rect& frame,
                    const SkBitmap& backdrop,
                    const SkBitmap& content,
                    float from_x,
                    base::TimeDelta duration) = 0;
  // Removes the visuals; the window shows its own contents again.
  virtual void Hide() = 0;
  virtual bool visible() const = 0;
};

}  // namespace zitter::prototype

#endif  // ZITTER_CHROMIUM_PROTOTYPE_DCOMP_SLIDE_WIN_H_
