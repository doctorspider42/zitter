// Music and video. The player asks for the file itself, in parts, as any page
// would; the response handed over by the browser only gives the title and cover.

const clock = seconds => {
  if (!Number.isFinite(seconds)) return '–:––';
  const [hours, minutes, rest] = [Math.floor(seconds / 3600), Math.floor(seconds / 60) % 60, String(Math.floor(seconds % 60)).padStart(2, '0')];
  return hours ? `${hours}:${String(minutes).padStart(2, '0')}:${rest}` : `${minutes}:${rest}`;
};

function readId3(bytes) {
  const tags = {};
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const version = bytes[3];
  const safe = at => bytes[at] << 21 | bytes[at + 1] << 14 | bytes[at + 2] << 7 | bytes[at + 3];
  const end = Math.min(10 + safe(6), bytes.length);
  const encodings = ['windows-1250', 'utf-16', 'utf-16be', 'utf-8'];
  const words = part => new TextDecoder(encodings[part[0]] ?? 'utf-8').decode(part.subarray(1)).split('\0')[0].trim();
  const wide = version === 2 ? 3 : 4;
  let at = 10;
  if (bytes[5] & 0x40 && version > 2) at += version === 4 ? safe(10) : data.getUint32(10) + 4;
  while (at + wide * 2 < end && bytes[at]) {
    const id = String.fromCharCode(...bytes.subarray(at, at + wide));
    const size = version === 2 ? bytes[at + 3] << 16 | bytes[at + 4] << 8 | bytes[at + 5] : version === 4 ? safe(at + 4) : data.getUint32(at + 4);
    at += version === 2 ? 6 : 10;
    const part = bytes.subarray(at, Math.min(at + size, end));
    at += size;
    if (size <= 0) break;
    const name = {TIT2: 'title', TT2: 'title', TPE1: 'artist', TP1: 'artist', TALB: 'album', TAL: 'album'}[id];
    if (name) tags[name] = words(part);
    if ((id === 'APIC' || id === 'PIC') && at <= end && !tags.cover) {
      let from = id === 'PIC' ? 5 : part.indexOf(0, 1) + 2;
      if (part[0] === 1 || part[0] === 2) { while (from + 1 < part.length && (part[from] || part[from + 1])) from += 2; from += 2; }
      else from = part.indexOf(0, from) + 1;
      tags.cover = part.slice(from);
    }
  }
  return tags;
}

function readComments(bytes, tags) {
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let at = 4 + data.getUint32(0, true);
  const count = data.getUint32(at, true);
  at += 4;
  for (let index = 0; index < count && at + 4 <= bytes.length; ++index) {
    const size = data.getUint32(at, true);
    const line = new TextDecoder().decode(bytes.subarray(at + 4, at + 4 + size));
    at += 4 + size;
    const name = line.slice(0, line.indexOf('=')).toLowerCase();
    const value = line.slice(line.indexOf('=') + 1);
    if (['title', 'artist', 'album'].includes(name)) tags[name] ??= value;
    if (name === 'metadata_block_picture') tags.cover ??= flacPicture(Uint8Array.fromBase64(value));
  }
  return tags;
}
function flacPicture(bytes) {
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let at = 8 + data.getUint32(4);
  at += 4 + data.getUint32(at) + 16;
  return bytes.slice(at + 4, at + 4 + data.getUint32(at));
}
function readFlac(bytes) {
  const tags = {};
  for (let at = 4, last = false; !last && at + 4 < bytes.length;) {
    last = bytes[at] >= 128;
    const type = bytes[at] & 127;
    const size = bytes[at + 1] << 16 | bytes[at + 2] << 8 | bytes[at + 3];
    const part = bytes.subarray(at + 4, at + 4 + size);
    if (part.length < size) break;
    if (type === 4) readComments(part, tags);
    if (type === 6) tags.cover ??= flacPicture(part);
    at += 4 + size;
  }
  return tags;
}
function readOgg(bytes) {
  // Joins the first pages; the comments are the second packet.
  const parts = [];
  for (let at = 0, page = 0; at + 27 < bytes.length && page < 64 && bytes[at] === 0x4f; ++page) {
    const sizes = bytes.subarray(at + 27, at + 27 + bytes[at + 26]);
    const size = sizes.reduce((a, b) => a + b, 0);
    const start = at + 27 + sizes.length;
    if (page > 0) parts.push(...bytes.subarray(start, start + size));
    at = start + size;
    if (page > 0 && sizes.at(-1) < 255) break;
  }
  const packet = Uint8Array.from(parts);
  const head = String.fromCharCode(...packet.subarray(0, 8));
  return readComments(packet.subarray(head === 'OpusTags' ? 8 : 7), {});
}
function readMp4(bytes) {
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const tags = {};
  const walk = (from, to, path) => {
    for (let at = from; at + 8 <= to;) {
      let size = data.getUint32(at);
      const name = String.fromCharCode(...bytes.subarray(at + 4, at + 8));
      let head = 8;
      if (size === 1) { size = Number(data.getBigUint64(at + 8)); head = 16; }
      if (size < head) return;
      const end = Math.min(at + size, to);
      if (['moov', 'udta', 'ilst'].includes(name)) walk(at + head, end, name);
      else if (name === 'meta') walk(at + head + 4, end, name);
      else if (path === 'ilst') {
        const value = bytes.subarray(at + head + 16, end);
        const key = {'\u00a9nam': 'title', '\u00a9ART': 'artist', '\u00a9alb': 'album', covr: 'cover'}[name];
        if (key === 'cover') tags.cover = value.slice();
        else if (key) tags[key] = new TextDecoder().decode(value);
      }
      at += size;
    }
  };
  walk(0, bytes.length, '');
  return tags;
}
function readTags(bytes) {
  const mark = String.fromCharCode(...bytes.subarray(0, 4));
  if (mark.startsWith('ID3')) return readId3(bytes);
  if (mark === 'fLaC') return readFlac(bytes);
  if (mark === 'OggS') return readOgg(bytes);
  if (String.fromCharCode(...bytes.subarray(4, 8)) === 'ftyp') return readMp4(bytes);
  return {};
}

async function readStart(limit) {
  const reader = (await readResponse()).body.getReader();
  const parts = [];
  let size = 0;
  while (size < limit) {
    const {done, value} = await reader.read();
    if (done) break;
    parts.push(value);
    size += value.length;
  }
  reader.cancel().catch(() => {});
  return new Uint8Array(await new Blob(parts).arrayBuffer());
}

function audioPlayer() {
  const audio = el('audio', {src: file.url, autoplay: true, preload: 'metadata'});
  const button = (icon, label, action, name = '') => {
    const node = el('button', {class: name, title: text[label], 'aria-label': text[label]}, iconNode(icon));
    node.onclick = action;
    return node;
  };
  const toggle = () => audio.paused ? audio.play().catch(() => {}) : audio.pause();
  const skip = seconds => { audio.currentTime = Math.min(Math.max(audio.currentTime + seconds, 0), audio.duration || 0); };
  const play = button('play', 'play', toggle, 'play');
  const seek = el('input', {type: 'range', min: 0, max: 1000, value: 0, 'aria-label': text.position});
  const volume = el('input', {type: 'range', min: 0, max: 100, value: 100, 'aria-label': text.volume, style: {'--done': '100%'}});
  const [now, length] = [el('span', {}, '0:00'), el('span', {}, clock(NaN))];
  const cover = el('div', {class: 'cover'}, iconNode('note'));
  const [title, artist] = [el('h1', {}, file.name), el('p', {class: 'artist'})];
  const paint = () => {
    const part = audio.duration ? audio.currentTime / audio.duration : 0;
    if (!seek.matches(':active')) seek.value = part * 1000;
    seek.style.setProperty('--done', seek.value / 10 + '%');
    now.textContent = clock(audio.currentTime);
    length.textContent = clock(audio.duration);
    const label = audio.paused ? 'play' : 'pause';
    if (play.dataset.state !== label) {
      play.dataset.state = label;
      play.replaceChildren(iconNode(label));
      play.title = text[label];
      play.setAttribute('aria-label', text[label]);
    }
  };
  for (const name of ['timeupdate', 'durationchange', 'play', 'pause', 'seeked', 'ended']) audio.addEventListener(name, paint);
  seek.oninput = () => { if (audio.duration) audio.currentTime = seek.value / 1000 * audio.duration; paint(); };
  volume.oninput = () => { audio.volume = (volume.value / 100) ** 2; volume.style.setProperty('--done', volume.value + '%'); };
  audio.onerror = () => fail(new PreviewError(text.cannotPlay), file.name);
  addEventListener('keydown', event => {
    if (event.target.matches('input, button') || event.metaKey || event.ctrlKey || event.altKey) return;
    const action = {' ': toggle, ArrowLeft: () => skip(-10), ArrowRight: () => skip(10)}[event.key];
    if (action) { event.preventDefault(); action(); }
  });
  const node = el('div', {class: 'player'}, audio, cover, title, artist,
      el('div', {class: 'seek'}, now, seek, length),
      el('div', {class: 'keys'}, el('span'), button('replay', 'back10', () => skip(-10), 'skip'), play,
         button('forward', 'forward10', () => skip(10), 'skip'), el('label', {class: 'volume'}, iconNode('volume'), volume)));
  place({node, still: true}, file.name);
  paint();
  readStart(24 * MEGABYTE).then(readTags).catch(() => ({})).then(tags => {
    if (tags.title) title.textContent = document.title = tags.title;
    artist.textContent = [tags.artist, tags.album].filter(Boolean).join(' · ');
    const artwork = [];
    if (tags.cover?.length) {
      const type = tags.cover[0] === 0x89 ? 'image/png' : 'image/jpeg';
      const url = URL.createObjectURL(new Blob([tags.cover], {type}));
      const picture = el('img', {src: url, alt: ''});
      picture.onload = () => cover.replaceChildren(picture);
      artwork.push({src: url, type});
    }
    navigator.mediaSession.metadata = new MediaMetadata({title: title.textContent, artist: tags.artist ?? '', album: tags.album ?? '', artwork});
  });
}

function videoPlayer() {
  const video = el('video', {src: file.url, controls: true, autoplay: true});
  video.onerror = () => fail(new PreviewError(text.cannotPlay), file.name);
  place({node: el('div', {class: 'film'}, video), still: true}, file.name);
  readResponse().then(response => response.body.cancel()).catch(() => {});
}

views.audio = {player: audioPlayer};
views.video = {player: videoPlayer};
