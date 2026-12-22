// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "zitter_content/pdf_viewer_renderer.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "components/pdf/common/constants.h"
#include "components/pdf/renderer/internal_plugin_renderer_helpers.h"
#include "components/pdf/renderer/pdf_view_web_plugin_client.h"
#include "content/public/renderer/render_frame.h"
#include "mojo/public/cpp/bindings/associated_remote.h"
#include "pdf/mojom/pdf.mojom.h"
#include "pdf/pdf_view_web_plugin.h"
#include "services/screen_ai/buildflags/buildflags.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_plugin_params.h"
#include "url/origin.h"
#include "zitter_content/pdf_viewer_origin.h"

#if BUILDFLAG(ENABLE_SCREEN_AI_SERVICE)
#include "services/screen_ai/public/mojom/screen_ai_service.mojom.h"
#endif

namespace zitter::content_embedder {
namespace {

bool IsViewerContentFrame(blink::WebLocalFrame* frame) {
  blink::WebFrame* parent = frame ? frame->Parent() : nullptr;
  return parent && url::Origin(parent->GetSecurityOrigin()) == PdfViewerOrigin();
}

class EngineClient final : public pdf::PdfViewWebPluginClient {
 public:
  using PdfViewWebPluginClient::PdfViewWebPluginClient;

  // The engine accepts Chrome's viewer extension only. Zitter's viewer takes
  // its place; CreatePdfEnginePlugin() has already checked the real parent.
  std::string GetEmbedderOriginString() override {
    return "chrome-extension://mhjfbmdgcfjbbpaeojofohoefgiehjai/";
  }
  // Printing starts from the browser's print sheet, never from a document.
  void Print() override {}
#if BUILDFLAG(ENABLE_SCREEN_AI_SERVICE)
  // Zitter ships no text recognition service.
  void GetOcrMaxImageDimension(base::OnceCallback<void(uint32_t)>) override {}
  void PerformOcr(const SkBitmap&,
                  base::OnceCallback<void(screen_ai::mojom::VisualAnnotationPtr)>
                      callback) override {
    std::move(callback).Run(nullptr);
  }
  void SetOcrDisconnectedCallback(base::RepeatingClosure) override {}
#endif
};

}  // namespace

blink::WebPlugin* CreatePdfEnginePlugin(content::RenderFrame* frame,
                                        const blink::WebPluginParams& params) {
  auto* web_frame = frame->GetWebFrame();
  if (params.mime_type.Utf8() != pdf::kInternalPluginMimeType ||
      !IsViewerContentFrame(web_frame)) {
    return nullptr;
  }
  // The same guarantees as pdf::CreateInternalPlugin(): PDFium runs only in a
  // PDF process, which it never shares with the viewer.
  CHECK(pdf::IsPdfRenderer());
  CHECK(url::Origin(web_frame->GetSecurityOrigin()) != PdfViewerOrigin());
  CHECK(web_frame->Parent()->IsWebRemoteFrame());

  mojo::AssociatedRemote<pdf::mojom::PdfHost> host;
  frame->GetRemoteAssociatedInterfaces()->GetInterface(
      host.BindNewEndpointAndPassReceiver());
  return new chrome_pdf::PdfViewWebPlugin(std::make_unique<EngineClient>(frame),
                                          std::move(host), params);
}

blink::WebElement PdfElementToPrint(blink::WebLocalFrame* frame) {
  if (!pdf::IsPdfRenderer() || !IsViewerContentFrame(frame))
    return blink::WebElement();
  return frame->GetDocument().QuerySelector(blink::WebString::FromUtf8("embed"));
}

}  // namespace zitter::content_embedder
