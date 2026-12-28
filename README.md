<div align="center">

<img src="assets/icon/zitter-1024.png" alt="Zitter" width="112" height="112">

# Zitter Browser

**A browser for people who miss what browsing could feel like.**

Spaces. A sidebar that makes sense. Room for the web.

[![License: Apache 2.0](https://img.shields.io/badge/license-Apache_2.0-8B83FF?style=flat-square)](LICENSE)
[![Status: In development](https://img.shields.io/badge/status-in_development-E9B872?style=flat-square)](#project-status)
[![Engine: Chromium](https://img.shields.io/badge/engine-Chromium-8B83FF?style=flat-square)](chromium/revision.json)
[![UI: Rust + C++](https://img.shields.io/badge/UI-Rust_%2B_C%2B%2B-8B83FF?style=flat-square)](#under-the-hood)

[Why Zitter](#why-zitter) · [Features](#built-around-your-spaces) · [Build](#build--explore) · [Under the hood](#under-the-hood)

</div>

---

## Why Zitter

Zitter is deeply inspired by **[Arc](https://arc.net)** and **[Zen](https://zen-browser.app)**: the sidebar, the spaces, and the care that makes a browser feel personal.

Seeing Arc lose active development was heartbreaking. With its [shutdown announced for December 22, 2026](https://arc.net), that loss feels even more real. Zitter was born to fill that gap — to keep building on the ideas that made Arc worth caring about.

An independent, open-source browser built on Chromium, with its own interface and its own path forward.

## Built around your spaces

| | The idea |
| :--- | :--- |
| **Workspaces & profiles** | Separate contexts, colors and tabs. Assign distinct profiles to keep cookies and logins apart. |
| **Vertical tabs & pins** | Keep everyday sites close, organize them in nested folders, resize or hide the sidebar. |
| **Split View & Peek** | Work with two pages side by side or stacked. Preview a link without leaving your page. |
| **Command Center** | Find tabs, pins, spaces, history and actions from the keyboard. Customize shortcuts and search engines. |
| **Time Machine** | Save workspace layouts, recover closed tabs and restore snapshots. Sleep spaces until you need them. |
| **Bring your Arc along** | On macOS, import Arc spaces, favorites, nested pins and emoji. You don’t need to be signed in to Arc if its local files are still present and readable. Keep them until you’ve verified the import. Chrome, Edge and Brave imports are supported too. |
| **Private browsing** | Open a temporary session with Command+Shift+N (macOS) or Ctrl+Shift+N (Windows). Private windows share isolated site data and discard it when the last one closes; private tabs are excluded from history and restore. See [behavior and privacy](docs/private-browsing.md). |
| **Optional AI assistant** | A pinnable right panel with per-session models, explicit browser-data grants, tab mentions, browser actions and parallel web research. Supports native Codex CLI, Claude CLI, OpenAI API and local Ollama. See [setup and privacy](docs/ai-assistant.md). |
| **Built-in ad blocking** | EasyList and EasyPrivacy through Brave's adblock-rust, with no extension: blocked requests never leave the browser, a toolbar shield counts them and switches a site off, consent walls disappear without you consenting to anything, and the assistant writes rules for sites the lists miss, with a preview and your consent. See [design and licenses](docs/ad-blocking.md). |

Ctrl+T and Ctrl+K share the Command Center. When text is entered, the first result
always opens the typed address or searches in a new tab; existing tabs and pins
require an explicit arrow or mouse selection. Use `>` for commands. Matching
commands learn from your selections using frequency and a seven-day half-life,
so recent habits gradually replace older ones. Command IDs and workspace targets
are stored locally in `ZitterTools.json`; typed queries and page URLs are not
part of this command history.

A pinned tab's context menu can unpin it, edit its saved starting URL, or return
to that URL with **Back to Pinned URL**. Editing the saved URL keeps the current
page open. An active pin remains visible beneath a collapsed folder; its revealed
shortcut also remains available when you temporarily select an ordinary tab.
Domain routing menu items name the domain and destination workspace explicitly.

Light, dark and system themes. Workspace accents. Native preferences, history and downloads.

Shift-click a link to open **Peek**, then move it into a regular tab without reloading. In **Settings → Appearance**, you can disable this gesture or enable **Magic image previews**: hover over a direct image link (`.png`, `.jpg`, `.jpeg`, `.gif`, `.webp`, `.avif`, `.bmp`, `.ico` or `.svg`) for a small, passive preview. Image previews are off by default and may fetch the image before you click. Both settings apply across the app.

> **Spaces organize. Profiles isolate.** Spaces using the same profile share cookies and logins. Time Machine restores tab layouts and URLs, not page contents or unsaved forms.

## Project status

**Under active development.** Zitter is built and tested on **macOS (Apple Silicon)** and **Windows 10/11 (x64)**. On Windows Zitter ships with its own installer, Snap Layouts, a jump list, link handoff from other apps, a first-run wizard and native notifications. Linux has a bootstrap target but has not been validated.

Zitter is built on Chromium's Content API. macOS releases ship as a signed, notarized DMG; the Windows installer is not signed yet. Full Chrome feature and extension compatibility is not claimed.

## Build & explore

Zitter builds against the **pinned Chromium revision** in [`chromium/revision.json`](chromium/revision.json) on Chromium's Content API (`//zitter_content:zitter_content`), using a dedicated checkout in `.chromium/`. Building the browser requires Chromium's platform toolchain and a substantial checkout.

On macOS, with the pinned checkout in `.chromium/src`:

```sh
./build.sh --run
```

This stages the Content embedder into the checkout, builds `out/ZitterContentBundle`, packages `build/ZitterContentLab.app` and launches it with temporary profiles. `./build.sh` alone builds and packages without launching; see the [development reference](docs/development.md) for the other modes.

<details>
<summary><strong>Windows (x64)</strong></summary>

Needs Visual Studio 2026 Build Tools (C++ desktop + ATL/MFC), the Windows 11 SDK 10.0.28000 and about 150 GB free. If Build Tools are installed under `Program Files (x86)`, set `vs2026_install` to the Build Tools installation directory before running GN. See the [Windows setup guide](docs/windows-port.md#phase-0-environment) for the PowerShell command and Chromium checkout setup.

```powershell
$env:DEPOT_TOOLS_WIN_TOOLCHAIN = '0'
python tools/stage_content_embedder.py .chromium/src
cd .chromium/src
mkdir out/ZitterWinContent; copy ../../chromium/windows-release.args.gn out/ZitterWinContent/args.gn
gn gen out/ZitterWinContent --root-target=//zitter_content:zitter_content
autoninja -C out/ZitterWinContent zitter_content
cd ../..
python tools/package_win.py --out .chromium/src/out/ZitterWinContent --setup .chromium/src/out/ZitterWinContent/zitter_setup.exe --destination build/release
```

This produces a portable package and `Zitter-<version>-win-x64-setup.exe`, which installs per user or for all users and supports `--quiet`.

</details>

<details>
<summary><strong>Developing with Claude Code</strong></summary>

The [`zitter-dev`](tools/claude-plugins/zitter-dev/README.md) mod adds Content build and run commands (`/dev`, `/dev-run`, `/dev-test`), a live build panel and guards for this repository's build rules to Claude Code sessions in a Zitter checkout, on macOS and Windows. At the prompt of a Claude Code terminal session:

```
/plugin install zitter-dev --marketplace doctorspider42/zitter
```

</details>

<details>
<summary><strong>Developing with Codex</strong></summary>

[Zitter Dev for Codex](tools/codex-plugins/zitter-dev/README.md) adds a live build panel, a local job queue and shell guards for Content development.

```sh
codex plugin marketplace add .
codex plugin add zitter-dev@zitter-tools
```

</details>

<details>
<summary><strong>Explore the core without building Chromium</strong></summary>

The workspace model and controller build independently with CMake and a C++20 compiler. This runs their contract tests; it does not build the browser.

```sh
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --config Debug
ctest --test-dir build/core -C Debug --output-on-failure
python3 tools/check_boundaries.py
```

</details>

## Under the hood

**Chromium's Content API** handles the web. **Rust** owns Zitter's UI models, layout and interaction logic. **C++ and Views adapters** connect them to browser services, native windows, input and accessibility. Chromium's compositor draws the UI.

The [product/browser boundary](docs/product-browser-boundary.md) describes the
standalone workspace, command-ranking and pin-tree logic, shared UI data models,
and the responsibilities retained by the Chromium adapters.

## Contributing

Bug reports and focused pull requests are welcome. Include your platform, build revision and reproduction steps. For UI changes, add screenshots; for performance claims, include the measurement method.

[Report an issue](https://github.com/doctorspider42/zitter/issues) · [Open a pull request](https://github.com/doctorspider42/zitter/pulls)

## License & credits

Original Zitter code is licensed under **[Apache 2.0](LICENSE)**. Third-party code keeps its own licenses; see [NOTICE](NOTICE).

With gratitude to Arc and Zen for the inspiration, and to Chromium and the open-source projects underneath.
