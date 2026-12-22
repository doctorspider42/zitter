# Copyright 2026 Zitter contributors. SPDX-License-Identifier: Apache-2.0
"""Puts the file preview into a header: the page, its style and its script."""

import pathlib
import sys

output, html, style, *scripts = map(pathlib.Path, sys.argv[1:])


def constant(name, text):
    if ')ZITTER"' in text or "</script" in text:
        raise SystemExit(f"{name} cannot be embedded")
    return f'inline constexpr char {name}[] = R"ZITTER({text})ZITTER";\n'


def read(path):
    return path.read_text(encoding="utf-8")


page = read(html).replace("</script>", "")
output.write_text(
    "#pragma once\n" + constant("kFilePreviewPage", page)
    + constant("kFilePreviewStyle", read(style))
    + constant("kFilePreviewScript", "\n;".join(map(read, scripts)) + "\nstart();\n"),
    encoding="utf-8", newline="\n")
