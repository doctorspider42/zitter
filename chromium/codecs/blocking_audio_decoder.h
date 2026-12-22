// Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
#ifndef ZITTER_CODECS_BLOCKING_AUDIO_DECODER_H_
#define ZITTER_CODECS_BLOCKING_AUDIO_DECODER_H_

#include <memory>

#include "media/base/audio_decoder.h"

namespace zitter_codecs {

// Returns a decoder for media::AudioFileReader, which needs each callback to
// run before the call returns. It hands the work to the audio decoder in the
// GPU process, where the operating system codecs are reachable, and blocks.
//
// Decode() only queues: errors and output arrive with the end of stream
// buffer. Use it on a thread that may block.
std::unique_ptr<media::AudioDecoder> CreateBlockingGpuAudioDecoder();

}  // namespace zitter_codecs

#endif  // ZITTER_CODECS_BLOCKING_AUDIO_DECODER_H_
