// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "zitter_content/file_preview.h"

#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chromium/prototype/i18n.h"
#include "chromium/prototype/preview_files.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/download_utils.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/isolated_world_ids.h"
#include "net/base/filename_util.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/content_security_policy/content_security_policy.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "services/network/public/mojom/parsed_headers.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/common/mime_util/mime_util.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/loader/transferrable_url_loader.mojom.h"
#include "url/origin.h"
#include "url/url_constants.h"
#include "zitter_content/download_file_actions.h"
#include "zitter_content/file_preview_page.h"
#include "zitter_content/viewer_response.h"

namespace zitter::content_embedder {
namespace {

constexpr char kShellStyle[] =
#include "zitter_content/viewer_shell.css.inc"
    ;
constexpr char kShellScript[] =
#include "zitter_content/viewer_shell.js.inc"
    ;
constexpr std::string_view kCommandScheme = "zitter-preview";

// A document that shows a preview.
class PreviewDocument final : public content::DocumentUserData<PreviewDocument> {
 public:
  ~PreviewDocument() override = default;

  static PreviewDocument* Get(content::WebContents* page) {
    return page ? GetForCurrentDocument(page->GetPrimaryMainFrame()) : nullptr;
  }

 private:
  friend class content::DocumentUserData<PreviewDocument>;
  explicit PreviewDocument(content::RenderFrameHost* frame) : DocumentUserData(frame) {}
  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(PreviewDocument);

class PreviewPage final : public content::WebContentsObserver,
                          public content::WebContentsUserData<PreviewPage> {
 public:
  ~PreviewPage() override = default;

  void AddStream(int64_t navigation_id, blink::mojom::TransferrableURLLoaderPtr stream) {
    pending_.insert_or_assign(navigation_id, std::move(stream));
  }
  void Run(FilePreviewAction action) {
    if (action_)
      action_.Run(action);
  }
  void set_action(base::RepeatingCallback<void(FilePreviewAction)> action) {
    action_ = std::move(action);
  }

 private:
  friend class content::WebContentsUserData<PreviewPage>;
  explicit PreviewPage(content::WebContents* page)
      : WebContentsObserver(page), WebContentsUserData(*page) {}

  void ReadyToCommitNavigation(content::NavigationHandle* navigation) override {
    if (auto found = pending_.find(navigation->GetNavigationId());
        found != pending_.end() && found->second) {
      navigation->RegisterSubresourceOverride(std::move(found->second));
    }
  }
  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (pending_.erase(navigation->GetNavigationId()) && navigation->HasCommitted() &&
        !navigation->IsErrorPage()) {
      PreviewDocument::CreateForCurrentDocument(navigation->GetRenderFrameHost());
    }
  }

  // The original responses of navigations that have not committed yet.
  std::map<int64_t, blink::mojom::TransferrableURLLoaderPtr> pending_;
  base::RepeatingCallback<void(FilePreviewAction)> action_;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};
WEB_CONTENTS_USER_DATA_KEY_IMPL(PreviewPage);

base::FilePath PathOf(const GURL& url) {
  base::FilePath path;
  if (url.SchemeIsFile() && net::FileURLToFilePath(url, &path))
    return path;
  return base::FilePath::FromUTF8Unsafe(base::UnescapeBinaryURLComponent(url.ExtractFileName()));
}

// The view for a response, or "" to leave it to Content.
std::string_view KindOf(const GURL& url, const std::string& mime) {
  static constexpr auto kTypes = base::MakeFixedFlatMap<std::string_view, std::string_view>({
      {"application/json", "json"}, {"text/json", "json"}, {"application/x-ndjson", "json"},
      {"application/jsonl", "json"},
      {"text/csv", "csv"}, {"text/x-csv", "csv"}, {"text/comma-separated-values", "csv"},
      {"text/tab-separated-values", "csv"}, {"text/tsv", "csv"},
      {"text/markdown", "markdown"}, {"text/x-markdown", "markdown"},
      {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "xlsx"},
      {"application/vnd.ms-excel.sheet.macroenabled.12", "xlsx"},
      {"application/vnd.oasis.opendocument.spreadsheet", "ods"},
      {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "docx"},
      {"application/vnd.ms-word.document.macroenabled.12", "docx"},
      {"application/vnd.openxmlformats-officedocument.presentationml.presentation", "pptx"},
      {"application/vnd.openxmlformats-officedocument.presentationml.slideshow", "pptx"},
      {"text/css", "code"}, {"text/javascript", "code"}, {"application/javascript", "code"},
      {"application/x-javascript", "code"}, {"text/yaml", "code"}, {"application/yaml", "code"},
      {"application/x-yaml", "code"}, {"application/toml", "code"}, {"application/x-sh", "code"},
      {"video/quicktime", "video"}, {"video/x-matroska", "video"}, {"video/matroska", "video"},
  });
  const std::string_view by_name = prototype::PreviewKind(PathOf(url));
  // The name is all a file on the disk says about itself.
  if (url.SchemeIsFile())
    return by_name;
  if (!url.SchemeIsHTTPOrHTTPS())
    return {};
  const auto type = base::ToLowerASCII(mime);
  if (const auto found = kTypes.find(type); found != kTypes.end())
    return found->second;
  if (type.ends_with("+json"))
    return "json";
  if (type.starts_with("audio/"))
    return blink::IsSupportedMimeType(type) ? "audio" : "";
  // Servers send most sources as plain text. An archive from the web downloads.
  const bool text = type == "text/plain" || type.starts_with("text/x-");
  return text && (by_name == "json" || by_name == "csv" || by_name == "markdown" || by_name == "code")
             ? by_name : std::string_view();
}

base::DictValue PreviewStrings() {
  using prototype::T;
  base::DictValue strings;
  const auto add = [&](const char* key, std::u16string text) {
    strings.Set(key, base::UTF16ToUTF8(text));
  };
  add("back", T(u"Wróć"));
  add("source", T(u"Źródło"));
  add("fold", T(u"Zwiń"));
  add("zoomOut", T(u"Oddal"));
  add("zoomIn", T(u"Przybliż"));
  add("actualSize", T(u"Rzeczywisty rozmiar"));
  add("find", T(u"Znajdź"));
  add("print", T(u"Drukuj"));
  add("external", T(u"Otwórz w innej aplikacji"));
  add("save", T(u"Pobierz"));
  add("failed", T(u"Nie udało się pokazać pliku."));
  add("tooLarge", T(u"Plik jest za duży na podgląd."));
  add("locked", T(u"Plik jest chroniony hasłem."));
  add("cannotPlay", T(u"Nie da się odtworzyć tego pliku."));
  add("play", T(u"Odtwórz"));
  add("pause", T(u"Wstrzymaj"));
  add("back10", T(u"10 sekund wstecz"));
  add("forward10", T(u"10 sekund dalej"));
  add("position", T(u"Pozycja"));
  add("volume", T(u"Głośność"));
  return strings;
}

std::string ToAttribute(const base::DictValue& value) {
  return base::EscapeForHTML(base::WriteJson(value).value_or("{}"));
}

std::string PreviewHtml(const GURL& url, const network::mojom::URLResponseHead& head,
                        std::string_view kind, const GURL& stream_url, const std::string& nonce) {
  std::string disposition;
  if (head.headers)
    disposition = head.headers->GetNormalizedHeader("Content-Disposition").value_or("");
  const std::string name = base::UTF16ToUTF8(net::GetSuggestedFilename(
      url, disposition, /*referrer_charset=*/"", /*suggested_name=*/"", head.mime_type, "file"));
  base::DictValue kinds;
  for (const auto& [extension, view] : prototype::kPreviewKinds)
    kinds.Set(extension, view);
  base::DictValue file;
  file.Set("kind", kind);
  file.Set("name", name);
  file.Set("url", url.spec());
  file.Set("stream", stream_url.spec());
  file.Set("local", url.SchemeIsFile());
  file.Set("size", static_cast<double>(
      head.client_side_content_decoding_types.empty() ? head.content_length : 0));
  file.Set("charset", head.charset);
  file.Set("kinds", std::move(kinds));

  const std::map<std::string_view, std::string> values = {
      {"language", prototype::UiLanguageIsEnglish() ? "en" : "pl"},
      {"strings", ToAttribute(PreviewStrings())},
      {"file", ToAttribute(file)},
      {"title", base::EscapeForHTML(name)},
      {"nonce", nonce},
      {"style", base::StrCat({kShellStyle, kFilePreviewStyle})},
      {"script", base::StrCat({kShellScript, kFilePreviewScript, "</script>"})},
  };
  // One pass, so that a file's name cannot stand for another part.
  std::string html;
  std::string_view rest(kFilePreviewPage);
  for (size_t open; (open = rest.find("{{")) != std::string_view::npos;) {
    const size_t close = rest.find("}}", open);
    html.append(rest.substr(0, open));
    html.append(values.at(rest.substr(open + 2, close - open - 2)));
    rest.remove_prefix(close + 2);
  }
  html.append(rest);
  return html;
}

// Replaces what the site said about its response with the preview's own policy.
void SetPolicy(network::mojom::URLResponseHead& head, const GURL& url, bool player,
               const GURL& stream_url, const std::string& nonce) {
  const std::string policy = base::StrCat({
      // A player needs the site's origin to ask for the rest of the file.
      player ? "" : "sandbox allow-scripts allow-downloads allow-popups "
                    "allow-popups-to-escape-sandbox; ",
      "default-src 'none'; script-src 'nonce-", nonce, "'; style-src 'nonce-", nonce,
      "'; img-src blob: data:; connect-src ", stream_url.spec(),
      player ? "; media-src * file:" : "", "; base-uri 'none'; form-action 'none'"});
  const std::string status = base::NumberToString(head.headers ? head.headers->response_code() : 200);
  net::HttpResponseHeaders::Builder builder(net::HttpVersion(1, 1), status);
  builder.AddHeader("Content-Type", "text/html; charset=utf-8");
  builder.AddHeader("Content-Security-Policy", policy);
  const std::string cache =
      head.headers ? head.headers->GetNormalizedHeader("Cache-Control").value_or("") : "";
  if (!cache.empty())
    builder.AddHeader("Cache-Control", cache);
  head.headers = builder.Build();
  head.parsed_headers = network::mojom::ParsedHeaders::New();
  head.parsed_headers->content_security_policy = network::ParseContentSecurityPolicies(
      policy, network::mojom::ContentSecurityPolicyType::kEnforce,
      network::mojom::ContentSecurityPolicySource::kHTTP, url);
}

class FilePreviewThrottle final : public blink::URLLoaderThrottle {
 public:
  FilePreviewThrottle(content::FrameTreeNodeId frame, int64_t navigation_id)
      : frame_(frame), navigation_id_(navigation_id) {}

  void WillProcessResponse(const GURL& url, network::mojom::URLResponseHead* head,
                           bool* defer) override {
    auto* page = content::WebContents::FromFrameTreeNodeId(frame_);
    const auto kind = KindOf(url, head->mime_type);
    if (kind.empty() || !page ||
        page->GetPrimaryMainFrame()->GetFrameTreeNodeId() != frame_ ||
        !page->GetOrCreateWebPreferences().javascript_enabled ||
        content::download_utils::MustDownload(page->GetBrowserContext(), url,
                                              head->headers.get(), head->mime_type)) {
      return;
    }
    if (auto* entry = page->GetController().GetPendingEntry();
        entry && entry->IsViewSourceMode()) {
      return;
    }
    const auto id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    const auto nonce = base::Uuid::GenerateRandomV4().AsLowercaseString();
    // Never leaves the renderer: the response below answers the only request.
    const GURL stream_url(base::StrCat({"https://", id, ".zitter-preview.invalid/"}));
    auto stream = ReplaceResponse(*delegate_, *head,
                                  PreviewHtml(url, *head, kind, stream_url, nonce), stream_url);
    if (!stream)
      return;
    SetPolicy(*head, url, kind == "audio" || kind == "video", stream_url, nonce);
    PreviewPage::CreateForWebContents(page);
    PreviewPage::FromWebContents(page)->AddStream(navigation_id_, std::move(stream));
    *defer = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&FilePreviewThrottle::Resume, weak_factory_.GetWeakPtr()));
  }

  const char* NameForLoggingWillProcessResponse() override {
    return "ZitterFilePreviewThrottle";
  }

 private:
  void Resume() { delegate_->Resume(); }

  const content::FrameTreeNodeId frame_;
  const int64_t navigation_id_;
  base::WeakPtrFactory<FilePreviewThrottle> weak_factory_{this};
};

}  // namespace

void AttachFilePreview(content::WebContents& page,
                       base::RepeatingCallback<void(FilePreviewAction)> action) {
  PreviewPage::CreateForWebContents(&page);
  PreviewPage::FromWebContents(&page)->set_action(std::move(action));
}

std::unique_ptr<blink::URLLoaderThrottle> CreateFilePreviewThrottle(
    const network::ResourceRequest& request,
    content::FrameTreeNodeId frame_tree_node_id,
    std::optional<int64_t> navigation_id) {
  if (!frame_tree_node_id || !navigation_id ||
      request.destination != network::mojom::RequestDestination::kDocument) {
    return nullptr;
  }
  return std::make_unique<FilePreviewThrottle>(frame_tree_node_id, *navigation_id);
}

bool RunFilePreviewCommand(content::RenderFrameHost* opener, const GURL& url,
                           bool user_gesture) {
  if (!url.SchemeIs(kCommandScheme))
    return false;
  auto* page = content::WebContents::FromRenderFrameHost(opener);
  if (!page || !user_gesture || opener != page->GetPrimaryMainFrame() ||
      !PreviewDocument::Get(page)) {
    return true;
  }
  if (url.path() == "find") {
    PreviewPage::FromWebContents(page)->Run(FilePreviewAction::kFind);
  } else if (url.path() == "print") {
    PreviewPage::FromWebContents(page)->Run(FilePreviewAction::kPrint);
  } else if (url.path() == "open" && page->GetLastCommittedURL().SchemeIsFile()) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock()},
        base::BindOnce(&VerifyDownloadFilePath, PathOf(page->GetLastCommittedURL())),
        base::BindOnce([](base::FilePath path) {
          if (!path.empty())
            RunDownloadFileAction(DownloadFileAction::kOpen, path);
        }));
  }
  return true;
}

bool ZoomFilePreview(content::WebContents& page, int step) {
  if (!PreviewDocument::Get(&page))
    return false;
  page.GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      base::StrCat({u"postMessage({type: 'zoom', step: ", base::NumberToString16(step),
                    u"}, '*')"}),
      {}, content::ISOLATED_WORLD_ID_CONTENT_END);
  return true;
}

bool IsLocalPreviewCopy(content::WebContents* page, const GURL& url,
                        const std::optional<url::Origin>& initiator) {
  return page && url.SchemeIsBlob() && initiator && initiator->opaque() &&
         initiator->GetTupleOrPrecursorTupleIfOpaque().scheme() == url::kFileScheme &&
         page->GetLastCommittedURL().SchemeIsFile() && PreviewDocument::Get(page);
}

}  // namespace zitter::content_embedder
