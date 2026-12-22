// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0

#include "zitter_content/viewer_response.h"

#include <tuple>
#include <utility>

#include "base/byte_size.h"
#include "base/containers/span.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/system/data_pipe.h"
#include "net/http/http_response_headers.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"

namespace zitter::content_embedder {

blink::mojom::TransferrableURLLoaderPtr ReplaceResponse(
    blink::URLLoaderThrottle::Delegate& delegate,
    network::mojom::URLResponseHead& head,
    const std::string& document,
    const GURL& stream_url) {
  mojo::ScopedDataPipeProducerHandle producer;
  mojo::ScopedDataPipeConsumerHandle consumer;
  if (mojo::CreateDataPipe(document.size(), producer, consumer) != MOJO_RESULT_OK ||
      producer->WriteAllData(base::as_byte_span(document)) != MOJO_RESULT_OK) {
    return nullptr;
  }
  producer.reset();

  mojo::PendingRemote<network::mojom::URLLoader> loader;
  std::ignore = loader.InitWithNewPipeAndPassReceiver();
  mojo::Remote<network::mojom::URLLoaderClient> client;
  auto receiver = client.BindNewPipeAndPassReceiver();
  network::URLLoaderCompletionStatus status(net::OK);
  status.decoded_body_length = base::ByteSize(document.size());
  client->OnComplete(status);

  auto original = blink::mojom::TransferrableURLLoader::New();
  original->url = stream_url;
  original->head = head.Clone();
  if (head.headers) {
    original->head->headers =
        base::MakeRefCounted<net::HttpResponseHeaders>(head.headers->raw_headers());
  }
  original->head->intercepted_by_plugin = true;
  delegate.InterceptResponse(std::move(loader), std::move(receiver),
                             &original->url_loader, &original->url_loader_client,
                             &consumer);
  original->body = std::move(consumer);

  // Content would otherwise treat the replaced response as a download.
  head.intercepted_by_plugin = true;
  head.mime_type = "text/html";
  head.charset = "utf-8";
  head.client_side_content_decoding_types.clear();
  return original;
}

}  // namespace zitter::content_embedder
