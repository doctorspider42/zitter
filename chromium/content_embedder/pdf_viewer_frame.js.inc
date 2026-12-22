R"FRAME(
// Runs beside the engine in the content frame. It owns scrolling and zoom, so
// neither waits for the viewer's process, and relays the rest to the viewer.
const plugin = document.querySelector('embed');
const sizer = document.querySelector('#sizer');
const root = document.documentElement;
const STEPS = [.25, .33, .5, .67, .75, .8, .9, 1, 1.1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4, 5];
const channel = new MessageChannel();
const viewer = channel.port1;

let layout;
let zoom = 1;
let mode = 'auto';  // 'auto' fits wide pages, 'page' shows a whole page.
let editing = false;
let queued = false;
let orientation;

const clamp = (value, low, high) => Math.min(Math.max(value, low), high);

function fitZoom() {
  const width = root.clientWidth / layout.width;
  if (mode === 'auto') return Math.min(1, width);
  const page = layout.pages[currentPage()];
  return Math.min(width, root.clientHeight / page.height);
}

function pageAt(y) {
  const index = layout.pages.findIndex(page => page.y + page.height > y);
  return index < 0 ? layout.pages.length - 1 : index;
}

// The page at the top, or the next one once it takes most of the window.
function currentPage() {
  const page = pageAt(scrollY / zoom);
  const {y, height} = layout.pages[page];
  const reach = Math.min(root.clientHeight / zoom, height) / 2;
  return y + height - scrollY / zoom >= reach ? page : pageAt(scrollY / zoom + reach);
}

function report() {
  viewer.postMessage({type: 'view', page: currentPage(), count: layout.pages.length,
                      zoom, fit: mode === 'page'});
}

function sendViewport(options) {
  const message = {type: 'viewport', userInitiated: true, zoom,
                   xOffset: scrollX, yOffset: scrollY, pinchPhase: 0};
  if (options) message.layoutOptions = options;
  plugin.postMessage(message);
  report();
}

// Keeps the document point under (x, y) in place.
function setZoom(value, x = root.clientWidth / 2, y = 0) {
  value = clamp(value, STEPS[0], STEPS.at(-1));
  plugin.postMessage({type: 'stopScrolling'});
  const margin = scale => Math.max(0, (root.clientWidth - layout.width * scale) / 2);
  const left = (scrollX + x - margin(zoom)) / zoom;
  const top = (scrollY + y) / zoom;
  zoom = value;
  sizer.style.width = layout.width * zoom + 'px';
  sizer.style.height = layout.height * zoom + 'px';
  scrollTo(left * zoom + margin(zoom) - x, top * zoom - y);
  sendViewport();
}

function goTo(index, x, y) {
  const page = layout.pages[clamp(index, 0, layout.pages.length - 1)];
  scrollTo(x === undefined ? scrollX : (page.x + x) * zoom, (page.y + (y ?? 0)) * zoom);
}

// The outline names places in PDF coordinates: points from the bottom left.
function goToPoint(index, x = 0, y) {
  const page = layout.pages[clamp(index, 0, layout.pages.length - 1)];
  const scale = 96 / 72;
  const turns = orientation ?? 0;
  const height = turns % 2 ? page.width : page.height;
  const width = turns % 2 ? page.height : page.width;
  const [left, top] = [x * scale, y === undefined ? 0 : height - y * scale];
  const [toX, toY] = [[left, top], [height - top, left],
                      [width - left, height - top], [top, width - left]][turns];
  goTo(index, Math.max(0, toX), clamp(toY, 0, page.height));
}

function setLayout(data) {
  const first = !layout;
  const turned = !first && data.layoutOptions?.defaultPageOrientation !== orientation;
  const page = turned ? currentPage() : 0;
  orientation = data.layoutOptions?.defaultPageOrientation;
  layout = {width: data.width, height: data.height, pages: data.pageDimensions};
  if (!layout.pages.length) return;
  if (mode !== 'free') zoom = fitZoom();
  sizer.style.width = layout.width * zoom + 'px';
  sizer.style.height = layout.height * zoom + 'px';
  if (turned) goTo(page);
  sendViewport(data.layoutOptions);
  if (first) {
    const wanted = Number(new URLSearchParams(location.hash.slice(1)).get('page'));
    if (wanted > 1) goTo(wanted - 1);
    // Take the keyboard only when the PDF is the page itself.
    if (plugin.hasAttribute('full-frame')) plugin.focus();
  }
}

plugin.addEventListener('message', ({data}) => {
  switch (data.type) {
    case 'documentDimensions': setLayout(data); return;
    case 'setScrollPosition': scrollTo(data.x ?? scrollX, data.y ?? scrollY); return;
    case 'scrollBy': scrollBy(data.x, data.y); return;
    case 'goToPage': goTo(data.page); return;
    case 'navigateToDestination':
      if (data.zoom) { mode = 'free'; setZoom(data.zoom); }
      goTo(data.page, data.x, data.y);
      return;
    case 'formFocusChange': editing = data.focused !== 'none'; break;
  }
  viewer.postMessage(data);
});

viewer.onmessage = ({data}) => {
  switch (data.type) {
    case 'zoom':
      if (!layout) return;
      if (data.step === 0) { mode = 'auto'; setZoom(fitZoom()); return; }
      mode = 'free';
      setZoom(data.value ?? (data.step > 0
          ? STEPS.find(step => step > zoom + .001)
          : STEPS.findLast(step => step < zoom - .001)) ?? zoom);
      return;
    case 'fit':
      if (!layout) return;
      mode = mode === 'page' ? 'auto' : 'page';
      { const page = currentPage(); setZoom(fitZoom()); goTo(page); }
      return;
    case 'page': if (layout) goTo(data.index); return;
    case 'destination': if (layout) goToPoint(data.page, data.x, data.y); return;
  }
  plugin.postMessage(data);
};

addEventListener('scroll', () => {
  if (queued || !layout) return;
  queued = true;
  requestAnimationFrame(() => { queued = false; sendViewport(); });
});
addEventListener('resize', () => {
  if (layout) setZoom(mode === 'free' ? zoom : fitZoom());
});

let pinch = 1;
addEventListener('wheel', event => {
  if (!event.ctrlKey || !layout) return;
  event.preventDefault();
  if (pinch === 1) {
    requestAnimationFrame(() => {
      mode = 'free';
      setZoom(zoom * pinch, event.clientX, event.clientY);
      pinch = 1;
    });
  }
  pinch *= Math.exp(-clamp(event.deltaY, -50, 50) / 100);
}, {passive: false});

addEventListener('keydown', event => {
  if (!layout || editing || event.ctrlKey || event.metaKey || event.altKey) return;
  const screen = root.clientHeight * .9;
  const wide = root.scrollWidth > root.clientWidth;
  const actions = {
    ArrowUp: () => scrollBy(0, -40),
    ArrowDown: () => scrollBy(0, 40),
    ArrowLeft: () => wide ? scrollBy(-40, 0) : goTo(currentPage() - 1),
    ArrowRight: () => wide ? scrollBy(40, 0) : goTo(currentPage() + 1),
    PageUp: () => scrollBy(0, -screen),
    PageDown: () => scrollBy(0, screen),
    Home: () => scrollTo(scrollX, 0),
    End: () => scrollTo(scrollX, layout.height * zoom),
    ' ': () => scrollBy(0, event.shiftKey ? -screen : screen),
  };
  if (!Object.hasOwn(actions, event.key) || (event.shiftKey && event.key !== ' ')) return;
  event.preventDefault();
  actions[event.key]();
}, true);
addEventListener('keypress', event => {
  if (event.key === ' ' && !editing) event.preventDefault();
}, true);

parent.postMessage({type: 'connect'}, 'chrome-untrusted://pdf', [channel.port2]);
)FRAME"
