// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// The page shown in place of a site that failed to load or was blocked.

#ifndef ZITTER_CONTENT_ERROR_PAGE_H_
#define ZITTER_CONTENT_ERROR_PAGE_H_

#include <string>
#include <string_view>

class GURL;
namespace content {
class NavigationHandle;
}

namespace zitter::content_embedder {

struct ErrorPageText {
  // The <main> element's ID, which tests look for.
  std::string_view id;
  std::string_view title;
  std::string_view hint;
  std::string_view code;
  // From ErrorPageLink, or empty.
  std::string action;
  // Draws the symbol in the warning color.
  bool warning = false;
};

std::string BuildErrorPage(const ErrorPageText& text, bool polish, bool dark);

// The page's one way on. `label` is trusted text.
std::string ErrorPageLink(const GURL& url, std::string_view label);

// Whether the user started `navigation` by clicking a link on the error page
// its tab shows. Only BuildErrorPage puts links there.
bool IsErrorPageClick(content::NavigationHandle& navigation);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_ERROR_PAGE_H_
