---
name: zitter-windows
description: Rules for working on Zitter on Windows - building the Content embedder, deleting large trees, launching helpers off the working desktop, UI checks with the mouse, UAC and writing files with Polish text. Use whenever a task runs on the Windows build PC or touches the Windows port, Windows builds (out/ZitterWinContent, autoninja, depot_tools, Visual Studio), PowerShell, junctions or Windows UI checks, even if Windows is only implied ("na windowsie", "na pececie", "na kompie z windowsem").
---

# Zitter on Windows

The port's decisions, build steps and status live in `docs/windows-port.md`.

## Build

- Env: `DEPOT_TOOLS_WIN_TOOLCHAIN=0`, `vs2026_install` when VS 2026 sits under
  Program Files (x86), depot_tools on `PATH`. Build with `autoninja`.
- Build dir: `out/ZitterWinContent` (`chromium/windows-release.args.gn`, root target
  `//zitter_content:zitter_content`).

## Deleting large trees

- Use `cmd /c rmdir /s /q <dir>`, which removes junctions without entering them.
- Never use `robocopy /MIR`: it follows junctions, and a junction to `.chromium`
  in an old worktree once made it wipe the Chromium checkout.
- Before deleting a worktree or anything outside `out/`, list its reparse points
  (`Get-ChildItem -Recurse -Attributes ReparsePoint`).
- Bash `rm -rf` takes hours on Chromium output directories.

## Programs and the working desktop

- Keep agent-started programs off the working desktop by default. Run CLI tools
  in the current terminal; start separate console helpers with
  `Start-Process -WindowStyle Hidden` or `subprocess.CREATE_NO_WINDOW`.
- Use the tool's background mode for GUI work, or run a standalone GUI command with
  `python tools/windows_test_desktop.py -- <executable> <arguments...>`.
- Use the working desktop only when the user asks to watch or interact, or agrees
  to an interactive step.
- `verify-ui` on Windows uses `scripts/ui_win.py` (`--scale`, `--theme`) for its
  fallbacks. Synthetic clicks move the user's real mouse: ask before taking over
  the screen.

## Never do yourself

- Click UAC prompts or install anything elevated: the user does.
- Write files with PowerShell `Set-Content`: it mangles Polish text. Use Python or
  the Write tool.
