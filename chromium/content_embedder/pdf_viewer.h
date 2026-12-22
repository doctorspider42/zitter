// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Shows PDF responses in the page instead of downloading them.
//
// Three frames take part. The document that asked for the PDF holds the viewer
// (chrome-untrusted://pdf), which draws the toolbar and holds the content
// frame. PDFium runs only in the content frame, in a PDF renderer process of
// its own, and reads the original response without requesting it again.

#ifndef ZITTER_CONTENT_PDF_VIEWER_H_
#define ZITTER_CONTENT_PDF_VIEWER_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "base/functional/callback.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "mojo/public/cpp/bindings/pending_associated_receiver.h"
#include "pdf/mojom/pdf.mojom-forward.h"

namespace blink {
class URLLoaderThrottle;
}
namespace content {
class NavigationThrottleRegistry;
class RenderFrameHost;
class URLLoaderRequestInterceptor;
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

enum class PdfViewerAction { kFind, kPrint };

// Buttons of the viewer that open the browser's own UI.
void AttachPdfViewer(content::WebContents& page,
                     base::RepeatingCallback<void(PdfViewerAction)> action);

std::unique_ptr<blink::URLLoaderThrottle> CreatePdfResponseThrottle(
    const network::ResourceRequest& request,
    content::FrameTreeNodeId frame_tree_node_id,
    std::optional<int64_t> navigation_id);
void AddPdfNavigationThrottle(content::NavigationThrottleRegistry& registry);
std::unique_ptr<content::URLLoaderRequestInterceptor> CreatePdfRequestInterceptor(
    content::FrameTreeNodeId frame_tree_node_id);
void BindPdfHost(content::RenderFrameHost* frame,
                 mojo::PendingAssociatedReceiver<pdf::mojom::PdfHost> receiver);

// Zooms the document when the page itself is a PDF: in, out, or back to the
// first size when `step` is 0. The page's own zoom would scale the toolbar.
bool ZoomPdf(content::WebContents& page, int step);

// The frame to print when the page itself is a PDF, otherwise null.
content::RenderFrameHost* PdfContentFrame(content::WebContents& page);

// Whether `url` is the filled-in copy of the local PDF that `page` shows.
bool IsLocalPdfCopy(content::WebContents* page, const GURL& url,
                    const std::optional<url::Origin>& initiator);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_PDF_VIEWER_H_
