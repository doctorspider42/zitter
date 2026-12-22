# H.264 and AAC through the operating system

With the GN argument `zitter_system_codecs = true` Zitter contains no H.264 or
AAC decoder and no OpenH264 encoder. macOS (VideoToolbox, AudioToolbox) and
Windows (D3D11/D3D12 video, Media Foundation) do that work. Packaging requires
the argument; without it a build behaves like stock Chromium.

This describes what the package contains. Whether it settles patent licensing is
a question for a lawyer.

## What changes

`tools/system_codecs_patch.py` edits the Chromium checkout, and
`tools/stage_content_embedder.py` runs it.

- FFmpeg is compiled from configurations in `//zitter_codecs/ffmpeg`, generated
  from Chromium's own, without the two decoders and the code only they use.
- The macOS audio decoder also takes AAC-LC, HE-AAC and HE-AAC v2, including
  streams that announce HE-AAC only inside the audio data.
- VideoToolbox may decode H.264 in software and accepts all sizes up to 8192
  pixels, 10-bit, 4:2:2 and 4:4:4.
- `decodeAudioData()` sends AAC to the GPU process.
- `canPlayType()`, `isTypeSupported()` and `MediaCapabilities` report what the
  GPU process found on this computer.

## What stays in the package

FFmpeg's demuxers and its H.264 and AAC parsers, which read stream headers but
decode no picture or sound, and its decoders for other formats, such as MP3,
Opus, Vorbis and FLAC. VP8, VP9 and AV1 are unaffected.

## What no longer plays

- Interlaced H.264. The page gets a decode error; `canPlayType()` cannot tell in
  advance.
- H.264 when hardware acceleration is off or the GPU process cannot decode video.
- An H.264 or AAC video, once the GPU process has crashed more than three times in
  quick succession. After a single crash the player restarts its decoders.
- On Windows, H.264 the graphics card cannot decode, and H.264 and AAC on
  Windows N without the Media Feature Pack.
- Calls send H.264 only where the system has an encoder; otherwise they use VP8,
  VP9 or AV1.

The Windows part has not been built or tested.

## Checking a package

`tools/verify_content_codecs.py` looks for the removed code in the binaries, then
plays generated media in a hidden window. It needs FFmpeg.

## Undoing it

```sh
python3 tools/system_codecs_patch.py --reverse .chromium/src
```

This restores the Chromium sources from the journal in `//zitter_codecs` and
keeps other local edits. Also remove `zitter_system_codecs` from the `args.gn` of
the output directories. `--check` lists the files without changing them.
