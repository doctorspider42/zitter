// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_HISTORY_SWIPE_MAC_H_
#define ZITTER_CONTENT_HISTORY_SWIPE_MAC_H_

#include <memory>

namespace content {
class WebContents;
class WebContentsViewDelegate;
}  // namespace content

namespace zitter::content_embedder {

// A view delegate that turns a horizontal two-finger trackpad swipe (or a
// Magic Mouse swipe) over a page into Back or Forward, with an animated arrow
// that follows the fingers.
std::unique_ptr<content::WebContentsViewDelegate> CreateHistorySwipeViewDelegate(
    content::WebContents* web_contents);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_HISTORY_SWIPE_MAC_H_
