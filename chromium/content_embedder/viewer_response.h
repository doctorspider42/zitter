// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
// Puts a document of Zitter's in place of a response, and keeps the response.

#ifndef ZITTER_CONTENT_VIEWER_RESPONSE_H_
#define ZITTER_CONTENT_VIEWER_RESPONSE_H_

#include <string>

#include "services/network/public/mojom/url_response_head.mojom-forward.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"
#include "third_party/blink/public/mojom/loader/transferrable_url_loader.mojom.h"
#include "url/gurl.h"

namespace zitter::content_embedder {

// Called from WillProcessResponse(), which must then defer and resume later.
// Returns the original response, to be read once from `stream_url`, or null
// when nothing was replaced.
blink::mojom::TransferrableURLLoaderPtr ReplaceResponse(
    blink::URLLoaderThrottle::Delegate& delegate,
    network::mojom::URLResponseHead& head,
    const std::string& document,
    const GURL& stream_url);

}  // namespace zitter::content_embedder

#endif  // ZITTER_CONTENT_VIEWER_RESPONSE_H_
