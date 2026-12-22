R"VIEWER(
.pages { display: flex; align-items: center; gap: 6px; margin-left: 6px; color: var(--muted); font-variant-numeric: tabular-nums; white-space: nowrap; }
#page { width: 40px; }
main { position: relative; display: flex; flex: 1; min-height: 0; }
#content { flex: 1; min-width: 0; }
iframe { display: block; width: 100%; height: 100%; border: 0; }
aside { display: flex; flex-direction: column; width: 196px; background: var(--base); border-right: 1px solid var(--line); }
.tabs { display: grid; grid-template-columns: 1fr 1fr; gap: 2px; padding: 8px 8px 0; }
.tabs button { padding: 0 6px; }
.tabs [aria-selected="true"] { background: var(--hover); color: var(--ink); }
#thumbs, #outline { flex: 1; min-height: 0; overflow: auto; padding: 12px; }
.thumb { display: block; width: 100%; height: auto; margin-bottom: 8px; padding: 8px; font-variant-numeric: tabular-nums; }
.thumb canvas { display: block; width: 100%; margin-bottom: 6px; border-radius: 4px; background: #fff; box-shadow: 0 0 0 1px var(--line); }
.thumb[aria-current="true"] { background: var(--hover); color: var(--ink); }
.thumb[aria-current="true"] canvas { box-shadow: 0 0 0 2px var(--ket); }
#outline { padding: 8px; }
#outline button { display: block; width: 100%; height: auto; padding: 6px 8px; text-align: left; overflow-wrap: anywhere; }
#outline div { padding-left: 12px; }
#password, #failed { position: absolute; inset: 0; margin: auto; width: 260px; height: fit-content; text-align: center; }
#password { display: grid; justify-items: center; gap: 12px; padding: 24px; border-radius: 20px; background: var(--raised); box-shadow: 0 0 0 1px var(--line), 0 18px 48px #0003; }
#password input { width: 100%; height: 34px; }
#password p { margin: 0; color: var(--danger); }
#password p:empty { display: none; }
#password .lock svg { width: 24px; height: 24px; color: var(--muted); }
.primary { width: 100%; height: 34px; border-radius: 999px; background: var(--ket); color: var(--on-ket); font-weight: 600; }
.primary:hover { background: var(--ket); color: var(--on-ket); filter: brightness(1.08); }
#failed { color: var(--muted); }
@media (max-width: 520px) {
  header { grid-template-columns: auto 1fr auto; }
  .group:nth-child(2) { justify-content: center; }
  #rotate, #fit, .text { display: none; }
  aside { position: absolute; inset: 0 auto 0 0; z-index: 1; }
}
@media (max-width: 340px) { .pages, #find { display: none; } }
@media (prefers-reduced-motion: reduce) { * { transition: none !important; } }
)VIEWER"
