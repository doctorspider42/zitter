// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_PDF_VIEWER_RENDERER_H_
#define ZITTER_CONTENT_PDF_VIEWER_RENDERER_H_

#include "third_party/blink/public/web/web_element.h"

namespace blink {
class WebLocalFrame;
class WebPlugin;
struct WebPluginParams;
}
namespace content {
class RenderFrame;
}

namespace zitter::content_embedder {

// Null unless `frame` is the content frame of Zitter's PDF viewer.
blink::WebPlugin* CreatePdfEnginePlugin(content::RenderFrame* frame,
                                        const blink::WebPluginParams& params);
// The PDF drawn by `frame`, to print instead of the frame's own document.
blink::WebElement PdfElementToPrint(blink::WebLocalFrame* frame);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_PDF_VIEWER_RENDERER_H_
