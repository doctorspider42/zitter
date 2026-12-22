R"VIEWER(
:root {
  --void: #ebe8e1; --base: #f5f3ef; --raised: #fff; --hover: #e2ded6;
  --line: #dcd7cd; --strong: #8c8678; --ink: #16141c; --muted: #5a5566;
  --ket: #4b40d9; --on-ket: #fff; --focus: #16141c; --danger: #c2410c;
  font: 13px/18px system-ui, sans-serif;
  color: var(--ink);
  background: var(--void);
}
@media (prefers-color-scheme: dark) {
  :root {
    --void: #0c0b11; --base: #14121b; --raised: #1e1b28; --hover: #2a2638;
    --line: #2c2839; --strong: #736d89; --ink: #f3f1f8; --muted: #aaa5bb;
    --ket: #9a92ff; --on-ket: #0c0b11; --focus: #d7ff3f; --danger: #ff7a55;
  }
}
* { box-sizing: border-box; }
[hidden] { display: none !important; }
html, body { height: 100%; margin: 0; }
body { display: flex; flex-direction: column; user-select: none; }
header {
  position: relative;
  display: grid;
  grid-template-columns: 1fr auto 1fr;
  align-items: center;
  gap: 8px;
  height: 44px;
  padding: 0 8px;
  background: var(--base);
  border-bottom: 1px solid var(--line);
}
.group { display: flex; align-items: center; gap: 2px; min-width: 0; }
.end { justify-content: flex-end; }
button {
  display: grid;
  place-items: center;
  min-width: 30px;
  height: 30px;
  padding: 0;
  border: 0;
  border-radius: 8px;
  background: none;
  color: var(--muted);
  font: inherit;
  transition: background 120ms;
}
button:hover { background: var(--hover); color: var(--ink); }
button[aria-expanded="true"], button[aria-pressed="true"] { background: var(--hover); color: var(--ink); }
:focus-visible { outline: 2px solid var(--focus); outline-offset: 1px; }
svg { width: 18px; height: 18px; fill: none; stroke: currentColor; stroke-width: 1.7; stroke-linecap: round; stroke-linejoin: round; }
.text { width: 48px; font-variant-numeric: tabular-nums; }
input {
  height: 26px;
  border: 1px solid transparent;
  border-radius: 8px;
  background: var(--raised);
  box-shadow: 0 0 0 1px var(--line);
  color: var(--ink);
  font: inherit;
  text-align: center;
}
#progress {
  position: absolute; left: 0; bottom: -1px; height: 2px; width: 0;
  background: var(--ket); transition: width 220ms, opacity 220ms;
}
)VIEWER"
