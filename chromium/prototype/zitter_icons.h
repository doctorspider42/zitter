// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Portions redrawn from Lucide (https://lucide.dev), ISC License; see
// third_party/lucide/LICENSE.
//
// Zitter's line icon set (design: "Zitter icons"): a 16 px grid, a 1.6 px
// round stroke and rounded corners, painted in the caller's color. Names match
// the Chromium vector icons they replace, so a call site swaps
// `vector_icons::kFooIcon` for `zitter_icons::kFooIcon` and nothing else.
// The sidebar scene draws the same geometry in Rust (sidebar_scene.rs, `icon_path`).
#ifndef ZITTER_CHROMIUM_PROTOTYPE_ZITTER_ICONS_H_
#define ZITTER_CHROMIUM_PROTOTYPE_ZITTER_ICONS_H_

#include "ui/gfx/vector_icon_types.h"

namespace zitter_icons {
namespace internal {
using namespace gfx;  // Path commands only; nothing leaves this namespace.

#define ZITTER_ICON(name, ...)                                              \
  inline constexpr PathElement k##name##Path[] = {CANVAS_DIMENSIONS, 16,    \
                                                  STROKE, 1.6f, __VA_ARGS__}; \
  inline constexpr VectorIconRep k##name##Rep[] = {{k##name##Path}};        \
  inline constexpr VectorIcon k##name##Icon(k##name##Rep, 1, "zitter_" #name);

// A slash over an icon that is switched off (camera off, mic off, …).
#define ZITTER_SLASH MOVE_TO, 2, 2, LINE_TO, 14, 14

// Navigation.
ZITTER_ICON(ArrowBack, MOVE_TO, 9.75f, 4.25f, LINE_TO, 6, 8, LINE_TO, 9.75f, 11.75f)
ZITTER_ICON(ArrowForward, MOVE_TO, 6.25f, 4.25f, LINE_TO, 10, 8, LINE_TO, 6.25f, 11.75f)
ZITTER_ICON(KeyboardArrowDown, MOVE_TO, 4.5f, 6.25f, LINE_TO, 8, 9.75f, LINE_TO, 11.5f, 6.25f)
ZITTER_ICON(KeyboardArrowUp, MOVE_TO, 4.5f, 9.75f, LINE_TO, 8, 6.25f, LINE_TO, 11.5f, 9.75f)
ZITTER_ICON(Refresh,
            MOVE_TO, 13.33f, 8, ARC_TO, 5.33f, 5.33f, 0, 1, 1, 11.77f, 4.23f,
            LINE_TO, 13.33f, 5.67f, MOVE_TO, 13.33f, 2.67f, V_LINE_TO, 5.67f,
            H_LINE_TO, 10.33f)
ZITTER_ICON(Replay,
            MOVE_TO, 2.67f, 8, ARC_TO, 5.33f, 5.33f, 0, 1, 0, 4.23f, 4.23f,
            LINE_TO, 2.67f, 5.67f, MOVE_TO, 2.67f, 2.67f, V_LINE_TO, 5.67f,
            H_LINE_TO, 5.67f)
ZITTER_ICON(Search, CIRCLE, 7, 7, 4.5f, MOVE_TO, 10.4f, 10.4f, LINE_TO, 13.5f, 13.5f)
ZITTER_ICON(OpenInNewFlippable, FLIPS_IN_RTL,
            MOVE_TO, 9.5f, 2.5f, H_LINE_TO, 13.5f, V_LINE_TO, 6.5f,
            MOVE_TO, 13.5f, 2.5f, LINE_TO, 8, 8,
            MOVE_TO, 12, 9.5f, V_LINE_TO, 12, ARC_TO, 1.5f, 1.5f, 0, 0, 1, 10.5f, 13.5f,
            H_LINE_TO, 4, ARC_TO, 1.5f, 1.5f, 0, 0, 1, 2.5f, 12, V_LINE_TO, 5.5f,
            ARC_TO, 1.5f, 1.5f, 0, 0, 1, 4, 4, H_LINE_TO, 6.5f)
ZITTER_ICON(BackToTab,
            ROUND_RECT, 2.5f, 3, 11, 10, 2,
            MOVE_TO, 10, 6, LINE_TO, 6.5f, 9.5f,
            MOVE_TO, 6.5f, 6.5f, V_LINE_TO, 9.5f, H_LINE_TO, 9.5f)

// Closing and editing.
ZITTER_ICON(Add2, MOVE_TO, 8, 3.5f, V_LINE_TO, 12.5f, MOVE_TO, 3.5f, 8, H_LINE_TO, 12.5f)
ZITTER_ICON(Close, MOVE_TO, 4, 4, LINE_TO, 12, 12, MOVE_TO, 12, 4, LINE_TO, 4, 12)
ZITTER_ICON(CloseSmall, MOVE_TO, 5, 5, LINE_TO, 11, 11, MOVE_TO, 11, 5, LINE_TO, 5, 11)
ZITTER_ICON(Edit,
            MOVE_TO, 10.5f, 2.75f, LINE_TO, 13.25f, 5.5f, LINE_TO, 5.5f, 13.25f,
            H_LINE_TO, 2.75f, V_LINE_TO, 10.5f, CLOSE,
            MOVE_TO, 9, 4.25f, LINE_TO, 11.75f, 7)
ZITTER_ICON(ContentCopy,
            ROUND_RECT, 5.5f, 5.5f, 8, 8, 1.5f,
            MOVE_TO, 2.5f, 10.5f, V_LINE_TO, 4, ARC_TO, 1.5f, 1.5f, 0, 0, 1, 4, 2.5f,
            H_LINE_TO, 10.5f)
ZITTER_ICON(ContentPaste,
            MOVE_TO, 5.5f, 3, H_LINE_TO, 4.5f, ARC_TO, 1.5f, 1.5f, 0, 0, 0, 3, 4.5f,
            V_LINE_TO, 12.5f, ARC_TO, 1.5f, 1.5f, 0, 0, 0, 4.5f, 14, H_LINE_TO, 11.5f,
            ARC_TO, 1.5f, 1.5f, 0, 0, 0, 13, 12.5f, V_LINE_TO, 4.5f,
            ARC_TO, 1.5f, 1.5f, 0, 0, 0, 11.5f, 3, H_LINE_TO, 10.5f,
            ROUND_RECT, 5.5f, 1.75f, 5, 2.5f, 0.8f)
ZITTER_ICON(ContentPasteOff,
            MOVE_TO, 5.5f, 3, H_LINE_TO, 4.5f, ARC_TO, 1.5f, 1.5f, 0, 0, 0, 3, 4.5f,
            V_LINE_TO, 12.5f, ARC_TO, 1.5f, 1.5f, 0, 0, 0, 4.5f, 14, H_LINE_TO, 11.5f,
            ARC_TO, 1.5f, 1.5f, 0, 0, 0, 13, 12.5f, V_LINE_TO, 4.5f,
            ARC_TO, 1.5f, 1.5f, 0, 0, 0, 11.5f, 3, H_LINE_TO, 10.5f,
            ROUND_RECT, 5.5f, 1.75f, 5, 2.5f, 0.8f, ZITTER_SLASH)
ZITTER_ICON(Checklist,
            MOVE_TO, 2.5f, 4.5f, LINE_TO, 3.75f, 5.75f, LINE_TO, 6, 3.5f,
            MOVE_TO, 2.5f, 10.5f, LINE_TO, 3.75f, 11.75f, LINE_TO, 6, 9.5f,
            MOVE_TO, 8.5f, 4.75f, H_LINE_TO, 13.5f, MOVE_TO, 8.5f, 10.75f, H_LINE_TO, 13.5f)
ZITTER_ICON(Code,
            MOVE_TO, 5.5f, 4.5f, LINE_TO, 2, 8, LINE_TO, 5.5f, 11.5f,
            MOVE_TO, 10.5f, 4.5f, LINE_TO, 14, 8, LINE_TO, 10.5f, 11.5f)
ZITTER_ICON(Link,
            MOVE_TO, 6.67f, 9, R_ARC_TO, 3, 3, 0, 0, 0, 4.27f, 0.27f,
            R_LINE_TO, 1.87f, -1.87f, R_ARC_TO, 3, 3, 0, 0, 0, -4.27f, -4.27f,
            R_LINE_TO, -0.87f, 0.87f,
            MOVE_TO, 9.33f, 7, R_ARC_TO, 3, 3, 0, 0, 0, -4.27f, -0.27f,
            R_LINE_TO, -1.87f, 1.87f, R_ARC_TO, 3, 3, 0, 0, 0, 4.27f, 4.27f,
            R_LINE_TO, 0.87f, -0.87f)
ZITTER_ICON(Tune,
            MOVE_TO, 2.67f, 4.67f, H_LINE_TO, 8, MOVE_TO, 10.67f, 4.67f, H_LINE_TO, 13.33f,
            MOVE_TO, 2.67f, 8, H_LINE_TO, 4.67f, MOVE_TO, 7.33f, 8, H_LINE_TO, 13.33f,
            MOVE_TO, 2.67f, 11.33f, H_LINE_TO, 9.33f, MOVE_TO, 12, 11.33f, H_LINE_TO, 13.33f,
            CIRCLE, 9.33f, 4.67f, 1.33f, CIRCLE, 6, 8, 1.33f, CIRCLE, 10.67f, 11.33f, 1.33f)
ZITTER_ICON(StarOld,
            MOVE_TO, 8, 2.5f, LINE_TO, 9.53f, 6.2f, LINE_TO, 13.52f, 6.51f,
            LINE_TO, 10.47f, 9.1f, LINE_TO, 11.41f, 12.99f, LINE_TO, 8, 10.9f,
            LINE_TO, 4.59f, 12.99f, LINE_TO, 5.53f, 9.1f, LINE_TO, 2.48f, 6.51f,
            LINE_TO, 6.47f, 6.2f, CLOSE)

// Files and folders.
ZITTER_ICON(Download,
            MOVE_TO, 8, 2.5f, V_LINE_TO, 9.5f, MOVE_TO, 4.75f, 6.5f, LINE_TO, 8, 9.75f,
            LINE_TO, 11.25f, 6.5f, MOVE_TO, 3, 13, H_LINE_TO, 13)
ZITTER_ICON(FileDownloadOff,
            MOVE_TO, 8, 2.5f, V_LINE_TO, 9.5f, MOVE_TO, 4.75f, 6.5f, LINE_TO, 8, 9.75f,
            LINE_TO, 11.25f, 6.5f, MOVE_TO, 3, 13, H_LINE_TO, 13, ZITTER_SLASH)
ZITTER_ICON(FolderFilled,
            MOVE_TO, 2.5f, 4.5f, ARC_TO, 1, 1, 0, 0, 1, 3.5f, 3.5f, H_LINE_TO, 6.2f,
            LINE_TO, 7.6f, 5, H_LINE_TO, 12.5f, ARC_TO, 1, 1, 0, 0, 1, 13.5f, 6,
            V_LINE_TO, 11.5f, ARC_TO, 1, 1, 0, 0, 1, 12.5f, 12.5f, H_LINE_TO, 3.5f,
            ARC_TO, 1, 1, 0, 0, 1, 2.5f, 11.5f, CLOSE)
ZITTER_ICON(FolderOpen,
            MOVE_TO, 2.5f, 11, V_LINE_TO, 4.5f, ARC_TO, 1, 1, 0, 0, 1, 3.5f, 3.5f,
            H_LINE_TO, 6.2f, LINE_TO, 7.6f, 5, H_LINE_TO, 10.5f,
            ARC_TO, 1, 1, 0, 0, 1, 11.5f, 6, V_LINE_TO, 7,
            MOVE_TO, 2.5f, 12.5f, LINE_TO, 4.3f, 7.6f, H_LINE_TO, 14.2f,
            LINE_TO, 12.4f, 12.5f, CLOSE)
ZITTER_ICON(Database,
            MOVE_TO, 2.5f, 4, ARC_TO, 5.5f, 2, 0, 1, 0, 13.5f, 4,
            ARC_TO, 5.5f, 2, 0, 1, 0, 2.5f, 4,
            V_LINE_TO, 12, ARC_TO, 5.5f, 2, 0, 0, 0, 13.5f, 12, V_LINE_TO, 4,
            MOVE_TO, 2.5f, 8, ARC_TO, 5.5f, 2, 0, 0, 0, 13.5f, 8)
ZITTER_ICON(FontDownload,
            MOVE_TO, 3.5f, 13, LINE_TO, 8, 3, LINE_TO, 12.5f, 13,
            MOVE_TO, 5.3f, 9.5f, H_LINE_TO, 10.7f)
ZITTER_ICON(Photo,
            ROUND_RECT, 2.5f, 2.5f, 11, 11, 2, CIRCLE, 6, 6, 1.25f,
            MOVE_TO, 3, 13, LINE_TO, 10, 6.5f, LINE_TO, 13.5f, 10)

// Security and identity.
ZITTER_ICON(Lock,
            ROUND_RECT, 3.5f, 7, 9, 6.5f, 1.5f,
            MOVE_TO, 5.5f, 7, V_LINE_TO, 5, ARC_TO, 2.5f, 2.5f, 0, 0, 1, 10.5f, 5,
            V_LINE_TO, 7)
ZITTER_ICON(PasswordManager,
            CIRCLE, 5.5f, 10.5f, 3, MOVE_TO, 7.6f, 8.4f, LINE_TO, 13, 3,
            MOVE_TO, 11, 5, LINE_TO, 12.5f, 6.5f, MOVE_TO, 9.5f, 6.5f, LINE_TO, 10.75f, 7.75f)
ZITTER_ICON(Passkey,
            CIRCLE, 6, 5, 2.5f, MOVE_TO, 1.5f, 13.5f, ARC_TO, 4.5f, 4.5f, 0, 0, 1, 9, 10.3f,
            CIRCLE, 12, 8.5f, 1.5f, MOVE_TO, 12, 10, V_LINE_TO, 14, MOVE_TO, 12, 12.25f,
            H_LINE_TO, 13.5f)
ZITTER_ICON(Visibility,
            MOVE_TO, 1.5f, 8, CUBIC_TO, 3, 4.8f, 5.3f, 3.5f, 8, 3.5f,
            CUBIC_TO, 10.7f, 3.5f, 13, 4.8f, 14.5f, 8,
            CUBIC_TO, 13, 11.2f, 10.7f, 12.5f, 8, 12.5f,
            CUBIC_TO, 5.3f, 12.5f, 3, 11.2f, 1.5f, 8, CLOSE, CIRCLE, 8, 8, 2)
ZITTER_ICON(VisibilityOff,
            MOVE_TO, 1.5f, 8, CUBIC_TO, 3, 4.8f, 5.3f, 3.5f, 8, 3.5f,
            CUBIC_TO, 10.7f, 3.5f, 13, 4.8f, 14.5f, 8,
            CUBIC_TO, 13, 11.2f, 10.7f, 12.5f, 8, 12.5f,
            CUBIC_TO, 5.3f, 12.5f, 3, 11.2f, 1.5f, 8, CLOSE, CIRCLE, 8, 8, 2, ZITTER_SLASH)

// Media and devices (site permissions, picture in picture).
#define ZITTER_BELL                                                          \
  MOVE_TO, 4, 6.33f, ARC_TO, 4, 4, 0, 0, 1, 12, 6.33f,                       \
      CUBIC_TO, 12, 10, 13.67f, 11.33f, 13.67f, 11.33f, H_LINE_TO, 2.33f,    \
      CUBIC_TO, 2.33f, 11.33f, 4, 10, 4, 6.33f, CLOSE, MOVE_TO, 6.67f, 13.33f, \
      ARC_TO, 1.55f, 1.55f, 0, 0, 0, 9.33f, 13.33f
ZITTER_ICON(Notifications, ZITTER_BELL)
ZITTER_ICON(NotificationsOff, ZITTER_BELL, ZITTER_SLASH)
#define ZITTER_SPEAKER                                                       \
  MOVE_TO, 7.33f, 3.33f, LINE_TO, 4.33f, 6, H_LINE_TO, 3,                   \
      ARC_TO, 0.67f, 0.67f, 0, 0, 0, 2.33f, 6.67f, V_LINE_TO, 9.33f,        \
      ARC_TO, 0.67f, 0.67f, 0, 0, 0, 3, 10, H_LINE_TO, 4.33f,               \
      LINE_TO, 7.33f, 12.67f, CLOSE
ZITTER_ICON(VolumeUp, ZITTER_SPEAKER,
            MOVE_TO, 10.33f, 6, ARC_TO, 2.67f, 2.67f, 0, 0, 1, 10.33f, 10,
            MOVE_TO, 12.33f, 4, ARC_TO, 5.33f, 5.33f, 0, 0, 1, 12.33f, 12)
ZITTER_ICON(VolumeOff, ZITTER_SPEAKER,
            MOVE_TO, 10.33f, 6.33f, LINE_TO, 13.67f, 9.67f,
            MOVE_TO, 13.67f, 6.33f, LINE_TO, 10.33f, 9.67f)
#define ZITTER_MIC                                                           \
  ROUND_RECT, 6, 2, 4, 7.5f, 2, MOVE_TO, 3.5f, 7.5f,                         \
      ARC_TO, 4.5f, 4.5f, 0, 0, 0, 12.5f, 7.5f, MOVE_TO, 8, 12, V_LINE_TO, 14
ZITTER_ICON(Mic, ZITTER_MIC)
ZITTER_ICON(MicOff, ZITTER_MIC, ZITTER_SLASH)
#define ZITTER_CAMERA                                                        \
  ROUND_RECT, 1.5f, 4, 9, 8, 1.5f, MOVE_TO, 10.5f, 7, LINE_TO, 14.5f, 4.75f, \
      V_LINE_TO, 11.25f, LINE_TO, 10.5f, 9
ZITTER_ICON(Videocam, ZITTER_CAMERA)
ZITTER_ICON(VideocamOff, ZITTER_CAMERA, ZITTER_SLASH)
#define ZITTER_PIN                                                           \
  MOVE_TO, 8, 14, CUBIC_TO, 8, 14, 3, 9.8f, 3, 6.5f,                         \
      ARC_TO, 5, 5, 0, 0, 1, 13, 6.5f, CUBIC_TO, 13, 9.8f, 8, 14, 8, 14,    \
      CLOSE, CIRCLE, 8, 6.5f, 1.75f
ZITTER_ICON(LocationOn, ZITTER_PIN)
ZITTER_ICON(LocationOff, ZITTER_PIN, ZITTER_SLASH)
#define ZITTER_PIANO                                                         \
  ROUND_RECT, 2.5f, 2.5f, 11, 11, 1.5f, MOVE_TO, 6, 8.5f, V_LINE_TO, 13.5f,  \
      MOVE_TO, 10, 8.5f, V_LINE_TO, 13.5f, MOVE_TO, 5, 2.5f, V_LINE_TO, 8.5f, \
      H_LINE_TO, 7, V_LINE_TO, 2.5f, MOVE_TO, 9, 2.5f, V_LINE_TO, 8.5f,      \
      H_LINE_TO, 11, V_LINE_TO, 2.5f
ZITTER_ICON(Piano, ZITTER_PIANO)
ZITTER_ICON(PianoOff, ZITTER_PIANO, ZITTER_SLASH)
#define ZITTER_ROUTER                                                        \
  ROUND_RECT, 2, 8.5f, 12, 5, 1.5f, MOVE_TO, 5, 11, H_LINE_TO, 5.01f,        \
      MOVE_TO, 7.5f, 11, H_LINE_TO, 7.51f, MOVE_TO, 11, 8.5f, V_LINE_TO, 4.5f, \
      MOVE_TO, 9, 3.5f, ARC_TO, 2.8f, 2.8f, 0, 0, 1, 13, 3.5f
ZITTER_ICON(Router, ZITTER_ROUTER)
ZITTER_ICON(RouterOff, ZITTER_ROUTER, ZITTER_SLASH)
ZITTER_ICON(Bluetooth,
            MOVE_TO, 4.5f, 5, LINE_TO, 11, 10.5f, LINE_TO, 8, 13, V_LINE_TO, 3,
            LINE_TO, 11, 5.5f, LINE_TO, 4.5f, 11)
ZITTER_ICON(Usb,
            MOVE_TO, 8, 12, V_LINE_TO, 2.5f, MOVE_TO, 6.5f, 4, LINE_TO, 8, 2.5f,
            LINE_TO, 9.5f, 4, MOVE_TO, 8, 10, LINE_TO, 4.75f, 8, V_LINE_TO, 6.5f,
            MOVE_TO, 8, 8.5f, LINE_TO, 11.25f, 6.75f, V_LINE_TO, 5.5f,
            CIRCLE, 8, 13, 1)
ZITTER_ICON(Sensors,
            CIRCLE, 8, 8, 1.5f, MOVE_TO, 5.2f, 5.2f, ARC_TO, 4, 4, 0, 0, 0, 5.2f, 10.8f,
            MOVE_TO, 10.8f, 5.2f, ARC_TO, 4, 4, 0, 0, 1, 10.8f, 10.8f,
            MOVE_TO, 3.1f, 3.1f, ARC_TO, 7, 7, 0, 0, 0, 3.1f, 12.9f,
            MOVE_TO, 12.9f, 3.1f, ARC_TO, 7, 7, 0, 0, 1, 12.9f, 12.9f)
ZITTER_ICON(DesktopWindows,
            ROUND_RECT, 2, 2.5f, 12, 8.5f, 1.5f, MOVE_TO, 5.5f, 13.5f, H_LINE_TO, 10.5f,
            MOVE_TO, 8, 11, V_LINE_TO, 13.5f)
ZITTER_ICON(Devices,
            ROUND_RECT, 2.5f, 3, 8.5f, 6, 1, MOVE_TO, 1.5f, 11.5f, H_LINE_TO, 9,
            ROUND_RECT, 11.5f, 6.5f, 3, 6, 0.8f)
ZITTER_ICON(ScreenShare,
            ROUND_RECT, 1.5f, 2.5f, 13, 9, 1.5f, MOVE_TO, 5.5f, 14, H_LINE_TO, 10.5f,
            MOVE_TO, 8, 9, V_LINE_TO, 5, MOVE_TO, 6, 7, LINE_TO, 8, 5, LINE_TO, 10, 7)
ZITTER_ICON(PictureInPictureAlt,
            ROUND_RECT, 1.5f, 3, 13, 10, 2, ROUND_RECT, 8, 8, 4.5f, 3, 0.75f)
ZITTER_ICON(PlayArrow, MOVE_TO, 5, 3.2f, LINE_TO, 12.5f, 8, LINE_TO, 5, 12.8f, CLOSE)
ZITTER_ICON(Pause, MOVE_TO, 5.5f, 3.5f, V_LINE_TO, 12.5f, MOVE_TO, 10.5f, 3.5f, V_LINE_TO, 12.5f)
ZITTER_ICON(SkipNext,
            MOVE_TO, 3.5f, 3.5f, LINE_TO, 10, 8, LINE_TO, 3.5f, 12.5f, CLOSE,
            MOVE_TO, 12.5f, 3.5f, V_LINE_TO, 12.5f)
ZITTER_ICON(SkipPrevious,
            MOVE_TO, 12.5f, 3.5f, LINE_TO, 6, 8, LINE_TO, 12.5f, 12.5f, CLOSE,
            MOVE_TO, 3.5f, 3.5f, V_LINE_TO, 12.5f)


#undef ZITTER_ROUTER
#undef ZITTER_PIANO
#undef ZITTER_PIN
#undef ZITTER_CAMERA
#undef ZITTER_MIC
#undef ZITTER_SPEAKER
#undef ZITTER_BELL
#undef ZITTER_SLASH
#undef ZITTER_ICON
}  // namespace internal

// Re-export only the icons.
#define ZITTER_EXPORT(name) using internal::k##name##Icon;
ZITTER_EXPORT(ArrowBack) ZITTER_EXPORT(ArrowForward) ZITTER_EXPORT(KeyboardArrowDown)
ZITTER_EXPORT(KeyboardArrowUp) ZITTER_EXPORT(Refresh) ZITTER_EXPORT(Replay)
ZITTER_EXPORT(Search) ZITTER_EXPORT(OpenInNewFlippable) ZITTER_EXPORT(BackToTab)
ZITTER_EXPORT(Add2) ZITTER_EXPORT(Close) ZITTER_EXPORT(CloseSmall) ZITTER_EXPORT(Edit)
ZITTER_EXPORT(ContentCopy) ZITTER_EXPORT(ContentPaste) ZITTER_EXPORT(ContentPasteOff)
ZITTER_EXPORT(Checklist) ZITTER_EXPORT(Code) ZITTER_EXPORT(Link) ZITTER_EXPORT(Tune)
ZITTER_EXPORT(StarOld) ZITTER_EXPORT(Download) ZITTER_EXPORT(FileDownloadOff)
ZITTER_EXPORT(FolderFilled) ZITTER_EXPORT(FolderOpen) ZITTER_EXPORT(Database)
ZITTER_EXPORT(FontDownload) ZITTER_EXPORT(Photo) ZITTER_EXPORT(Lock)
ZITTER_EXPORT(PasswordManager) ZITTER_EXPORT(Passkey) ZITTER_EXPORT(Visibility)
ZITTER_EXPORT(VisibilityOff) ZITTER_EXPORT(Notifications) ZITTER_EXPORT(NotificationsOff)
ZITTER_EXPORT(VolumeUp) ZITTER_EXPORT(VolumeOff) ZITTER_EXPORT(Mic) ZITTER_EXPORT(MicOff)
ZITTER_EXPORT(Videocam) ZITTER_EXPORT(VideocamOff) ZITTER_EXPORT(LocationOn)
ZITTER_EXPORT(LocationOff) ZITTER_EXPORT(Piano) ZITTER_EXPORT(PianoOff)
ZITTER_EXPORT(Router) ZITTER_EXPORT(RouterOff) ZITTER_EXPORT(Bluetooth) ZITTER_EXPORT(Usb)
ZITTER_EXPORT(Sensors) ZITTER_EXPORT(DesktopWindows) ZITTER_EXPORT(Devices)
ZITTER_EXPORT(ScreenShare) ZITTER_EXPORT(PictureInPictureAlt) ZITTER_EXPORT(PlayArrow)
ZITTER_EXPORT(Pause) ZITTER_EXPORT(SkipNext) ZITTER_EXPORT(SkipPrevious)
#undef ZITTER_EXPORT

}  // namespace zitter_icons

#endif  // ZITTER_CHROMIUM_PROTOTYPE_ZITTER_ICONS_H_
