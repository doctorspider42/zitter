R"VIEWER(
'use strict';

const $ = id => document.getElementById(id);
const text = JSON.parse(document.documentElement.dataset.strings);
const icons = {
  panel: 'M4 5h16v14H4zM10 5v14',
  minus: 'M6 12h12',
  plus: 'M6 12h12M12 6v12',
  fit: 'M4 9V5h4M20 9V5h-4M4 15v4h4M20 15v4h-4',
  rotate: 'M19 12a7 7 0 1 1-2-5l2 2M19 4v5h-5',
  search: 'M15.5 15.5 20 20M17 11a6 6 0 1 1-12 0 6 6 0 0 1 12 0z',
  print: 'M7 9V4h10v5M7 17H4v-7h16v7h-3M7 14h10v6H7z',
  download: 'M12 4v11M7 11l5 5 5-5M5 20h14',
  lock: 'M6 11h12v9H6zM8.5 11V8a3.5 3.5 0 0 1 7 0v3',
};
for (const node of document.querySelectorAll('[data-icon]')) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  const path = document.createElementNS(svg.namespaceURI, 'path');
  path.setAttribute('d', icons[node.dataset.icon]);
  svg.append(path);
  node.append(svg);
}
for (const node of document.querySelectorAll('[data-label]')) {
  node.setAttribute('aria-label', text[node.dataset.label]);
  node.title = text[node.dataset.label];
}
$('pagesTab').textContent = text.pages;
$('outlineTab').textContent = text.outline;
$('password').querySelector('input').placeholder = text.password;
$('password').querySelector('button').textContent = text.open;
$('failed').textContent = text.failed;

const id = location.search.slice(1);
const embedded = parent !== top;
$('print').hidden = embedded;
// A file from the disk is already saved; only a filled-in form is worth a copy.
$('save').hidden = location.ancestorOrigins[0]?.startsWith('file:') ?? false;

let engine;
let edited = false;
let pages = 0;
let current = -1;
let askedPassword = false;

const frame = document.createElement('iframe');
frame.name = id;
frame.allow = 'fullscreen';
frame.src = '/' + id;
$('content').append(frame);

const send = message => engine?.postMessage(message);
const holder = message => parent.postMessage(message, '*');
const browser = command => fetch(`/do/${command}?${id}`).catch(() => {});

addEventListener('message', event => {
  if (event.source === parent && event.data?.type === 'page')
    send({type: 'page', index: event.data.index});
  // The browser's zoom commands, posted from its own world in this document.
  if (event.source === window && event.data?.type === 'zoom')
    send({type: 'zoom', step: event.data.step});
  if (event.source !== frame.contentWindow || event.data?.type !== 'connect' || engine)
    return;
  engine = event.ports[0];
  engine.onmessage = ({data}) => receive[data.type]?.(data);
  paintBackground();
});

const dark = matchMedia('(prefers-color-scheme: dark)');
function paintBackground() {
  send({type: 'setBackgroundColor', color: dark.matches ? 0xff0c0b11 : 0xffebe8e1});
}
dark.addEventListener('change', paintBackground);

const receive = {
  view({page, count, zoom, fit}) {
    if (count !== pages) buildThumbnails(count);
    $('scale').textContent = Math.round(zoom * 100) + '%';
    $('fit').setAttribute('aria-pressed', fit);
    if (page === current) return;
    thumbs[current]?.removeAttribute('aria-current');
    current = page;
    thumbs[current]?.setAttribute('aria-current', 'true');
    if (!$('side').hidden) thumbs[current]?.scrollIntoView({block: 'nearest'});
    if (document.activeElement !== $('page')) $('page').value = page + 1;
  },
  loadProgress({progress}) {
    $('failed').hidden = progress >= 0;
    $('progress').style.width = Math.max(progress, 0) + '%';
    $('progress').style.opacity = progress < 0 || progress >= 100 ? 0 : 1;
    if (progress < 0) $('content').hidden = true;
    if (progress >= 100) $('password').hidden = true;
  },
  metadata({metadataData}) {
    if (!embedded) holder({type: 'title', title: metadataData.title});
  },
  bookmarks({bookmarksData}) {
    $('outline').replaceChildren(...bookmarksData.map(outlineItem));
    document.querySelector('.tabs').hidden = false;
  },
  getPassword() {
    $('password').querySelector('p').textContent = askedPassword ? text.wrongPassword : '';
    askedPassword = true;
    $('password').hidden = false;
    $('password').querySelector('input').select();
  },
  navigate({url, disposition}) {
    // 1 is the current tab, as in ui::WindowOpenDisposition.
    holder({type: 'link', url, newTab: disposition !== 1});
  },
  email({to, cc, bcc, subject, body}) {
    holder({type: 'link', url: `mailto:${to}?cc=${cc}&bcc=${bcc}&subject=${subject}&body=${body}`});
  },
  setIsEditing() {
    edited = true;
    $('save').hidden = false;
  },
  // The engine reports a changed field only when it loses focus, which may be
  // the click on Save.
  formFocusChange({focused}) { if (focused !== 'none') receive.setIsEditing(); },
  saveData({dataToSave, fileName}) {
    if (dataToSave) holder({type: 'copy', data: dataToSave, name: fileName});
    else browser('save');
  },
  getThumbnailReply({messageId, imageData, width, height}) {
    const canvas = thumbs[messageId]?.firstChild;
    if (!canvas || !width || !height) return;
    canvas.width = width;
    canvas.height = height;
    canvas.style.aspectRatio = `${width} / ${height}`;
    canvas.getContext('2d').putImageData(
        new ImageData(new Uint8ClampedArray(imageData), width, height), 0, 0);
  },
};

let thumbs = [];
const seen = new IntersectionObserver(entries => {
  for (const {isIntersecting, target} of entries) {
    if (!isIntersecting) continue;
    seen.unobserve(target);
    const index = thumbs.indexOf(target);
    send({type: 'getThumbnail', messageId: String(index), pageIndex: index});
  }
}, {root: $('thumbs'), rootMargin: '400px'});

function buildThumbnails(count) {
  pages = count;
  seen.disconnect();
  thumbs = Array.from({length: count}, (_, index) => {
    const button = document.createElement('button');
    button.className = 'thumb';
    const canvas = document.createElement('canvas');
    canvas.style.aspectRatio = '1 / 1.414';
    button.append(canvas, String(index + 1));
    button.onclick = () => send({type: 'page', index});
    seen.observe(button);
    return button;
  });
  $('thumbs').replaceChildren(...thumbs);
  $('count').textContent = '/ ' + count;
  document.querySelector('.pages').hidden = !count;
}

function outlineItem({title, page, x, y, uri, children}) {
  const item = document.createDocumentFragment();
  const button = document.createElement('button');
  button.textContent = title;
  button.onclick = () => {
    if (uri) holder({type: 'link', url: uri, newTab: true});
    else if (page !== undefined) send({type: 'destination', page, x, y});
  };
  item.append(button);
  if (children?.length) {
    const group = document.createElement('div');
    group.append(...children.map(outlineItem));
    item.append(group);
  }
  return item;
}

function showTab(outline) {
  $('outline').hidden = !outline;
  $('thumbs').hidden = outline;
  $('outlineTab').setAttribute('aria-selected', outline);
  $('pagesTab').setAttribute('aria-selected', !outline);
}
$('pagesTab').onclick = () => showTab(false);
$('outlineTab').onclick = () => showTab(true);
$('panel').onclick = () => {
  const open = $('side').hidden;
  $('side').hidden = !open;
  $('panel').setAttribute('aria-expanded', open);
  if (open) thumbs[current]?.scrollIntoView({block: 'center'});
};
$('zoomOut').onclick = () => send({type: 'zoom', step: -1});
$('zoomIn').onclick = () => send({type: 'zoom', step: 1});
$('scale').onclick = () => send({type: 'zoom', value: 1});
$('fit').onclick = () => send({type: 'fit'});
$('rotate').onclick = () => {
  send({type: 'rotateClockwise'});
  buildThumbnails(pages);
  thumbs[current]?.setAttribute('aria-current', 'true');
};
$('find').onclick = () => browser('find');
$('print').onclick = () => browser('print');
$('save').onclick = () => {
  // A filled-in form exists only in the engine; anything else is saved as sent.
  if (edited) send({type: 'save', saveRequestType: 'EDITED', token: id});
  else browser('save');
};
$('page').onfocus = () => $('page').select();
$('page').onchange = () => {
  const page = Number.parseInt($('page').value, 10);
  if (page >= 1 && page <= pages) send({type: 'page', index: page - 1});
  else $('page').value = current + 1;
};
$('page').onkeydown = event => { if (event.key === 'Enter') $('page').blur(); };
$('password').onsubmit = event => {
  event.preventDefault();
  send({type: 'getPasswordComplete', password: $('password').querySelector('input').value});
  $('password').hidden = true;
};
)VIEWER"
