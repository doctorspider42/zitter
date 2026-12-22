#!/usr/bin/env python3
"""Check that the package has no H.264 or AAC decoder and still plays both.

Generates all media with FFmpeg (and afconvert on macOS), then plays it in a
hidden window with a disposable profile. `--binary-only` skips the playback.
"""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / '.claude/skills/verify-ui/scripts'))
from ui_ipc import request

PAGE = ROOT / 'testdata/codec_probe.html'
# Messages that only the removed code contains, and one the package must have.
REMOVED = {
    'FFmpeg H.264 decoder': (b'mmco: unref short failure', b'cabac decode of qscale diff failed'),
    'FFmpeg AAC decoder': (b'channel element %d.%d is not allocated',
                           b'SBR was found before the first channel element'),
    'OpenH264': (b'[OpenH264] this = 0x%p',),
}
PRESENT = b'matroska,webm'
MIME = {'.mp4': 'video/mp4', '.m4a': 'audio/mp4', '.aac': 'audio/aac', '.mkv': 'video/x-matroska',
        '.webm': 'video/webm', '.mp3': 'audio/mpeg', '.ts': 'video/mp2t', '.opus': 'audio/ogg',
        '.m3u8': 'application/vnd.apple.mpegurl'}


def check_binaries(package):
    """Return the removed components still found, as (component, file)."""
    found, controls = [], 0
    for path in sorted(package.rglob('*')):
        if path.is_symlink() or not path.is_file() or path.stat().st_size < 100_000:
            continue
        data = path.read_bytes()
        if data[:4] not in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe') and data[:2] != b'MZ':
            continue
        controls += PRESENT in data
        found += [(name, path.relative_to(package).as_posix()) for name, markers in REMOVED.items()
                  if any(marker in data for marker in markers)]
    if not controls:
        raise ValueError('No binary with FFmpeg found; is this a packaged Zitter?')
    return found


def make_fixtures(ffmpeg, directory):
    """Write the media and return the checks the page runs."""
    def encode(name, *args):
        subprocess.run([ffmpeg, '-nostdin', '-v', 'error', '-y', *args, directory / name],
                       check=True, env={**os.environ, 'SVT_LOG': '1'})
        return '/' + name

    def colors(size):
        return ['-f', 'lavfi', '-i', f'color=red:s={size}:r=25:d=1', '-f', 'lavfi',
                '-i', f'color=green:s={size}:r=25:d=1', '-f', 'lavfi', '-i', f'color=blue:s={size}:r=25:d=1',
                '-f', 'lavfi', '-i', 'sine=440:r=44100:d=3']
    joined = '[0][1][2]concat=n=3:v=1[v]'
    checks = []

    def video(name, size, *args, kind='source', audio=True, **options):
        sound = ['-map', '3', '-ac', '2'] if audio else []
        url = encode(name, *colors(size), '-filter_complex', joined, '-map', '[v]', *sound, *args)
        width, height = map(int, size.split('x'))
        checks.append({'name': f'{kind} {name}', 'kind': kind, 'url': url,
                       'size': [width, height], 'audio': audio, **options})

    x264 = ['-c:v', 'libx264', '-g', '25', '-pix_fmt', 'yuv420p']
    fragmented = ['-movflags', '+frag_keyframe+empty_moov+default_base_moof']
    video('high.mp4', '640x360', *x264, '-profile:v', 'high', '-bf', '3', '-c:a', 'aac')
    video('baseline.mp4', '640x360', *x264, '-profile:v', 'baseline', '-c:a', 'aac')
    video('h264.mkv', '640x360', *x264, '-c:a', 'aac')
    for size in ('16x16', '66x50', '176x144', '854x480', '1920x1080', '4096x2304'):
        video(f'{size}.mp4', size, *x264, '-preset', 'ultrafast', audio=False)
    for name, pixels in (('high10', 'yuv420p10le'), ('high422', 'yuv422p'), ('high444', 'yuv444p')):
        video(f'{name}.mp4', '640x360', '-c:v', 'libx264', '-g', '25', '-pix_fmt', pixels, audio=False)
    video('fragmented.mp4', '640x360', *x264, '-c:a', 'aac', *fragmented, kind='mse',
          type='video/mp4; codecs="avc1.64001e, mp4a.40.2"')
    video('hls.m3u8', '640x360', *x264, '-c:a', 'aac', '-hls_time', '1', '-hls_list_size', '0',
          '-hls_segment_filename', directory / 'hls%d.ts')
    video('vp9.webm', '640x360', '-c:v', 'libvpx-vp9', '-g', '25', '-c:a', 'libopus')
    video('vp9-mse.webm', '640x360', '-c:v', 'libvpx-vp9', '-g', '25', audio=False,
          kind='mse', type='video/webm; codecs="vp9"')
    video('av1.mp4', '640x360', '-c:v', 'libsvtav1', '-g', '25', '-pix_fmt', 'yuv420p', audio=False)

    tone = ['-f', 'lavfi', '-i', 'sine=440:r=44100:d=4', '-af', 'volume=4']
    wav = directory / 'tone.wav'
    encode('tone.wav', *tone, '-ac', '2')
    audio = {
        'lc.m4a': (encode('lc.m4a', '-i', wav, '-c:a', 'aac'), 44100, 2),
        'lc.aac': (encode('lc.aac', '-i', wav, '-c:a', 'aac'), 44100, 2),
        'mono22.aac': (encode('mono22.aac', '-i', wav, '-ac', '1', '-ar', '22050', '-c:a', 'aac'), 22050, 1),
        'surround.m4a': (encode('surround.m4a', '-i', wav, '-af', 'pan=5.1|c0=c0|c1=c1|c2=c0|c3=c0|c4=c0|c5=c1',
                                '-ar', '48000', '-c:a', 'aac'), 48000, 6),
        'tone.mp3': (encode('tone.mp3', '-i', wav, '-c:a', 'libmp3lame'), 44100, 2),
        'tone.opus': (encode('tone.opus', '-i', wav, '-c:a', 'libopus'), 48000, 2),
    }
    if converter := shutil.which('afconvert'):
        for name, codec, rate in (('he', 'aach', '48000'), ('hev2', 'aacp', '32000')):
            subprocess.run([converter, '-f', 'm4af', '-d', codec, '-b', rate, wav,
                            directory / f'{name}.m4a'], check=True)
            audio[f'{name}.m4a'] = (f'/{name}.m4a', 44100, 2)
            # In ADTS nothing but the audio data announces HE-AAC.
            audio[f'{name}.aac'] = (encode(f'{name}.aac', '-i', directory / f'{name}.m4a', '-c', 'copy'),
                                    44100, 2)
    for name, (url, rate, channels) in audio.items():
        checks.append({'name': f'sound {name}', 'kind': 'sound', 'url': url, 'duration': 4})
        checks.append({'name': f'decodeAudioData {name}', 'kind': 'decode', 'url': url, 'duration': 4,
                       'rate': rate, 'channels': channels, 'tone': 440})
    checks += [
        {'name': 'mse opus.webm', 'kind': 'mse', 'type': 'audio/webm; codecs="opus"',
         'url': encode('opus.webm', '-i', wav, '-c:a', 'libopus')},
        {'name': 'mse lc.aac', 'kind': 'mse', 'url': '/lc.aac', 'type': 'audio/aac'},
        {'name': 'WebCodecs AAC', 'kind': 'webCodecsAudio', 'url': '/lc.aac', 'rate': 44100,
         'channels': 2, 'codec': 'mp4a.40.2'},
        *({'name': f'WebCodecs H.264 {w}x{h}', 'kind': 'webCodecsVideo', 'size': [w, h]}
          for w, h in ((64, 64), (640, 360))),
        *({'name': f'call {codec} {w}x{h}', 'kind': 'call', 'mimeType': f'video/{codec}', 'size': [w, h]}
          for codec, w, h in (('H264', 64, 64), ('H264', 640, 360), ('VP8', 640, 360), ('VP9', 640, 360))),
        {'name': 'capabilities', 'kind': 'capabilities'},
        # Chromium gives up on the GPU after several crashes, so these run last.
        *({'name': f'GPU crash {name}', 'kind': 'crash', 'size': [640, 360], **options}
          for name, options in (
              ('playing', {'url': '/high.mp4'}),
              ('paused mse', {'url': '/fragmented.mp4', 'paused': True,
                              'type': 'video/mp4; codecs="avc1.64001e, mp4a.40.2"'}))),
    ]
    return checks


def kill_gpu(app):
    """Kill the GPU process that `app` started."""
    if os.name == 'nt':
        query = (f'Get-CimInstance Win32_Process -Filter "ParentProcessId={app}" | '
                 "Where-Object CommandLine -like '*--type=gpu-process*' | "
                 'ForEach-Object { Stop-Process -Force -PassThru $_.ProcessId }')
        return bool(subprocess.run(['powershell', '-NoProfile', '-Command', query],
                                   capture_output=True, text=True).stdout.strip())
    processes = subprocess.run(['ps', '-axo', 'pid=,ppid=,command='],
                               capture_output=True, text=True, check=True).stdout
    for line in processes.splitlines():
        pid, parent, command = line.split(None, 2)
        if int(parent) == app and '--type=gpu-process' in command:
            os.kill(int(pid), signal.SIGKILL)
            return True
    return False


class MediaServer(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, body, mime, status=200, headers=()):
        self.send_response(status)
        for name, value in (('Content-Type', mime), ('Content-Length', len(body)),
                            ('Accept-Ranges', 'bytes'), *headers):
            self.send_header(name, str(value))
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_GET(self):
        name = self.path.lstrip('/')
        if not name:
            return self.reply(PAGE.read_bytes(), 'text/html; charset=utf-8')
        if name == 'checks':
            return self.reply(json.dumps(self.server.checks).encode(), 'application/json')
        path = self.server.directory / name
        if '/' in name or not path.is_file():
            return self.reply(b'', 'text/plain', 404)
        body, mime = path.read_bytes(), MIME.get(path.suffix, 'application/octet-stream')
        wanted = self.headers.get('Range', '')
        if wanted.startswith('bytes='):
            first, _, last = wanted[6:].partition('-')
            start, end = int(first), min(int(last or len(body) - 1), len(body) - 1)
            return self.reply(body[start:end + 1], mime, 206,
                              [('Content-Range', f'bytes {start}-{end}/{len(body)}')])
        self.reply(body, mime)

    def do_POST(self):
        if self.path == '/kill-gpu':
            return self.reply(b'', 'text/plain', 200 if kill_gpu(self.server.app) else 500)
        self.server.results = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        self.reply(b'', 'text/plain')
        self.server.finished.set()


def open_page(sock, process, url):
    def ask(command):
        answer = request(sock, command)
        if not answer.get('ok'):
            raise ValueError(f"{command['cmd']}: {answer.get('error')}")
        return answer

    end = time.monotonic() + 30
    while True:
        try:
            if any(w.get('visible') and w['title'] == 'Zitter' for w in ask({'cmd': 'windows'})['windows']):
                break
        except (OSError, ValueError):
            pass
        if process.poll() is not None or time.monotonic() > end:
            raise ValueError('Zitter did not open its window')
        time.sleep(0.25)
    time.sleep(1)
    ask({'cmd': 'key', 'key': 't', 'modifiers': ['ctrl' if os.name == 'nt' else 'cmd']})
    time.sleep(1)
    ask({'cmd': 'type', 'text': url})
    time.sleep(0.5)
    ask({'cmd': 'key', 'key': 'return'})


def play(executable, ffmpeg, timeout, only=''):
    with tempfile.TemporaryDirectory(prefix='zitter-content-probe-') as directory:
        root = Path(directory).resolve()
        media = root / 'media'
        media.mkdir()
        key = root / 'probe-cookie-key'
        key.write_bytes(secrets.token_bytes(32))
        key.chmod(0o600)
        server = ThreadingHTTPServer(('127.0.0.1', 0), MediaServer)
        server.directory, server.finished, server.results = media, threading.Event(), None
        server.checks = [c for c in make_fixtures(ffmpeg, media) if only in c['name']]
        threading.Thread(target=server.serve_forever, daemon=True).start()
        automation = '--zitter-automation=hidden' if sys.platform == 'darwin' else '--zitter-automation'
        command = [str(executable), '--zitter-content-workspace',
                   f'--zitter-content-workspace-root={root}', automation, '--no-proxy-server',
                   '--autoplay-policy=no-user-gesture-required']
        if os.name == 'nt':
            command = [sys.executable, str(ROOT / 'tools/windows_test_desktop.py'), '--', *command]
        with (root / 'app.log').open('w+', encoding='utf-8', errors='replace') as log:
            process = subprocess.Popen(command, stdout=log, stderr=log)
            server.app = process.pid
            try:
                open_page(root / 'automation.sock', process, f'http://127.0.0.1:{server.server_port}/')
                end = time.monotonic() + timeout
                while not server.finished.wait(0.5):
                    if process.poll() is not None or time.monotonic() > end:
                        raise ValueError('The page did not finish')
            except (OSError, ValueError) as error:
                log.seek(0)
                raise ValueError(f'{error}\n{log.read()[-3000:]}') from error
            finally:
                process.terminate()
                try:
                    process.wait(20)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                server.shutdown()
        return server.results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--app', type=Path, default=ROOT / 'build/ZitterContentLab.app',
                        help='the .app, or the package folder on Windows')
    parser.add_argument('--executable', type=Path, help='the program to start, if not found in --app')
    parser.add_argument('--binary-only', action='store_true')
    parser.add_argument('--playback-only', action='store_true')
    parser.add_argument('--only', default='', help='run the checks whose name contains this text')
    parser.add_argument('--ffmpeg', default='ffmpeg')
    parser.add_argument('--timeout', type=float, default=240)
    args = parser.parse_args()
    failed = False
    if not args.playback_only:
        found = check_binaries(args.app)
        for name, path in found:
            print(f'FAIL {name} is in {path}')
        failed = bool(found)
        if not found:
            print('No bundled H.264 or AAC decoder and no OpenH264')
    if not args.binary_only:
        executable = args.executable
        if not executable:
            from verify_content_bundle import bundle_executable
            executable = bundle_executable(args.app)
        results = play(executable, args.ffmpeg, args.timeout, args.only)
        for name, result in results.items():
            ok = result.pop('ok')
            failed |= not ok
            print('ok  ' if ok else 'FAIL', name, json.dumps(result) if result else '')
        print(f'{sum(1 for _ in results)} playback checks')
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
