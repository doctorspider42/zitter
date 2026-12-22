// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Shows JSON, tables, Markdown, code, Office files, archives and music in a tab.
//
// The response of a page's main frame is replaced with a document of Zitter's,
// which reads the original response once. It has an opaque origin, so it runs in
// a process apart from the site, and a policy that leaves it no network at all.
// Music and video keep the site's origin, because the player asks the site for
// the file in parts; their policy allows nothing else.

#ifndef ZITTER_CONTENT_FILE_PREVIEW_H_
#define ZITTER_CONTENT_FILE_PREVIEW_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "base/functional/callback.h"
#include "content/public/browser/frame_tree_node_id.h"

namespace blink {
class URLLoaderThrottle;
}
namespace content {
class RenderFrameHost;
class WebContents;
}
namespace network {
struct ResourceRequest;
}
namespace url {
class Origin;
}
class GURL;

namespace zitter::content_embedder {

enum class FilePreviewAction { kFind, kPrint };

// Buttons of the preview that open the browser's own UI.
void AttachFilePreview(content::WebContents& page,
                       base::RepeatingCallback<void(FilePreviewAction)> action);

std::unique_ptr<blink::URLLoaderThrottle> CreateFilePreviewThrottle(
    const network::ResourceRequest& request,
    content::FrameTreeNodeId frame_tree_node_id,
    std::optional<int64_t> navigation_id);

// Runs a toolbar command, which the preview sends as the address of a window
// that must not open. Returns whether `url` was one.
bool RunFilePreviewCommand(content::RenderFrameHost* opener, const GURL& url,
                           bool user_gesture);

// Zooms the content under the toolbar: in, out, or back when `step` is 0.
bool ZoomFilePreview(content::WebContents& page, int step);

// Whether `url` is a file taken out of a local archive that `page` shows.
bool IsLocalPreviewCopy(content::WebContents* page, const GURL& url,
                        const std::optional<url::Origin>& initiator);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_FILE_PREVIEW_H_
