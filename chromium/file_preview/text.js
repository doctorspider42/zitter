// Code, JSON, tables of values and Markdown.

const words = list => new Set(list.split(' '));
const C_WORDS = 'if else for while do switch case break continue return default struct enum union static const void int char float double long short unsigned signed bool true false sizeof typedef extern goto volatile inline auto';
const C_NOTES = String.raw`\/\/.*|\/\*[\s\S]*?(?:\*\/|$)`;
const HASH_NOTES = String.raw`(?<![^\s;])#.*`;
const QUOTES = String.raw`"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?`;
const LANGUAGES = {
  js: {notes: C_NOTES, strings: QUOTES + '|`(?:\\\\[\\s\\S]|[^`\\\\])*`?',
       words: words('as async await break case catch class const continue debugger default delete do else enum export extends false finally for from function get if implements import in instanceof interface let new null of private protected public readonly return set static super switch this throw true try type typeof undefined var void while yield')},
  python: {notes: HASH_NOTES, strings: String.raw`"""[\s\S]*?(?:"""|$)|'''[\s\S]*?(?:'''|$)|` + QUOTES,
           words: words('and as assert async await break class continue def del elif else except False finally for from global if import in is lambda match case None nonlocal not or pass raise return self True try while with yield')},
  rust: {notes: C_NOTES, strings: String.raw`"(?:\\[\s\S]|[^"\\])*"?|'(?:\\.[^']*|[^'\\\n])'`,
         words: words('as async await box break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while')},
  go: {notes: C_NOTES, strings: QUOTES + '|`[^`]*`?',
       words: words('break case chan const continue default defer else fallthrough false for func go goto if import interface map nil package range return select struct switch true type var')},
  c: {notes: C_NOTES, strings: QUOTES,
      words: words(C_WORDS + ' class namespace template typename public private protected virtual override final new delete this throw try catch using operator nullptr constexpr explicit friend mutable abstract as base extends implements import package interface instanceof null super synchronized throws boolean byte string var val fun when is in out object companion data sealed async await foreach get set internal func let guard protocol extension self init deinit nil defer where')},
  ruby: {notes: HASH_NOTES, strings: QUOTES,
         words: words('alias and begin break case class def do else elsif end ensure false for if in module next nil not or redo rescue retry return self super then true undef unless until when while yield require local function repeat')},
  shell: {notes: HASH_NOTES, strings: String.raw`"(?:\\[\s\S]|[^"\\])*"?|'[^']*'?`,
          words: words('if then else elif fi for in do done while until case esac function return local export set unset echo exit source true false param foreach')},
  sql: {notes: String.raw`--.*|\/\*[\s\S]*?(?:\*\/|$)`, strings: String.raw`'(?:''|[^'])*'?|"[^"\n]*"?`, ignoreCase: true,
        words: words('add all alter and as asc begin between by case cast column commit constraint create cross default delete desc distinct drop else end exists foreign from full function group having if in index inner insert into is join key left like limit not null offset on or order outer primary references replace returning right rollback select set table then transaction trigger union unique update using values view when where with')},
  lua: {notes: String.raw`--\[\[[\s\S]*?(?:\]\]|$)|--.*`, strings: QUOTES,
        words: words('and break do else elseif end false for function goto if in local nil not or repeat return then true until while')},
  css: {notes: String.raw`\/\*[\s\S]*?(?:\*\/|$)|(?<!:)\/\/.*`, strings: QUOTES, keys: String.raw`[-\w$@]+(?=\s*:[^{]*?[;}\n])`, words: words('')},
  config: {notes: HASH_NOTES + String.raw`|^\s*;.*`, strings: QUOTES, keys: String.raw`^\s*(?:- )*[\w."/$@*-]+(?=\s*[:=])|^\s*\[.*\]`,
           words: words('true false null yes no on off')},
  json: {notes: C_NOTES, strings: String.raw`"(?:\\.|[^"\\])*"?`, keys: String.raw`"(?:\\.|[^"\\])*"(?=\s*:)`, words: words('true false null')},
  diff: {lines: true},
};
const LANGUAGE_BY_EXTENSION = {};
for (const [language, extensions] of Object.entries({
  js: 'js mjs cjs jsx ts tsx mts cts vue svelte', python: 'py pyi pyw', rust: 'rs', go: 'go',
  c: 'c h cc cpp cxx hpp hh m mm java kt kts cs swift scala dart php proto gradle groovy glsl hlsl metal',
  ruby: 'rb', shell: 'sh bash zsh fish ps1 bat cmd', sql: 'sql', lua: 'lua', css: 'css scss sass less',
  config: 'yaml yml toml ini cfg conf env properties gn gni cmake mk dockerfile tf r pl',
  json: 'json jsonc json5 jsonl ndjson geojson webmanifest map ipynb', diff: 'diff patch',
})) {
  for (const extension of extensions.split(' ')) LANGUAGE_BY_EXTENSION[extension] = language;
}

// Colours of `source` as [start, end, class], in order and without overlaps.
function tokenize(source, language) {
  const tokens = [];
  if (!language) return tokens;
  if (language.lines) {
    for (const {0: line, index} of source.matchAll(/^(?:[+-]|@@).*/gm))
      tokens.push([index, index + line.length, line[0] === '+' ? 'added' : line[0] === '-' ? 'removed' : 'key']);
    return tokens;
  }
  const pattern = new RegExp([
    `(?<comment>${language.notes})`, language.keys && `(?<key>${language.keys})`, `(?<string>${language.strings})`,
    String.raw`(?<number>(?<![\w$])-?(?:0[xXbBoO][\da-fA-F_]+|\d[\d_]*(?:\.\d[\d_]*)?(?:[eE][+-]?\d+)?)[a-zA-Z%]*)`,
    String.raw`(?<word>[A-Za-z_$][\w$]*)`,
  ].filter(Boolean).join('|'), 'gm');
  for (const {0: match, index, groups} of source.matchAll(pattern)) {
    const type = groups.comment !== undefined ? 'comment' : groups.key !== undefined ? 'key' :
        groups.string !== undefined ? 'string' : groups.number !== undefined ? 'number' : 'word';
    if (type === 'word' && !language.words.has(language.ignoreCase ? match.toLowerCase() : match)) continue;
    if (match) tokens.push([index, index + match.length, type]);
  }
  return tokens;
}

function coloured(source, tokens, from, to, first = 0) {
  const result = document.createDocumentFragment();
  let at = from;
  for (let index = first; index < tokens.length && tokens[index][0] < to; ++index) {
    const [start, end, type] = tokens[index];
    if (end <= at) continue;
    if (start > at) result.append(source.slice(at, start));
    result.append(el('span', {class: type}, source.slice(Math.max(start, at), Math.min(end, to))));
    at = Math.min(end, to);
  }
  if (at < to) result.append(source.slice(at, to));
  return result;
}

const LINES = 100;
function codeView(source, language) {
  source = source.replace(/\r\n?/g, '\n').replace(/\n$/, '');
  const starts = [0];
  let longest = 0;
  for (let at = source.indexOf('\n'); at >= 0; at = source.indexOf('\n', at + 1)) {
    longest = Math.max(longest, at + 1 - starts.at(-1));
    starts.push(at + 1);
  }
  longest = Math.max(longest, source.length - starts.at(-1));
  let tokens;
  const node = el('div', {class: 'code', style: {'--digits': String(starts.length).length}});
  // Lines of generated files can be megabytes long; colour only readable ones.
  const plain = source.length > 5 * MEGABYTE || longest > 20000;
  for (let line = 0; line < starts.length; line += LINES) {
    const count = Math.min(LINES, starts.length - line);
    const from = starts[line];
    const to = starts[line + count] ?? source.length;
    const part = chunk(count * 20, source.slice(from, to), () => {
      if (plain) return source.slice(from, to);
      tokens ??= tokenize(source, language);
      let low = 0;
      for (let high = tokens.length; low < high;) {
        const middle = (low + high) >> 1;
        if (tokens[middle][1] <= from) low = middle + 1; else high = middle;
      }
      return coloured(source, tokens, from, to, low);
    });
    part.dataset.lines = Array.from({length: count}, (_, index) => line + index + 1).join('\n');
    node.append(part);
  }
  node.style.minWidth = `calc(${Math.min(longest, 100000)}ch + 100px)`;
  return node;
}
const languageOf = name => LANGUAGES[LANGUAGE_BY_EXTENSION[name.toLowerCase().split('.').pop()]];

views.code = (bytes, name) => ({node: codeView(decodeText(bytes, file.charset), languageOf(name))});

// JSON. A number that a double cannot hold keeps the digits it was written with.
class Digits { constructor(source) { this.source = source; } }
function parseJson(source) {
  return JSON.parse(source, (key, value, context) =>
      typeof value === 'number' && context?.source !== undefined && String(value) !== context.source &&
      context.source.replace(/\D/g, '').length > 15 ? new Digits(context.source) : value);
}

function countNodes(value, limit) {
  const stack = [value];
  let count = 0;
  while (stack.length && count < limit) {
    const item = stack.pop();
    ++count;
    if (item && typeof item === 'object' && !(item instanceof Digits)) for (const child of Object.values(item)) stack.push(child);
  }
  return count;
}

function jsonValue(value) {
  if (value instanceof Digits) return el('span', {class: 'number'}, value.source);
  if (typeof value !== 'string') return el('span', {class: typeof value === 'number' ? 'number' : 'word'}, String(value));
  const quoted = JSON.stringify(value);
  if (/^https?:\/\/\S+$/i.test(value))
    return el('span', {class: 'string'}, el('a', {href: value, target: '_blank', rel: 'noopener noreferrer'}, quoted));
  return el('span', {class: 'string'}, quoted);
}

const GROUP = 500;
function jsonBranch(label, entries, brackets, note, open, lazy, depth) {
  const inner = el('div');
  const build = () => {
    if (entries.length <= GROUP) {
      inner.append(...entries.map(([key, value]) => jsonNode(key, value, depth + 1, lazy)));
      return;
    }
    for (let at = 0; at < entries.length; at += GROUP) {
      const part = entries.slice(at, at + GROUP);
      inner.append(jsonBranch([], part, '', `${at} – ${at + part.length - 1}`, false, true, depth));
    }
  };
  const node = el('details', {open},
      el('summary', {}, ...label, brackets, el('span', {class: 'count'}, ` ${note}`)), inner);
  if (lazy && !open) node.addEventListener('toggle', build, {once: true});
  else build();
  return node;
}

function jsonNode(key, value, depth, lazy) {
  const label = key === undefined ? [] :
      typeof key === 'number' ? [el('span', {class: 'count'}, `${key}`), '  '] :
      [el('span', {class: 'key'}, JSON.stringify(key)), ': '];
  if (!value || typeof value !== 'object' || value instanceof Digits)
    return el('div', {class: 'leaf'}, ...label, jsonValue(value));
  const list = Array.isArray(value);
  const entries = list ? value.map((item, index) => [index, item]) : Object.entries(value);
  if (!entries.length) return el('div', {class: 'leaf'}, ...label, list ? '[]' : '{}');
  const far = lazy ? depth > 0 : depth > 60;
  return jsonBranch(label, entries, list ? '[ ]' : '{ }', String(entries.length), !far, far, depth);
}

views.json = (bytes, name) => {
  const source = decodeText(bytes, file.charset);
  if (source.length > 30 * MEGABYTE) return {node: codeView(source, LANGUAGES.json)};
  let value;
  try {
    value = parseJson(source);
  } catch (error) {
    const lines = source.split('\n').filter(line => line.trim());
    if (lines.length < 2) throw error;
    value = lines.map(parseJson);  // One value on each line, as in JSON Lines.
  }
  const node = el('div', {class: 'tree'}, jsonNode(undefined, value, 0, countNodes(value, 20000) >= 20000));
  return {
    node,
    source: () => codeView(source, LANGUAGES.json),
    fold: value && typeof value === 'object' ? folded => {
      for (const branch of node.querySelectorAll('details details')) branch.open = !folded;
    } : undefined,
  };
};

// Tables. `cell(row, column)` gives a text or {text, style, right, wide, tall}.
function gridView({name = '', widths, rows, heights, head, letters, cell, index = 44,
                   used = [rows, widths.length]}) {
  const template = sizes => `${index}px ${sizes.map(width => width + 'px').join(' ')}`;
  const node = el('div', {class: `grid ${name}`,
                          style: {'--columns': template(widths), '--used': template(widths.slice(0, used[1]))}});
  if (head) node.append(head);
  const size = Math.min(Math.max(Math.floor(4000 / Math.max(widths.length, 1)), 10), 100);
  for (let from = 0; from < rows; from += size) {
    const to = Math.min(from + size, rows);
    let height = 0;
    let plain = '';
    let spread = false;
    for (let row = from; row < to; ++row) {
      height += heights?.(row) ?? 25;
      for (let column = 0; column < widths.length; ++column) {
        const value = cell(row, column);
        if (value?.tall) spread = true;
        const words = typeof value === 'object' ? value.text : value;
        if (words) plain += words + '\t';
      }
      plain += '\n';
    }
    const part = chunk(height, plain, () => {
      const result = document.createDocumentFragment();
      for (let row = from; row < to; ++row) {
        const line = el('div', {class: row < used[0] ? 'row' : 'row unused', style: {height: (heights?.(row) ?? 25) + 'px'}},
                        el('div', {class: 'index', 'data-row': row + 1}));
        for (let column = 0; column < widths.length; ++column) {
          const content = cell(row, column) ?? '';
          const value = typeof content === 'object' ? content : {text: content};
          const words = value.text;
          const box = el('div', {class: 'cell', style: value.style}, value.link ?
              el('a', {href: value.link, target: '_blank', rel: 'noopener noreferrer'}, words) : words);
          if (column >= used[1]) box.classList.add('unused');
          if (words.length > 20) box.title = words;
          if (words) box.classList.add('full');
          if (value.spill && !cell(row, column + 1)?.text) box.classList.add('spill');
          if (value.right) box.classList.add('end-align');
          if (value.wide) { box.style.width = value.wide + 'px'; box.style.height = value.tall + 'px'; box.classList.add('fixed'); }
          line.append(box);
        }
        result.append(line);
      }
      return result;
    });
    // A merged cell may reach into the next chunk.
    if (spread) Object.assign(part.style, {contentVisibility: 'visible', contain: 'none', overflow: 'visible'});
    node.append(part);
  }
  return node;
}

function guessDelimiter(source) {
  const sample = source.slice(0, 20000).replace(/"[^"]*"/g, '');
  const lines = sample.split('\n').slice(0, 20).filter(line => line.trim());
  let best = ',';
  let score = 0;
  for (const delimiter of [',', ';', '\t', '|']) {
    const counts = lines.map(line => line.split(delimiter).length - 1);
    const same = counts.filter(count => count === counts[0]).length / counts.length;
    if (counts[0] * same * same > score) [best, score] = [delimiter, counts[0] * same * same];
  }
  return best;
}

function parseCsv(source, delimiter) {
  const rows = [];
  let row = [];
  let at = 0;
  for (;;) {
    let value;
    if (source[at] === '"') {
      value = '';
      for (++at;;) {
        const end = source.indexOf('"', at);
        value += source.slice(at, end < 0 ? undefined : end);
        at = end < 0 ? source.length : end + 1;
        if (end < 0 || source[at] !== '"') break;
        value += '"';
        ++at;
      }
    } else {
      value = '';
    }
    const start = at;
    while (at < source.length && source[at] !== delimiter && source[at] !== '\n') ++at;
    value += source.slice(start, source[at - 1] === '\r' && at > start && source[at] !== delimiter ? at - 1 : at);
    row.push(value);
    if (source[at] === delimiter) { ++at; continue; }
    if (row.length > 1 || row[0]) rows.push(row);
    row = [];
    if (at++ >= source.length || at >= source.length) return rows;
  }
}

const NUMERIC = /^\s*[-+]?[\d\s .,']*\d\s*%?\s*$/;
const isNumber = value => value.length < 40 && NUMERIC.test(value);
function asNumber(value) {
  const digits = value.replace(/[\s %']/g, '');
  const comma = digits.lastIndexOf(',');
  return Number(comma > digits.lastIndexOf('.') ? digits.replaceAll('.', '').replace(',', '.') : digits.replaceAll(',', ''));
}

views.csv = (bytes, name) => {
  const source = decodeText(bytes, file.charset).replace(/^\ufeff/, '');
  const declared = /^sep=(.)\r?\n/.exec(source);
  const data = parseCsv(declared ? source.slice(declared[0].length) : source,
                        declared?.[1] ?? (/\.(tsv|tab)$/i.test(name) ? '\t' : guessDelimiter(source)));
  if (!data.length) return {node: codeView(source)};
  let columns = 0;
  for (const row of data) columns = Math.max(columns, row.length);
  // The first row names the columns unless it holds numbers.
  const titled = data.length > 1 && !data[0].some(value => isNumber(value));
  const names = titled ? data.shift() : [];
  const widths = [];
  const numeric = [];
  const step = Math.ceil(data.length / 500);
  for (let column = 0; column < columns; ++column) {
    const sample = data.filter((_, row) => row < 200 || row % step === 0).map(row => row[column] ?? '');
    const longest = Math.max((names[column] ?? '').length + 2, ...sample.map(value => value.length));
    widths.push(Math.min(Math.max(longest * 8 + 20, 56), 380));
    numeric.push(sample.some(Boolean) && sample.every(value => !value || isNumber(value)));
  }
  const node = el('div');
  let order = data;
  let sorted;
  const draw = () => {
    const head = el('div', {class: 'row head'}, el('div', {class: 'corner'}), ...widths.map((_, column) => {
      const title = names[column] ?? String(column + 1);
      const cell = el('div', {class: 'cell', style: {padding: '0'}}, el('button', {title}, title));
      cell.setAttribute('aria-sort', sorted?.column !== column ? 'none' : sorted.down ? 'descending' : 'ascending');
      if (numeric[column]) cell.firstChild.classList.add('end-align');
      cell.firstChild.onclick = () => {
        sorted = sorted?.column !== column ? {column} : sorted.down ? undefined : {column, down: true};
        const compare = new Intl.Collator(document.documentElement.lang, {numeric: true}).compare;
        order = sorted ? data.toSorted((a, b) => {
          const [left, right] = [a[column] ?? '', b[column] ?? ''];
          if (!left || !right) return left ? -1 : right ? 1 : 0;  // Empty cells stay last.
          const result = numeric[column] ? asNumber(left) - asNumber(right) : compare(left, right);
          return sorted.down ? -result : result;
        }) : data;
        draw();
      };
      return cell;
    }));
    node.replaceChildren(gridView({
      widths, rows: order.length, head, index: Math.max(44, String(order.length).length * 8 + 16),
      cell: (row, column) => {
        const value = order[row][column] ?? '';
        const line = value.replace(/\s*\n\s*/g, ' ');
        return numeric[column] ? {text: line, right: true} : line;
      },
    }));
  };
  draw();
  return {node, source: () => codeView(source)};
};

views.markdown = bytes => {
  const source = decodeText(bytes, file.charset);
  const node = el('div', {class: 'prose'});
  const body = source.replace(/^---\n[\s\S]*?\n---\n/, '');  // Front matter is for programs.
  const allowed = new Sanitizer();
  allowed.allowElement({name: 'input', attributes: ['type', 'checked']});
  allowed.allowElement({name: 'img', attributes: ['src', 'alt']});
  allowed.allowElement({name: 'code', attributes: ['class']});
  for (const name of ['th', 'td']) allowed.allowElement({name, attributes: ['align', 'colspan', 'rowspan']});
  node.setHTML(marked.parse(body, {gfm: true}), {sanitizer: allowed});
  const used = new Map();
  for (const heading of node.querySelectorAll('h1, h2, h3, h4, h5, h6')) {
    const slug = heading.textContent.trim().toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, '').replace(/\s/g, '-');
    const count = used.get(slug) ?? 0;
    used.set(slug, count + 1);
    heading.id = count ? `${slug}-${count}` : slug;
  }
  for (const link of node.querySelectorAll('a[href]')) {
    const address = link.getAttribute('href');
    if (address.startsWith('#')) {
      link.onclick = event => {
        event.preventDefault();
        document.getElementById(decodeURIComponent(address.slice(1)))?.scrollIntoView();
      };
      continue;
    }
    let target;
    try { target = new URL(address, file.url); } catch { /* Not an address. */ }
    if (target && /^(https?|mailto):$/.test(target.protocol)) {
      link.href = target.href;
      link.target = '_blank';
      link.rel = 'noopener noreferrer';
    } else {
      link.removeAttribute('href');
    }
  }
  // Pictures would tell their server that the file was opened.
  for (const image of node.querySelectorAll('img, picture, svg, video, audio')) {
    if (image.getAttribute('src')?.startsWith('data:image/')) continue;
    image.replaceWith(el('span', {class: 'picture'}, image.getAttribute('alt') || '▢'));
  }
  for (const block of node.querySelectorAll('pre > code')) {
    const language = LANGUAGES[LANGUAGE_BY_EXTENSION[/language-(\w+)/.exec(block.className)?.[1]]] ??
        LANGUAGES[/language-(\w+)/.exec(block.className)?.[1]];
    const code = block.textContent;
    if (language) block.replaceChildren(coloured(code, tokenize(code, language), 0, code.length));
  }
  for (const box of node.querySelectorAll('input')) {
    if (box.type === 'checkbox') box.disabled = true; else box.remove();
  }
  return {node, source: () => codeView(source)};
};
