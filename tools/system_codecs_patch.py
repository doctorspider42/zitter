#!/usr/bin/env python3
# Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
"""Chromium edits that move H.264 and AAC decoding to the operating system.

The GN argument `zitter_system_codecs` turns them on. While it is false the
build keeps FFmpeg's H.264 and AAC decoders and OpenH264.

A journal in //zitter_codecs records every edit, so `--reverse` restores the
checkout even after this script changes, and keeps unrelated local edits.
"""
import argparse
import json
import os
from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
OWNED_DIR = 'zitter_codecs'
JOURNAL = f'{OWNED_DIR}/journal.json'
SOURCES = ('options.gni', 'aac_format.h', 'aac_format.cc',
           'blocking_audio_decoder.h', 'blocking_audio_decoder.cc')
FFMPEG = 'third_party/ffmpeg/'
FFMPEG_CONFIG = FFMPEG + 'chromium/config/Chrome/'
PLATFORMS = ('mac/arm64', 'mac/x64', 'win/x64')
MEDIA_PLAYER = 'third_party/blink/renderer/platform/media/web_media_player_impl'
REMOVED_DECODERS = ('H264_DECODER', 'AAC_DECODER')
# Helpers that only those decoders use in this configuration.
REMOVED_HELPERS = ('CABAC', 'H264CHROMA', 'H264DSP', 'H264PRED', 'H264QPEL', 'VIDEODSP',
                   'BSWAPDSP', 'SINEWIN')

# (path, old, new): each old text is replaced once.
EDITS = [
    # Build: one argument selects the FFmpeg configuration and drops OpenH264.
    ('media/media_options.gni', 'import("//third_party/libaom/options.gni")\n',
     'import("//third_party/libaom/options.gni")\nimport("//zitter_codecs/options.gni")\n'),
    ('media/media_options.gni',
     '  if (is_ios || (is_android && current_cpu == "arm") || !proprietary_codecs) {\n'
     '    media_use_openh264 = false\n',
     '  if (is_ios || (is_android && current_cpu == "arm") || !proprietary_codecs ||\n'
     '      zitter_system_codecs) {\n'
     '    media_use_openh264 = false\n'),
    ('media/media_options.gni',
     '  enable_ffmpeg_video_decoders =\n'
     '      media_use_ffmpeg && (!is_android || current_cpu != "arm")\n}\n',
     '  enable_ffmpeg_video_decoders =\n'
     '      media_use_ffmpeg && !zitter_system_codecs &&\n'
     '      (!is_android || current_cpu != "arm")\n}\n\n'
     '# Zitter: the C++ code takes ENABLE_FFMPEG_VIDEO_DECODERS for both codecs.\n'
     'assert(!zitter_system_codecs ||\n'
     '           (!enable_ffmpeg_video_decoders && !media_use_openh264),\n'
     '       "zitter_system_codecs excludes the bundled H.264 codecs")\n'),
    (FFMPEG + 'BUILD.gn', 'import("//build/config/sanitizers/sanitizers.gni")\n',
     'import("//build/config/sanitizers/sanitizers.gni")\nimport("//zitter_codecs/options.gni")\n'),
    (FFMPEG + 'BUILD.gn',
     '    "chromium/config/$ffmpeg_branding/$os_config/$ffmpeg_arch"\n',
     '    "chromium/config/$ffmpeg_branding/$os_config/$ffmpeg_arch"\n\n'
     'if (zitter_system_codecs) {\n'
     '  platform_config_root = "//zitter_codecs/ffmpeg/$os_config/$ffmpeg_arch"\n\n'
     '  # The parsers need h264_parse, h264_parser, h264_ps, h264_sei, h264data and\n'
     '  # aac_ac3_parser; everything else here only serves the two decoders.\n'
     '  _zitter_decoder_sources = [\n'
     '    "*/aac/*",\n'
     '    "*aacps*",\n'
     '    "*aacsbr.c",\n'
     '    "*sbrdsp*",\n'
     '    "*/bswapdsp*",\n'
     '    "*_bswapdsp*",\n'
     '    "*/cabac.c",\n'
     '    "*/fpel.asm",\n'
     '    "*/h264_cabac.c",\n'
     '    "*/h264_cavlc.c",\n'
     '    "*/h264_chroma*",\n'
     '    "*/h264_deblock*",\n'
     '    "*/h264_direct.c",\n'
     '    "*/h264_idct*",\n'
     '    "*h264_intrapred*",\n'
     '    "*/h264_loopfilter.c",\n'
     '    "*/h264_mb.c",\n'
     '    "*/h264_picture.c",\n'
     '    "*/h264_qpel*",\n'
     '    "*/h264_refs.c",\n'
     '    "*/h264_slice.c",\n'
     '    "*/h264_weight*",\n'
     '    "*h264chroma*",\n'
     '    "*h264cmc*",\n'
     '    "*/h264dec.c",\n'
     '    "*h264dsp*",\n'
     '    "*h264idct*",\n'
     '    "*h264pred*",\n'
     '    "*h264qpel*",\n'
     '    "*/qpel.asm",\n'
     '    "*videodsp*",\n'
     '  ]\n'
     '  _zitter_c = filter_exclude(ffmpeg_c_sources, _zitter_decoder_sources)\n'
     '  _zitter_gas = filter_exclude(ffmpeg_gas_sources, _zitter_decoder_sources)\n'
     '  _zitter_asm = filter_exclude(ffmpeg_asm_sources, _zitter_decoder_sources)\n'
     '  ffmpeg_c_sources = []\n'
     '  ffmpeg_c_sources = _zitter_c\n'
     '  ffmpeg_gas_sources = []\n'
     '  ffmpeg_gas_sources = _zitter_gas\n'
     '  ffmpeg_asm_sources = []\n'
     '  ffmpeg_asm_sources = _zitter_asm\n'
     '}\n'),
    # FFmpeg: the demuxers must describe streams they cannot decode.
    (FFMPEG + 'libavcodec/h264_parser.c',
     '    ff_h264dsp_init(&p->h264dsp, 8, 1);\n',
     '#if CONFIG_H264DSP\n'
     '    ff_h264dsp_init(&p->h264dsp, 8, 1);\n'
     '#else\n'
     '    /* Zitter: the parser only searches for start codes. */\n'
     '    p->h264dsp.startcode_find_candidate = ff_startcode_find_candidate_c;\n'
     '#endif\n'),
    (FFMPEG + 'libavcodec/aac_ac3_parser.c',
     '            /* ADTS does not support USAC */\n',
     '#if !CONFIG_AAC_DECODER\n'
     '            /* Zitter: no decoder corrects these later. They describe the core\n'
     '             * layer, whose duration also holds for HE-AAC. */\n'
     '            avctx->sample_rate = hdr.sample_rate;\n'
     '            avctx->frame_size = 1024;\n'
     '            s1->duration = hdr.samples;\n'
     '            if (hdr.chan_config) {\n'
     '                av_channel_layout_uninit(&avctx->ch_layout);\n'
     '                av_channel_layout_default(&avctx->ch_layout,\n'
     '                                          hdr.chan_config == 7 ? 8 : hdr.chan_config);\n'
     '            }\n'
     '#endif\n'
     '            /* ADTS does not support USAC */\n'),
    (FFMPEG + 'libavformat/demux.c',
     '        avpriv_h264_has_num_reorder_frames(sti->avctx) == sti->avctx->has_b_frames)\n'
     '        return 1;\n#endif\n',
     '        avpriv_h264_has_num_reorder_frames(sti->avctx) == sti->avctx->has_b_frames)\n'
     '        return 1;\n#else\n'
     '    /* Zitter: nothing decodes frames here, so more probing learns nothing. */\n'
     '    return 1;\n#endif\n'),
    # Demuxed configurations.
    ('media/ffmpeg/ffmpeg_common.cc', '#include "media/formats/mp4/aac.h"\n',
     '#include "media/formats/mp4/aac.h"\n#include "media/parsers/h264_parser.h"\n'),
    ('media/ffmpeg/ffmpeg_common.cc',
     'const char* GetAllowedVideoDecoders() {\n',
     '#if BUILDFLAG(USE_PROPRIETARY_CODECS) && !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '// Zitter: without FFmpeg\'s decoder nothing else reads the parameter sets.\n'
     'void ReadH264ParameterSet(base::span<const uint8_t> sps_data,\n'
     '                          VideoColorSpace& color_space,\n'
     '                          VideoChromaSampling& chroma_sampling,\n'
     '                          VideoAspectRatio& aspect_ratio,\n'
     '                          bool has_container_aspect_ratio) {\n'
     '  std::vector<uint8_t> stream = {0, 0, 0, 1};\n'
     '  stream.insert(stream.end(), sps_data.begin(), sps_data.end());\n'
     '  H264Parser parser;\n'
     '  parser.SetStream(stream);\n'
     '  H264NALU nalu;\n'
     '  int sps_id = 0;\n'
     '  if (parser.AdvanceToNextNALU(&nalu) != H264Parser::kOk ||\n'
     '      nalu.nal_unit_type != H264NALU::kSPS ||\n'
     '      parser.ParseSPS(&sps_id) != H264Parser::kOk) {\n'
     '    return;\n'
     '  }\n'
     '  const H264SPS* sps = parser.GetSPS(sps_id);\n'
     '  if (!color_space.IsSpecified()) {\n'
     '    color_space = sps->GetColorSpace();\n'
     '  }\n'
     '  chroma_sampling = sps->GetChromaSampling();\n'
     '  if (!has_container_aspect_ratio && sps->sar_width > 0 &&\n'
     '      sps->sar_height > 0) {\n'
     '    aspect_ratio = VideoAspectRatio::PAR(sps->sar_width, sps->sar_height);\n'
     '  }\n'
     '}\n'
     '#endif\n\n'
     'const char* GetAllowedVideoDecoders() {\n'),
    ('media/ffmpeg/ffmpeg_common.cc',
     '      // All the heuristics failed, let\'s assign a default profile\n',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '      if (codec_context->extradata && codec_context->extradata_size) {\n'
     '        mp4::AVCDecoderConfigurationRecord avc_config;\n'
     '        if (avc_config.Parse(\n'
     '                AVCodecContextExtraDataToSpan(codec_context.get())) &&\n'
     '            !avc_config.sps_list.empty()) {\n'
     '          ReadH264ParameterSet(avc_config.sps_list.front(), color_space,\n'
     '                               chroma_sampling, aspect_ratio,\n'
     '                               stream->sample_aspect_ratio.num ||\n'
     '                                   codec_context->sample_aspect_ratio.num);\n'
     '          natural_size = aspect_ratio.GetNaturalSize(visible_rect);\n'
     '        }\n'
     '      }\n'
     '#endif\n'
     '      // All the heuristics failed, let\'s assign a default profile\n'),
    ('media/ffmpeg/ffmpeg_common.cc',
     '    default:\n      break;\n  }\n\n  base::TimeDelta seek_preroll;\n',
     '    case AudioCodec::kAAC:\n'
     '      // Zitter: FFmpeg sets the format only when it can decode AAC.\n'
     '      if (codec_context->sample_fmt == AV_SAMPLE_FMT_NONE) {\n'
     '        sample_format = kSampleFormatPlanarF32;\n'
     '      }\n'
     '      break;\n\n'
     '    default:\n      break;\n  }\n\n  base::TimeDelta seek_preroll;\n'),
    ('media/ffmpeg/ffmpeg_common.cc',
     '  // Verify that AudioConfig.bytes_per_channel was calculated correctly for\n',
     '  if (codec == AudioCodec::kAAC &&\n'
     '      codec_context->sample_fmt == AV_SAMPLE_FMT_NONE) {\n'
     '    return true;\n'
     '  }\n\n'
     '  // Verify that AudioConfig.bytes_per_channel was calculated correctly for\n'),
    # Capability answers follow what the GPU process reports.
    ('media/base/supported_types.cc', '    case VideoCodec::kH264:\n      return true;\n',
     '    case VideoCodec::kH264:\n'
     '      // Zitter: without a bundled decoder the platform decides.\n'
     '      return IsDecoderBuiltInVideoCodec(type.codec) ||\n'
     '             GetSupplementalDecoderVideoProfileCache()->IsProfileSupported(\n'
     '                 type.profile);\n'),
    ('media/base/supported_types.cc',
     '  if (type.profile != AudioCodecProfile::kXHE_AAC) {\n    return true;\n  }\n',
     '  if (type.profile != AudioCodecProfile::kXHE_AAC) {\n'
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '    // Zitter: AAC and H.264 leave FFmpeg together.\n'
     '    return GetSupplementalDecoderAudioTypeCache()->IsProfileSupported(\n'
     '        {AudioCodec::kAAC, AudioCodecProfile::kUnknown, false});\n'
     '#else\n'
     '    return true;\n'
     '#endif\n'
     '  }\n'),
    ('media/mojo/services/gpu_mojo_media_client_mac.cc',
     '    audio_configs.emplace_back(AudioCodec::kAAC, AudioCodecProfile::kXHE_AAC);\n',
     '    audio_configs.emplace_back(AudioCodec::kAAC, AudioCodecProfile::kXHE_AAC);\n'
     '    // Zitter: LC, HE and HEv2.\n'
     '    audio_configs.emplace_back(AudioCodec::kAAC, AudioCodecProfile::kUnknown);\n'),
    ('media/mojo/services/gpu_mojo_media_client_win.cc',
     '    if (base::win::GetVersion() >= base::win::Version::WIN11_22H2 &&\n'
     '        InitializeMediaFoundation()) {\n',
     '    // Zitter: LC, HE and HEv2. Windows N has no decoder without its media pack.\n'
     '    if (MediaFoundationAudioDecoder::IsAacDecoderAvailable()) {\n'
     '      audio_configs.emplace_back(AudioCodec::kAAC, AudioCodecProfile::kUnknown);\n'
     '    }\n\n'
     '    if (base::win::GetVersion() >= base::win::Version::WIN11_22H2 &&\n'
     '        InitializeMediaFoundation()) {\n'),
    # HE-AAC may only announce its real sample rate in the bitstream.
    ('media/renderers/audio_renderer_impl.cc',
     '  bool use_stream_params =\n      !expecting_config_changes_ ||',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '  // Zitter: the platform decoder may find HE-AAC in a stream that announces\n'
     '  // plain AAC, and then doubles the sample rate.\n'
     '  if (current_decoder_config_.codec() == AudioCodec::kAAC) {\n'
     '    expecting_config_changes_ = true;\n'
     '  }\n'
     '#endif\n\n'
     '  bool use_stream_params =\n      !expecting_config_changes_ ||'),
    # Both decoders live in the GPU process, and no bundled decoder takes over when
    # it dies. Losing it restarts the player instead of ending the playback.
    ('media/mojo/clients/mojo_audio_decoder.cc',
     '        base::BindOnce(std::move(decode_cb), DecoderStatus::Codes::kFailed));\n',
     '        // Zitter: the pipe closes before the disconnect handler runs.\n'
     '        base::BindOnce(std::move(decode_cb),\n'
     '                       DecoderStatus::Codes::kDisconnected));\n'),
    ('media/mojo/clients/mojo_video_decoder.cc',
     '                       DecoderStatus::Codes::kFailedToGetDecoderBuffer));\n',
     '                       // Zitter: the pipe closes before the disconnect handler\n'
     '                       // runs.\n'
     '                       DecoderStatus::Codes::kDisconnected));\n'),
    # A renderer that has already failed must not block the seek before a restart.
    ('media/renderers/renderer_impl.cc',
     '  if (state_ != STATE_PLAYING) {\n    DCHECK_EQ(state_, STATE_ERROR);\n    return;\n  }\n\n'
     '  flush_cb_ = std::move(flush_cb);\n',
     '  if (state_ != STATE_PLAYING) {\n    DCHECK_EQ(state_, STATE_ERROR);\n'
     '    // Zitter: the player restarts after this seek.\n'
     '    task_runner_->PostTask(FROM_HERE, std::move(flush_cb));\n    return;\n  }\n\n'
     '  flush_cb_ = std::move(flush_cb);\n'),
    ('media/base/pipeline_impl.cc', '#include "media/base/video_decoder_config.h"\n',
     '#include "media/base/video_decoder_config.h"\n#include "media/media_buildflags.h"\n'),
    ('media/base/pipeline_impl.cc',
     '  // PIPELINE_ERROR_HARDWARE_CONTEXT_RESET and DEMUXER_ERROR_DETECTED_HLS are\n',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '  // Zitter: a lost GPU process takes the decoders with it. A seek in progress\n'
     '  // still completes, so its callback stays.\n'
     '  if (error == PIPELINE_ERROR_DISCONNECTED &&\n'
     '      (state_ == State::kPlaying || state_ == State::kSeeking)) {\n'
     '    main_task_runner_->PostTask(\n'
     '        FROM_HERE, base::BindOnce(\n'
     '                       [](base::WeakPtr<PipelineImpl> pipeline) {\n'
     '                         if (pipeline && pipeline->client_) {\n'
     '                           pipeline->client_->OnError(\n'
     '                               PIPELINE_ERROR_HARDWARE_CONTEXT_RESET);\n'
     '                         }\n'
     '                       },\n'
     '                       weak_pipeline_));\n'
     '    return;\n'
     '  }\n'
     '#endif\n\n'
     '  // PIPELINE_ERROR_HARDWARE_CONTEXT_RESET and DEMUXER_ERROR_DETECTED_HLS are\n'),
    (MEDIA_PLAYER + '.h',
     '#if BUILDFLAG(IS_WIN)\n  // The media time when a hardware context reset occurs.',
     '  // Zitter: restarts after the GPU process died, to give up when it keeps dying.\n'
     '  base::TimeTicks last_decoder_restart_;\n'
     '  int decoder_restarts_ = 0;\n\n'
     '#if BUILDFLAG(IS_WIN)\n  // The media time when a hardware context reset occurs.'),
    (MEDIA_PLAYER + '.cc',
     '#if BUILDFLAG(IS_WIN)\n'
     '  // An error or another hardware context reset (HCR) occurred within a very\n',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '  // Zitter: the pipeline reports a lost GPU process as this reset.\n'
     '  if (status == media::PIPELINE_ERROR_HARDWARE_CONTEXT_RESET) {\n'
     '    const auto now = base::TimeTicks::Now();\n'
     '    if (now - last_decoder_restart_ > base::Seconds(10)) {\n'
     '      decoder_restarts_ = 0;\n'
     '    }\n'
     '    last_decoder_restart_ = now;\n'
     '    if (++decoder_restarts_ <= 3) {\n'
     '      ScheduleRestart();\n'
     '      return;\n'
     '    }\n'
     '  }\n'
     '#endif\n\n'
     '#if BUILDFLAG(IS_WIN)\n'
     '  // An error or another hardware context reset (HCR) occurred within a very\n'),
    # The next read after a failure must still learn that the decoder is gone.
    ('media/filters/decoder_stream.h', '  bool decoder_produced_a_frame_;\n',
     '  bool decoder_produced_a_frame_;\n\n'
     '  // Zitter: whether the process with |decoder_| died.\n'
     '  bool decoder_disconnected_ = false;\n'),
    ('media/filters/decoder_stream.cc',
     '    SatisfyRead(\n'
     '        base::unexpected(DecoderStatus::Codes::kDecoderStreamInErrorState));\n',
     '    SatisfyRead(base::unexpected(\n'
     '        decoder_disconnected_\n'
     '            ? DecoderStatus::Codes::kDisconnected\n'
     '            : DecoderStatus::Codes::kDecoderStreamInErrorState));\n'),
    ('media/filters/decoder_stream.cc',
     '            << GetStreamTypeString() << " decode error!";\n\n',
     '            << GetStreamTypeString() << " decode error!";\n\n'
     '        decoder_disconnected_ =\n'
     '            status.code() == DecoderStatus::Codes::kDisconnected;\n'),
    # A paused player may sleep after the restart only if no seek waits for a frame.
    (MEDIA_PLAYER + '.cc',
     '                            paused_ && !seeking_ && !needs_first_frame_;\n',
     '                            paused_ && !seeking_ && !needs_first_frame_ &&\n'
     '                            // Zitter: a seek may still wait for its frame.\n'
     '                            (!decoder_restarts_ ||\n'
     '                             ready_state_ >= kReadyStateHaveCurrentData);\n'),
    # Shared AAC helpers.
    ('media/filters/BUILD.gn', '      "mac/audio_toolbox_audio_decoder.cc",\n',
     '      "//zitter_codecs/aac_format.cc",\n      "//zitter_codecs/aac_format.h",\n'
     '      "mac/audio_toolbox_audio_decoder.cc",\n'),
    ('media/filters/BUILD.gn', '      "win/media_foundation_audio_decoder.cc",\n',
     '      "//zitter_codecs/aac_format.cc",\n      "//zitter_codecs/aac_format.h",\n'
     '      "win/media_foundation_audio_decoder.cc",\n'),
    # Web Audio.
    ('media/filters/audio_file_reader.h', '  // Open() reads the audio data format so',
     '  // Zitter: the decoder for AAC when FFmpeg has none. Set it before Open().\n'
     '  void set_aac_decoder(std::unique_ptr<AudioDecoder> decoder) {\n'
     '    aac_decoder_ = std::move(decoder);\n'
     '  }\n\n'
     '  // Open() reads the audio data format so'),
    ('media/filters/audio_file_reader.h', '  std::unique_ptr<AudioDecoder> decoder_;\n',
     '  std::unique_ptr<AudioDecoder> decoder_;\n'
     '  std::unique_ptr<AudioDecoder> aac_decoder_;\n'
     '  bool received_output_ = false;\n'),
    ('media/filters/audio_file_reader.cc', '  // By default, use the FFmpegAudioDecoder.\n',
     '  if (!decoder_ && config.codec() == AudioCodec::kAAC) {\n'
     '    decoder_ = std::move(aac_decoder_);\n'
     '  }\n\n'
     '  // By default, use the FFmpegAudioDecoder.\n'),
    ('media/filters/audio_file_reader.cc',
     '  // Ensure that there are no unsupported midstream configuration changes.\n',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '  // Zitter: the platform decoder may find HE-AAC in a stream that announces\n'
     '  // plain AAC. Its first output then sets the format.\n'
     '  if (!received_output_ && config_->codec() == AudioCodec::kAAC) {\n'
     '    config_->Initialize(\n'
     '        config_->codec(), config_->sample_format(),\n'
     '        {buffer->channel_layout(), buffer->channel_count()},\n'
     '        buffer->sample_rate(), config_->extra_data(),\n'
     '        config_->encryption_scheme(), config_->seek_preroll(),\n'
     '        config_->codec_delay());\n'
     '  }\n'
     '#endif\n'
     '  received_output_ = true;\n\n'
     '  // Ensure that there are no unsupported midstream configuration changes.\n'),
    ('content/renderer/media/audio_decoder.cc',
     '#include "third_party/blink/public/platform/web_audio_bus.h"\n',
     '#include "third_party/blink/public/platform/web_audio_bus.h"\n'
     '#include "zitter_codecs/blocking_audio_decoder.h"\n'),
    ('content/renderer/media/audio_decoder.cc',
     '  bool open_success = reader->Open();\n',
     '#if !BUILDFLAG(ENABLE_FFMPEG_VIDEO_DECODERS)\n'
     '  reader->set_aac_decoder(zitter_codecs::CreateBlockingGpuAudioDecoder());\n'
     '#endif\n'
     '  bool open_success = reader->Open();\n'),
    ('content/renderer/media/audio_decoder.cc',
     '  const size_t number_of_channels = reader->channels();\n'
     '  const double sample_rate = reader->sample_rate();\n',
     '  size_t number_of_channels = reader->channels();\n'
     '  double sample_rate = reader->sample_rate();\n'),
    ('content/renderer/media/audio_decoder.cc',
     '  // Allocate and configure the output audio channel data and then\n',
     '  // Zitter: decoding may correct what the container announced.\n'
     '  number_of_channels = reader->channels();\n'
     '  sample_rate = reader->sample_rate();\n\n'
     '  // Allocate and configure the output audio channel data and then\n'),
    ('content/renderer/BUILD.gn', '    "media/audio_decoder.cc",\n',
     '    "//zitter_codecs/blocking_audio_decoder.cc",\n'
     '    "//zitter_codecs/blocking_audio_decoder.h",\n'
     '    "media/audio_decoder.cc",\n'),
    ('third_party/blink/renderer/modules/webaudio/base_audio_context.cc',
     '    worker_pool::PostTask(\n        FROM_HERE,\n        CrossThreadBindOnce(\n'
     '            &DecodeOnBackgroundThread,',
     '    worker_pool::PostTask(\n        FROM_HERE,\n'
     '        // Zitter: AAC waits for the GPU process.\n'
     '        {base::MayBlock(), base::WithBaseSyncPrimitives()},\n'
     '        CrossThreadBindOnce(\n'
     '            &DecodeOnBackgroundThread,'),
    # VideoToolbox: take what the bundled decoder used to handle.
    ('media/gpu/mac/video_toolbox_video_decoder.cc',
     '  return VTIsHardwareDecodeSupported(kCMVideoCodecType_H264);\n',
     '  // Zitter: macOS also decodes H.264 in software.\n  return true;\n'),
    ('media/gpu/mac/video_toolbox_video_decoder.cc',
     '        /*profile_max=*/H264PROFILE_HIGH,\n'
     '        /*coded_size_min=*/kMinSize,\n'
     '        /*coded_size_max=*/kLegacyMaxSize,\n',
     '        /*profile_max=*/H264PROFILE_HIGH444PREDICTIVEPROFILE,\n'
     '        /*coded_size_min=*/gfx::Size(1, 1),\n'
     '        /*coded_size_max=*/kModernMaxSize,\n'),
    ('media/gpu/mac/video_toolbox_h264_accelerator.cc',
     '#if defined(ARCH_CPU_X86_FAMILY)\n'
     '      // Allow software decoding on Intel hardware where the cutoff is around\n'
     '      // 480p and breaks tests.\n'
     '      /*allow_software_decoding=*/true,\n'
     '#else\n'
     '      /*allow_software_decoding=*/false,\n'
     '#endif  // defined(ARCH_CPU_X86_FAMILY)\n'
     '      /*bit_depth=*/8,\n'
     '      /*chroma_sampling=*/VideoChromaSampling::k420,\n',
     '      // Zitter: there is no bundled decoder for what the hardware refuses.\n'
     '      /*allow_software_decoding=*/true,\n'
     '      /*bit_depth=*/bit_depth_,\n'
     '      /*chroma_sampling=*/chroma_sampling_,\n'),
    ('media/gpu/mac/video_toolbox_h264_accelerator.cc',
     '  ResetFrameData();\n  return Status::kOk;\n}\n',
     '  ResetFrameData();\n'
     '  bit_depth_ = 8 + sps->bit_depth_luma_minus8;\n'
     '  chroma_sampling_ = sps->GetChromaSampling();\n'
     '  return Status::kOk;\n}\n'),
    ('media/gpu/mac/video_toolbox_h264_accelerator.cc',
     'void VideoToolboxH264Accelerator::Reset() {\n',
     'bool VideoToolboxH264Accelerator::SupportsAllChromaSampling() {\n'
     '  return true;\n}\n\n'
     'void VideoToolboxH264Accelerator::Reset() {\n'),
    ('media/gpu/mac/video_toolbox_h264_accelerator.h', '  void Reset() override;\n',
     '  void Reset() override;\n  bool SupportsAllChromaSampling() override;\n'),
    ('media/gpu/mac/video_toolbox_h264_accelerator.h',
     '  bool first_decode_ = true;\n',
     '  bool first_decode_ = true;\n\n'
     '  // Format of the current frame.\n'
     '  uint8_t bit_depth_ = 8;\n'
     '  VideoChromaSampling chroma_sampling_ = VideoChromaSampling::k420;\n'),
    ('media/gpu/h264_decoder.h', '    virtual bool RequiresRefLists();\n',
     '    virtual bool RequiresRefLists();\n\n'
     '    // Zitter: whether 4:2:2 and 4:4:4 decode as well as 4:2:0.\n'
     '    virtual bool SupportsAllChromaSampling();\n'),
    ('media/gpu/h264_decoder.cc',
     'bool H264Decoder::H264Accelerator::RequiresRefLists() {\n  return false;\n}\n',
     'bool H264Decoder::H264Accelerator::RequiresRefLists() {\n  return false;\n}\n\n'
     'bool H264Decoder::H264Accelerator::SupportsAllChromaSampling() {\n  return false;\n}\n'),
    ('media/gpu/h264_decoder.cc',
     '  if (chroma_sampling_ != VideoChromaSampling::k420) {\n',
     '  if (chroma_sampling_ != VideoChromaSampling::k420 &&\n'
     '      !accelerator_->SupportsAllChromaSampling()) {\n'),
    # Calls: WebRTC has no H.264 decoder of its own to fall back to.
    ('third_party/blink/renderer/platform/peerconnection/rtc_video_decoder_adapter.cc',
     '#include "media/base/platform_features.h"\n',
     '#include "media/base/platform_features.h"\n#include "media/base/supported_types.h"\n'),
    ('third_party/blink/renderer/platform/peerconnection/rtc_video_decoder_adapter.cc',
     '#else\n  return true;\n#endif\n}\n',
     '#else\n'
     '  // Zitter: H.264 has none without the bundled decoder.\n'
     '  return video_codec != media::VideoCodec::kH264 ||\n'
     '         media::IsDecoderBuiltInVideoCodec(video_codec);\n'
     '#endif\n}\n'),
]

MAC_DECODER = 'media/filters/mac/audio_toolbox_audio_decoder'
EDITS += [
    (MAC_DECODER + '.h', '#include <memory>\n', '#include <memory>\n#include <vector>\n'),
    (MAC_DECODER + '.h', '#include "media/base/media_export.h"\n',
     '#include "media/base/media_export.h"\n#include "zitter_codecs/aac_format.h"\n'),
    (MAC_DECODER + '.h', '  bool CreateDecoder(const AudioDecoderConfig& config);\n',
     '  bool CreateDecoder(const AudioDecoderConfig& config);\n\n'
     '  // Zitter: LC, HE and HEv2.\n'
     '  bool IsPlainAac() const;\n'
     '  void PrepareAac();\n'
     '  DecoderStatus DecodeBuffer(scoped_refptr<DecoderBuffer> buffer);\n'
     '  // Holds buffers back until one of them tells whether the stream has SBR or\n'
     '  // PS, then decodes them.\n'
     '  DecoderStatus DetectExtension(scoped_refptr<DecoderBuffer> buffer);\n'),
    (MAC_DECODER + '.h', '  base::TimeDelta last_input_timestamp_ = kNoTimestamp;\n',
     '  base::TimeDelta last_input_timestamp_ = kNoTimestamp;\n\n'
     '  // Zitter: LC, HE and HEv2.\n'
     '  AudioDecoderConfig config_;\n'
     '  std::vector<uint8_t> aac_config_;\n'
     '  std::optional<zitter_codecs::AacFormat> undetermined_format_;\n'
     '  std::vector<scoped_refptr<DecoderBuffer>> held_buffers_;\n'
     '  // The converter drops its own delay from the first output after a start.\n'
     '  bool pad_next_output_ = true;\n'
     '  int consecutive_errors_ = 0;\n'),
    (MAC_DECODER + '.cc',
     '  // We use AudioToolbox for decoding xHE-AAC content and that\'s available on\n'
     '  // macOS 10.15 or higher.\n'
     '  return config.profile() == AudioCodecProfile::kXHE_AAC;\n}\n',
     '  // xHE-AAC needs macOS 10.15 or higher; the other profiles are older.\n'
     '  return config.codec() == AudioCodec::kAAC;\n}\n\n'
     '// Zitter: how many buffers may pass without telling whether HE-AAC follows, and\n'
     '// how many damaged ones in a row become silence.\n'
     'constexpr size_t kMaxHeldBuffers = 8;\n'
     'constexpr int kMaxConsecutiveErrors = 16;\n\n'
     '// Asks the system parser what one access unit holds. SBR and PS may be\n'
     '// announced nowhere else. Empty when this access unit does not tell.\n'
     'std::optional<zitter_codecs::AacExtension> FindAacExtension(\n'
     '    const zitter_codecs::AacFormat& format,\n'
     '    base::span<const uint8_t> access_unit) {\n'
     '  std::vector<uint8_t> frames =\n'
     '      zitter_codecs::MakeAdtsFrame(format, access_unit);\n'
     '  if (frames.empty()) {\n'
     '    return std::nullopt;\n'
     '  }\n'
     '  // The parser reports formats once it sees a second header.\n'
     '  const std::vector<uint8_t> frame = frames;\n'
     '  frames.insert(frames.end(), frame.begin(), frame.end());\n\n'
     '  AudioFileStreamID stream = nullptr;\n'
     '  if (AudioFileStreamOpen(\n'
     '          nullptr,\n'
     '          [](void*, AudioFileStreamID, AudioFileStreamPropertyID,\n'
     '             AudioFileStreamPropertyFlags*) {},\n'
     '          [](void*, UInt32, UInt32, const void*,\n'
     '             AudioStreamPacketDescription*) {},\n'
     '          kAudioFileAAC_ADTSType, &stream) != noErr) {\n'
     '    return std::nullopt;\n'
     '  }\n'
     '  std::optional<zitter_codecs::AacExtension> extension;\n'
     '  UInt32 size = 0;\n'
     '  if (AudioFileStreamParseBytes(stream, frames.size(), frames.data(),\n'
     '                                kAudioFileStreamParseFlag_Discontinuity) ==\n'
     '          noErr &&\n'
     '      AudioFileStreamGetPropertyInfo(stream,\n'
     '                                     kAudioFileStreamProperty_FormatList,\n'
     '                                     &size, nullptr) == noErr) {\n'
     '    std::vector<AudioFormatListItem> formats(size /\n'
     '                                             sizeof(AudioFormatListItem));\n'
     '    size = formats.size() * sizeof(AudioFormatListItem);\n'
     '    if (!formats.empty() &&\n'
     '        AudioFileStreamGetProperty(stream, kAudioFileStreamProperty_FormatList,\n'
     '                                   &size, formats.data()) == noErr &&\n'
     '        size >= sizeof(AudioFormatListItem)) {\n'
     '      switch (formats[0].mASBD.mFormatID) {\n'
     '        case kAudioFormatMPEG4AAC_HE_V2:\n'
     '          extension = zitter_codecs::AacExtension::kPs;\n'
     '          break;\n'
     '        case kAudioFormatMPEG4AAC_HE:\n'
     '          extension = zitter_codecs::AacExtension::kSbr;\n'
     '          break;\n'
     '        default:\n'
     '          extension = zitter_codecs::AacExtension::kNone;\n'
     '      }\n'
     '    }\n'
     '  }\n'
     '  AudioFileStreamClose(stream);\n'
     '  return extension;\n}\n'),
    (MAC_DECODER + '.cc',
     '        << "Only xHE-AAC/AC3/E-AC3 decoding is supported by this decoder.";\n',
     '        << "Only AAC/AC3/E-AC3 decoding is supported by this decoder.";\n'),
    (MAC_DECODER + '.cc', '  const bool success = CreateDecoder(config);\n',
     '  config_ = config;\n'
     '  PrepareAac();\n'
     '  const bool success = CreateDecoder(config);\n'),
    (MAC_DECODER + '.cc',
     '  InputData input_data;\n  input_data.buffer = buffer.get();\n',
     '  if (IsPlainAac()) {\n'
     '    buffer = zitter_codecs::WithoutAdtsHeader(std::move(buffer));\n'
     '  }\n'
     '  std::move(decode_cb_bound)\n'
     '      .Run(undetermined_format_ ? DetectExtension(std::move(buffer))\n'
     '                                : DecodeBuffer(std::move(buffer)));\n'
     '}\n\n'
     'bool AudioToolboxAudioDecoder::IsPlainAac() const {\n'
     '  return config_.codec() == AudioCodec::kAAC &&\n'
     '         config_.profile() != AudioCodecProfile::kXHE_AAC;\n'
     '}\n\n'
     'void AudioToolboxAudioDecoder::PrepareAac() {\n'
     '  aac_config_ = config_.extra_data();\n'
     '  undetermined_format_.reset();\n'
     '  held_buffers_.clear();\n'
     '  pad_next_output_ = true;\n'
     '  consecutive_errors_ = 0;\n'
     '  if (!IsPlainAac()) {\n'
     '    return;\n'
     '  }\n'
     '  if (aac_config_.empty()) {\n'
     '    // ADTS streams describe themselves in each frame.\n'
     '    if (auto format = zitter_codecs::AacFormatFromStream(\n'
     '            config_.samples_per_second(), config_.channels())) {\n'
     '      aac_config_ = zitter_codecs::MakeAudioSpecificConfig(\n'
     '          *format, zitter_codecs::AacExtension::kNone);\n'
     '    }\n'
     '  }\n'
     '  undetermined_format_ =\n'
     '      zitter_codecs::AacFormatWithPossibleExtension(aac_config_);\n'
     '}\n\n'
     'DecoderStatus AudioToolboxAudioDecoder::DetectExtension(\n'
     '    scoped_refptr<DecoderBuffer> buffer) {\n'
     '  std::optional<zitter_codecs::AacExtension> extension;\n'
     '  const bool end_of_stream = buffer->end_of_stream();\n'
     '  if (!end_of_stream) {\n'
     '    extension = FindAacExtension(*undetermined_format_, base::span(*buffer));\n'
     '  }\n'
     '  held_buffers_.push_back(std::move(buffer));\n'
     '  if (!extension && !end_of_stream && held_buffers_.size() < kMaxHeldBuffers) {\n'
     '    return OkStatus();\n'
     '  }\n'
     '  if (extension && *extension != zitter_codecs::AacExtension::kNone) {\n'
     '    aac_config_ = zitter_codecs::MakeAudioSpecificConfig(*undetermined_format_,\n'
     '                                                         *extension);\n'
     '    decoder_.reset();\n'
     '    if (!CreateDecoder(config_)) {\n'
     '      return DecoderStatus::Codes::kFailedToCreateDecoder;\n'
     '    }\n'
     '  }\n'
     '  undetermined_format_.reset();\n'
     '  for (auto& held : std::exchange(held_buffers_, {})) {\n'
     '    DecoderStatus status = DecodeBuffer(std::move(held));\n'
     '    if (!status.is_ok()) {\n'
     '      return status;\n'
     '    }\n'
     '  }\n'
     '  return OkStatus();\n'
     '}\n\n'
     'DecoderStatus AudioToolboxAudioDecoder::DecodeBuffer(\n'
     '    scoped_refptr<DecoderBuffer> buffer) {\n'
     '  if (!decoder_) {\n'
     '    return DecoderStatus::Codes::kFailedToCreateDecoder;\n'
     '  }\n\n'
     '  InputData input_data;\n  input_data.buffer = buffer.get();\n'),
    (MAC_DECODER + '.cc',
     '      OnOutputReady(AudioDiscardHelper::TimeInfo::FromBuffer(*buffer), nullptr);\n'
     '      std::move(decode_cb_bound).Run(OkStatus());\n      return;\n',
     '      OnOutputReady(AudioDiscardHelper::TimeInfo::FromBuffer(*buffer), nullptr);\n'
     '      return OkStatus();\n'),
    (MAC_DECODER + '.cc',
     '      limiter_queue_->Flush();\n    }\n\n'
     '    std::move(decode_cb_bound).Run(OkStatus());\n    return;\n  }\n',
     '      limiter_queue_->Flush();\n    }\n\n'
     '    return OkStatus();\n  }\n'),
    (MAC_DECODER + '.cc',
     '        << "AudioConverterFillComplexBuffer() failed";\n'
     '    std::move(decode_cb_bound)\n'
     '        .Run(DecoderStatus::Codes::kPlatformDecodeFailure);\n'
     '    return;\n  }\n',
     '        << "AudioConverterFillComplexBuffer() failed";\n'
     '    if (!IsPlainAac() || buffer->end_of_stream() ||\n'
     '        ++consecutive_errors_ > kMaxConsecutiveErrors) {\n'
     '      return DecoderStatus::Codes::kPlatformDecodeFailure;\n'
     '    }\n'
     '    // Keep damaged streams going, and in sync, with silence.\n'
     '    AudioConverterReset(decoder_.get());\n'
     '    pad_next_output_ = true;\n'
     '    output_bus_->Zero();\n'
     '    num_frames = output_bus_->frames();\n'
     '  } else {\n'
     '    consecutive_errors_ = 0;\n'
     '    if (IsPlainAac() && pad_next_output_) {\n'
     '      pad_next_output_ = false;\n'
     '      const size_t missing = output_bus_->frames() - num_frames;\n'
     '      if (missing > 0 && !buffer->end_of_stream()) {\n'
     '        for (int i = 0; i < output_bus_->channels(); ++i) {\n'
     '          auto channel = output_bus_->channel(i);\n'
     '          std::copy_backward(channel.begin(), channel.begin() + num_frames,\n'
     '                             channel.end());\n'
     '          std::ranges::fill(channel.first(missing), 0.0f);\n'
     '        }\n'
     '        num_frames = output_bus_->frames();\n'
     '      }\n'
     '    }\n'
     '  }\n'),
    (MAC_DECODER + '.cc',
     '                                      base::Unretained(this), time_info));\n\n'
     '  std::move(decode_cb_bound).Run(OkStatus());\n}\n',
     '                                      base::Unretained(this), time_info));\n\n'
     '  return OkStatus();\n}\n'),
    (MAC_DECODER + '.cc', '  last_input_timestamp_ = kNoTimestamp;\n  base::BindPost',
     '  last_input_timestamp_ = kNoTimestamp;\n'
     '  held_buffers_.clear();\n'
     '  pad_next_output_ = true;\n'
     '  consecutive_errors_ = 0;\n  base::BindPost'),
    (MAC_DECODER + '.cc',
     '      // Input is xHE-AAC / USAC.\n'
     '      CHECK_EQ(config.profile(), AudioCodecProfile::kXHE_AAC);\n',
     '      if (config.profile() != AudioCodecProfile::kXHE_AAC) {\n'
     '        magic_cookie = mp4::ESDescriptor::CreateEsds(aac_config_);\n'
     '        AudioFormatInfo format_info = {};\n'
     '        format_info.mASBD.mFormatID = kAudioFormatMPEG4AAC;\n'
     '        format_info.mMagicCookie = magic_cookie.data();\n'
     '        format_info.mMagicCookieSize = magic_cookie.size();\n'
     '        UInt32 list_size = 0;\n'
     '        auto status = AudioFormatGetPropertyInfo(\n'
     '            kAudioFormatProperty_FormatList, sizeof(format_info), &format_info,\n'
     '            &list_size);\n'
     '        std::vector<AudioFormatListItem> formats(list_size /\n'
     '                                                 sizeof(AudioFormatListItem));\n'
     '        list_size = formats.size() * sizeof(AudioFormatListItem);\n'
     '        if (status == noErr && !formats.empty()) {\n'
     '          status = AudioFormatGetProperty(kAudioFormatProperty_FormatList,\n'
     '                                          sizeof(format_info), &format_info,\n'
     '                                          &list_size, formats.data());\n'
     '        }\n'
     '        if (status != noErr || list_size < sizeof(AudioFormatListItem)) {\n'
     '          OSSTATUS_MEDIA_LOG(ERROR, status, media_log_)\n'
     '              << "No AAC format for this configuration";\n'
     '          return false;\n'
     '        }\n'
     '        // The richest format comes first.\n'
     '        input_format = formats[0].mASBD;\n'
     '        if (input_format.mSampleRate < limits::kMinSampleRate ||\n'
     '            input_format.mSampleRate > limits::kMaxSampleRate ||\n'
     '            input_format.mChannelsPerFrame < 1 ||\n'
     '            input_format.mChannelsPerFrame >\n'
     '                static_cast<UInt32>(kMaxConcurrentChannels) ||\n'
     '            input_format.mFramesPerPacket < 1 ||\n'
     '            input_format.mFramesPerPacket > 4096) {\n'
     '          return false;\n'
     '        }\n'
     '        break;\n'
     '      }\n\n'
     '      // Input is xHE-AAC / USAC.\n'),
    (MAC_DECODER + '.cc',
     '    // macOS doesn\'t provide a default target loudness. Use the value\n',
     '  }\n\n'
     '  if (config.codec() == AudioCodec::kAAC &&\n'
     '      config.profile() == AudioCodecProfile::kXHE_AAC) {\n'
     '    // macOS doesn\'t provide a default target loudness. Use the value\n'),
    (MAC_DECODER + '.cc', '#include <optional>\n\n', '#include <optional>\n#include <utility>\n\n'),
]

WIN_DECODER = 'media/filters/win/media_foundation_audio_decoder'
EDITS += [
    (WIN_DECODER + '.h', '  static std::unique_ptr<MediaFoundationAudioDecoder> Create();\n',
     '  static std::unique_ptr<MediaFoundationAudioDecoder> Create();\n\n'
     '  // Zitter: whether this Windows installation decodes AAC.\n'
     '  static bool IsAacDecoderAvailable();\n'),
    (WIN_DECODER + '.cc', '#include "media/base/win/mf_initializer.h"\n',
     '#include "media/base/win/mf_initializer.h"\n#include "zitter_codecs/aac_format.h"\n'),
    (WIN_DECODER + '.cc', '  // Sometimes HE-AAC configurations may be off by a factor of two, so allow\n',
     '  // Zitter: SBR doubles the sample rate and PS turns mono into stereo.\n'
     '  if (config.codec() == AudioCodec::kAAC &&\n'
     '      (config.samples_per_second() == static_cast<int>(format.nSamplesPerSec) ||\n'
     '       2 * config.samples_per_second() ==\n'
     '           static_cast<int>(format.nSamplesPerSec)) &&\n'
     '      (config.channels() == format.nChannels ||\n'
     '       (config.channels() == 1 && format.nChannels == 2))) {\n'
     '    return true;\n'
     '  }\n\n'
     '  // Sometimes HE-AAC configurations may be off by a factor of two, so allow\n'),
    (WIN_DECODER + '.cc',
     '      if (config.profile() == AudioCodecProfile::kXHE_AAC &&\n'
     '          base::win::GetVersion() >= base::win::Version::WIN11_22H2) {\n',
     '      if (config.profile() != AudioCodecProfile::kXHE_AAC ||\n'
     '          base::win::GetVersion() >= base::win::Version::WIN11_22H2) {\n'),
    (WIN_DECODER + '.cc',
     'MediaFoundationAudioDecoder::MediaFoundationAudioDecoder() = default;\n',
     '// static\n'
     'bool MediaFoundationAudioDecoder::IsAacDecoderAvailable() {\n'
     '  if (!InitializeMediaFoundation()) {\n'
     '    return false;\n'
     '  }\n'
     '  MFT_REGISTER_TYPE_INFO type_info = {MFMediaType_Audio, MFAudioFormat_AAC};\n'
     '  base::win::ScopedCoMem<IMFActivate*> acts;\n'
     '  UINT32 acts_num = 0;\n'
     '  if (FAILED(MFTEnumEx(MFT_CATEGORY_AUDIO_DECODER,\n'
     '                       MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_LOCALMFT |\n'
     '                           MFT_ENUM_FLAG_SORTANDFILTER,\n'
     '                       &type_info, nullptr, &acts, &acts_num))) {\n'
     '    return false;\n'
     '  }\n'
     '  // SAFETY: MFTEnumEx() returns `acts_num` pointers in `acts`.\n'
     '  for (auto* act : UNSAFE_BUFFERS(base::span(acts.get(), acts_num))) {\n'
     '    act->Release();\n'
     '  }\n'
     '  return acts_num > 0;\n'
     '}\n\n'
     'MediaFoundationAudioDecoder::MediaFoundationAudioDecoder() = default;\n'),
    (WIN_DECODER + '.cc', '  config_ = config;\n  output_cb_ = output_cb;\n',
     '  config_ = config;\n  output_cb_ = output_cb;\n'
     '  if (config.codec() == AudioCodec::kAAC && config.extra_data().empty()) {\n'
     '    // ADTS streams describe themselves in each frame.\n'
     '    if (auto format = zitter_codecs::AacFormatFromStream(\n'
     '            config.samples_per_second(), config.channels())) {\n'
     '      config_.Initialize(config.codec(), config.sample_format(),\n'
     '                         {config.channel_layout(), config.channels()},\n'
     '                         config.samples_per_second(),\n'
     '                         zitter_codecs::MakeAudioSpecificConfig(\n'
     '                             *format, zitter_codecs::AacExtension::kNone),\n'
     '                         config.encryption_scheme(), config.seek_preroll(),\n'
     '                         config.codec_delay());\n'
     '    }\n'
     '  }\n'),
    (WIN_DECODER + '.cc', '  if (has_reset_) {\n    ResetTimestampState();\n',
     '  if (config_.codec() == AudioCodec::kAAC) {\n'
     '    buffer = zitter_codecs::WithoutAdtsHeader(std::move(buffer));\n'
     '  }\n\n'
     '  if (has_reset_) {\n    ResetTimestampState();\n'),
]


def _target(root, path):
    target = root / path
    if target.is_symlink() or not target.resolve().is_relative_to(root):
        raise ValueError(f'System codec path escapes the checkout: {path}')
    return target


def _swap(text, old, new, path):
    if text.count(old) != 1:
        raise ValueError(f'Unexpected upstream layout in {path}; review the system codec edits')
    return text.replace(old, new, 1)


def _set_config(text, name, path):
    text, count = re.subn(rf'^([#%]define CONFIG_{name}) 1$', r'\1 0', text, flags=re.M)
    if count != 1:
        raise ValueError(f'Unexpected CONFIG_{name} in {path}')
    return text


def ffmpeg_config(root):
    """The Chrome configuration without the two decoders, as {path: bytes}."""
    result = {}
    for platform in PLATFORMS:
        base = _target(root, FFMPEG_CONFIG + platform)
        files = [path for path in sorted(base.rglob('*')) if path.is_file() and path.name != '.DS_Store']
        if not files:
            raise ValueError(f'No FFmpeg configuration for {platform}')
        for source in files:
            name = source.relative_to(base).as_posix()
            path = FFMPEG_CONFIG + f'{platform}/{name}'
            text = _target(root, path).read_bytes().decode('utf-8')
            if name in ('config_components.h', 'config_components.asm'):
                for decoder in REMOVED_DECODERS:
                    text = _set_config(text, decoder, path)
            elif name in ('config.h', 'config.asm'):
                for helper in REMOVED_HELPERS:
                    text = _set_config(text, helper, path)
                if name == 'config.h':
                    text = _swap(text, " --enable-decoder='aac,h264'", '', path)
            elif name == 'libavcodec/codec_list.c':
                for decoder in ('h264', 'aac'):
                    text = _swap(text, f'    &ff_{decoder}_decoder,\n', '', path)
            result[f'{OWNED_DIR}/ffmpeg/{platform}/{name}'] = text.encode('utf-8')
    return result


def _read_journal(root):
    path = _target(root, JOURNAL)
    if path.exists():
        return json.loads(path.read_text(encoding='utf-8'))
    owned = _target(root, OWNED_DIR)
    if owned.exists() and any(owned.iterdir()):
        raise ValueError(f'Refusing to use an unowned directory: {owned}')
    return {'edits': [], 'files': []}


def _load(root, texts, path):
    # Bytes as they are: Windows' text mode would turn CRLF into LF.
    if path not in texts:
        data = _target(root, path).read_bytes()
        texts[path] = [data, data.decode('utf-8')]
    return texts[path]


def prepare(checkout, *, reverse=False):
    """Plan every write as {path: (old bytes, new bytes)}; None means no file."""
    root = Path(checkout).resolve()
    journal = _read_journal(root)
    texts = {}
    # First take back what an earlier run did, whichever version it was.
    for path, old, new in reversed(journal['edits']):
        entry = _load(root, texts, path)
        # An interrupted run may have left this file unedited.
        if new in entry[1] or entry[1].count(old) != 1:
            entry[1] = _swap(entry[1], new, old, path)
    files = {}
    if not reverse:
        for path, old, new in EDITS:
            entry = _load(root, texts, path)
            if new in entry[1]:
                raise ValueError(f'System codec edit without a journal in {path}')
            entry[1] = _swap(entry[1], old, new, path)
        files = {f'{OWNED_DIR}/{name}': (ROOT / 'chromium/codecs' / name).read_bytes()
                 for name in SOURCES}
        files.update(ffmpeg_config(root))
        record = {'edits': [list(edit) for edit in EDITS], 'files': sorted(files)}
        files[JOURNAL] = (json.dumps(record, indent=1) + '\n').encode('utf-8')
    # The journal goes first when applying and last when reversing, so that an
    # interrupted run can still be undone.
    plan = {}
    if JOURNAL in files:
        target = _target(root, JOURNAL)
        plan[target] = (target.read_bytes() if target.exists() else None, files.pop(JOURNAL))
    plan.update((_target(root, path), (data, text.encode('utf-8')))
                for path, (data, text) in texts.items())
    stale = [path for path in journal['files'] if path not in files]
    if reverse and journal['files']:
        stale.append(JOURNAL)
    for path in stale:
        target = _target(root, path)
        plan[target] = (target.read_bytes() if target.exists() else None, None)
    for path, data in files.items():
        target = _target(root, path)
        plan[target] = (target.read_bytes() if target.exists() else None, data)
    return plan


def _write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    # A compiler never sees a half-written source file.
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix='.zitter-codecs-', delete=False) as output:
        temporary = Path(output.name)
        output.write(data)
    # Closed first: Windows cannot replace a file through an open handle.
    try:
        os.chmod(temporary, path.stat().st_mode if path.exists() else 0o644)
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def _put(path, data):
    if data is None:
        path.unlink(missing_ok=True)
        # Leave no empty directories of ours behind.
        for parent in path.parents:
            if OWNED_DIR not in parent.parts or not parent.is_dir() or any(parent.iterdir()):
                break
            parent.rmdir()
    else:
        _write(path, data)


def apply(plan):
    """Apply idempotently; unchanged files keep their mtimes. Roll back on error."""
    for path, (old, _) in plan.items():
        if (path.read_bytes() if path.exists() else None) != old:
            raise ValueError('System codec sources changed during staging')
    written = []
    try:
        for path, (old, new) in plan.items():
            if old != new:
                written.append(path)
                _put(path, new)
    except Exception:
        for path in reversed(written):
            _put(path, plan[path][0])
        raise
    return written


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkout', type=Path, metavar='CHROMIUM_SRC')
    parser.add_argument('--reverse', action='store_true', help='restore the checkout')
    parser.add_argument('--check', action='store_true', help='only list what would change')
    args = parser.parse_args()
    try:
        plan = prepare(args.checkout, reverse=args.reverse)
        changed = [path for path, (old, new) in plan.items() if old != new]
        if not args.check:
            apply(plan)
    except (OSError, ValueError) as error:
        sys.exit(f'System codec patch failed: {error}')
    root = args.checkout.resolve()
    for path in changed:
        print(path.relative_to(root).as_posix())
    print(f'{len(changed)} files {"would change" if args.check else "changed"}', file=sys.stderr)


if __name__ == '__main__':
    main()
