// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#ifndef ZITTER_CODECS_AAC_FORMAT_H_
#define ZITTER_CODECS_AAC_FORMAT_H_

#include <stddef.h>
#include <stdint.h>

#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "base/memory/scoped_refptr.h"

namespace media {
class DecoderBuffer;
}

namespace zitter_codecs {

// The core AAC layer, without SBR and PS.
struct AacFormat {
  uint8_t object_type = 2;
  uint8_t frequency_index = 0;
  uint8_t channel_config = 0;

  int sample_rate() const;
};

// How HE-AAC extends the core layer.
enum class AacExtension { kNone, kSbr, kPs };

struct AdtsFrame {
  AacFormat format;
  size_t header_size = 0;
};

// Parses `data` when it is exactly one ADTS frame holding one access unit.
std::optional<AdtsFrame> ParseAdtsFrame(base::span<const uint8_t> data);

// Returns `buffer` without its ADTS header, or `buffer` itself when it is raw
// AAC. Operating system decoders are given raw access units.
scoped_refptr<media::DecoderBuffer> WithoutAdtsHeader(
    scoped_refptr<media::DecoderBuffer> buffer);

// The core format for a stream that carries no AudioSpecificConfig.
std::optional<AacFormat> AacFormatFromStream(int sample_rate, int channels);

// The core format when the bitstream may hold more than `config` signals: SBR
// or PS that only the bitstream announces. Empty when `config` is conclusive.
std::optional<AacFormat> AacFormatWithPossibleExtension(
    base::span<const uint8_t> config);

// Builds an AudioSpecificConfig with explicit hierarchical signalling.
std::vector<uint8_t> MakeAudioSpecificConfig(const AacFormat& format,
                                             AacExtension extension);

// Wraps a raw access unit in an ADTS header. Empty when it does not fit.
std::vector<uint8_t> MakeAdtsFrame(const AacFormat& format,
                                   base::span<const uint8_t> access_unit);

}  // namespace zitter_codecs

#endif  // ZITTER_CODECS_AAC_FORMAT_H_
