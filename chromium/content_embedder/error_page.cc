// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "error_page.h"

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace zitter::content_embedder {

std::string BuildErrorPage(const ErrorPageText& text, bool polish, bool dark) {
  const std::string_view theme = dark ? "dark" : "light";
  return base::StrCat({R"HTML(<!doctype html>
<html lang=")HTML", polish ? "pl" : "en", R"HTML(" data-theme=")HTML", theme, R"HTML(">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content=")HTML", theme, R"HTML(">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<title>)HTML", text.title, R"HTML(</title>
<style>
  :root {
    color-scheme: light;
    --base: #f4f1ec;
    --ink: #25212d;
    --surface: #fdfaf7;
    --line: #ded7e1;
    --muted: #635a6e;
    --accent: #654892;
    --accent-soft: #eee5f8;
    --warning: #9a3129;
    --warning-soft: #fce7e2;
    background: var(--base);
    color: var(--ink);
  }
  :root[data-theme="dark"] {
    color-scheme: dark;
    --base: #17151d;
    --ink: #f3edf8;
    --surface: #211e2a;
    --line: #3c3549;
    --muted: #bbb1c7;
    --accent: #caaeef;
    --accent-soft: #382b4e;
    --warning: #ffb4a8;
    --warning-soft: #492927;
  }
  body {
    box-sizing: border-box;
    display: grid;
    place-items: center;
    min-height: 100vh;
    margin: 0;
    padding: clamp(12px, 5vw, 48px);
    font: 15px/1.5 system-ui, sans-serif;
  }
  main {
    box-sizing: border-box;
    width: min(100%, 30rem);
    padding: clamp(18px, 5vw, 34px);
    border: 1px solid var(--line);
    border-radius: 20px;
    background: var(--surface);
    overflow-wrap: anywhere;
  }
  .symbol {
    display: grid;
    place-items: center;
    width: 44px;
    height: 44px;
    margin-bottom: 20px;
    border-radius: 13px;
    background: var(--accent-soft);
    color: var(--accent);
    font: 600 22px/1 system-ui, sans-serif;
  }
  main.warning {
    --accent: var(--warning);
    --accent-soft: var(--warning-soft);
  }
  h1 {
    margin: 0 0 8px;
    color: var(--ink);
    font-size: clamp(22px, 5vw, 32px);
    line-height: 1.12;
    letter-spacing: -.025em;
  }
  p { margin: 0; color: var(--muted); }
  a { display: inline-block; margin-top: 16px; color: var(--ink); text-underline-offset: 3px; }
  footer { margin-top: 24px; padding-top: 14px; border-top: 1px solid var(--line); }
  code { font: 12px ui-monospace, monospace; color: var(--muted); }
</style>
<main id=")HTML", text.id, text.warning ? "\" class=\"warning" : "", R"HTML(">
  <div class="symbol" aria-hidden="true">!</div>
  <h1>)HTML", text.title, R"HTML(</h1>
  <p>)HTML", text.hint, "</p>", text.action, R"HTML(
  <footer><code>)HTML", text.code, "</code></footer>\n</main>\n"});
}

std::string ErrorPageLink(const GURL& url, std::string_view label) {
  return base::StrCat({"<a rel=\"noreferrer\" href=\"", base::EscapeForHTML(url.spec()),
                       "\">", label, "</a>"});
}

bool IsErrorPageClick(content::NavigationHandle& navigation) {
  auto* frame = navigation.GetWebContents()->GetPrimaryMainFrame();
  return navigation.IsInPrimaryMainFrame() && frame->IsErrorDocument() &&
         navigation.IsRendererInitiated() && navigation.HasUserGesture() &&
         navigation.GetInitiatorFrameToken() == frame->GetFrameToken() &&
         navigation.GetRequestMethod() == "GET" &&
         ui::PageTransitionCoreTypeIs(navigation.GetPageTransition(),
                                      ui::PAGE_TRANSITION_LINK);
}

}  // namespace zitter::content_embedder
