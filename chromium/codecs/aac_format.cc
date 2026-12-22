// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#include "zitter_codecs/aac_format.h"

#include <algorithm>
#include <array>
#include <iterator>

#include "base/memory/raw_span.h"
#include "media/base/decoder_buffer.h"

namespace zitter_codecs {

namespace {

constexpr std::array<int, 13> kSampleRates = {
    96000, 88200, 64000, 48000, 44100, 32000, 24000,
    22050, 16000, 12000, 11025, 8000,  7350};
constexpr size_t kAdtsHeaderSize = 7;
constexpr size_t kAdtsCrcSize = 2;
constexpr size_t kMaxAdtsFrameSize = (1 << 13) - 1;
constexpr uint8_t kLowComplexity = 2;
constexpr uint8_t kSbr = 5;
constexpr uint8_t kPs = 29;
// SBR doubles the core rate and tops out at 48 kHz.
constexpr int kMaxSbrCoreRate = 24000;

class BitReader {
 public:
  explicit BitReader(base::span<const uint8_t> data) : data_(data) {}

  // Returns zero past the end; check ok() after the last read.
  uint32_t Read(int bits) {
    uint32_t value = 0;
    for (; bits > 0; --bits, ++position_) {
      const size_t byte = position_ / 8;
      if (byte >= data_.size()) {
        ok_ = false;
        return 0;
      }
      value = (value << 1) | ((data_[byte] >> (7 - position_ % 8)) & 1);
    }
    return value;
  }
  bool ok() const { return ok_; }

 private:
  const base::raw_span<const uint8_t> data_;
  size_t position_ = 0;
  bool ok_ = true;
};

}  // namespace

int AacFormat::sample_rate() const {
  return frequency_index < kSampleRates.size() ? kSampleRates[frequency_index]
                                               : 0;
}

std::optional<AdtsFrame> ParseAdtsFrame(base::span<const uint8_t> data) {
  // A raw access unit never starts with the sync word: its first three bits
  // would be the end element.
  if (data.size() < kAdtsHeaderSize || data[0] != 0xFF ||
      (data[1] & 0xF6) != 0xF0) {
    return std::nullopt;
  }
  const bool has_crc = !(data[1] & 1);
  AdtsFrame frame;
  frame.header_size = kAdtsHeaderSize + (has_crc ? kAdtsCrcSize : 0);
  frame.format.object_type = (data[2] >> 6) + 1;
  frame.format.frequency_index = (data[2] >> 2) & 0xF;
  frame.format.channel_config = ((data[2] & 1) << 2) | (data[3] >> 6);
  const size_t frame_size =
      (size_t{data[3] & 3u} << 11) | (size_t{data[4]} << 3) | (data[5] >> 5);
  const bool single_access_unit = !(data[6] & 3);
  if (frame_size != data.size() || frame_size <= frame.header_size ||
      !single_access_unit || !frame.format.sample_rate()) {
    return std::nullopt;
  }
  return frame;
}

scoped_refptr<media::DecoderBuffer> WithoutAdtsHeader(
    scoped_refptr<media::DecoderBuffer> buffer) {
  if (buffer->end_of_stream()) {
    return buffer;
  }
  const base::span<const uint8_t> data(*buffer);
  const auto frame = ParseAdtsFrame(data);
  if (!frame) {
    return buffer;
  }
  auto raw =
      media::DecoderBuffer::CopyFrom(data.subspan(frame->header_size));
  raw->set_timestamp(buffer->timestamp());
  raw->set_duration(buffer->duration());
  raw->set_is_key_frame(buffer->is_key_frame());
  if (buffer->discard_padding()) {
    raw->set_discard_padding(*buffer->discard_padding());
  }
  return raw;
}

std::optional<AacFormat> AacFormatFromStream(int sample_rate, int channels) {
  const auto rate = std::ranges::find(kSampleRates, sample_rate);
  if (rate == kSampleRates.end() || channels < 1 ||
      (channels > 6 && channels != 8)) {
    return std::nullopt;
  }
  AacFormat format;
  format.frequency_index = std::distance(kSampleRates.begin(), rate);
  format.channel_config = channels == 8 ? 7 : channels;
  return format;
}

std::optional<AacFormat> AacFormatWithPossibleExtension(
    base::span<const uint8_t> config) {
  BitReader reader(config);
  AacFormat format;
  format.object_type = reader.Read(5);
  format.frequency_index = reader.Read(4);
  format.channel_config = reader.Read(4);
  const bool explicit_sbr = format.object_type == kSbr;
  if (explicit_sbr) {
    if (reader.Read(4) == 0xF) {
      return std::nullopt;
    }
    format.object_type = reader.Read(5);
  }
  const bool short_frames = reader.Read(1);
  if (!reader.ok() || short_frames || format.object_type != kLowComplexity ||
      !format.sample_rate() || format.sample_rate() > kMaxSbrCoreRate ||
      format.channel_config < 1 || format.channel_config > 7) {
    return std::nullopt;
  }
  // Only PS can still hide behind explicit SBR, and it needs a mono core.
  if (explicit_sbr && format.channel_config != 1) {
    return std::nullopt;
  }
  return format;
}

std::vector<uint8_t> MakeAudioSpecificConfig(const AacFormat& format,
                                             AacExtension extension) {
  uint32_t bits = 0;
  int count = 0;
  auto write = [&](uint32_t value, int size) {
    bits = (bits << size) | value;
    count += size;
  };
  if (extension == AacExtension::kNone) {
    write(format.object_type, 5);
    write(format.frequency_index, 4);
    write(format.channel_config, 4);
  } else {
    write(extension == AacExtension::kPs ? kPs : kSbr, 5);
    write(format.frequency_index, 4);
    write(format.channel_config, 4);
    // Three steps up the table is twice the rate.
    write(format.frequency_index - 3, 4);
    write(format.object_type, 5);
  }
  write(0, 3);  // GASpecificConfig: 1024 samples, no core coder, no extension.
  std::vector<uint8_t> config;
  for (int left = count; left > 0; left -= 8) {
    config.push_back(left >= 8 ? bits >> (left - 8) : bits << (8 - left));
  }
  return config;
}

std::vector<uint8_t> MakeAdtsFrame(const AacFormat& format,
                                   base::span<const uint8_t> access_unit) {
  const size_t size = kAdtsHeaderSize + access_unit.size();
  if (access_unit.empty() || size > kMaxAdtsFrameSize ||
      format.object_type < 1 || format.object_type > 4) {
    return {};
  }
  std::vector<uint8_t> frame = {
      0xFF,
      0xF1,
      static_cast<uint8_t>(((format.object_type - 1) << 6) |
                           (format.frequency_index << 2) |
                           (format.channel_config >> 2)),
      static_cast<uint8_t>((format.channel_config << 6) | (size >> 11)),
      static_cast<uint8_t>(size >> 3),
      static_cast<uint8_t>((size << 5) | 0x1F),
      0xFC,
  };
  frame.insert(frame.end(), access_unit.begin(), access_unit.end());
  return frame;
}

}  // namespace zitter_codecs
