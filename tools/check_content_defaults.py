#!/usr/bin/env python3
"""Check that docs/content-defaults.md classifies every network context field."""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
STRUCTS = ("NetworkContextFilePaths", "NetworkContextParams")
STATES = {"Set", "Default", "Open"}


def fields(mojom, struct):
    body = re.search(rf"^struct {struct} \{{\n(.*?)^\}};", mojom, re.M | re.S)
    if not body:
        raise ValueError(f"{struct} is missing from network_context.mojom")
    text = re.sub(r"//[^\n]*", "", body[1])
    # Drop attributes and nested enums, then read "type name [= default];".
    text = re.sub(r"\[[^\]]*\]|enum \w+ \{.*?\};", "", text, flags=re.S)
    found = set()
    for statement in text.split(";"):
        match = re.search(r"\s(\w+)\s*$", statement.split("=")[0])
        if match:
            found.add(match[1])
    return found


def classified(table, struct):
    section = re.search(rf"^## {struct}\n(.*?)(?=^## |\Z)", table, re.M | re.S)
    rows = re.findall(r"^\| `(\w+)` \| (\w+) \|", section[1] if section else "", re.M)
    names = [name for name, _ in rows]
    if len(names) != len(set(names)) or {state for _, state in rows} - STATES:
        raise ValueError(f"Duplicate field or unknown state under {struct}")
    return set(names)


def problems(mojom, table):
    result = []
    for struct in STRUCTS:
        actual, known = fields(mojom, struct), classified(table, struct)
        result += [f"{struct}.{name}: not classified" for name in sorted(actual - known)]
        result += [f"{struct}.{name}: no longer exists" for name in sorted(known - actual)]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", nargs="?", type=Path, default=ROOT / ".chromium/src")
    checkout = parser.parse_args().checkout
    found = problems(
        (checkout / "services/network/public/mojom/network_context.mojom").read_text("utf-8"),
        (ROOT / "docs/content-defaults.md").read_text("utf-8"))
    print("\n".join(found) or "Every network context field is classified")
    return 1 if found else 0


if __name__ == "__main__":
    raise SystemExit(main())
