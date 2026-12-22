// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#ifndef ZITTER_CONTENT_PDF_VIEWER_ORIGIN_H_
#define ZITTER_CONTENT_PDF_VIEWER_ORIGIN_H_

#include "url/gurl.h"
#include "url/origin.h"

namespace zitter::content_embedder {

inline constexpr char kPdfViewerUrl[] = "chrome-untrusted://pdf/";
inline constexpr char kPdfViewerPluginPath[] = "zitter-pdf-viewer";
inline constexpr char kPdfEnginePluginPath[] = "zitter-pdf-engine";

inline url::Origin PdfViewerOrigin() {
  return url::Origin::Create(GURL(kPdfViewerUrl));
}

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_PDF_VIEWER_ORIGIN_H_
