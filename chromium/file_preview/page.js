// Shared parts of the file preview: reading the file, the toolbar and long content.
// The document has no network and no storage. It reads one response, handed over by
// the browser, from the address in `file.stream`.

const file = JSON.parse(document.documentElement.dataset.file);
const views = {};
const MEGABYTE = 1024 * 1024;

function el(tag, props = {}, ...children) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) {
    if (value === undefined) continue;
    if (key === 'style') {
      for (const [name, style] of Object.entries(value)) {
        if (name.startsWith('--')) node.style.setProperty(name, style);
        else if (style !== undefined) node.style[name] = style;
      }
    } else if (key === 'class') {
      node.className = value;
    } else if (key in node) {
      node[key] = value;
    } else {
      node.setAttribute(key, value);
    }
  }
  node.append(...children);
  return node;
}

function iconNode(name) {
  const node = el('i', {'data-icon': name});
  paintIcon(node);
  return node.firstChild;
}

// Long content is built when it comes near the window. Until then a chunk holds
// its plain text, so finding on the page still sees all of it.
const near = new IntersectionObserver(entries => {
  for (const {isIntersecting, target} of entries) if (isIntersecting) fill(target);
}, {rootMargin: '1000px'});
const waiting = new Map();
function chunk(height, plain, build, name = '') {
  const node = el('div', {class: `chunk ${name}`, textContent: plain, style: {height: height + 'px'}});
  waiting.set(node, build);
  near.observe(node);
  return node;
}
function fill(node) {
  const build = waiting.get(node);
  if (!build) return;
  waiting.delete(node);
  near.unobserve(node);
  node.replaceChildren(build(node));
}
addEventListener('beforeprint', () => { for (const node of [...waiting.keys()].slice(0, 2000)) fill(node); });

class PreviewError extends Error {}
const refuse = reason => { throw new PreviewError(text[reason]); };

async function readAll(stream, limit, progress) {
  const parts = [];
  let size = 0;
  const reader = stream.getReader();
  for (;;) {
    const {done, value} = await reader.read();
    if (done) break;
    size += value.length;
    if (size > limit) {
      reader.cancel().catch(() => {});
      refuse('tooLarge');
    }
    parts.push(value);
    progress?.(size);
  }
  const bytes = new Uint8Array(size);
  let offset = 0;
  for (const part of parts) {
    bytes.set(part, offset);
    offset += part.length;
  }
  return bytes;
}

function decodeText(bytes, charset) {
  if (bytes[0] === 0xff && bytes[1] === 0xfe) charset = 'utf-16le';
  else if (bytes[0] === 0xfe && bytes[1] === 0xff) charset = 'utf-16be';
  if (charset) {
    try { return new TextDecoder(charset).decode(bytes); } catch { /* An unknown name. */ }
  }
  try {
    return new TextDecoder('utf-8', {fatal: true}).decode(bytes);
  } catch {
    return new TextDecoder(document.documentElement.lang === 'pl' ? 'windows-1250' : 'windows-1252').decode(bytes);
  }
}

const decimal = new Intl.NumberFormat(document.documentElement.lang, {maximumFractionDigits: 1});
function sizeLabel(size) {
  const units = ['B', 'KB', 'MB', 'GB'];
  let unit = 0;
  while (size >= 1000 && unit < 3) { size /= 1000; ++unit; }
  return `${decimal.format(size)} ${units[unit]}`;
}

function download(bytes, name) {
  const link = el('a', {href: URL.createObjectURL(new Blob([bytes])), download: name});
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 60000);
}

// The browser handles these addresses itself and never opens them.
const browser = command => open('zitter-preview:' + command);

// What is on screen: the file, or something opened from inside an archive.
let current = {};
let zoom = 1;
const STEPS = [.25, .33, .5, .67, .75, .8, .9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5];
function setZoom(value) {
  const place = scrollY / zoom;
  zoom = value;
  document.documentElement.style.setProperty('--zoom', zoom);
  $('scale').textContent = Math.round(zoom * 100) + '%';
  scrollTo(scrollX, place * zoom);
}
const stepZoom = step => setZoom(step === 0 ? 1 :
    (step > 0 ? STEPS.find(value => value > zoom + .001)
              : STEPS.findLast(value => value < zoom - .001)) ?? zoom);

function showSource(on) {
  $('source').setAttribute('aria-pressed', on);
  $('fold').hidden = on || !current.fold;
  current.sourceNode ??= on ? current.source() : undefined;
  $('content').replaceChildren(on ? current.sourceNode : current.node);
  scrollTo(0, 0);
}

function place(view, name, bytes, parent) {
  current = {...view, name, bytes, parent};
  $('failed').hidden = true;
  $('back').hidden = !parent;
  $('name').hidden = !parent;
  $('name').textContent = name;
  $('source').hidden = !view.source;
  $('zoom').hidden = Boolean(view.still);
  $('save').hidden = file.local && !parent;
  $('external').hidden = !file.local || Boolean(parent);
  $('sheets').hidden = !view.tabs;
  $('sheets').replaceChildren(...view.tabs ?? []);
  $('fold').setAttribute('aria-pressed', false);
  $('find').hidden = $('print').hidden = Boolean(view.still);
  if (view.node) showSource(false);
  else $('content').replaceChildren();
  fitWidth();
}

// Pages wider than the window start scaled down to it.
let fitted = false;
function fitWidth() {
  if (fitted) setZoom(1);
  const widths = current.fit ? [...current.node.querySelectorAll(current.fit)].map(page => page.offsetWidth) : [];
  const room = (document.documentElement.clientWidth - 32) / Math.max(1, ...widths);
  fitted = widths.length > 0 && room < 1;
  if (fitted) setZoom(Math.max(room, .25));
}

function fail(error, name, bytes, parent) {
  place({still: true}, name, bytes, parent);
  $('failed').textContent = error instanceof PreviewError ? error.message : text.failed;
  $('failed').hidden = false;
}

async function show(kind, name, bytes, parent) {
  try {
    place(await views[kind](bytes, name), name, bytes, parent);
  } catch (error) {
    // A damaged or unusual file still has its text to show.
    if (kind !== 'code' && ['json', 'csv', 'markdown'].includes(kind) && !(error instanceof PreviewError))
      await show('code', name, bytes, parent);
    else
      fail(error, name, bytes, parent);
  }
}

$('back').onclick = () => {
  const {parent} = current;
  place(parent, parent.name, parent.bytes, parent.parent);
};
$('source').onclick = () => showSource($('source').getAttribute('aria-pressed') !== 'true');
$('fold').onclick = () => {
  const folded = $('fold').getAttribute('aria-pressed') !== 'true';
  $('fold').setAttribute('aria-pressed', folded);
  current.fold(folded);
};
$('zoomOut').onclick = () => stepZoom(-1);
$('zoomIn').onclick = () => stepZoom(1);
$('scale').onclick = () => setZoom(1);
$('find').onclick = () => browser('find');
$('print').onclick = () => browser('print');
$('external').onclick = () => browser('open');
$('save').onclick = () => {
  if (current.bytes) download(current.bytes, current.name);
  else el('a', {href: file.url, download: file.name}).click();
};
// The browser's zoom commands, posted from its own world in this document.
addEventListener('message', event => {
  if (event.source === window && event.data?.type === 'zoom') stepZoom(event.data.step);
});
addEventListener('wheel', event => {
  if (!event.ctrlKey || $('zoom').hidden) return;
  event.preventDefault();
  setZoom(Math.min(Math.max(zoom * Math.exp(-Math.max(-50, Math.min(event.deltaY, 50)) / 100), .25), 5));
}, {passive: false});

// Blink reads GET requests in the background, where it cannot see a response handed
// over by the browser. Nothing is posted: the request never leaves this process.
const readResponse = () => fetch(file.stream, {method: 'POST'});

function showProgress(part) {
  $('progress').style.width = part * 100 + '%';
  $('progress').style.opacity = part >= 1 ? 0 : 1;
}

async function start() {
  if (views[file.kind].player) return views[file.kind].player();
  let bytes;
  try {
    const response = await readResponse();
    const limit = (['json', 'csv', 'markdown', 'code'].includes(file.kind) ? 100 : 500) * MEGABYTE;
    bytes = await readAll(response.body, limit, size => showProgress(file.size > 0 ? Math.min(size / file.size, 1) : .5));
  } catch (error) {
    showProgress(1);
    return fail(error, file.name);
  }
  showProgress(1);
  await show(file.kind, file.name, bytes);
}
