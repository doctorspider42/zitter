// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "zitter_content/pdf_viewer.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chromium/prototype/i18n.h"
#include "components/pdf/browser/pdf_navigation_throttle.h"
#include "components/pdf/browser/pdf_stream_delegate.h"
#include "components/pdf/browser/pdf_url_loader_request_interceptor.h"
#include "components/pdf/common/constants.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/download_utils.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/url_loader_request_interceptor.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"
#include "content/public/browser/webui_config_map.h"
#include "content/public/common/bindings_policy.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/common/referrer.h"
#include "content/public/common/url_constants.h"
#include "mojo/public/cpp/bindings/associated_receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "net/base/filename_util.h"
#include "net/http/http_response_headers.h"
#include "pdf/mojom/pdf.mojom.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "services/screen_ai/buildflags/buildflags.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/loader/transferrable_url_loader.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_provider_key.h"
#include "zitter_content/pdf_viewer_origin.h"

namespace zitter::content_embedder {
namespace {

constexpr char kHtml[] =
#include "zitter_content/pdf_viewer.html.inc"
    ;
constexpr char kCss[] =
#include "zitter_content/pdf_viewer.css.inc"
    ;
constexpr char kScript[] =
#include "zitter_content/pdf_viewer.js.inc"
    ;
constexpr char kFrameScript[] =
#include "zitter_content/pdf_viewer_frame.js.inc"
    ;

struct Stream {
  std::string id;
  GURL original_url;
  content::FrameTreeNodeId frame;
  blink::mojom::TransferrableURLLoaderPtr loader;

  GURL viewer_url() const { return GURL(base::StrCat({kPdfViewerUrl, "?", id})); }
  GURL stream_url() const { return GURL(base::StrCat({kPdfViewerUrl, id})); }
};

// The document that holds a viewer. Each step below happens once, in order;
// anything else that tries to navigate the two inner frames is refused.
class PdfDocument final : public content::DocumentUserData<PdfDocument> {
 public:
  ~PdfDocument() override = default;

  static PdfDocument* Get(content::RenderFrameHost* frame) {
    return frame ? GetForCurrentDocument(frame) : nullptr;
  }
  // The document around the viewer `frame`.
  static PdfDocument* ForViewer(content::RenderFrameHost* frame) {
    auto* document = frame ? Get(frame->GetParent()) : nullptr;
    return document && document->viewer_frame == frame->GetFrameTreeNodeId()
               ? document : nullptr;
  }

  Stream stream;
  content::FrameTreeNodeId viewer_frame;
  content::FrameTreeNodeId content_frame;
  bool viewer_loaded = false;
  bool content_loaded = false;
  std::optional<pdf::PdfStreamDelegate::StreamInfo> info;

 private:
  friend class content::DocumentUserData<PdfDocument>;
  PdfDocument(content::RenderFrameHost* frame, Stream value)
      : DocumentUserData(frame), stream(std::move(value)) {}
  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(PdfDocument);

SkColor PageBackground(content::WebContents& page) {
  return page.GetColorMode() == ui::ColorProviderKey::ColorMode::kDark
             ? SkColorSetRGB(0x0c, 0x0b, 0x11)
             : SkColorSetRGB(0xeb, 0xe8, 0xe1);
}

class PdfPage final : public content::WebContentsObserver,
                      public content::WebContentsUserData<PdfPage> {
 public:
  ~PdfPage() override = default;

  void AddStream(int64_t navigation_id, Stream stream) {
    pending_.insert_or_assign(navigation_id, std::move(stream));
  }

  bool DropStream(content::FrameTreeNodeId frame) {
    return std::erase_if(pending_, [&](const auto& item) {
      return item.second.frame == frame;
    }) > 0;
  }

  void Run(PdfViewerAction action) {
    if (action_)
      action_.Run(action);
  }

  void Save(std::string_view id) {
    web_contents()->GetPrimaryMainFrame()->ForEachRenderFrameHost(
        [&](content::RenderFrameHost* frame) {
          auto* document = PdfDocument::Get(frame);
          if (!document || document->stream.id != id)
            return;
          const GURL& url = document->stream.original_url;
          web_contents()->SaveFrame(
              url,
              content::Referrer::SanitizeForRequest(
                  url, content::Referrer(
                           url, network::mojom::ReferrerPolicy::kDefault)),
              frame);
        });
  }

  void set_action(base::RepeatingCallback<void(PdfViewerAction)> action) {
    action_ = std::move(action);
  }

 private:
  friend class content::WebContentsUserData<PdfPage>;
  explicit PdfPage(content::WebContents* page)
      : WebContentsObserver(page), WebContentsUserData(*page) {}

  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override {
    auto* document = PdfDocument::ForViewer(navigation->GetParentFrame());
    if (document && document->stream.loader &&
        navigation->GetFrameTreeNodeId() == document->content_frame &&
        navigation->GetURL() == document->stream.original_url) {
      navigation->RegisterSubresourceOverride(std::move(document->stream.loader));
    }
  }

  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (navigation->IsInPrimaryMainFrame() && navigation->HasCommitted() &&
        !navigation->IsSameDocument()) {
      UseSiteZoom(*navigation->GetRenderFrameHost(),
                  navigation->IsErrorPage() ||
                      (!pending_.contains(navigation->GetNavigationId()) &&
                       !PdfDocument::Get(navigation->GetRenderFrameHost())));
    }
    if (auto pending = pending_.find(navigation->GetNavigationId());
        pending != pending_.end()) {
      Stream stream = std::move(pending->second);
      pending_.erase(pending);
      if (navigation->HasCommitted() && !navigation->IsErrorPage()) {
        PdfDocument::CreateForCurrentDocument(navigation->GetRenderFrameHost(),
                                              std::move(stream));
      }
      return;
    }
    if (!navigation->HasCommitted())
      return;
    auto* parent = navigation->GetParentFrame();
    if (auto* document = PdfDocument::Get(parent)) {
      const auto frame = navigation->GetFrameTreeNodeId();
      if (!document->viewer_frame && navigation->GetURL().IsAboutBlank()) {
        document->viewer_frame = frame;
        LoadViewer(*document, *parent);
      } else if (document->viewer_frame == frame) {
        document->viewer_loaded = true;
      }
    } else if (auto* outer = PdfDocument::ForViewer(parent);
               outer && outer->content_frame == navigation->GetFrameTreeNodeId()) {
      outer->content_loaded = true;
    }
  }

  // A PDF opens at the profile's default zoom, not at the one its site has.
  void UseSiteZoom(content::RenderFrameHost& frame, bool use) {
    auto* zoom = content::HostZoomMap::GetForWebContents(web_contents());
    const auto id = frame.GetGlobalId();
    if (!use)
      zoom->SetTemporaryZoomLevel(id, zoom->GetDefaultZoomLevel());
    else if (zoom->UsesTemporaryZoomLevel(id))
      zoom->ClearTemporaryZoomLevel(id);
  }

  // Content looks up the zoom of the site while the browser navigates a frame,
  // so the viewer starts with it. Once it has loaded, the page's zoom applies.
  void DidFinishLoad(content::RenderFrameHost* frame, const GURL&) override {
    if (PdfDocument::ForViewer(frame))
      frame->GetRenderWidgetHost()->SynchronizeVisualProperties();
  }

  // Web content may not open chrome-untrusted: pages, so the browser does.
  void LoadViewer(const PdfDocument& document, content::RenderFrameHost& parent) {
    content::NavigationController::LoadURLParams params(document.stream.viewer_url());
    params.frame_tree_node_id = document.viewer_frame;
    params.source_site_instance = parent.GetSiteInstance();
    params.transition_type = ui::PAGE_TRANSITION_AUTO_SUBFRAME;
    web_contents()->GetController().LoadURLWithParams(params);
  }

  std::map<int64_t, Stream> pending_;
  base::RepeatingCallback<void(PdfViewerAction)> action_;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};
WEB_CONTENTS_USER_DATA_KEY_IMPL(PdfPage);

class StreamDelegate final : public pdf::PdfStreamDelegate {
 public:
  std::optional<GURL> MapToOriginalUrl(
      content::NavigationHandle& navigation) override {
    auto* document = PdfDocument::ForViewer(navigation.GetParentFrame());
    if (!document || document->content_frame ||
        navigation.GetURL() != document->stream.stream_url()) {
      return std::nullopt;
    }
    document->content_frame = navigation.GetFrameTreeNodeId();
    static const base::NoDestructor<std::string> script(kFrameScript);
    StreamInfo info;
    info.stream_url = document->stream.stream_url();
    info.original_url = document->stream.original_url;
    info.injected_script = script.get();
    info.background_color = PageBackground(*navigation.GetWebContents());
    info.full_frame = document->render_frame_host().IsInPrimaryMainFrame();
    info.allow_javascript = true;
    document->info = std::move(info);
    return document->stream.original_url;
  }

  std::optional<StreamInfo> GetStreamInfo(content::RenderFrameHost* viewer) override {
    auto* document = PdfDocument::ForViewer(viewer);
    return document ? std::exchange(document->info, std::nullopt) : std::nullopt;
  }

  bool MaybeDeleteSandboxedStream(content::FrameTreeNodeId frame) override {
    auto* page = content::WebContents::FromFrameTreeNodeId(frame);
    auto* streams = page ? PdfPage::FromWebContents(page) : nullptr;
    return streams && streams->DropStream(frame);
  }

  bool ShouldAllowPdfFrameNavigation(content::NavigationHandle* navigation) override {
    auto* parent = navigation->GetParentFrame();
    const auto frame = navigation->GetFrameTreeNodeId();
    if (auto* document = PdfDocument::Get(parent)) {
      return document->viewer_frame != frame ||
             (!document->viewer_loaded &&
              navigation->GetURL() == document->stream.viewer_url());
    }
    if (auto* document = PdfDocument::ForViewer(parent)) {
      return document->content_frame == frame && !document->content_loaded &&
             navigation->GetURL() == document->stream.original_url;
    }
    return true;
  }

  bool ShouldAllowPdfExtensionFrameNavigation(content::NavigationHandle*) override {
    return true;
  }
};

std::string ViewerStrings() {
  using prototype::T;
  base::DictValue strings;
  const auto add = [&](const char* key, std::u16string text) {
    strings.Set(key, base::UTF16ToUTF8(text));
  };
  add("pages", T(u"Strony"));
  add("outline", T(u"Spis treści"));
  add("page", T(u"Numer strony"));
  add("zoomOut", T(u"Oddal"));
  add("zoomIn", T(u"Przybliż"));
  add("actualSize", T(u"Rzeczywisty rozmiar"));
  add("fit", T(u"Dopasuj do okna"));
  add("rotate", T(u"Obróć"));
  add("find", T(u"Znajdź"));
  add("print", T(u"Drukuj"));
  add("save", T(u"Pobierz"));
  add("password", T(u"Hasło do pliku"));
  add("wrongPassword", T(u"Nieprawidłowe hasło"));
  add("open", T(u"Otwórz"));
  add("failed", T(u"Nie udało się otworzyć pliku PDF."));
  return base::WriteJson(strings).value_or("{}");
}

class ViewerSource final : public content::URLDataSource {
 public:
  std::string GetSource() override { return kPdfViewerUrl; }
  std::string GetMimeType(const GURL& url) override {
    if (url.path() == "/viewer.css")
      return "text/css";
    if (url.path() == "/viewer.js")
      return "application/javascript";
    return url.path() == "/" ? "text/html" : "text/plain";
  }
  bool ShouldServeMimeTypeAsContentTypeHeader() override { return true; }
  bool AllowCaching() override { return false; }
  bool ShouldDenyXFrameOptions() override { return false; }
  std::string GetContentSecurityPolicy(
      network::mojom::CSPDirectiveName directive) override {
    // StreamDelegate decides which URL the content frame may load, and only
    // the browser can open the viewer inside another document.
    if (directive == network::mojom::CSPDirectiveName::ChildSrc)
      return "child-src * file:;";
    if (directive == network::mojom::CSPDirectiveName::FrameAncestors)
      return "frame-ancestors * file:;";
    return URLDataSource::GetContentSecurityPolicy(directive);
  }
  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& getter,
                        GotDataCallback callback) override {
    std::string body;
    if (url.path() == "/") {
      body = kHtml;
      base::ReplaceFirstSubstringAfterOffset(
          &body, 0, "{{language}}", prototype::UiLanguageIsEnglish() ? "en" : "pl");
      base::ReplaceFirstSubstringAfterOffset(
          &body, 0, "{{strings}}", base::EscapeForHTML(ViewerStrings()));
    } else if (url.path() == "/viewer.css") {
      body = kCss;
    } else if (url.path() == "/viewer.js") {
      body = kScript;
    } else if (!RunCommand(url, getter.Run())) {
      std::move(callback).Run(nullptr);
      return;
    }
    std::move(callback).Run(
        base::MakeRefCounted<base::RefCountedString>(std::move(body)));
  }

 private:
  static bool RunCommand(const GURL& url, content::WebContents* contents) {
    auto* page = contents ? PdfPage::FromWebContents(contents) : nullptr;
    if (!page)
      return false;
    if (url.path() == "/do/find")
      page->Run(PdfViewerAction::kFind);
    else if (url.path() == "/do/print")
      page->Run(PdfViewerAction::kPrint);
    else if (url.path() == "/do/save")
      page->Save(url.query());
    else
      return false;
    return true;
  }
};

class ViewerController final : public content::WebUIController {
 public:
  explicit ViewerController(content::WebUI* ui) : content::WebUIController(ui) {
    ui->SetBindings(content::BindingsPolicySet());
    content::URLDataSource::Add(ui->GetWebContents()->GetBrowserContext(),
                                std::make_unique<ViewerSource>());
  }
  TrustPolicy GetTrustPolicy() override { return TrustPolicy::kUntrusted; }
};

class ViewerConfig final : public content::DefaultWebUIConfig<ViewerController> {
 public:
  ViewerConfig() : DefaultWebUIConfig(content::kChromeUIUntrustedScheme, "pdf") {}
};

void RegisterViewer() {
  static const bool registered = [] {
    content::WebUIConfigMap::GetInstance().AddUntrustedWebUIConfig(
        std::make_unique<ViewerConfig>());
    return true;
  }();
  static_cast<void>(registered);
}

// The document that replaces the PDF response. It runs with the PDF's origin,
// so links and saved copies behave as if the PDF had opened them itself.
std::string HolderPage(const Stream& stream) {
  const auto name = net::GetSuggestedFilename(
      stream.original_url, /*content_disposition=*/"", /*referrer_charset=*/"",
      /*suggested_name=*/"", pdf::kPDFMimeType, "document.pdf");
  return base::StrCat({R"HTML(<!doctype html>
<html style="height:100%"><meta charset="utf-8"><title>)HTML",
      base::EscapeForHTML(base::UTF16ToUTF8(name)), R"HTML(</title>
<body style="height:100%;margin:0;overflow:hidden">
<iframe name=")HTML", stream.id, R"HTML(" src="about:blank" allow="fullscreen *"
  style="position:absolute;inset:0;width:100%;height:100%;border:0"></iframe>
<script>
addEventListener('hashchange', () => {
  const page = Number(new URLSearchParams(location.hash.slice(1)).get('page'));
  if (page >= 1) {
    document.querySelector('iframe').contentWindow.postMessage(
        {type: 'page', index: page - 1}, 'chrome-untrusted://pdf');
  }
});
addEventListener('message', event => {
  const viewer = document.querySelector('iframe').contentWindow;
  if (event.origin !== 'chrome-untrusted://pdf' || event.source !== viewer) return;
  const {type, title, url, newTab, data, name} = event.data;
  if (type === 'title' && title) document.title = title;
  if (type === 'link' && /^(https?|mailto):/i.test(url)) {
    if (newTab) open(url, '_blank', 'noopener');
    else location.href = url;
  }
  if (type === 'copy') {
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([data], {type: 'application/pdf'}));
    link.download = name || document.title;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
  }
});
</script>
)HTML"});
}

// A PDF response may carry a policy meant for documents that would keep the
// viewer from running. Only its limits on embedding still make sense.
void KeepOnlyFrameAncestors(network::mojom::URLResponseHead& head) {
  if (head.headers) {
    head.headers->RemoveHeader("Content-Security-Policy");
    head.headers->RemoveHeader("Content-Security-Policy-Report-Only");
    head.headers->RemoveHeader("Cross-Origin-Embedder-Policy");
  }
  if (!head.parsed_headers)
    return;
  head.parsed_headers->cross_origin_embedder_policy = {};
  static constexpr auto kKeep = network::mojom::CSPDirectiveName::FrameAncestors;
  auto& policies = head.parsed_headers->content_security_policy;
  std::erase_if(policies, [](const auto& policy) {
    return !policy->directives.contains(kKeep);
  });
  for (auto& policy : policies) {
    auto kept = network::mojom::ContentSecurityPolicy::New();
    kept->self_origin = std::move(policy->self_origin);
    kept->header = std::move(policy->header);
    kept->directives[kKeep] = std::move(policy->directives[kKeep]);
    if (auto raw = policy->raw_directives.find(kKeep);
        raw != policy->raw_directives.end()) {
      kept->header->header_value = "frame-ancestors " + raw->second;
      kept->raw_directives[kKeep] = std::move(raw->second);
      if (head.headers) {
        head.headers->AddHeader(
            kept->header->type == network::mojom::ContentSecurityPolicyType::kEnforce
                ? "Content-Security-Policy"
                : "Content-Security-Policy-Report-Only",
            kept->header->header_value);
      }
    }
    policy = std::move(kept);
  }
}

class PdfResponseThrottle final : public blink::URLLoaderThrottle {
 public:
  PdfResponseThrottle(content::FrameTreeNodeId frame, int64_t navigation_id)
      : frame_(frame), navigation_id_(navigation_id) {}

  void WillProcessResponse(const GURL& url,
                           network::mojom::URLResponseHead* head,
                           bool* defer) override {
    auto* page = content::WebContents::FromFrameTreeNodeId(frame_);
    if (!page || !IsPdf(url, *head) || page->IsPrerenderedFrame(frame_) ||
        !page->GetOrCreateWebPreferences().javascript_enabled ||
        content::download_utils::MustDownload(page->GetBrowserContext(), url,
                                              head->headers.get(),
                                              head->mime_type)) {
      return;
    }
    KeepOnlyFrameAncestors(*head);

    Stream stream{.id = base::Uuid::GenerateRandomV4().AsLowercaseString(),
                  .original_url = url,
                  .frame = frame_};
    const std::string body = HolderPage(stream);
    mojo::ScopedDataPipeProducerHandle producer;
    mojo::ScopedDataPipeConsumerHandle consumer;
    if (mojo::CreateDataPipe(body.size(), producer, consumer) != MOJO_RESULT_OK ||
        producer->WriteAllData(base::as_byte_span(body)) != MOJO_RESULT_OK) {
      return;
    }
    producer.reset();

    mojo::PendingRemote<network::mojom::URLLoader> loader;
    std::ignore = loader.InitWithNewPipeAndPassReceiver();
    mojo::Remote<network::mojom::URLLoaderClient> client;
    auto receiver = client.BindNewPipeAndPassReceiver();
    network::URLLoaderCompletionStatus status(net::OK);
    status.decoded_body_length = base::ByteSize(body.size());
    client->OnComplete(status);

    stream.loader = blink::mojom::TransferrableURLLoader::New();
    stream.loader->url = stream.stream_url();
    stream.loader->head = head->Clone();
    if (head->headers) {
      stream.loader->head->headers =
          base::MakeRefCounted<net::HttpResponseHeaders>(head->headers->raw_headers());
    }
    stream.loader->head->intercepted_by_plugin = true;
    delegate_->InterceptResponse(std::move(loader), std::move(receiver),
                                 &stream.loader->url_loader,
                                 &stream.loader->url_loader_client, &consumer);
    stream.loader->body = std::move(consumer);

    // Content would otherwise treat the replaced response as a download.
    head->intercepted_by_plugin = true;
    head->mime_type = "text/html";
    head->charset = "utf-8";
    head->client_side_content_decoding_types.clear();

    RegisterViewer();
    PdfPage::CreateForWebContents(page);
    PdfPage::FromWebContents(page)->AddStream(navigation_id_, std::move(stream));
    *defer = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&PdfResponseThrottle::Resume,
                                  weak_factory_.GetWeakPtr()));
  }

  const char* NameForLoggingWillProcessResponse() override {
    return "ZitterPdfResponseThrottle";
  }

 private:
  static bool IsPdf(const GURL& url, const network::mojom::URLResponseHead& head) {
    if (head.mime_type == "text/pdf")
      return true;
    if (head.mime_type != pdf::kPDFMimeType)
      return false;
    // Text that only looks like a PDF stays text, as in Chrome.
    std::string declared;
    return !url.SchemeIsHTTPOrHTTPS() || !head.headers ||
           !head.headers->GetMimeType(&declared) || declared != "text/plain";
  }

  void Resume() { delegate_->Resume(); }

  const content::FrameTreeNodeId frame_;
  const int64_t navigation_id_;
  base::WeakPtrFactory<PdfResponseThrottle> weak_factory_{this};
};

// The engine reports here. The viewer has its own buttons for saving and
// printing, so nothing a document asks for needs an answer.
class PdfHost final : public content::DocumentUserData<PdfHost>,
                      public pdf::mojom::PdfHost {
 public:
  ~PdfHost() override = default;
  void Bind(mojo::PendingAssociatedReceiver<pdf::mojom::PdfHost> receiver) {
    receiver_.reset();
    receiver_.Bind(std::move(receiver));
  }

 private:
  friend class content::DocumentUserData<PdfHost>;
  explicit PdfHost(content::RenderFrameHost* frame) : DocumentUserData(frame) {}

  void SetListener(mojo::PendingRemote<pdf::mojom::PdfListener> listener) override {
    listener_.reset();
    listener_.Bind(std::move(listener));
  }
  void OnDocumentLoadComplete() override {}
  void OnPdfFirstContentPainted(base::TimeTicks) override {}
  void UpdateContentRestrictions(int32_t) override {}
  void SavePdf() override {}
  void SelectionChanged(const gfx::PointF&, int32_t, const gfx::PointF&,
                        int32_t) override {}
  void SetPluginCanSave(bool) override {}
#if BUILDFLAG(ENABLE_SCREEN_AI_SERVICE)
  void OnSearchifyStarted() override {}
#endif

  mojo::AssociatedReceiver<pdf::mojom::PdfHost> receiver_{this};
  mojo::Remote<pdf::mojom::PdfListener> listener_;
  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(PdfHost);

}  // namespace

void AttachPdfViewer(content::WebContents& page,
                     base::RepeatingCallback<void(PdfViewerAction)> action) {
  PdfPage::CreateForWebContents(&page);
  PdfPage::FromWebContents(&page)->set_action(std::move(action));
}

bool ZoomPdf(content::WebContents& page, int step) {
  auto* document = PdfDocument::Get(page.GetPrimaryMainFrame());
  if (!document)
    return false;
  auto* viewer = page.UnsafeFindFrameByFrameTreeNodeId(document->viewer_frame);
  if (viewer && document->viewer_loaded) {
    viewer->ExecuteJavaScriptInIsolatedWorld(
        base::StrCat({u"postMessage({type: 'zoom', step: ",
                      base::NumberToString16(step), u"}, origin)"}),
        {}, content::ISOLATED_WORLD_ID_CONTENT_END);
  }
  return true;
}

std::unique_ptr<blink::URLLoaderThrottle> CreatePdfResponseThrottle(
    const network::ResourceRequest& request,
    content::FrameTreeNodeId frame_tree_node_id,
    std::optional<int64_t> navigation_id) {
  using Destination = network::mojom::RequestDestination;
  if (!frame_tree_node_id || !navigation_id ||
      (request.destination != Destination::kDocument &&
       request.destination != Destination::kIframe &&
       request.destination != Destination::kFrame &&
       request.destination != Destination::kEmbed &&
       request.destination != Destination::kObject)) {
    return nullptr;
  }
  return std::make_unique<PdfResponseThrottle>(frame_tree_node_id, *navigation_id);
}

void AddPdfNavigationThrottle(content::NavigationThrottleRegistry& registry) {
  registry.AddThrottle(std::make_unique<pdf::PdfNavigationThrottle>(
      registry, std::make_unique<StreamDelegate>()));
}

std::unique_ptr<content::URLLoaderRequestInterceptor> CreatePdfRequestInterceptor(
    content::FrameTreeNodeId frame_tree_node_id) {
  return pdf::PdfURLLoaderRequestInterceptor::MaybeCreateInterceptor(
      frame_tree_node_id, std::make_unique<StreamDelegate>());
}

void BindPdfHost(content::RenderFrameHost* frame,
                 mojo::PendingAssociatedReceiver<pdf::mojom::PdfHost> receiver) {
  // Only the content frame of a viewer runs the engine.
  if (!frame->GetProcess()->IsPdf() || !PdfDocument::ForViewer(frame->GetParent()))
    return;
  PdfHost::GetOrCreateForCurrentDocument(frame)->Bind(std::move(receiver));
}

content::RenderFrameHost* PdfContentFrame(content::WebContents& page) {
  auto* document = PdfDocument::Get(page.GetPrimaryMainFrame());
  if (!document || !document->content_loaded)
    return nullptr;
  content::RenderFrameHost* result = nullptr;
  page.GetPrimaryMainFrame()->ForEachRenderFrameHost(
      [&](content::RenderFrameHost* frame) {
        if (frame->IsActive() &&
            frame->GetFrameTreeNodeId() == document->content_frame) {
          result = frame;
        }
      });
  return result;
}

bool IsLocalPdfCopy(content::WebContents* page, const GURL& url,
                    const std::optional<url::Origin>& initiator) {
  return page && url.SchemeIsBlob() && initiator &&
         initiator->GetTupleOrPrecursorTupleIfOpaque().scheme() == url::kFileScheme &&
         page->GetLastCommittedURL().SchemeIsFile() && PdfContentFrame(*page);
}

}  // namespace zitter::content_embedder
