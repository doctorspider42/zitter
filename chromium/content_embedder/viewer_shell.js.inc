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
  back: 'M15 5l-7 7 7 7',
  code: 'M9 7l-5 5 5 5M15 7l5 5-5 5',
  fold: 'M7 4l5 5 5-5M7 20l5-5 5 5',
  external: 'M10 5H5v14h14v-5M14 4h6v6M20 4l-9 9',
  folder: 'M4 7a2 2 0 0 1 2-2h4l2 3h6a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2z',
  file: 'M7 4h7l4 4v12H7zM14 4v4h4',
  note: 'M9 18V6l10-2v12M9 18a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0zM19 16a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0z',
  play: 'M8 5.5v13l11-6.5z',
  pause: 'M7.5 6h2v12h-2zM14.5 6h2v12h-2z',
  replay: 'M5 12a7 7 0 1 0 2-5L5 9M5 4v5h5',
  forward: 'M19 12a7 7 0 1 1-2-5l2 2M19 4v5h-5',
  volume: 'M4 10v4h3l5 4V6l-5 4zM16 9a4 4 0 0 1 0 6',
};
function paintIcon(node) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  const path = document.createElementNS(svg.namespaceURI, 'path');
  path.setAttribute('d', icons[node.dataset.icon]);
  svg.append(path);
  node.append(svg);
}
document.querySelectorAll('[data-icon]').forEach(paintIcon);
for (const node of document.querySelectorAll('[data-label]')) {
  node.setAttribute('aria-label', text[node.dataset.label]);
  node.title = text[node.dataset.label];
}
)VIEWER"
