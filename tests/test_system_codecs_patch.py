# Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

with mock.patch.object(sys, 'path', [str(Path(__file__).resolve().parents[1] / 'tools'), *sys.path]):
    import system_codecs_patch as patch


def seed(root):
    """A checkout that holds only the text the edits look for."""
    texts = {}
    for path, old, _ in patch.EDITS:
        texts.setdefault(path, []).append(old)
    for path, anchors in texts.items():
        # An anchor inside a longer one must not appear twice.
        kept = [a for i, a in enumerate(anchors)
                if not any(a in b and (len(a) < len(b) or i > j)
                           for j, b in enumerate(anchors) if i != j)]
        target = root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('\n// upstream\n'.join(['', *kept, '']), newline='\n')
    for platform in patch.PLATFORMS:
        base = root / patch.FFMPEG_CONFIG / platform
        (base / 'libavcodec').mkdir(parents=True)
        (base / 'config.h').write_text(
            '#define FFMPEG_CONFIGURATION "--enable-decoder=\'vorbis,flac\' --enable-decoder=\'aac,h264\'"\n'
            + ''.join(f'#define CONFIG_{name} 1\n' for name in (*patch.REMOVED_HELPERS, 'H264PARSE')),
            newline='\n')
        (base / 'config_components.h').write_text(
            ''.join(f'#define CONFIG_{name} 1\n'
                    for name in (*patch.REMOVED_DECODERS, 'H264_PARSER', 'MP3_DECODER')), newline='\n')
        (base / 'libavcodec/codec_list.c').write_text(
            '    &ff_h264_decoder,\n    &ff_aac_decoder,\n    &ff_mp3_decoder,\n', newline='\n')


def snapshot(root):
    return {p.relative_to(root).as_posix(): p.read_bytes() for p in root.rglob('*') if p.is_file()}


class SystemCodecsPatchTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        seed(self.root)
        self.original = snapshot(self.root)

    def apply(self, **options):
        return patch.apply(patch.prepare(self.root, **options))

    def test_plan_is_read_only_and_apply_is_idempotent(self):
        patch.prepare(self.root)
        self.assertEqual(self.original, snapshot(self.root))
        self.assertTrue(self.apply())
        self.assertEqual([], self.apply())

    def test_ffmpeg_keeps_everything_but_the_two_decoders(self):
        self.apply()
        for platform in patch.PLATFORMS:
            base = self.root / patch.OWNED_DIR / 'ffmpeg' / platform
            components = (base / 'config_components.h').read_text()
            for line in ('CONFIG_H264_DECODER 0', 'CONFIG_AAC_DECODER 0',
                         'CONFIG_H264_PARSER 1', 'CONFIG_MP3_DECODER 1'):
                self.assertIn(line, components)
            self.assertNotIn('aac,h264', (base / 'config.h').read_text())
            self.assertIn('CONFIG_H264PARSE 1', (base / 'config.h').read_text())
            self.assertEqual('    &ff_mp3_decoder,\n', (base / 'libavcodec/codec_list.c').read_text())

    def test_reverse_restores_the_checkout_and_keeps_other_edits(self):
        self.apply()
        path = 'media/media_options.gni'
        with (self.root / path).open('a', newline='\n') as stream:
            stream.write('# unrelated local edit\n')
        self.apply(reverse=True)
        self.assertEqual({**self.original, path: self.original[path] + b'# unrelated local edit\n'},
                         snapshot(self.root))
        self.assertFalse((self.root / patch.OWNED_DIR).exists())

    def test_reverse_without_a_patch_changes_nothing(self):
        self.assertEqual([], self.apply(reverse=True))
        self.assertEqual(self.original, snapshot(self.root))

    def test_reverse_follows_the_journal_of_another_version(self):
        self.apply()
        with mock.patch.object(patch, 'EDITS', patch.EDITS[:3]):
            self.apply()
            self.assertEqual(3, len(json.loads((self.root / patch.JOURNAL).read_text())['edits']))
        with mock.patch.object(patch, 'EDITS', []):
            self.apply(reverse=True)
        self.assertEqual(self.original, snapshot(self.root))

    def test_recovers_from_an_interrupted_run(self):
        plan = patch.prepare(self.root)
        for path, (_, new) in list(plan.items())[:6]:
            patch._put(path, new)
        self.apply(reverse=True)
        self.assertEqual(self.original, snapshot(self.root))

    def test_a_failed_write_rolls_back(self):
        plan = patch.prepare(self.root)
        write, calls = patch._write, []

        def fail(path, data):
            calls.append(path)
            if len(calls) == 9:
                raise OSError('disk full')
            write(path, data)

        with mock.patch.object(patch, '_write', fail), self.assertRaises(OSError):
            patch.apply(plan)
        self.assertEqual(self.original, snapshot(self.root))

    def test_rejects_edits_between_prepare_and_apply(self):
        plan = patch.prepare(self.root)
        (self.root / 'media/media_options.gni').write_text('changed')
        with self.assertRaises(ValueError):
            patch.apply(plan)
        self.assertFalse((self.root / patch.OWNED_DIR).exists())

    def test_rejects_an_unexpected_layout(self):
        (self.root / 'media/base/supported_types.cc').write_text('unexpected')
        with self.assertRaises(ValueError):
            patch.prepare(self.root)

    def test_rejects_an_unowned_directory(self):
        (self.root / patch.OWNED_DIR).mkdir()
        (self.root / patch.OWNED_DIR / 'file').write_text('someone else')
        with self.assertRaises(ValueError):
            patch.prepare(self.root)

    @unittest.skipIf(sys.platform == 'win32', 'symlinks need a privilege')
    def test_rejects_a_symlink(self):
        path = self.root / 'media/media_options.gni'
        path.rename(path.with_suffix('.real'))
        path.symlink_to(path.with_suffix('.real'))
        with self.assertRaises(ValueError):
            patch.prepare(self.root)


if __name__ == '__main__':
    unittest.main()
