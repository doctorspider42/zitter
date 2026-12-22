// Reads ZIP files, which also hold every Office document.

const MAX_ENTRY = 300 * MEGABYTE;

function entryName(bytes, utf8) {
  if (!utf8) {
    try { return new TextDecoder('utf-8', {fatal: true}).decode(bytes); } catch { /* An older archive. */ }
    return new TextDecoder('windows-1252').decode(bytes);
  }
  return new TextDecoder().decode(bytes);
}

function unzip(bytes) {
  const data = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let end = bytes.length - 22;
  const last = Math.max(0, end - 65535);
  while (end >= last && data.getUint32(end, true) !== 0x06054b50) --end;
  if (end < last || end < 0) throw new Error('Not a ZIP file');
  let count = data.getUint16(end + 10, true);
  let at = data.getUint32(end + 16, true);
  if ((count === 0xffff || at === 0xffffffff) && end >= 20 && data.getUint32(end - 20, true) === 0x07064b50) {
    const wide = Number(data.getBigUint64(end - 12, true));
    count = Number(data.getBigUint64(wide + 32, true));
    at = Number(data.getBigUint64(wide + 48, true));
  }
  const entries = new Map();
  for (let index = 0; index < count && data.getUint32(at, true) === 0x02014b50; ++index) {
    const flags = data.getUint16(at + 8, true);
    const method = data.getUint16(at + 10, true);
    const time = data.getUint16(at + 12, true);
    const date = data.getUint16(at + 14, true);
    let packed = data.getUint32(at + 20, true);
    let size = data.getUint32(at + 24, true);
    const nameLength = data.getUint16(at + 28, true);
    const extraLength = data.getUint16(at + 30, true);
    let offset = data.getUint32(at + 42, true);
    const name = entryName(bytes.subarray(at + 46, at + 46 + nameLength), flags & 0x800).replaceAll('\\', '/');
    for (let extra = at + 46 + nameLength, stop = extra + extraLength; extra + 4 <= stop;
         extra += 4 + data.getUint16(extra + 2, true)) {
      if (data.getUint16(extra, true) !== 1) continue;
      let field = extra + 4;
      const next = () => { field += 8; return Number(data.getBigUint64(field - 8, true)); };
      if (size === 0xffffffff) size = next();
      if (packed === 0xffffffff) packed = next();
      if (offset === 0xffffffff) offset = next();
    }
    at += 46 + nameLength + extraLength + data.getUint16(at + 32, true);
    entries.set(name, {
      name, size, locked: Boolean(flags & 1),
      date: new Date(1980 + (date >> 9), ((date >> 5) & 15) - 1, date & 31, time >> 11, (time >> 5) & 63),
      async read(limit = MAX_ENTRY) {
        if (flags & 1) refuse('locked');
        if (data.getUint32(offset, true) !== 0x04034b50) throw new Error('Damaged ZIP file');
        const start = offset + 30 + data.getUint16(offset + 26, true) + data.getUint16(offset + 28, true);
        const part = bytes.subarray(start, start + packed);
        if (method === 0) return part;
        if (method !== 8) throw new Error('Unknown compression');
        // The size an archive declares is only a claim, so the limit applies to what comes out.
        return readAll(new Blob([part]).stream().pipeThrough(new DecompressionStream('deflate-raw')), limit);
      },
    });
  }
  return entries;
}

const IMAGES = {png: 'image/png', jpg: 'image/jpeg', jpeg: 'image/jpeg', gif: 'image/gif', webp: 'image/webp',
                avif: 'image/avif', bmp: 'image/bmp', svg: 'image/svg+xml', ico: 'image/x-icon'};
const extensionOf = name => name.includes('.') ? name.toLowerCase().split('.').pop() : '';
function kindOf(name) {
  const extension = extensionOf(name);
  if (IMAGES[extension]) return 'image';
  return file.kinds[extension] ?? (LANGUAGE_BY_EXTENSION[extension] || /^(txt|log|xml|html?|srt|)$/.test(extension) ? 'code' : undefined);
}

function pictureUrl(bytes, name) {
  const type = IMAGES[extensionOf(name)];
  return type && URL.createObjectURL(new Blob([bytes], {type}));
}
views.image = (bytes, name) => ({node: el('div', {class: 'image'}, el('img', {src: pictureUrl(bytes, name), alt: name}))});

views.zip = bytes => {
  const root = {folders: new Map(), files: []};
  for (const entry of unzip(bytes).values()) {
    const path = entry.name.split('/').filter(part => part && part !== '.');
    if (!path.length || path[0] === '__MACOSX') continue;
    const name = entry.name.endsWith('/') ? undefined : path.pop();
    let folder = root;
    for (const part of path.slice(0, 100)) {
      if (!folder.folders.has(part)) folder.folders.set(part, {folders: new Map(), files: []});
      folder = folder.folders.get(part);
    }
    if (name && name !== '.DS_Store') folder.files.push({name, entry});
  }
  const compare = new Intl.Collator(document.documentElement.lang, {numeric: true}).compare;
  const dates = new Intl.DateTimeFormat(document.documentElement.lang, {dateStyle: 'medium'});
  const facts = (size, date) => [el('span', {class: 'fact'}, size),
                                 el('span', {class: 'fact date'}, date && !Number.isNaN(+date) ? dates.format(date) : '')];
  const list = (folder, depth) => {
    const rows = [...folder.folders].sort(([a], [b]) => compare(a, b)).map(([name, inner]) => {
      const box = el('div');
      const node = el('details', {}, el('summary', {}, iconNode('folder'), el('span', {class: 'name'}, name),
                                        ...facts(String(inner.folders.size + inner.files.length))), box);
      const build = () => box.append(...list(inner, depth + 1));
      if (depth === 0 && root.folders.size === 1 && !root.files.length) { node.open = true; build(); }
      else node.addEventListener('toggle', build, {once: true});
      return node;
    });
    for (const {name, entry} of folder.files.sort((a, b) => compare(a.name, b.name))) {
      const kind = kindOf(name);
      const row = el('button', {title: name, disabled: entry.locked},
          iconNode(entry.locked ? 'lock' : kind ? 'file' : 'download'), el('span', {class: 'name'}, name),
          ...facts(sizeLabel(entry.size), entry.date));
      row.onclick = async () => {
        const parent = current;
        row.disabled = true;
        try {
          const content = await entry.read();
          if (current !== parent) return;
          if (kind) await show(kind, name, content, parent);
          else download(content, name);
        } catch (error) {
          fail(error, name, undefined, parent);
        } finally {
          row.disabled = false;
        }
      };
      rows.push(row);
    }
    return rows;
  };
  return {node: el('div', {class: 'files'}, ...list(root, 0))};
};
