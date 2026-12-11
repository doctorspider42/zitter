"""Wrap the built-in assistant's reader for chrome.scripting.executeScript."""
from pathlib import Path
import sys

source, output = map(Path, sys.argv[1:])
reader = source.read_text(encoding="utf-8").strip()
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text("""function pageAction(ZITTER_ARGS) {
  const result = """ + reader + """;
  if (ZITTER_ARGS.tool === "click" && result.point) {
    globalThis.__zitterAssistant.map.get(ZITTER_ARGS.element).click();
    return {ok: true};
  }
  return result;
}
""", encoding="utf-8")
