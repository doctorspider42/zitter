// Spreadsheets, Word documents and presentations, read from their XML.

const parser = new DOMParser();
const decoder = new TextDecoder();
function parseXml(bytes) {
  const document = parser.parseFromString(typeof bytes === 'string' ? bytes : decoder.decode(bytes), 'application/xml');
  if (document.querySelector('parsererror')) throw new Error('Damaged XML');
  return document.documentElement;
}
const kids = (node, name) => node ? [...node.children].filter(child => !name || child.localName === name) : [];
const kid = (node, ...path) => {
  for (const name of path) {
    let next = node?.firstElementChild;
    while (next && next.localName !== name) next = next.nextElementSibling;
    node = next;
  }
  return node ?? undefined;
};
// Attributes are looked up without their prefix: documents may choose any.
function attr(node, name) {
  if (!node) return undefined;
  const direct = node.getAttribute(name);
  if (direct !== null) return direct;
  for (const item of node.attributes) if (item.localName === name) return item.value;
  return undefined;
}
// r:id, which is not the plain id of the same element.
function relation(node, name = 'id') {
  for (const item of node?.attributes ?? []) if (item.localName === name && item.prefix) return item.value;
  return undefined;
}
const every = (node, name) => node ? [...node.getElementsByTagNameNS('*', name)] : [];
const isOn = node => node && !['0', 'false', 'off', 'none'].includes(attr(node, 'val') ?? '1');

class Package {
  constructor(bytes) {
    // Office wraps documents protected with a password in another container.
    if (bytes[0] === 0xd0 && bytes[1] === 0xcf) refuse('locked');
    this.entries = unzip(bytes);
    this.urls = new Map();
    this.read = 0;
  }
  has(path) { return this.entries.has(path); }
  async bytes(path) {
    const content = await this.entries.get(path).read();
    this.read += content.length;
    if (this.read > 2 * MAX_ENTRY) refuse('tooLarge');
    return content;
  }
  async xml(path) { return this.has(path) ? parseXml(await this.bytes(path)) : undefined; }
  async relations(path) {
    const folder = path.slice(0, path.lastIndexOf('/') + 1);
    const result = new Map();
    for (const item of kids(await this.xml(`${folder}_rels/${path.slice(folder.length)}.rels`))) {
      const target = attr(item, 'Target') ?? '';
      const external = attr(item, 'TargetMode') === 'External';
      result.set(attr(item, 'Id'), {
        type: (attr(item, 'Type') ?? '').split('/').pop(), external,
        target: external ? target : decodeURIComponent(new URL(target, 'https://x/' + folder).pathname.slice(1)),
      });
    }
    return result;
  }
  async picture(path) {
    if (!this.urls.has(path)) this.urls.set(path, this.has(path) ? pictureUrl(await this.bytes(path), path) : undefined);
    return this.urls.get(path);
  }
}

const isWebLink = address => /^(https?|mailto):/i.test(address ?? '');
const webLink = address => el('a', {href: address, target: '_blank', rel: 'noopener noreferrer'});
const missing = (label, style) => el('span', {class: 'missing', style}, label ?? '');

// Colours ---------------------------------------------------------------

const toRgb = hex => [0, 2, 4].map(at => parseInt(hex.slice(at, at + 2), 16));
const toHex = rgb => rgb.map(value => Math.round(Math.min(Math.max(value, 0), 255)).toString(16).padStart(2, '0')).join('');
const isDark = hex => { const [r, g, b] = toRgb(hex); return .299 * r + .587 * g + .114 * b < 140; };
function lighten(hex, change) {  // `change` maps lightness to lightness, both 0 to 1.
  const [r, g, b] = toRgb(hex).map(value => value / 255);
  const [high, low] = [Math.max(r, g, b), Math.min(r, g, b)];
  const light = (high + low) / 2;
  const spread = high - low;
  const saturation = spread ? spread / (1 - Math.abs(2 * light - 1)) : 0;
  const hue = !spread ? 0 : high === r ? ((g - b) / spread + 6) % 6 : high === g ? (b - r) / spread + 2 : (r - g) / spread + 4;
  const next = Math.min(Math.max(change(light), 0), 1);
  const chroma = (1 - Math.abs(2 * next - 1)) * saturation;
  const middle = chroma * (1 - Math.abs(hue % 2 - 1));
  const [x, y, z] = [[chroma, middle, 0], [middle, chroma, 0], [0, chroma, middle], [0, middle, chroma], [middle, 0, chroma], [chroma, 0, middle]][Math.floor(hue) % 6];
  return toHex([x, y, z].map(value => (value + next - chroma / 2) * 255));
}
function readTheme(theme) {
  const colours = {};
  for (const item of kids(kid(theme, 'themeElements', 'clrScheme')))
    colours[item.localName] = attr(item.firstElementChild, 'lastClr') ?? attr(item.firstElementChild, 'val');
  const fonts = kid(theme, 'themeElements', 'fontScheme');
  return {colours, major: attr(kid(fonts, 'majorFont', 'latin'), 'typeface'), minor: attr(kid(fonts, 'minorFont', 'latin'), 'typeface'),
          fills: kids(kid(theme, 'themeElements', 'fmtScheme', 'fillStyleLst')), backgrounds: kids(kid(theme, 'themeElements', 'fmtScheme', 'bgFillStyleLst'))};
}
const fontStack = name => name ? `"${name.replaceAll('"', '')}", system-ui, sans-serif` : undefined;

// Spreadsheets ----------------------------------------------------------

const PALETTE = ('000000FFFFFFFF000000FF000000FFFFFF00FF00FF00FFFF'.repeat(2) +
    '800000008000000080808000800080008080C0C0C08080809999FF993366FFFFCCCCFFFF660066FF80800066CCCCCCFF000080FF00FFFFFF0000FFFF' +
    '8000808000000080800000FF00CCFFCCFFFFCCFFCCFFFF9999CCFFFF99CCCC99FFFFCC993366FF33CCCC99CC00FFCC00FF9900FF6600666699969696' +
    '003366339966003300333300993300993366333399333333').match(/.{6}/g);
const THEME_ORDER = ['lt1', 'dk1', 'lt2', 'dk2', 'accent1', 'accent2', 'accent3', 'accent4', 'accent5', 'accent6', 'hlink', 'folHlink'];

function sheetColour(node, theme) {
  if (!node) return undefined;
  const rgb = attr(node, 'rgb');
  let hex = rgb ? rgb.slice(-6) : attr(node, 'theme') !== undefined ? theme.colours[THEME_ORDER[attr(node, 'theme')]]
      : PALETTE[attr(node, 'indexed')];
  const tint = Number(attr(node, 'tint') ?? 0);
  if (hex && tint) hex = lighten(hex, light => tint < 0 ? light * (1 + tint) : light + (1 - light) * tint);
  return /^[\da-f]{6}$/i.test(hex ?? '') ? hex : undefined;
}

const FORMATS = {1: '0', 2: '0.00', 3: '#,##0', 4: '#,##0.00', 9: '0%', 10: '0.00%', 11: '0.00E+00', 14: 'dd.mm.yyyy', 15: 'd-mmm-yy', 16: 'd-mmm',
                 17: 'mmm-yy', 18: 'h:mm AM/PM', 19: 'h:mm:ss AM/PM', 20: 'h:mm', 21: 'h:mm:ss', 22: 'dd.mm.yyyy h:mm', 37: '#,##0', 38: '#,##0',
                 39: '#,##0.00', 40: '#,##0.00', 41: '#,##0', 42: '#,##0', 43: '#,##0.00', 44: '#,##0.00', 45: 'mm:ss', 46: '[h]:mm:ss', 47: 'mm:ss', 49: '@'};
const language = document.documentElement.lang;
const general = new Intl.NumberFormat(language, {maximumSignificantDigits: 11, useGrouping: false});
const numberFormats = new Map();
const monthName = (date, style) => new Intl.DateTimeFormat(language, {month: style, timeZone: 'UTC'}).format(date);
const dayName = (date, style) => new Intl.DateTimeFormat(language, {weekday: style, timeZone: 'UTC'}).format(date);

function formatDate(value, format, from1904) {
  // Excel counts days from 1900 and believes that year was a leap one.
  const days = from1904 ? value + 1462 : value < 60 ? value + 1 : value;
  const date = new Date(Math.round((days - 25569) * 86400) * 1000);
  if (Number.isNaN(+date)) return general.format(value);
  const two = number => String(number).padStart(2, '0');
  const half = /AM\/PM|A\/P/i.test(format);
  let afterHours = false;
  return format.replace(/"([^"]*)"|\\(.)|\[(h+|m+|s+)\]|\[[^\]]*\]|AM\/PM|A\/P|y+|m+|d+|h+|s+(?:\.0+)?|_.|\*./gi, (match, quoted, escaped, total, at) => {
    if (quoted !== undefined) return quoted;
    if (escaped) return escaped;
    if (total) {
      afterHours = true;
      return String(Math.floor(value * {h: 24, m: 1440, s: 86400}[total[0].toLowerCase()] + 1e-6));
    }
    const lower = match.toLowerCase();
    switch (lower[0]) {
      case 'y': return lower.length > 2 ? date.getUTCFullYear() : two(date.getUTCFullYear() % 100);
      case 'd': return lower.length > 2 ? dayName(date, lower.length > 3 ? 'long' : 'short') : lower.length > 1 ? two(date.getUTCDate()) : date.getUTCDate();
      case 'h': {
        afterHours = true;
        const hour = half ? (date.getUTCHours() + 11) % 12 + 1 : date.getUTCHours();
        return lower.length > 1 ? two(hour) : hour;
      }
      case 's': return lower.length > 1 ? two(date.getUTCSeconds()) : date.getUTCSeconds();
      case 'a': return date.getUTCHours() < 12 ? 'AM' : 'PM';
      case 'm':
        // The same letter means minutes beside hours or seconds.
        if (afterHours || /^m+[^a-z]*s/i.test(format.slice(at))) {
          afterHours = false;
          return lower.length > 1 ? two(date.getUTCMinutes()) : date.getUTCMinutes();
        }
        return lower.length > 2 ? monthName(date, lower.length > 3 ? 'long' : 'short') : lower.length > 1 ? two(date.getUTCMonth() + 1) : date.getUTCMonth() + 1;
    }
    return '';
  });
}

function formatNumber(value, format, from1904) {
  if (!format || /^general$/i.test(format)) return general.format(value);
  const sections = format.match(/(?:"[^"]*"|\\.|[^;])+/g) ?? [format];
  let part = sections[0];
  if (value < 0 && sections.length > 1) { part = sections[1]; value = -value; }
  else if (value === 0 && sections.length > 2) part = sections[2];
  const bare = part.replace(/"[^"]*"|\\.|_.|\*./g, '');
  if (/^general$/i.test(bare.replace(/\[[^\]]*\]/g, ''))) return general.format(value);
  if (/[ymdhs]/i.test(bare.replace(/\[(?!h|m|s)[^\]]*\]/gi, ''))) return formatDate(value, part, from1904);
  const pattern = /[#0?][#0?,.\s]*(?:\/[#0?\d]+)?(?:E[+-]0+)?/i.exec(bare)?.[0].trimEnd();
  const words = text => text.replace(/"([^"]*)"|\\(.)|\[\$([^\]-]*)[^\]]*\]|\[[^\]]*\]|_(.)|\*./g,
      (match, quoted, escaped, currency, space) => quoted ?? escaped ?? currency ?? (space ? ' ' : ''));
  if (!pattern) return words(part);
  if (pattern.includes('/')) return general.format(value);
  for (const _ of bare.matchAll(/%/g)) value *= 100;
  const thousands = /,+$/.exec(pattern)?.[0].length ?? 0;
  value /= 1000 ** thousands;
  const [whole, fraction = ''] = pattern.split('.');
  let shown;
  if (/E/i.test(pattern)) {
    shown = value.toExponential((/\.(0*)/.exec(pattern)?.[1] ?? '').length).toUpperCase().replace(/E([+-])(\d)$/, 'E$10$2');
  } else {
    const key = `${whole}.${fraction}`;
    if (!numberFormats.has(key)) {
      numberFormats.set(key, new Intl.NumberFormat(language, {
        minimumIntegerDigits: Math.min(Math.max((whole.match(/0/g) ?? []).length, 1), 21),
        minimumFractionDigits: (fraction.match(/0/g) ?? []).length,
        maximumFractionDigits: (fraction.match(/[0#?]/g) ?? []).length,
        useGrouping: /,[#0?]/.test(whole) ? 'always' : false,
      }));
    }
    shown = numberFormats.get(key).format(value);
  }
  // The pattern sits between texts such as a currency; both keep their place.
  const start = part.search(/[#0?](?=(?:[^"]*"[^"]*")*[^"]*$)/);
  let end = start;
  while (end < part.length && /[#0?,.\sE+\-]/i.test(part[end])) ++end;
  while (end > start && /\s/.test(part[end - 1])) --end;
  return words(part.slice(0, start)) + shown + words(part.slice(end));
}

function columnName(index) {
  let name = '';
  for (++index; index > 0; index = Math.floor((index - 1) / 26)) name = String.fromCharCode(65 + (index - 1) % 26) + name;
  return name;
}
function cellPlace(reference) {
  const match = /^\$?([A-Z]+)\$?(\d+)$/i.exec(reference ?? '');
  if (!match) return undefined;
  let column = 0;
  for (const letter of match[1].toUpperCase()) column = column * 26 + letter.charCodeAt(0) - 64;
  return [Number(match[2]) - 1, column - 1];
}

const paper = matchMedia('(prefers-color-scheme: dark)');
function sheetStyles(styles, theme) {
  const fonts = kids(kid(styles, 'fonts'));
  const fills = kids(kid(styles, 'fills'));
  const formats = new Map(kids(kid(styles, 'numFmts')).map(item => [attr(item, 'numFmtId'), attr(item, 'formatCode')]));
  return kids(kid(styles, 'cellXfs')).map(item => {
    const font = fonts[attr(item, 'fontId') ?? 0];
    const fill = kid(fills[attr(item, 'fillId') ?? 0], 'patternFill');
    const align = kid(item, 'alignment');
    const style = {};
    const pattern = attr(fill, 'patternType');
    const back = pattern && pattern !== 'none' && sheetColour(kid(fill, pattern === 'solid' ? 'fgColor' : 'bgColor'), theme);
    const ink = sheetColour(kid(font, 'color'), theme);
    if (back) Object.assign(style, {background: '#' + back, color: '#' + (ink ?? (isDark(back) ? 'ffffff' : '000000'))});
    // Without a fill the cell has the page's colour, which black text would vanish on.
    else if (ink && isDark(ink) !== paper.matches) style.color = '#' + ink;
    if (isOn(kid(font, 'b'))) style.fontWeight = '600';
    if (isOn(kid(font, 'i'))) style.fontStyle = 'italic';
    const lines = [isOn(kid(font, 'u')) && 'underline', isOn(kid(font, 'strike')) && 'line-through'].filter(Boolean).join(' ');
    if (lines) style.textDecoration = lines;
    const size = Number(attr(kid(font, 'sz'), 'val') ?? 11);
    if (size !== 11) Object.assign(style, {fontSize: size * 13 / 11 + 'px', lineHeight: '1.25'});
    const horizontal = attr(align, 'horizontal');
    if (['left', 'center', 'right', 'justify'].includes(horizontal)) style.textAlign = horizontal;
    if (attr(align, 'wrapText') === '1') style.whiteSpace = 'pre-wrap';
    if (attr(align, 'indent')) style.paddingLeft = 4 + attr(align, 'indent') * 9 + 'px';
    const vertical = attr(align, 'vertical');
    if (vertical === 'center') style.alignContent = 'center';
    else if (vertical !== 'top') style.alignContent = 'end';
    const id = attr(item, 'numFmtId') ?? '0';
    return {style, format: formats.get(id) ?? FORMATS[id]};
  });
}

function drawSheet({cells, widths, heights, merges, rows, columns}) {
  const width = column => widths.get(column) ?? 68;
  const height = row => heights.get(row) ?? 20;
  for (const [from, to] of merges) {
    const main = cells.get(from[0])?.[from[1]];
    if (!main || to[0] - from[0] > 5000 || to[1] - from[1] > 5000) continue;
    let [wide, tall] = [0, 0];
    for (let column = from[1]; column <= to[1]; ++column) wide += width(column);
    for (let row = from[0]; row <= to[0]; ++row) tall += height(row);
    Object.assign(main, {wide, tall, spill: false});
    main.style = {background: 'var(--sheet)', ...main.style};
  }
  // A few empty cells around the data, so a small sheet still looks like one.
  const used = [rows, columns];
  columns = Math.max(columns + 1, 12);
  rows = Math.max(rows + 1, 50);
  const letters = el('div', {class: 'row head letters'}, el('div', {class: 'corner'}),
      ...Array.from({length: columns}, (_, column) => el('div', {class: column < used[1] ? 'cell' : 'cell unused'}, columnName(column))));
  return gridView({name: 'sheet', used, widths: Array.from({length: columns}, (_, column) => width(column)), rows,
                   heights: height, head: letters, cell: (row, column) => cells.get(row)?.[column]});
}

function workbook(sheets) {
  const panels = [];
  const holder = el('div');
  const tabs = sheets.map(({name}, index) => {
    const tab = el('button', {role: 'tab'}, name);
    tab.onclick = async () => {
      for (const other of tabs) other.setAttribute('aria-selected', other === tab);
      panels[index] ??= Promise.resolve().then(sheets[index].draw).catch(() => el('p', {class: 'prose'}, text.failed));
      const panel = await panels[index];
      if (tab.getAttribute('aria-selected') === 'true') { holder.replaceChildren(panel); scrollTo(0, 0); }
    };
    return tab;
  });
  tabs[0].click();
  return {node: holder, tabs: sheets.length > 1 ? tabs : undefined};
}

views.xlsx = async bytes => {
  const files = new Package(bytes);
  const main = 'xl/workbook.xml';
  const book = await files.xml(main);
  const relations = await files.relations(main);
  const find = type => [...relations.values()].find(item => item.type === type)?.target;
  const theme = readTheme(await files.xml(find('theme')));
  const styles = sheetStyles(await files.xml(find('styles')), theme);
  // Phonetic hints for Japanese are not part of the text.
  const richText = node => every(node, 't').filter(item => item.parentNode.localName !== 'rPh').map(item => item.textContent).join('');
  const shared = kids(await files.xml(find('sharedStrings')), 'si').map(richText);
  const from1904 = isOnValue(attr(kid(book, 'workbookPr'), 'date1904'));
  const sheets = kids(kid(book, 'sheets')).filter(sheet => !/hidden/i.test(attr(sheet, 'state') ?? '')).map(sheet => ({
    name: attr(sheet, 'name'),
    async draw() {
      const path = relations.get(relation(sheet))?.target;
      const root = await files.xml(path);
      const links = new Map();
      const sheetRelations = await files.relations(path);
      for (const link of kids(kid(root, 'hyperlinks'))) {
        const target = sheetRelations.get(relation(link))?.target;
        if (isWebLink(target)) links.set((attr(link, 'ref') ?? '').split(':')[0], target);
      }
      const [cells, widths, heights] = [new Map(), new Map(), new Map()];
      let [rows, columns] = [0, 0];
      for (const item of kids(kid(root, 'cols'))) {
        const width = attr(item, 'hidden') === '1' ? 0 : Math.round(Number(attr(item, 'width') ?? 9) * 7 + 5);
        for (let column = attr(item, 'min') - 1; column < Math.min(attr(item, 'max'), 1000); ++column) widths.set(column, width);
      }
      let row = -1;
      for (const line of kids(kid(root, 'sheetData'), 'row')) {
        row = attr(line, 'r') ? attr(line, 'r') - 1 : row + 1;
        if (attr(line, 'hidden') === '1') heights.set(row, 0);
        else if (attr(line, 'ht')) heights.set(row, Math.round(attr(line, 'ht') * 4 / 3));
        const values = [];
        let column = -1;
        for (const cell of kids(line, 'c')) {
          column = cellPlace(attr(cell, 'r'))?.[1] ?? column + 1;
          const type = attr(cell, 't') ?? 'n';
          const raw = kid(cell, 'v')?.textContent;
          const {style, format} = styles[attr(cell, 's') ?? 0] ?? {};
          let words = '';
          let right = false;
          if (type === 's') words = shared[raw] ?? '';
          else if (type === 'inlineStr') words = richText(kid(cell, 'is'));
          else if (type === 'b') words = raw === '1' ? '✓' : '✗';
          else if (type === 'n' && raw !== undefined && raw !== '') { words = formatNumber(Number(raw), format, from1904); right = !style?.textAlign; }
          else words = raw ?? (kid(cell, 'f')?.textContent ? '=' + kid(cell, 'f').textContent : '');
          if (!words && !style) continue;
          // Long text runs over empty cells beside it, as in Excel.
          const spill = type !== 'n' && !style?.whiteSpace && (!style?.textAlign || style.textAlign === 'left');
          values[column] = {text: words, style, right, spill};
          if (words || style?.background) { columns = Math.max(columns, column + 1); rows = Math.max(rows, row + 1); }
        }
        if (values.length) cells.set(row, values);
      }
      const merges = kids(kid(root, 'mergeCells')).map(item => (attr(item, 'ref') ?? '').split(':').map(cellPlace)).filter(([from, to]) => from && to);
      for (const [reference, target] of links) {
        const [linkRow, linkColumn] = cellPlace(reference) ?? [];
        const cell = cells.get(linkRow)?.[linkColumn];
        if (cell) cell.link = target;
      }
      return drawSheet({cells, widths, heights, merges, rows, columns});
    },
  }));
  if (!sheets.length) throw new Error('No sheets');
  return workbook(sheets);
};
const isOnValue = value => value === '1' || value === 'true';

views.ods = async bytes => {
  const files = new Package(bytes);
  const root = await files.xml('content.xml');
  const sheets = every(root, 'spreadsheet').flatMap(book => kids(book, 'table')).map(table => ({
    name: attr(table, 'name'),
    draw() {
      const [cells, merges] = [new Map(), []];
      let [row, rows, columns] = [0, 0, 0];
      for (const line of every(table, 'table-row')) {
        const values = [];
        let column = 0;
        for (const cell of kids(line)) {
          const words = kids(cell, 'p').map(item => item.textContent).join('\n');
          const repeat = Number(attr(cell, 'number-columns-repeated') ?? 1);
          if (words) {
            const right = !['string', undefined].includes(attr(cell, 'value-type'));
            for (let index = 0; index < Math.min(repeat, 1000); ++index) values[column + index] = {text: words, right};
            columns = Math.max(columns, column + Math.min(repeat, 1000));
            const [wide, tall] = [Number(attr(cell, 'number-columns-spanned') ?? 1), Number(attr(cell, 'number-rows-spanned') ?? 1)];
            if (wide > 1 || tall > 1) merges.push([[row, column], [row + tall - 1, column + wide - 1]]);
          }
          column += repeat;
        }
        const repeat = Number(attr(line, 'number-rows-repeated') ?? 1);
        if (values.length) {
          for (let index = 0; index < Math.min(repeat, 1000); ++index) cells.set(row + index, values);
          rows = row + Math.min(repeat, 1000);
        }
        row += repeat;
      }
      const widths = new Map();
      for (let column = 0; column < columns; ++column) {
        let longest = 0;
        for (const values of cells.values()) longest = Math.max(longest, values[column]?.text.length ?? 0);
        widths.set(column, Math.min(Math.max(longest * 7.2 + 12, 68), 360));
      }
      return drawSheet({cells, widths, heights: new Map(), merges, rows, columns});
    },
  }));
  if (!sheets.length) throw new Error('No sheets');
  return workbook(sheets);
};

// Word ------------------------------------------------------------------

const points = twips => twips === undefined ? undefined : Number(twips) / 20 + 'pt';
const HIGHLIGHTS = {yellow: '#ff0', green: '#0f0', cyan: '#0ff', magenta: '#f0f', blue: '#00f', red: '#f00', darkBlue: '#000080', darkCyan: '#008080',
                    darkGreen: '#008000', darkMagenta: '#800080', darkRed: '#800000', darkYellow: '#808000', darkGray: '#808080', lightGray: '#c0c0c0', black: '#000'};

function borderStyle(node) {
  const kind = attr(node, 'val');
  if (!node || kind === 'nil' || kind === 'none') return undefined;
  const colour = attr(node, 'color');
  const line = {double: 'double', dotted: 'dotted', dashed: 'dashed', dashSmallGap: 'dashed'}[kind] ?? 'solid';
  return `${Math.max((attr(node, 'sz') ?? 4) / 8, .75)}pt ${line} ${/^[\da-f]{6}$/i.test(colour ?? '') ? '#' + colour : 'currentColor'}`;
}

function runStyle(node, theme, style = {}) {
  for (const item of kids(node)) {
    const value = attr(item, 'val');
    switch (item.localName) {
      case 'b': style.fontWeight = isOn(item) ? '700' : '400'; break;
      case 'i': style.fontStyle = isOn(item) ? 'italic' : 'normal'; break;
      case 'caps': style.textTransform = isOn(item) ? 'uppercase' : 'none'; break;
      case 'smallCaps': style.fontVariantCaps = isOn(item) ? 'small-caps' : 'normal'; break;
      case 'u': style.underline = value !== 'none'; break;
      case 'strike': case 'dstrike': style.strike = isOn(item); break;
      case 'sz': style.fontSize = value / 2 + 'pt'; break;
      case 'color': style.color = /^[\da-f]{6}$/i.test(value ?? '') ? '#' + value : undefined; break;
      case 'highlight': style.background = HIGHLIGHTS[value]; break;
      case 'shd': if (/^[\da-f]{6}$/i.test(attr(item, 'fill') ?? '')) style.background = '#' + attr(item, 'fill'); break;
      case 'vertAlign': if (value !== 'baseline') { style.verticalAlign = value === 'superscript' ? 'super' : 'sub'; style.shrink = true; } break;
      case 'vanish': if (isOn(item)) style.display = 'none'; break;
      case 'spacing': style.letterSpacing = points(value); break;
      case 'rFonts': {
        const themed = attr(item, 'asciiTheme');
        const name = themed ? theme[themed.startsWith('major') ? 'major' : 'minor'] : attr(item, 'ascii');
        if (name) style.fontFamily = fontStack(name);
      }
    }
  }
  return style;
}
function runCss({underline, strike, shrink, ...style}) {
  const lines = [underline && 'underline', strike && 'line-through'].filter(Boolean).join(' ');
  if (lines) style.textDecoration = lines;
  if (shrink) style.fontSize = style.fontSize ? parseFloat(style.fontSize) * .65 + 'pt' : '.65em';
  return style;
}

function paragraphStyle(node, style = {}) {
  for (const item of kids(node)) {
    switch (item.localName) {
      case 'jc': style.textAlign = {center: 'center', right: 'right', end: 'right', both: 'justify', distribute: 'justify'}[attr(item, 'val')] ?? 'left'; break;
      case 'spacing': {
        const [before, after, line, rule] = ['before', 'after', 'line', 'lineRule'].map(name => attr(item, name));
        if (before !== undefined) style.marginTop = points(before);
        if (after !== undefined) style.marginBottom = points(after);
        if (line !== undefined) style.lineHeight = rule && rule !== 'auto' ? points(line) : String(line / 240 * 1.17);
        break;
      }
      case 'ind': {
        const left = attr(item, 'left') ?? attr(item, 'start');
        const right = attr(item, 'right') ?? attr(item, 'end');
        const [first, hanging] = [attr(item, 'firstLine'), attr(item, 'hanging')];
        if (left !== undefined) style.marginLeft = points(left);
        if (right !== undefined) style.marginRight = points(right);
        if (hanging !== undefined) style.textIndent = points(-hanging);
        else if (first !== undefined) style.textIndent = points(first);
        break;
      }
      case 'shd': if (/^[\da-f]{6}$/i.test(attr(item, 'fill') ?? '')) style.background = '#' + attr(item, 'fill'); break;
      case 'pBdr':
        for (const side of kids(item)) {
          const name = {top: 'borderTop', bottom: 'borderBottom', left: 'borderLeft', right: 'borderRight'}[side.localName];
          if (name) style[name] = borderStyle(side);
        }
        break;
      case 'numPr': style.list = {level: Number(attr(kid(item, 'ilvl'), 'val') ?? style.list?.level ?? 0), id: attr(kid(item, 'numId'), 'val') ?? style.list?.id}; break;
      case 'contextualSpacing': style.tight = isOn(item); break;
      case 'pageBreakBefore': style.newPage = isOn(item); break;
      case 'outlineLvl': style.outline = Number(attr(item, 'val')); break;
    }
  }
  return style;
}

const ROMAN = [[1000, 'm'], [900, 'cm'], [500, 'd'], [400, 'cd'], [100, 'c'], [90, 'xc'], [50, 'l'], [40, 'xl'], [10, 'x'], [9, 'ix'], [5, 'v'], [4, 'iv'], [1, 'i']];
function listNumber(value, format) {
  switch (format) {
    case 'lowerLetter': return columnName(value - 1).toLowerCase();
    case 'upperLetter': return columnName(value - 1);
    case 'lowerRoman': case 'upperRoman': {
      let result = '';
      for (const [size, letters] of ROMAN) while (value >= size) { result += letters; value -= size; }
      return format === 'upperRoman' ? result.toUpperCase() : result;
    }
    case 'decimalZero': return String(value).padStart(2, '0');
    case 'none': return '';
    default: return String(value);
  }
}
// Bullets from symbol fonts have no meaning outside them.
const bullet = value => /[\uf000-\uf0ff]/.test(value) || !value ? {'\uf0a7': '▪', '\uf0d8': '➢', '\uf0fc': '✓', '\uf0e0': '→'}[value] ?? '•' : value === 'o' ? '◦' : value;

class WordDocument {
  constructor(files, theme, styles, numbering) {
    this.files = files;
    this.theme = theme;
    this.styles = new Map(kids(styles, 'style').map(item => [attr(item, 'styleId'), item]));
    this.cache = new Map();
    this.normal = [...this.styles.values()].find(item => attr(item, 'type') === 'paragraph' && isOnValue(attr(item, 'default')));
    const defaults = kid(styles, 'docDefaults');
    this.base = {run: runStyle(kid(defaults, 'rPrDefault', 'rPr'), theme), paragraph: paragraphStyle(kid(defaults, 'pPrDefault', 'pPr'))};
    const abstract = new Map(kids(numbering, 'abstractNum').map(item => [attr(item, 'abstractNumId'), item]));
    this.lists = new Map();
    for (const item of kids(numbering, 'num')) {
      const levels = new Map(kids(abstract.get(attr(kid(item, 'abstractNumId'), 'val')), 'lvl').map(level => [Number(attr(level, 'ilvl')), level]));
      const starts = new Map();
      for (const override of kids(item, 'lvlOverride')) {
        if (kid(override, 'lvl')) levels.set(Number(attr(override, 'ilvl')), kid(override, 'lvl'));
        if (kid(override, 'startOverride')) starts.set(Number(attr(override, 'ilvl')), Number(attr(kid(override, 'startOverride'), 'val')));
      }
      this.lists.set(attr(item, 'numId'), {levels, starts, counts: []});
    }
    this.notes = [];
  }

  style(id) {
    if (this.cache.has(id)) return this.cache.get(id);
    const node = this.styles.get(id);
    if (!node) return {run: {}, paragraph: {}};
    this.cache.set(id, {run: {}, paragraph: {}});  // Styles based on each other must end.
    const parent = this.style(attr(kid(node, 'basedOn'), 'val'));
    const result = {run: runStyle(kid(node, 'rPr'), this.theme, {...parent.run}),
                    paragraph: paragraphStyle(kid(node, 'pPr'), {...parent.paragraph}),
                    table: kid(node, 'tblPr', 'tblBorders') ?? parent.table, node};
    this.cache.set(id, result);
    return result;
  }

  listMark(place, paragraph) {
    const list = this.lists.get(place?.id);
    const level = list?.levels.get(place.level);
    if (!level) return undefined;
    const startOf = index => list.starts.get(index) ?? Number(attr(kid(list.levels.get(index), 'start'), 'val') ?? 1);
    for (let index = 0; index < place.level; ++index) list.counts[index] ??= startOf(index);
    list.counts[place.level] = (list.counts[place.level] ?? startOf(place.level) - 1) + 1;
    list.counts.length = place.level + 1;
    const format = attr(kid(level, 'numFmt'), 'val');
    const label = attr(kid(level, 'lvlText'), 'val') ?? '';
    const mark = format === 'bullet' ? bullet(label) : label.replace(/%(\d)/g, (_, digit) =>
        listNumber(list.counts[digit - 1] ?? 1, attr(kid(list.levels.get(digit - 1), 'numFmt'), 'val')));
    const own = paragraphStyle(kid(level, 'pPr'));
    for (const key of ['marginLeft', 'textIndent']) paragraph[key] = own[key] ?? paragraph[key];
    const style = runCss(runStyle(kid(level, 'rPr'), this.theme));
    if (format === 'bullet') delete style.fontFamily;
    const indent = -parseFloat(own.textIndent ?? '0');
    return el('span', {class: 'mark', style: {...style, minWidth: indent > 0 ? indent + 'pt' : undefined, marginLeft: '0', textIndent: '0'}}, mark + ' ');
  }

  async drawing(node, relations) {
    const size = every(node, 'extent')[0];
    const [width, height] = [attr(size, 'cx') / 9525, attr(size, 'cy') / 9525];
    const target = relations.get(relation(every(node, 'blip')[0], 'embed'))?.target;
    const url = target && await this.files.picture(target);
    const anchor = every(node, 'anchor')[0];
    const side = attr(anchor, 'behindDoc') === '1' ? undefined : every(anchor, 'align').map(item => item.textContent).find(value => /left|right/.test(value));
    const style = {width: width ? width + 'px' : undefined, height: height ? height + 'px' : undefined,
                   float: anchor && (kid(anchor, 'wrapSquare') || kid(anchor, 'wrapTight')) ? side : undefined};
    if (url) return el('img', {src: url, alt: attr(every(node, 'docPr')[0], 'descr') ?? '', style: {...style, height: 'auto', aspectRatio: width && height ? `${width} / ${height}` : undefined}});
    const box = every(node, 'txbxContent')[0];
    if (box) return el('span', {style: {display: 'inline-block', width: style.width}}, ...await this.blocks(box, relations));
    return width > 4 && height > 4 ? missing('', {...style, display: 'inline-grid'}) : '';
  }

  async runs(node, relations, target, base) {
    for (const item of kids(node)) {
      switch (item.localName) {
        case 'r': {
          const properties = kid(item, 'rPr');
          const named = this.style(attr(kid(properties, 'rStyle'), 'val')).run;
          const span = el('span', {style: runCss(runStyle(properties, this.theme, {...base, ...named}))});
          for (const part of kids(item)) {
            switch (part.localName) {
              case 't': span.append(part.textContent); break;
              case 'tab': case 'ptab': span.append('\t'); break;
              case 'br': case 'cr': if (attr(part, 'type') !== 'page') span.append(el('br')); break;
              case 'noBreakHyphen': span.append('\u2011'); break;
              case 'sym': span.append(bullet(String.fromCharCode(parseInt(attr(part, 'char'), 16)))); break;
              case 'drawing': case 'pict': case 'object': span.append(await this.drawing(part, relations)); break;
              case 'AlternateContent': {
                const choice = every(part, 'drawing')[0] ?? every(part, 'pict')[0];
                if (choice) span.append(await this.drawing(choice, relations));
                break;
              }
              case 'footnoteReference': case 'endnoteReference': {
                const note = this[part.localName === 'footnoteReference' ? 'footnotes' : 'endnotes']?.get(attr(part, 'id'));
                if (note) { this.notes.push(note); span.append(el('sup', {}, String(this.notes.length))); }
              }
            }
          }
          if (span.childNodes.length) target.append(span);
          break;
        }
        case 'hyperlink': {
          const address = relations.get(relation(item))?.target;
          const link = isWebLink(address) ? webLink(address) : el('span');
          await this.runs(item, relations, link, base);
          target.append(link);
          break;
        }
        case 'ins': case 'smartTag': case 'fldSimple': case 'moveTo': await this.runs(item, relations, target, base); break;
        case 'sdt': await this.runs(kid(item, 'sdtContent'), relations, target, base); break;
        case 'oMath': case 'oMathPara': target.append(el('i', {}, every(item, 't').map(part => part.textContent).join(''))); break;
      }
    }
  }

  async paragraph(node, relations) {
    const properties = kid(node, 'pPr');
    const id = attr(kid(properties, 'pStyle'), 'val') ?? attr(this.normal, 'styleId');
    const named = this.style(id);
    const {list, tight, newPage, outline, ...style} = paragraphStyle(properties, {...this.base.paragraph, ...named.paragraph});
    const run = {...this.base.run, ...named.run};
    const mark = list && list.id !== '0' ? this.listMark(list, style) : undefined;
    const direct = kid(properties, 'ind');
    if (mark && direct) paragraphStyle({children: [direct]}, style);
    const level = outline ?? (/^heading\s*(\d)/i.exec(attr(kid(named.node, 'name'), 'val') ?? '')?.[1] - 1);
    const result = el('p', {style: {...style, ...runCss(run), background: style.background, textDecoration: undefined}});
    if (level >= 0 && level < 9) { result.setAttribute('role', 'heading'); result.setAttribute('aria-level', level + 1); }
    if (mark) result.append(mark);
    await this.runs(node, relations, result, run);
    result.styleId = id;
    result.tight = tight;
    result.newPage = newPage || every(node, 'lastRenderedPageBreak').length > 0;
    result.endPage = every(node, 'br').some(item => attr(item, 'type') === 'page');
    result.section = kid(properties, 'sectPr');
    return result;
  }

  async table(node, relations) {
    const properties = kid(node, 'tblPr');
    const borders = kid(properties, 'tblBorders') ?? this.style(attr(kid(properties, 'tblStyle'), 'val')).table;
    const body = el('tbody');
    const widths = kids(kid(node, 'tblGrid')).map(item => Number(attr(item, 'w') ?? 0));
    const open = new Map();
    const rows = kids(node, 'tr');
    for (const [index, row] of rows.entries()) {
      const line = el('tr');
      const height = attr(kid(row, 'trPr', 'trHeight'), 'val');
      if (height) line.style.height = points(height);
      let column = 0;
      const cells = kids(row).flatMap(item => item.localName === 'sdt' ? kids(kid(item, 'sdtContent'), 'tc') : item.localName === 'tc' ? [item] : []);
      for (const cell of cells) {
        const own = kid(cell, 'tcPr');
        const span = Number(attr(kid(own, 'gridSpan'), 'val') ?? 1);
        const merge = kid(own, 'vMerge');
        if (merge && attr(merge, 'val') !== 'restart' && open.has(column)) {
          ++open.get(column).rowSpan;
          column += span;
          continue;
        }
        const style = {width: points(attr(kid(own, 'tcW'), 'type') === 'dxa' ? attr(kid(own, 'tcW'), 'w') : widths.slice(column, column + span).reduce((a, b) => a + b, 0) || undefined),
                       verticalAlign: {center: 'middle', bottom: 'bottom'}[attr(kid(own, 'vAlign'), 'val')]};
        const fill = attr(kid(own, 'shd'), 'fill');
        if (/^[\da-f]{6}$/i.test(fill ?? '')) style.background = '#' + fill;
        const mine = kid(own, 'tcBorders');
        for (const [side, outer, inner, edge] of [['top', 'borderTop', 'insideH', index === 0], ['bottom', 'borderBottom', 'insideH', index === rows.length - 1],
                                                 ['left', 'borderLeft', 'insideV', column === 0], ['right', 'borderRight', 'insideV', column + span >= widths.length]])
          style[outer] = kid(mine, side) ? borderStyle(kid(mine, side)) : borderStyle(kid(borders, edge ? side : inner));
        const box = el('td', {colSpan: span, style}, ...await this.blocks(cell, relations));
        if (merge) open.set(column, box); else open.delete(column);
        line.append(box);
        column += span;
      }
      body.append(line);
    }
    const indent = attr(kid(properties, 'tblInd'), 'w');
    const centred = attr(kid(properties, 'jc'), 'val') === 'center';
    return el('table', {style: {margin: centred ? '0 auto' : undefined, marginLeft: !centred && indent > 0 ? points(indent) : undefined}}, body);
  }

  async blocks(node, relations) {
    const result = [];
    for (const item of kids(node)) {
      if (item.localName === 'p') {
        const paragraph = await this.paragraph(item, relations);
        const last = result.at(-1);
        if (last?.tight && last.styleId === paragraph.styleId) { last.style.marginBottom = '0'; if (paragraph.tight) paragraph.style.marginTop = '0'; }
        result.push(paragraph);
      } else if (item.localName === 'tbl') {
        result.push(await this.table(item, relations));
      } else if (item.localName === 'sdt') {
        result.push(...await this.blocks(kid(item, 'sdtContent'), relations));
      }
    }
    return result;
  }
}

views.docx = async bytes => {
  const files = new Package(bytes);
  const root = await files.relations('');
  const main = [...root.values()].find(item => item.type === 'officeDocument')?.target ?? 'word/document.xml';
  const body = kid(await files.xml(main), 'body');
  const relations = await files.relations(main);
  const part = async type => files.xml([...relations.values()].find(item => item.type === type)?.target);
  const word = new WordDocument(files, readTheme(await part('theme')), await part('styles'), await part('numbering'));
  for (const type of ['footnotes', 'endnotes']) {
    const path = [...relations.values()].find(item => item.type === type)?.target;
    if (path) word[type] = new Map(kids(await files.xml(path)).map(item => [attr(item, 'id'), {item, path}]));
  }
  const node = el('div', {class: 'paper'});
  const blocks = await word.blocks(body, relations);
  let page = [];
  let waitingPages = [];
  // Word writes where its own pages ended; a section says how large they are at its end.
  const endPage = () => { if (page.length) waitingPages.push(page); page = []; };
  const endSection = section => {
    const [size, margin] = [kid(section, 'pgSz'), kid(section, 'pgMar')];
    const side = name => points(Math.abs(attr(margin, name) ?? 1440));
    for (const content of waitingPages) {
      node.append(el('section', {class: 'page', style: {width: points(attr(size, 'w') ?? 11906), minHeight: points(attr(size, 'h') ?? 16838),
          padding: `${side('top')} ${side('right')} ${side('bottom')} ${side('left')}`}}, ...content));
    }
    waitingPages = [];
  };
  for (const block of blocks) {
    if (block.newPage && page.length) endPage();
    page.push(block);
    if (block.endPage) endPage();
    if (block.section) {
      endPage();
      endSection(block.section);
    }
  }
  if (word.notes.length) {
    const notes = el('div', {class: 'notes'});
    for (const [index, {item, path}] of word.notes.entries())
      notes.append(el('div', {}, el('sup', {}, `${index + 1} `), ...await word.blocks(item, await files.relations(path))));
    page.push(notes);
  }
  endPage();
  endSection(kid(body, 'sectPr'));
  if (!node.childNodes.length) node.append(el('section', {class: 'page', style: {width: '595pt', minHeight: '842pt'}}));
  return {node, fit: '.page'};
};

// Presentations ---------------------------------------------------------

const SHAPES = {
  triangle: 'polygon(50% 0, 100% 100%, 0 100%)', rtTriangle: 'polygon(0 0, 100% 100%, 0 100%)', diamond: 'polygon(50% 0, 100% 50%, 50% 100%, 0 50%)',
  parallelogram: 'polygon(25% 0, 100% 0, 75% 100%, 0 100%)', trapezoid: 'polygon(25% 0, 75% 0, 100% 100%, 0 100%)',
  pentagon: 'polygon(50% 0, 100% 38%, 81% 100%, 19% 100%, 0 38%)', hexagon: 'polygon(25% 0, 75% 0, 100% 50%, 75% 100%, 25% 100%, 0 50%)',
  homePlate: 'polygon(0 0, 80% 0, 100% 50%, 80% 100%, 0 100%)', chevron: 'polygon(0 0, 75% 0, 100% 50%, 75% 100%, 0 100%, 25% 50%)',
  rightArrow: 'polygon(0 25%, 60% 25%, 60% 0, 100% 50%, 60% 100%, 60% 75%, 0 75%)', leftArrow: 'polygon(100% 25%, 40% 25%, 40% 0, 0 50%, 40% 100%, 40% 75%, 100% 75%)',
  upArrow: 'polygon(25% 100%, 25% 40%, 0 40%, 50% 0, 100% 40%, 75% 40%, 75% 100%)', downArrow: 'polygon(25% 0, 25% 60%, 0 60%, 50% 100%, 100% 60%, 75% 60%, 75% 0)',
  star5: 'polygon(50% 0, 61% 35%, 98% 35%, 68% 57%, 79% 91%, 50% 70%, 21% 91%, 32% 57%, 2% 35%, 39% 35%)',
  plus: 'polygon(25% 0, 75% 0, 75% 25%, 100% 25%, 100% 75%, 75% 75%, 75% 100%, 25% 100%, 25% 75%, 0 75%, 0 25%, 25% 25%)',
};
const emu = value => Number(value ?? 0) / 9525;

class Presentation {
  constructor(files) { this.files = files; this.layers = new Map(); }

  async layer(path) {
    if (!path) return undefined;
    if (!this.layers.has(path)) {
      const root = await this.files.xml(path);
      this.layers.set(path, {path, root, relations: await this.files.relations(path), tree: kid(root, 'cSld', 'spTree')});
    }
    return this.layers.get(path);
  }

  colour(node, scope) {
    if (!node) return undefined;
    let hex;
    if (node.localName === 'srgbClr') hex = attr(node, 'val');
    else if (node.localName === 'sysClr') hex = attr(node, 'lastClr') ?? '000000';
    else if (node.localName === 'prstClr') hex = {black: '000000', white: 'ffffff', red: 'ff0000', green: '008000', blue: '0000ff', yellow: 'ffff00', gray: '808080'}[attr(node, 'val')] ?? '808080';
    else if (node.localName === 'schemeClr') {
      const name = attr(node, 'val');
      if (name === 'phClr') hex = scope.placeholder;
      else hex = scope.theme.colours[scope.map[name] ?? name];
    }
    if (!/^[\da-f]{6}$/i.test(hex ?? '')) return undefined;
    let alpha = 1;
    for (const change of kids(node)) {
      const amount = attr(change, 'val') / 100000;
      switch (change.localName) {
        case 'lumMod': hex = lighten(hex, light => light * amount); break;
        case 'lumOff': hex = lighten(hex, light => light + amount); break;
        case 'shade': hex = toHex(toRgb(hex).map(value => value * amount)); break;
        case 'tint': hex = toHex(toRgb(hex).map(value => 255 - (255 - value) * amount)); break;
        case 'alpha': alpha = amount;
      }
    }
    return alpha < 1 ? `rgb(${toRgb(hex).join(' ')} / ${alpha})` : '#' + hex;
  }

  // A CSS background, '' for none and undefined when the shape does not say.
  async fill(node, scope, relations) {
    for (const item of kids(node)) {
      switch (item.localName) {
        case 'noFill': return '';
        case 'solidFill': return this.colour(item.firstElementChild, scope) ?? '';
        case 'gradFill': {
          const stops = kids(kid(item, 'gsLst')).map(stop => [attr(stop, 'pos') / 1000, this.colour(stop.firstElementChild, scope) ?? 'transparent']).sort(([a], [b]) => a - b);
          const list = stops.map(([at, colour]) => `${colour} ${at}%`).join(', ');
          return kid(item, 'path') ? `radial-gradient(${list})` : `linear-gradient(${attr(kid(item, 'lin'), 'ang') / 60000 + 90 || 90}deg, ${list})`;
        }
        case 'blipFill': {
          const url = await this.files.picture(relations.get(relation(kid(item, 'blip'), 'embed'))?.target);
          return url ? `url("${url}") center / 100% 100%` : '';
        }
        case 'pattFill': return this.colour(kid(item, 'fgClr')?.firstElementChild, scope) ?? '';
      }
    }
    return undefined;
  }
  async styledFill(reference, list, scope, relations) {
    const index = Number(attr(reference, 'idx') ?? 0);
    if (!index) return undefined;
    const colour = this.colour(reference.firstElementChild, scope);
    const item = index > 1000 ? scope.theme.backgrounds[index - 1001] : scope.theme.fills[index - 1];
    if (!item) return colour;
    return await this.fill({children: [item]}, {...scope, placeholder: colour?.startsWith('#') ? colour.slice(1) : undefined}, relations) ?? colour;
  }

  line(node, scope) {
    if (!node || kid(node, 'noFill')) return undefined;
    const colour = this.colour(kid(node, 'solidFill')?.firstElementChild, scope);
    return {colour, width: Math.max(emu(attr(node, 'w') ?? 9525), .75), dash: /dash|dot/i.test(attr(kid(node, 'prstDash'), 'val') ?? '')};
  }

  // Finds what a placeholder takes from the layout and the master.
  inherited(shape, layers) {
    const own = kid(shape, 'nvSpPr', 'nvPr', 'ph') ?? kid(shape, 'nvPicPr', 'nvPr', 'ph') ?? kid(shape, 'nvGraphicFramePr', 'nvPr', 'ph');
    if (!own) return {parents: []};
    let type = attr(own, 'type') ?? 'body';
    const index = attr(own, 'idx');
    const parents = [];
    for (const layer of layers) {
      const all = kids(layer?.tree, 'sp').map(item => [item, kid(item, 'nvSpPr', 'nvPr', 'ph')]).filter(([, place]) => place);
      const same = {ctrTitle: 'title', subTitle: 'body', obj: 'body'};
      const found = all.find(([, place]) => index !== undefined && attr(place, 'idx') === index && layer === layers[0]) ??
          all.find(([, place]) => (attr(place, 'type') ?? 'body') === type) ??
          all.find(([, place]) => (same[attr(place, 'type')] ?? attr(place, 'type') ?? 'body') === (same[type] ?? type));
      if (found) { parents.push(found[0]); type = attr(found[1], 'type') ?? type; }
    }
    return {type, parents};
  }

  text(body, scope, sources, relations) {
    // Each source is a list style; earlier ones win.
    const lists = [kid(body, 'lstStyle'), ...sources];
    const shrink = Number(attr(kid(body, 'bodyPr', 'normAutofit'), 'fontScale') ?? 100000) / 100000;
    const counters = [];
    return kids(body, 'p').map(paragraph => {
      const own = kid(paragraph, 'pPr');
      const level = Number(attr(own, 'lvl') ?? 0);
      const chain = [own, ...lists.map(list => kid(list, `lvl${level + 1}pPr`)), ...lists.map(list => kid(list, 'defPPr'))].filter(Boolean);
      const pick = name => chain.map(item => attr(item, name)).find(value => value !== undefined);
      const child = (...names) => chain.flatMap(item => kids(item)).find(item => names.includes(item.localName));
      const defaults = chain.map(item => kid(item, 'defRPr')).filter(Boolean);
      const format = properties => {
        const from = [properties, ...defaults].filter(Boolean);
        const value = name => from.map(item => attr(item, name)).find(found => found !== undefined);
        const inner = (...path) => from.map(item => kid(item, ...path)).find(Boolean);
        const face = attr(inner('latin'), 'typeface');
        const size = Number(value('sz') ?? 1800) / 100 * shrink;
        const shift = Number(properties ? attr(properties, 'baseline') ?? 0 : 0);
        return {
          fontSize: size * (shift ? .66 : 1) + 'pt',
          fontWeight: isOnValue(value('b')) ? '700' : undefined, fontStyle: isOnValue(value('i')) ? 'italic' : undefined,
          textDecoration: [!['none', undefined].includes(value('u')) && 'underline', /Strike/.test(value('strike') ?? '') && value('strike') !== 'noStrike' && 'line-through'].filter(Boolean).join(' ') || undefined,
          textTransform: value('cap') === 'all' ? 'uppercase' : undefined, letterSpacing: value('spc') ? value('spc') / 100 + 'pt' : undefined,
          verticalAlign: shift > 0 ? 'super' : shift < 0 ? 'sub' : undefined,
          color: this.colour(inner('solidFill')?.firstElementChild, scope) ?? this.colour(inner('gradFill', 'gsLst', 'gs')?.firstElementChild, scope) ?? scope.ink,
          fontFamily: fontStack(face === '+mj-lt' ? scope.theme.major : !face || face === '+mn-lt' ? scope.theme.minor : face),
        };
      };
      const spacing = name => {
        const node = chain.map(item => kid(item, name)).find(Boolean);
        return attr(kid(node, 'spcPts'), 'val') ? attr(kid(node, 'spcPts'), 'val') / 100 + 'pt' :
            attr(kid(node, 'spcPct'), 'val') ? attr(kid(node, 'spcPct'), 'val') / 100000 : undefined;
      };
      const [before, after, line] = ['spcBef', 'spcAft', 'lnSpc'].map(spacing);
      const base = format(kid(paragraph, 'endParaRPr'));
      const relative = value => typeof value === 'number' ? value + 'em' : value;
      const node = el('p', {style: {
        fontSize: base.fontSize, textAlign: {ctr: 'center', r: 'right', just: 'justify'}[pick('algn')],
        marginLeft: emu(pick('marL')) + 'px', textIndent: emu(pick('indent')) + 'px', marginTop: relative(before), marginBottom: relative(after),
        lineHeight: typeof line === 'number' ? String(line * 1.2) : line ?? '1.2',
      }});
      const mark = child('buNone', 'buChar', 'buAutoNum', 'buBlip');
      const runs = kids(paragraph).filter(item => ['r', 'br', 'fld'].includes(item.localName));
      if (mark && mark.localName !== 'buNone' && runs.some(item => item.localName !== 'br')) {
        let sign = '•';
        if (mark.localName === 'buChar') sign = bullet(attr(mark, 'char'));
        if (mark.localName === 'buAutoNum') {
          counters[level] = (counters[level] ?? Number(attr(mark, 'startAt') ?? 1) - 1) + 1;
          const type = attr(mark, 'type') ?? '';
          sign = listNumber(counters[level], type.startsWith('alphaLc') ? 'lowerLetter' : type.startsWith('alphaUc') ? 'upperLetter' :
              type.startsWith('romanLc') ? 'lowerRoman' : type.startsWith('romanUc') ? 'upperRoman' : '') + (type.endsWith('ParenR') ? ')' : '.');
        }
        counters.length = level + 1;
        const colour = this.colour(child('buClr')?.firstElementChild, scope);
        const first = format(kid(runs.find(item => item.localName !== 'br'), 'rPr'));
        node.append(el('span', {style: {display: 'inline-block', minWidth: Math.max(-emu(pick('indent')), 0) + 'px', textIndent: '0', color: colour ?? first.color, fontSize: first.fontSize}}, sign));
      } else if (!mark || mark.localName === 'buNone') {
        counters.length = 0;
      }
      for (const run of runs) {
        if (run.localName === 'br') { node.append(el('br')); continue; }
        const properties = kid(run, 'rPr');
        const address = relations.get(relation(kid(properties, 'hlinkClick')))?.target;
        const words = run.localName === 'fld' && attr(run, 'type') === 'slidenum' ? String(scope.number) : kid(run, 't')?.textContent ?? '';
        const span = isWebLink(address) ? webLink(address) : el('span');
        Object.assign(span.style, Object.fromEntries(Object.entries(format(properties)).filter(([, value]) => value !== undefined)));
        if (span.href) { span.style.color = this.colour(parseXml('<a xmlns="x"><schemeClr val="hlink"/></a>').firstElementChild, scope) ?? ''; }
        span.append(words);
        node.append(span);
      }
      return node;
    });
  }

  path(geometry, width, height) {
    let result = '';
    for (const item of kids(kid(geometry, 'pathLst'))) {
      const [sx, sy] = [width / (attr(item, 'w') || width * 9525), height / (attr(item, 'h') || height * 9525)];
      const at = node => kids(node, 'pt').map(point => `${attr(point, 'x') * sx || 0} ${attr(point, 'y') * sy || 0}`).join(' ');
      for (const step of kids(item)) {
        const letter = {moveTo: 'M', lnTo: 'L', cubicBezTo: 'C', quadBezTo: 'Q', close: 'Z'}[step.localName];
        if (letter) result += letter + at(step);
      }
    }
    return result;
  }

  async shape(node, scope, layers, layer, space) {
    const {type, parents} = this.inherited(node, layers);
    const properties = kid(node, 'spPr');
    const chain = [node, ...parents];
    const place = node.localName === 'graphicFrame' ? kid(node, 'xfrm') : chain.map(item => kid(item, 'spPr', 'xfrm')).find(Boolean);
    if (!place) return undefined;
    const [x, y] = [emu(attr(kid(place, 'off'), 'x')), emu(attr(kid(place, 'off'), 'y'))];
    const [width, height] = [emu(attr(kid(place, 'ext'), 'cx')) * space.sx, emu(attr(kid(place, 'ext'), 'cy')) * space.sy];
    const turns = [attr(place, 'rot') && `rotate(${attr(place, 'rot') / 60000}deg)`].filter(Boolean);
    const flips = [attr(place, 'flipH') === '1' ? -1 : 1, attr(place, 'flipV') === '1' ? -1 : 1];
    const box = el('div', {class: 'shape', style: {left: (x - space.x) * space.sx + space.left + 'px', top: (y - space.y) * space.sy + space.top + 'px',
                                                   width: width + 'px', height: height + 'px', transform: turns.join(' ') || undefined}});
    const relations = layer.relations;

    if (node.localName === 'graphicFrame') {
      const table = every(node, 'tbl')[0];
      if (!table) { box.append(missing('', {position: 'absolute', inset: '0'})); return box; }
      const columns = kids(kid(table, 'tblGrid')).map(item => emu(attr(item, 'w')));
      const total = columns.reduce((a, b) => a + b, 0) || 1;
      const body = el('tbody');
      for (const row of kids(table, 'tr')) {
        const line = el('tr', {style: {height: emu(attr(row, 'h')) + 'px'}});
        for (const cell of kids(row, 'tc')) {
          if (attr(cell, 'hMerge') === '1' || attr(cell, 'vMerge') === '1') continue;
          const own = kid(cell, 'tcPr');
          const words = this.text(kid(cell, 'txBody'), scope, [scope.styles.other, scope.styles.base], relations);
          line.append(el('td', {colSpan: Number(attr(cell, 'gridSpan') ?? 1), rowSpan: Number(attr(cell, 'rowSpan') ?? 1),
                                style: {background: await this.fill(own, scope, relations), verticalAlign: {ctr: 'middle', b: 'bottom'}[attr(own, 'anchor')] ?? 'top'}}, ...words));
        }
        body.append(line);
      }
      box.append(el('table', {}, el('colgroup', {}, ...columns.map(value => el('col', {style: {width: value / total * 100 + '%'}}))), body));
      return box;
    }

    const preset = attr(chain.map(item => kid(item, 'spPr', 'prstGeom')).find(Boolean), 'prst') ?? 'rect';
    const custom = kid(properties, 'custGeom');
    const style = kid(node, 'style');
    let fill;
    for (const item of chain) fill ??= await this.fill(kid(item, 'spPr'), scope, relations);
    fill ??= await this.styledFill(kid(style, 'fillRef'), scope.theme.fills, scope, relations);
    let line = chain.map(item => kid(item, 'spPr', 'ln')).find(Boolean);
    const referred = kid(style, 'lnRef');
    line = line && kid(line, 'noFill') ? undefined : this.line(line, scope) ?? (Number(attr(referred, 'idx') ?? 0) ? {width: 1} : undefined);
    if (line) line.colour ??= this.colour(referred?.firstElementChild, scope);
    if (!line?.colour) line = undefined;
    const radius = {ellipse: '50%', roundRect: Math.min(width, height) * (Number(/\d+/.exec(attr(every(properties, 'gd')[0], 'fmla') ?? '')?.[0] ?? 16667) / 100000) + 'px'}[preset];

    if (node.localName === 'pic') {
      const blip = kid(node, 'blipFill');
      const url = await this.files.picture(relations.get(relation(kid(blip, 'blip'), 'embed'))?.target);
      const crop = kid(blip, 'srcRect');
      const [l, t, r, b] = ['l', 't', 'r', 'b'].map(side => Number(attr(crop, side) ?? 0) / 100000);
      const frame = el('div', {style: {position: 'absolute', inset: '0', overflow: 'hidden', borderRadius: radius, clipPath: SHAPES[preset], transform: flips.some(value => value < 0) ? `scale(${flips})` : undefined}});
      frame.append(url ? el('img', {src: url, alt: attr(kid(node, 'nvPicPr', 'cNvPr'), 'descr') ?? '',
                                    style: {maxWidth: 'none', width: 100 / (1 - l - r) + '%', height: 100 / (1 - t - b) + '%', left: -l / (1 - l - r) * 100 + '%', top: -t / (1 - t - b) * 100 + '%'}})
                       : missing('', {position: 'absolute', inset: '0'}));
      box.append(frame);
    } else if (custom || /^(line|.*Connector\d?)$/.test(preset)) {
      const drawing = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
      const path = document.createElementNS(drawing.namespaceURI, 'path');
      path.setAttribute('d', custom ? this.path(custom, width, height) : /^bent/.test(preset) ? `M0 0H${width / 2}V${height}H${width}` : `M0 0L${width} ${height}`);
      Object.assign(path.style, {fill: custom && fill && !/gradient|url/.test(fill) ? fill : custom && fill ? /#[\da-f]{6}|rgb\([^)]*\)/i.exec(fill)?.[0] ?? 'none' : 'none',
                                 stroke: line?.colour ?? 'none', strokeWidth: line?.width ?? 0, strokeDasharray: line?.dash ? '6 4' : 'none'});
      if (flips.some(value => value < 0)) drawing.style.transform = `scale(${flips})`;
      drawing.append(path);
      box.append(drawing);
    } else if (fill || line) {
      box.append(el('div', {style: {position: 'absolute', inset: '0', background: fill || undefined, borderRadius: radius, clipPath: SHAPES[preset],
                                    border: line ? `${line.width}px ${line.dash ? 'dashed' : 'solid'} ${line.colour}` : undefined,
                                    transform: flips.some(value => value < 0) ? `scale(${flips})` : undefined}}));
    }

    const body = kid(node, 'txBody');
    if (body && every(body, 't').length) {
      const settings = chain.map(item => kid(item, 'txBody', 'bodyPr')).filter(Boolean);
      const setting = name => settings.map(item => attr(item, name)).find(value => value !== undefined);
      const inset = (name, value) => emu(setting(name) ?? value) + 'px';
      const group = /title/i.test(type ?? '') ? 'title' : ['body', 'subTitle', 'obj'].includes(type) ? 'body' : 'other';
      const ink = this.colour(kid(style, 'fontRef')?.firstElementChild, scope) ?? scope.ink;
      const sources = [...parents.map(item => kid(item, 'txBody', 'lstStyle')), scope.styles[group], scope.styles.base].filter(Boolean);
      const vertical = {vert: 'vertical-rl', vert270: 'sideways-lr', eaVert: 'vertical-rl'}[setting('vert')];
      box.style.justifyContent = {ctr: 'center', b: 'flex-end'}[setting('anchor')] ?? 'flex-start';
      box.append(el('div', {class: 'body', style: {padding: `${inset('tIns', 45720)} ${inset('rIns', 91440)} ${inset('bIns', 45720)} ${inset('lIns', 91440)}`,
                                                   writingMode: vertical, whiteSpace: setting('wrap') === 'none' ? 'nowrap' : undefined}},
                    ...this.text(body, {...scope, ink}, sources, relations)));
    }
    return box;
  }

  async tree(node, scope, layers, layer, space, target, own) {
    for (let item of kids(node)) {
      if (item.localName === 'AlternateContent') item = kid(item, 'Fallback')?.firstElementChild ?? kid(item, 'Choice')?.firstElementChild;
      if (!item) continue;
      const hidden = every(item, 'cNvPr')[0];
      if (attr(hidden, 'hidden') === '1') continue;
      if (item.localName === 'grpSp') {
        const place = kid(item, 'grpSpPr', 'xfrm');
        const [off, ext, inOff, inExt] = ['off', 'ext', 'chOff', 'chExt'].map(name => kid(place, name));
        if (!place) { await this.tree(item, scope, layers, layer, space, target, own); continue; }
        const [sx, sy] = [attr(ext, 'cx') / attr(inExt, 'cx') || 1, attr(ext, 'cy') / attr(inExt, 'cy') || 1];
        await this.tree(item, scope, layers, layer, {
          sx: space.sx * sx, sy: space.sy * sy, x: emu(attr(inOff, 'x')), y: emu(attr(inOff, 'y')),
          left: (emu(attr(off, 'x')) - space.x) * space.sx + space.left, top: (emu(attr(off, 'y')) - space.y) * space.sy + space.top,
        }, target, own);
      } else if (['sp', 'pic', 'cxnSp', 'graphicFrame'].includes(item.localName)) {
        // Layouts and masters only lend their placeholders, they do not show them.
        if (!own && every(item, 'ph').length) continue;
        const shape = await this.shape(item, scope, layers, layer, space);
        if (shape) target.append(shape);
      }
    }
  }

  async slide(path, number, base) {
    const slide = await this.layer(path);
    const next = async (layer, type) => this.layer([...layer?.relations.values() ?? []].find(item => item.type === type)?.target);
    const layout = await next(slide, 'slideLayout');
    const master = await next(layout, 'slideMaster');
    const theme = readTheme((await next(master, 'theme'))?.root);
    const map = Object.fromEntries([...(kid(slide.root, 'clrMapOvr', 'overrideClrMapping') ?? kid(master?.root, 'clrMap'))?.attributes ?? []].map(item => [item.localName, item.value]));
    const styles = kid(master?.root, 'txStyles');
    const scope = {theme, map, number, styles: {title: kid(styles, 'titleStyle'), body: kid(styles, 'bodyStyle'), other: kid(styles, 'otherStyle'), base}};
    scope.ink = '#' + (theme.colours[map.tx1 ?? 'dk1'] ?? '000000');
    const stage = el('div', {class: 'stage'});
    for (const layer of [slide, layout, master]) {
      const background = kid(layer?.root, 'cSld', 'bg');
      if (!background) continue;
      const fill = await this.fill(kid(background, 'bgPr'), scope, layer.relations) ??
          await this.styledFill(kid(background, 'bgRef'), theme.backgrounds, scope, layer.relations);
      if (fill) stage.style.background = fill;
      break;
    }
    const space = {sx: 1, sy: 1, x: 0, y: 0, left: 0, top: 0};
    const shows = layer => attr(layer?.root, 'showMasterSp') !== '0';
    if (shows(slide) && shows(layout) && master) await this.tree(master.tree, scope, [], master, space, stage, false);
    if (shows(slide) && layout) await this.tree(layout.tree, scope, [master], layout, space, stage, false);
    await this.tree(slide.tree, scope, [layout, master], slide, space, stage, true);
    return stage;
  }
}

views.pptx = async bytes => {
  const files = new Package(bytes);
  const main = 'ppt/presentation.xml';
  const root = await files.xml(main);
  const relations = await files.relations(main);
  const size = kid(root, 'sldSz');
  const [width, height] = [emu(attr(size, 'cx') ?? 12192000), emu(attr(size, 'cy') ?? 6858000)];
  const show = new Presentation(files);
  const node = el('div', {class: 'paper'});
  const slides = [];
  for (const [index, item] of kids(kid(root, 'sldIdLst')).entries()) {
    const path = relations.get(relation(item))?.target;
    const source = await files.xml(path);
    const plain = every(source, 't').map(part => part.textContent).join(' ');
    // Slides are drawn when they come near the window; until then they hold their words.
    const slide = chunk(height, plain, target => {
      const holder = el('div');
      show.slide(path, index + 1, kid(root, 'defaultTextStyle')).then(stage => { holder.replaceWith(stage); fit(target); }).catch(() => {});
      return holder;
    }, 'slide');
    slide.dataset.slide = index + 1;
    slides.push(slide);
    node.append(slide);
  }
  if (!slides.length) throw new Error('No slides');
  const fit = slide => {
    const scale = Math.min((document.documentElement.clientWidth - 48) / width, 1100 / width);
    Object.assign(slide.style, {width: width * scale + 'px', height: height * scale + 'px'});
    slide.style.setProperty('--height', height * scale + 'px');
    const stage = slide.querySelector('.stage');
    if (stage) Object.assign(stage.style, {width: width + 'px', height: height + 'px', transform: `scale(${scale})`});
  };
  const fitAll = () => slides.forEach(fit);
  addEventListener('resize', fitAll);
  fitAll();
  return {node};
};
