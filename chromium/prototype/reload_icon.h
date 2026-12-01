// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// The reload glyph is the icon set's refresh arrow (zitter_icons.h); this name
// stays because the shell compares icons by address (`icon == &kReloadIcon`).
#ifndef ZITTER_CHROMIUM_PROTOTYPE_RELOAD_ICON_H_
#define ZITTER_CHROMIUM_PROTOTYPE_RELOAD_ICON_H_

#include "chromium/prototype/zitter_icons.h"

namespace zitter::prototype {

inline constexpr const gfx::VectorIcon& kReloadIcon = zitter_icons::kRefreshIcon;

}  // namespace zitter::prototype

#endif  // ZITTER_CHROMIUM_PROTOTYPE_RELOAD_ICON_H_
