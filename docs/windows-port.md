# Windows port

Plan and status of the Windows (x64) version of Zitter. About 95% of the code is
shared with macOS. The new work, roughly 2–3k lines, is in the text layer, the
Windows entry point, the native frame and packaging.

Windows builds only the Content embedder (`//zitter_content:zitter_content`) in
`out/ZitterWinContent`; see [Content on Windows](#content-on-windows) for the
current build, package and check steps. The Chrome-based Windows build
(`//zitter:zitter`, the overlay installer, the `zitter_prototype` browser tests
and the `out/ZitterWin`, `out/ZitterWinDev`, `out/ZitterWinRelease` and
`out/ZitterWinOfficial` directories) was removed from the repository. Phases 0–6
below record how that port was done; their notes describe the removed build.

## Decisions

- **x64 only** for now. ARM64 comes later.
- **Windows 10 is the minimum.** Mica and Snap Layouts are used only on Windows 11.
- **Workspace switching is Alt+1/2/3**, because Ctrl+Alt is AltGr on the Polish
  layout. Ctrl+Alt+←/→ goes to the previous/next workspace (⌥⌘←/→ on macOS) and
  wraps around after the last one.
- **No cookie import from Chrome.** App-Bound Encryption blocks it, so the import
  covers bookmarks, history, open tabs and passwords from a Chrome-exported CSV.
  Users sign in to sites again.
- **The design comes first.** Every screen that differs from macOS is in the
  [Windows design canvas](https://claude.ai/artifact/V1fAXXfmYYMv3QMbAURWjJ):
  - the title bar with caption buttons on the right and the |z⟩ Zitter menu;
  - Command Center shortcuts and the macOS → Windows copy table;
  - tool windows and the taskbar jump list;
  - the installer and the first-run wizard.

## Phase 0: environment

The checkout lives in the ignored `.chromium/` directory, the same place
`build.sh` uses on macOS, at the revision in
[chromium/revision.json](../chromium/revision.json).

Prerequisites:

- Visual Studio 2026 (18.x; Build Tools are enough) with **Desktop development
  with C++** and **C++ ATL and MFC**. VS 2022 is too old for this revision.
- Windows 11 SDK **10.0.28000.2270**, plus SDK Debugging Tools 10.0.26100.3323 or
  newer.
- About 150 GB free for the checkout and one build directory.

Steps:

```powershell
$env:DEPOT_TOOLS_WIN_TOOLCHAIN = '0'
# Only when VS 2026 sits under Program Files (x86), where Chromium doesn't look.
$env:vs2026_install = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools'
$env:PATH = "F:\Projects\zitter\.chromium\depot_tools;$env:PATH"
# Chromium needs LF checkouts; override autocrlf only for this shell.
$env:GIT_CONFIG_COUNT = '1'; $env:GIT_CONFIG_KEY_0 = 'core.autocrlf'; $env:GIT_CONFIG_VALUE_0 = 'false'
cd F:\Projects\zitter\.chromium
git clone https://chromium.googlesource.com/chromium/tools/depot_tools.git
# .gclient: solution "src" at https://chromium.googlesource.com/chromium/src.git, target_os = ["win"]
gclient sync --no-history --nohooks -D --revision src@<revision from revision.json>
gclient runhooks
```

Then:

1. Optionally build and run a plain `chrome.exe`. This separates toolchain
   problems from Zitter problems.
2. Build Zitter as described in [Content on Windows](#content-on-windows).

If ninja stops on a MIDL output mismatch (the local `midl.exe` writes different
`.tlb` bytes than Chromium's checked-in ones), run the `copy /y` command it prints
to rebaseline `third_party/win_build_output/midl` in the checkout, then resume.

**Done when** vanilla Chromium runs and the Content build links `zitter.exe`.

## Phase 1: the non-Mac build (shared with Linux)

- Replace CoreText with a shared text layer on `gfx::RenderText`, HarfBuzz and
  Skia:
  - `EditorTextLayout`: graphemes, words, carets, `HitTest`, `Spans` and `Draw`;
  - `ShapeSidebarParagraph`;
  - `PaintEditorSceneFallback`.

  `Draw(CGContextRef)` becomes a neutral `Draw(gfx::Canvas*)`.
- Move `editor_text_layout_test.mm` to a cross-platform test.
- Choose the font: the system font on macOS; Segoe UI Variable or the fonts in
  `assets/fonts` on Windows.
- `BUILD.gn`: build the `zitter` target for `is_win` too. Then compile and link
  `:shell` and fix whatever breaks, since this path has never been built.

**Done when** the Rust tests (`sidebar_scene`), `network_policy_tests` and the new
text tests pass on Windows.

## Phase 2: first launch of `zitter.exe`

- Entry point in [main.cc](../chromium/app/main.cc): `wWinMain`, sandbox info,
  plus the `install_static` and `chrome_elf` pieces that `//chrome/browser`
  requires on Windows.
  - Start with a single-exe spike, as in content_shell.
  - If that fails, split into `zitter.exe` and `zitter.dll`, as Chrome does.

  **This is the biggest risk of the port.**
- Store data (profiles, cache) in `%LOCALAPPDATA%\Zitter`.
- `Runtime`: generalize the macOS-only shutdown logic (`ConfirmDownloadShutdown`),
  because closing the last window exits the app on Windows. Moved to phase 3: it
  needs a dialog in Zitter's design; until then closing cancels downloads.
- `i18n.cc`: keep the language choice outside `CFPreferences`. Elsewhere it is
  Chromium's own `intl.app_locale` in Local State, which also switches the
  Chromium-owned UI on the next start, as in Chrome on Windows and Linux.
- `network_policy.cc`: check the Safe Browsing key file's permissions through
  ACLs instead of POSIX modes.
- Use the plain Views frame for now.

Notes from the first launch:

- `zitter.exe` is one executable for every process, as content_shell; only
  `chrome_elf.dll` stays separate. On Windows the crash reporter client lives in
  `chrome_elf`, so the `zitter` target compiles it only on POSIX.
- The pinned sidebar, palette and panels are separate translucent windows
  (the floating sidebar lives in the main window since 0.27). PrintWindow
  leaves them blank, so screenshots copy the screen with the window in front.
- The window has no app icon yet (`.ico` from `assets/icon`, phase 3 or 6).

**Done when** the window works, pages load, and profiles and workspaces survive a
restart with the session restored.

## Phase 3: native Windows look

- `workspace_frame_win.cc`: a custom title bar without the system frame.
  - Caption buttons are 46×38; the close button hovers red `#C42B1C`.
  - Hit tests return `HTCAPTION`, and `HTMAXBUTTON` for Snap Layouts on Windows 11.
  - Dark mode and Mica come from `DwmSetWindowAttribute`.
- Lay out the header as designed: caption buttons on the right, and the |z⟩ menu
  replacing the macOS menu bar.
- Keyboard:
  - Alt+1/2/3 and Ctrl+Alt+←/→ for workspaces;
  - panels without a `workspace_keyboard_mac` counterpart: Alt, F6, Ctrl+Tab and
    Alt+F4;
  - emoji through Win+. (`ui::ShowEmojiPanel`).
- HiDPI at 125% and 150%, and sharpness of the Rust scene.
- Finish with the `verify-ui` skill.

Notes:

- The client area covers the titlebar (`workspace_frame_win.cc`, as Chrome's
  frame does). Caption buttons are Views buttons that answer HTCLIENT: with the
  system frame, HTMINBUTTON/HTMAXBUTTON/HTCLOSE make Windows draw its classic
  buttons. Snap Layouts on Windows 11 needs HTMAXBUTTON, so there the frame
  host answers it over the maximize button and handles the non-client hover,
  press and click itself, which keeps DefWindowProc from drawing the classic
  button. `--zitter-force-snap-layouts` takes that path on Windows 10 (no
  flyout there): hover, press, maximize and restore checked; the flyout itself
  is not, for want of a Windows 11 machine.
- The |z⟩ menu follows the design: 16 px line icons per row, shortcuts in mono
  `ink-muted` (drawn as the row's minor icon, since Views draws minor text in
  the row's font; the accessible name keeps the chord), each space's dot in its
  color, and „O Zitter” with Zitter's and Chromium's versions.
- Scene dialogs (remove a space, quit while downloading, About) are bubbles
  without an anchor; macOS shows them as sheets, Windows put them at the
  screen's corner. They now center over the window.
- verify-ui: `ui.py launch --theme light` (Papier) and `--scale 1.25`/`1.5`.
  Checked: Noc and Papier with the menu open, 125% and 150% (Rust text and the
  1 px caption glyphs stay sharp), the inactive window's faint glyphs.
- Design fonts (Instrument Serif, Schibsted Grotesk, JetBrains Mono in
  `assets/fonts`) are registered from the bundle on macOS. On Windows GN copies
  them to `Fonts\` beside `zitter.exe`, which sideloads them into the browser
  process's DirectWrite collection before gfx creates it (Chromium's web-test
  hook); the overlay installer patches `ui/gfx/win/direct_write.cc` so variable
  fonts bring every named weight. Web pages don't see them. Text that asks for
  the default UI font stays Segoe UI, as it stays SF on macOS.
- The icon sits in chrome.dll's `IDR_MAINFRAME` slot, patched by the overlay
  installer: every icon must be in that one `.rc`, since icon image IDs collide
  across `.res` files.
## Phase 4: import and security

- `arc_importer.cc` paths:
  - Chrome: `%LOCALAPPDATA%\Google\Chrome\User Data`;
  - Arc for Windows: its MSIX package;
  - optionally Edge.
- Import bookmarks, history, tabs and CSV passwords. There is no cookie import
  (see Decisions).
- Zitter's own OSCrypt uses DPAPI, the default, with no patch.
- Check the sandbox (`chrome://sandbox`) and repeat the network audit
  (`audit_background_network.mjs`).

Notes:

- Arc for Windows is the MSIX package `TheBrowserCompany.Arc_*`; its
  `LocalCache\Local\Arc` holds `StorableSidebar.json` and `User Data` as on
  macOS. Its sidebar also holds Little Arc windows (`littleBrowser` containers)
  whose spaces have no pinned tabs; the importer skips them on both systems.
  `arc_importer_unittests` covers the format; its disabled tests read this
  computer's Arc, Chrome, Edge and Brave and print only counts.
- Chrome, Edge and Brave: `%LOCALAPPDATA%\<vendor>\<browser>\User Data`.
- The cookie option is hidden on Windows (App-Bound Encryption).
- Passwords come over as a CSV export: Saved sign-ins has Import passwords
  from CSV, which runs Chromium's `PasswordImporter` (as its
  `StartupPasswordsImporter`) into the profile's store
  (`password_csv_import.cc`). Checked with a two-entry Chrome-format file.
- Sandbox: renderers and the storage service run Untrusted, the GPU process Low,
  nothing with `--no-sandbox`. The network service runs at Medium, as in
  Chromium: `kNetworkServiceSandbox` is off upstream (Chrome turns it on by
  field trial). Turning it on is a decision for later.
- Network audit (four scenarios, 60 s): only `update.googleapis.com`
  (component updates), as on macOS. It found two Windows-only issues, fixed:
  - Chromium installed the extensions other apps register for Google Chrome
    (`Software\Google\Chrome\Extensions`, here Google Docs Offline from
    `clients2.google.com`). A guarded overlay patch skips that provider when
    `zitter.exe` passes `--zitter-ignore-chrome-registry-extensions`.
  - Chromium's own quit (DevTools `Browser.close`, the session ending) closed
    all browsers but not Zitter, whose keep-alive outlived them; Runtime now
    closes its window then. `WM_ENDSESSION` saves the session as Chrome does.
## Phase 5: tests and tools

The browser test suite (`zitter_prototype`) and `run_metal_sidebar.py` described
here belonged to the removed Chrome-based build. The Content build has no browser
UI suite; its checks are the `tools/verify_content_*.py` scripts.

- Run `zitter_prototype` on Windows. The macOS native keyboard tests (12 `IS_MAC`
  blocks in `profile_workspace_browsertest.cc`) get Windows counterparts.
- Replace `tools/ui_capture.swift` with a window capture through
  Windows.Graphics.Capture or `PrintWindow`, and add a Windows variant of the
  `verify-ui` skill.
- Add Windows sections to `CLAUDE.md` and the README.

Notes:

- `zitter_prototype` builds and runs on Windows (271 tests). The first full run
  failed 41, all for test-environment reasons, now fixed: the upload, media and
  preconnect fixtures turn the network sandbox off too; a mock TSF bridge keeps
  TSF from committing the compositions the editor tests inject (keys still type
  through `WM_CHAR`); primary-modifier chords send Ctrl; the Arc package path's
  parents exist before test data is copied; the profile tests run at
  200%, since a high-DPI desktop is small in DIPs (300% of 4K is 1280 × 720;
  at a forced 100% the harness renders extension `setIcon` images empty, while
  the app at 100% swaps them, checked by hand); cookie
  import and Return in the permission prompt follow Windows. Four tests that
  compare with macOS overlay scrollers or sidebar key focus run on macOS only:
  Windows scrollers are classic and take layout space, and its sidebar never
  takes key focus.
  The full suite then passes: 226 of 226, none flaky (four disabled).
- Browser tests run with `fieldtrial_testing_config`, which turns the network
  sandbox on, and its AppContainer can't read an `out\` directory no installer
  granted access to (`lpacChromeInstallFiles`); they turn the sandbox off on
  Windows. (The app itself had it off: Zitter passes
  `--disable-field-trial-config`. Phase 6 turns it on.)
- Windows-only fixes the tests found: shortcuts saved with Ctrl+H (History) were
  rejected on load, since H, M and Q were reserved as on macOS; `near` is a macro
  in the Windows SDK.
- Real input finds what injected events don't. Driving the window with real
  mouse and keyboard events showed that Windows ate every click on the sidebar
  and the undo toast: Views answers `WM_MOUSEACTIVATE` with
  `MA_NOACTIVATEANDEAT` for a non-activatable window that has a non-client
  view. Those panels now get a host that answers `MA_NOACTIVATE`
  (`ConfigureNonActivatingPanel`). Checked with real input since: tab and
  space context menus, New tab, Ctrl+T with typing and Enter, Alt+1/2, Ctrl+W,
  Ctrl+J, Ctrl+H, Ctrl+Shift+H and Ctrl+,.
- `ui_capture.swift` measures UI Lab frame timing, which is macOS-only (Metal); it
  has no Windows counterpart. `verify-ui` has: `ui_win.py` (launch, windows, click,
  shot) and `build_app_win.ps1`; `run_metal_sidebar.py` starts `zitter.exe`.
- The macOS-only Python tests (shebang stubs) skip elsewhere; the launcher writes
  its UTF-8 fixtures explicitly, so all 79 pass on Windows.
- The Windows sections in `CLAUDE.md` and the README wait for the rewrite of
  those files that is in progress.
## Phase 6: packaging and distribution

- `tools/package_win.py`:
  - first a portable ZIP: exe, `.pak` files, `locales`, `icudtl.dat`, V8
    snapshots, and the ANGLE and SwiftShader DLLs;
  - then the installer from the design.
- The installer:
  - detects an existing installation and offers update or removal;
  - lets the user choose per-user (`%LOCALAPPDATA%\Programs\Zitter`) or machine
    (`C:\Program Files\Zitter`).
- Icon (`.ico`), version resource (`.rc`), manifest (per-monitor DPI v2) and an
  AppUserModelID for the taskbar and jump list.
- Authenticode signing (or Azure Trusted Signing) to limit SmartScreen warnings.
- Registration as the default browser (ProgId, Capabilities).
- License audit of the Windows binaries (`audit_licenses.py`).
- Optimized x64 build with ThinLTO and PGO (`win64.pgo`).
  - Installed Windows copies support automatic updates starting with 0.3.0;
    see [windows-updates.md](windows-updates.md).

Notes:

- `tools/package_win.py` packs GN's runtime_deps of
  `//zitter_content:zitter_content` (`OUT/zitter_content.runtime_deps`, without
  symbols, generated sources and test data) into
  `build/Zitter-<version>-win-x64-portable.zip`, and with `--setup` appends the
  same files to `zitter_setup.exe` as `Zitter-<version>-win-x64-setup.exe`. The
  version is `chromium/app/zitter_version.h`; `zitter.exe` carries it and the
  AppUserModelID `Zitter.Browser`.
- `zitter_setup.exe` (`chromium/installer/`) is the design's installer: a
  Direct2D window in Noc with the design fonts embedded, no Chromium code. It
  installs just for the user or for everyone (relaunching itself elevated),
  updates or removes what it finds, and on removal can delete browsing data.
  It writes the files, `zitter_setup.exe` as the uninstaller (without the
  payload), Start menu and desktop shortcuts with the AppUserModelID, Apps &
  features, and the browser registration Default apps lists (`ZitterHTML`,
  `StartMenuInternet\Zitter`, `RegisteredApplications`; http, https and web
  files). It grants the install folder to the two install-files capabilities,
  as Chrome's installer does, and `NetworkServiceSandbox` is now on: installed,
  the network service runs in its AppContainer.
- Checked end to end for one user on Windows 10: install, update over it,
  pages loading with the sandboxed network service, removal from Apps &
  features leaving nothing behind. For everyone, with UAC: install to Program
  Files (HKLM entry, all-users Start menu shortcut, browser registration, the
  install-files capabilities on the folder), Zitter started from there as the
  user with its network service in the AppContainer, and a quiet removal
  through `QuietUninstallString` leaving nothing. The elevated copy starts a
  moment after UAC (Windows checks the unsigned file first), so scripts should
  wait for it rather than for the first process.
- The notes below on `out/ZitterWinRelease` and `out/ZitterWinOfficial` measured
  the removed Chrome-based build. The Content build packages from
  `out/ZitterWinContent`. Published builds use `chromium/windows-official.args.gn`
  there (ThinLTO and PGO); `chromium/windows-release.args.gn` links faster and is
  for local work only.
- A component build's installer needs its DLLs beside it; the standalone one
  comes from the static release build in `out/ZitterWinRelease`
  (`chromium/windows-release.args.gn`, about 8 hours from scratch on this
  machine). Its package is 191 MB (ZIP and installer alike) against 430 MB from
  the component build: `zitter.exe` is 325 MB uncompressed, and the packager
  leaves out what Chrome's installer leaves out too (Vulkan validation layer,
  mock driver, symbol readers, pseudolocales).
- `--quiet` with `--install-now` or `--uninstall` runs without questions or a
  launch afterwards and reports through the exit code (1 when Zitter is running
  or the work failed); Apps & features gets it as `QuietUninstallString`.
- Checked with the release installer: a fresh install from a folder holding only
  the setup, an update over it, a quiet update, a quiet removal refused while
  Zitter runs, and a quiet removal that leaves no folder, Apps & features entry,
  shortcut or browser registration.
- `tools/audit_licenses.py` also reads the Windows package (its folder or ZIP):
  binaries match their link rules by content, and their imports, delay-loaded
  ones included, come from the PE headers. The release package
  ([summary](licenses/windows-audit-2026-10-31.json),
  [manifest](licenses/windows-manifest.json.gz),
  [license texts](licenses/windows-THIRD_PARTY_LICENSES.txt.gz)) has 344
  components, 253 with direct link evidence; 7 of 8 binaries match a link rule,
  and the eighth, `d3dcompiler_47.dll`, is the Windows SDK's redistributable.
  The copyleft and restricted set is the macOS one (FFmpeg LGPL, hunspell,
  Symphonia MPL, UnRAR, WebKit LGPL) without libusb, plus three Windows-only
  entries: DirectX Shader Compiler (`dxcompiler.dll`; its GPL-2.0 file carries
  the autoconf exception), ISimpleDOM (MPL-1.1, accessibility interfaces) and
  WTL (MS-PL, headers with no link evidence). `zitter.exe` imports no MSVC
  runtime DLL: the static build carries the CRT. `package_win.py
  --third-party-licenses` ships the collection beside `zitter.exe`. The current
  commands are under [Content on Windows](#content-on-windows).
- `chromium/windows-official.args.gn` (`out/ZitterWinOfficial`) is the release
  build with `is_official_build`, which brings ThinLTO, and PGO from Chromium's
  win64 profile (gclient `checkout_pgo_profiles`): about 7 hours from scratch
  here, the LTO link last. `zitter.exe` is 296 MB against 325 MB without them,
  and the package 188 MB (189 MB installer). Checked: quiet install from the
  installer alone, the network service in its AppContainer, a page loading,
  the first-run wizard, quiet removal leaving nothing. It was the Chrome-based
  build that shipped; it was removed with that build.
- Not done: Authenticode signing (no certificate yet).
- The installer draws its own controls, so it describes them to UI Automation
  itself (`setup_accessibility.cc`): headings and sentences as text, the two
  placements as radio buttons, the switches with the Toggle pattern, buttons
  with Invoke, progress as a progress bar, each with a name, help text and an
  automation id, in reading order. Focus, toggles, selection and page changes
  raise events. The providers use COM threading, so UIA calls them on the
  window's thread. Checked with a UIA client on the install and remove pages:
  every control is listed with its state, and Toggle, Select, SetFocus and
  Invoke work. Keyboard: Tab, Enter, Space, Esc.
## Remote builds on the LAN

Compiles can run on other PCs through Siso and a self-hosted NativeLink
cluster. See [remote-builds.md](remote-builds.md).

## Zitter Dev for side-by-side testing

The Zitter Dev channel (`zitter_dev_build`, `out/ZitterWinDev`, the
`zitter-dev-install` skill) depended on the removed Chrome-based build. The
Content build has no Dev channel yet. To test a local build beside an installed
copy, run `out/ZitterWinContent/zitter.exe` with a disposable
`--zitter-content-workspace-root`.

## Windows integration

- Links from other apps: a second `zitter.exe` sends HTTP and HTTPS URLs to a
  workspace window for the same executable and data directory. The sender uses
  the directory resolved by `chrome_elf`, which is also how Chromium chooses
  the profile and singleton. Stable builds without an explicit profile or
  policy use `%LOCALAPPDATA%\Chromium\User Data`. The workspace applies domain
  rules and otherwise opens the link in the active space. If there is no
  matching workspace window, Chromium's startup and singleton handle the
  launch.
- Jump list (`jump_list_win.cc`): the spaces, then New tab and Command
  Center. Each entry runs `zitter.exe --zitter-command=…`; a running Zitter
  takes it through `WM_COPYDATA` before the second process starts Chromium,
  and a fresh start runs it once the window is ready. Windows refuses custom
  categories while „Show recently opened items in Jump Lists” is off
  (`Start_TrackDocs`), so the spaces then join the tasks above a separator.
- First run (`ShowWelcome`): welcome, default browser, then import or a new
  first space. The default-browser button opens Zitter's Default apps page for
  either a per-user or machine installation, with instructions for Windows 10
  and 11. Returning to the wizard checks both HTTP and HTTPS associations.
  Each browser card has a chevron for bookmark and history options and an
  import action in its header. The action imports bookmarks while collapsed
  and applies the selected options while expanded. The wizard sizes the list
  to show the detected browsers when screen space allows. A scrollbar appears
  if the list overflows. Passwords can
  be imported separately from a CSV file into the current profile.
  Completed sources are checked off, and a failed source can be retried in
  place. Continue closes the wizard after a successful browser import.
  Continuing without a browser import opens the first-space name and color step.
- The installer offers “Launch Zitter after installation”, enabled by default
  for interactive installs and updates. `--no-launch` disables it. Quiet setup
  launches Zitter after a successful browser-initiated update. For an all-users
  update, the original user session waits for elevated setup to finish, then
  starts the browser.
- Website notifications use Zitter's site permission prompt. Once allowed,
  `new Notification(…)` and `registration.showNotification(…)` show an in-app
  banner and add an entry for the profile in the tab sidebar's Notifications
  panel. As **Settings → Appearance → Windows notifications** says, Zitter
  also mirrors each one as a Windows toast (`system_toasts_win.cc`):
  - **Only in Zitter**: no toasts.
  - **When Zitter is in the background** (the default): a toast when the
    in-app banner could go unseen, that is when another app has the focus,
    the window is minimized or hidden, or the window shows another profile.
  - **Always**: a toast for every notification.

  The in-app center stays the source of truth: a click, an action button or
  a dismissal on either side closes both. Toasts reach the running process
  through their Activated event (no COM activator), so Zitter removes its
  toasts when it quits. Windows shows toasts from an unpackaged app only
  when its AppUserModelID has a Start menu shortcut or an
  `HKCU\Software\Classes\AppUserModelId` entry; without the installer's
  shortcut Zitter writes that entry itself. When Windows turns Zitter's
  toasts off, Zitter says so once per session with a button to the Windows
  settings. Sites have no push service yet (`GetPushMessagingService` returns
  null), so a site notifies only while one of its pages is open.
- The in-app notifications follow the "Zitter — Notifications" design canvas
  (https://claude.ai/artifact/PHBkkWqLLkWfhA2v1Soyqw): the bell shows the
  unread count; the panel is a card above the footer with rows grouped into
  "Now" and "Earlier" (a site tile, host and time, title, two lines of text,
  the site's actions, ✓ and × on hover); a new notification shows as a banner
  at the top right of the page with ✓, × and an 8-second countdown that hover
  pauses. Opening a notification or ✓ marks it read; × removes it.
- The notification test bench is `tools/notification_lab.py`:
  - `serve` hosts `testdata/notification_probe.html` on
    `http://127.0.0.1:8765/`: page and service worker notifications, delayed
    sends (to switch away first), bursts, tags, action buttons, a push check
    and an event log;
  - `doctor` reads what Windows does with Zitter's toasts (the account switch,
    the AppUserModelID registration, Zitter's switch in Windows settings);
  - `toast` shows a toast under Zitter's AppUserModelID without Zitter, to
    tell a Zitter bug from a Windows setting. `--dev` picks the Dev build's ID.
- Passwords open Chrome's password manager (`chrome://password-manager`) as a
  tab of the active space, as History opens `chrome://history`. The |z⟩ menu
  has „Importuj z przeglądarki…” instead of the passwords entry.
- Main's Time Machine timeline and fingerprint protection build and pass their
  tests on Windows. Windows needed three changes:
  - `tools/fingerprint_protection_patch.py` reads its targets as bytes and
    closes its temporary file before replacing (text mode turned CRLF into LF;
    Windows can't replace through an open handle).
  - Its browser test disables the network sandbox, as the other fixtures do.
  - The test enables pixel output: Windows browser tests otherwise read blank
    canvases, so noise had nothing to change.
- Find in page and printing (all systems; design: [Find & Print](https://claude.ai/artifact/TcySm8V2L3jZaWZzjXaivj)):
  - Ctrl+F opens a bar over the page's top right. It drives Chromium's
    `FindTabHelper`; the counter, Enter / Shift+Enter, match case and Esc are
    Zitter's.
  - Ctrl+P opens Zitter's print sheet:
    - The page goes to PDF in the renderer (`PrintToPdf`).
    - The sandboxed printing service rasterizes the preview (PDF to PWG raster).
    - Printers get the PDF through Chrome's print job queue (`PrintForPrintPreview`).
    - Save as PDF writes it after a save dialog.
    - Ctrl+Shift+P opens the system dialog.
  - Chrome's own Print Preview needs a Chrome browser window, so Zitter starts
    with `--disable-print-preview`. A page's `window.print()` reaches
    `ZitterPrintManager` (a `PrintViewManager`), which ends the page's call and
    opens the sheet for the page on screen.
  - Match highlights take the design's colors: the current one on `zing`, the
    others on light violet. The overlay patches Blink's `layout_theme.cc` for
    this. The scrollbar's match ticks keep Chromium's color.
  - Checked on Windows: the preview, Save as PDF, `window.print()`, and a real
    job through Microsoft Print to PDF.

## Media playback and browser controls

Windows blends the workspace tint into the tab sidebar and the rounded
surfaces of page and sidebar context menus, including their submenus. Menu
shadows extend beyond those surfaces. The floating assistant uses compositor
backdrop blur. These surfaces use opaque backgrounds when Windows transparency
effects are disabled. The pinned assistant keeps an opaque background on Windows;
macOS can apply a native material to that region of the main window.

The shared Content runtime includes per-profile private extension controls,
background update downloads with progress and retry in the sidebar, and
DevTools zoom independent of page zoom. DevTools keeps its zoom while moving
between docked and undocked hosts.

Windows protocol launches forward HTTP(S) URLs directly to the running workspace
window through the native command channel. Both the executable and user-data
directory must match. This avoids depending on a temporary stock Chromium window
to deliver the URL; requests arriving during profile loading wait until it is
ready. The registered `--single-argument %1` command preserves the whole URL.

The Windows development, release, and official GN configurations enable
`proprietary_codecs` with `ffmpeg_branding = "Chrome"`. These settings provide
H.264/AAC playback for common MP4 and MOV recordings and enable Chromium's
platform HEVC support where the device supports decoding it. With
`zitter_system_codecs = true` [Windows decodes H.264 and AAC](system-codecs.md),
which is not yet built or tested. Existing output
directories must receive the updated arguments and be rebuilt; installing the
source overlay alone does not change the codecs in an existing executable.

HTML fullscreen requests use the workspace widget's fullscreen mode. Browser
chrome and split-pane headers disappear while the requesting page fills the
window. Esc restores the previous window mode, sidebar preference, and pane
layout. Peek temporarily hosts its page in the main window and restores the
preview after fullscreen ends.

F5 reloads the active page on Windows. The refresh icon rotates during loading,
with a short minimum animation for fast reloads, respecting reduced motion.
The sidebar address row also offers a link button to copy the current URL.
The address palette accepts platform clipboard shortcuts; Tab fills the selected
suggestion's URL without opening it, and Enter opens it.

The auto-hidden sidebar slides over 130 ms. A 28-DIP margin beyond its right edge
and a 250-ms leave delay keep its resize handle reachable. The sidebar remains
open during resizing, dragging, and its menus or settings.

### Floating sidebar material

The floating (unpinned) sidebar is a frosted panel over the page. Its blur has
to slide with it and follow whatever lies beneath: a resized window, a space
switch or a page that scrolls. Earlier approaches didn't hold up:

- A one-time CPU snapshot of the main window as the sidebar's blurred
  background (0.16.6 to 0.27) went stale after a resize or a space switch.
- DWM Acrylic on the sidebar's own HWND covers the whole window: the blurred
  rectangle appears at once and the content slides in over it. Pausing Acrylic
  during the slide looked worse.
- A DirectComposition slide of a snapshot of the whole sidebar was a hack.

The sidebar view now has two hosts (`workspace_shell.cc`,
`UpdateSidebarHost`):

- **Floating:** a `TYPE_CONTROL` child widget (`views::NativeWidgetAura`) of
  the main window, titled like the sidebar's window. It is an aura window in
  the main window's compositor, so the sidebar's layer takes a compositor
  backdrop blur (`SetBackgroundBlur`, sigma 14, bounded by the 12-DIP rounded
  rect) over the page's surfaces, as the floating assistant does. The slide
  transforms that layer, so blur and content move together, and the blur reads
  the live page every frame. The tint stays the snapshot era's (alpha 224).
- **Pinned:** the sidebar's own translucent, non-activating window with the
  system's Acrylic, as before.

`sidebar_root_` moves between the two hosts' contents views when the pin state
changes, and when a floating sidebar opens. A visible sidebar moves without a
slide. `sidebar_widget_` always names the current host, so hit tests, menus,
drag and drop, rename and stacking code use it unchanged. Details:

- A child widget is placed in its parent's coordinates (`SetSidebarBounds`),
  moves with the main window (`MovePanelsBy` skips it), shares the main
  window's focus manager (no second accelerator registration), and stacks
  above the page's windows (`StackAtTop` on every show).
- `ShellClientView::NonClientHitTest` returns `HTCLIENT` over the floating
  sidebar: the views tree doesn't see the child window, and the frame's
  draggable areas would otherwise turn a click on the sidebar into a window
  drag.
- Top-level panels over the page can't sit below an in-window sidebar. With the
  preferences tab open, a floating sidebar uses its own window again (with the
  old snapshot backdrop), and returns to the main window when the tab closes. The split-view drop overlay cuts a hole where the
  sidebar is (`SetShape`).
- Acrylic is a window attribute, so `SetWorkspaceAcrylicBackdrop` always takes
  the sidebar's own window, never the main window behind the child widget.

## Status

| Phase | State |
| --- | --- |
| Design | Done ([canvas](https://claude.ai/artifact/V1fAXXfmYYMv3QMbAURWjJ)) |
| 0 — environment | Done: vanilla `chrome.exe` runs |
| 1 — non-Mac build | Done: `:shell` compiles on `text_services_skia.cc`; `sidebar_scene_unittests` (532), `zitter_network_policy_tests` (3) and `editor_text_layout_unittests` (6) pass. The `zitter` target for `is_win` moves to phase 2 |
| 2 — first launch | Done: `zitter.exe` opens the window, loads pages and restores the session and its space after a restart. The download shutdown prompt moves to phase 3 |
| 3 — native look | Done: own titlebar on the system frame (shadow, snap, resize), 46 × 38 caption buttons, Snap Layouts (HTMAXBUTTON, Windows 11), the Zitter menu with icons and mono shortcuts, Windows shortcuts and Kbd words, the emoji panel, the downloads prompt on close, centered dialogs, clickable sidebar and toasts, the jump list, the first-run wizard, links from other apps, the app icon, design fonts. verify-ui: Noc and Papier, restored and maximized, 125% and 150%. The Snap Layouts flyout itself awaits a Windows 11 machine |
| 4 — import and security | Done: Arc (MSIX), Chrome, Edge and Brave paths, real Arc and Chrome data read, CSV passwords, no cookie option, sandbox checked, network audit clean after two fixes |
| 5 — tests and tools | Done but the docs: the full browser suite passed (226; removed with the Chrome-based build), Rust (532) and Python (83) tests pass, verify-ui works on Windows. Open: Windows sections in CLAUDE.md and README, waiting on their rewrite |
| 6 — packaging | Done but signing (Chrome-based build): static release and ThinLTO + PGO builds (188 MB package), portable ZIP and standalone installer (191 MB), install, update and quiet remove checked for one user and for everyone, browser registration, network sandbox, license audit, installer accessibility. Open: Authenticode signing (no certificate) |

## Content on Windows

The Content embedder (`//zitter_content:zitter_content`, `out/ZitterWinContent`)
is the only Windows build. It builds as `zitter.exe`, so the installer, browser
registration, shortcuts and the updater's installation check stay the same as
for the removed Chrome-based build.

Build with the Phase 0 toolchain environment, from the repository root:

```powershell
python tools/stage_content_embedder.py .chromium/src
cd .chromium/src
mkdir out/ZitterWinContent   # first build only
copy ..\..\chromium\windows-release.args.gn out\ZitterWinContent\args.gn   # first build only
gn gen out/ZitterWinContent --root-target=//zitter_content:zitter_content
autoninja -C out/ZitterWinContent zitter_content   # zitter.exe and zitter_setup.exe
```

`gn gen` also writes `out/ZitterWinContent/zitter_content.runtime_deps`, the file
list that `package_win.py` and the bundle verifier read. The unit tests build
by name in the same directory: `sidebar_scene_unittests`,
`content_blocking_engine_unittests`, `assistant_engine_unittests` (Rust),
`zitter_network_policy_tests`, `arc_importer_unittests`,
`zitter:editor_text_layout_unittests`, `updater_unittests` and
`setup_runtime_tests`. The `verify-ui` skill builds the same directory with
`build_app_win.ps1`.

- **Startup.** A plain launch (Explorer, a shortcut, the jump list, a link from
  another app) opens the durable Workspace in `%LOCALAPPDATA%\Zitter Content`
  with the `windows-dpapi` layout. The first launch writes the layout marker
  into the empty directory. A second launch hands its URLs or jump-list command
  to the running window over `WM_COPYDATA` and exits; a plain one brings the
  window forward. Processes launched from an MSIX-packaged parent (such as the
  Claude desktop app) see a virtualized `AppData\Local`, which the layout check
  rejects; start test copies through `explorer.exe`.
- **Startup time.** After a full check of an installed extension (signed
  archive, sandboxed extraction, byte comparison of the tree), Zitter writes
  `verified-tree` beside the version directory: the SHA-256 of the archive and
  of every extracted file, encrypted with the Workspace's DPAPI key. Later
  starts hash the tree on the thread pool against it and fall back to the full
  check on any difference. With LastPass (500 files, 72 MB) this cut the
  extension restore from about 1.1 s to 0.2 s. Pinned pages of other spaces
  start loading after the first frame reveals the window. Measure with
  `--trace-startup=toplevel,startup --trace-startup-format=json`; the
  `startup` category names the extension and Workspace steps.
- **Startup dependencies.** The ordinary launch holds the workspace lock from
  the initial GPU preference read through session restore. A reset discards the
  preloaded snapshot. With an existing DPAPI key, cookie and login verification
  run concurrently. Both checks must finish successfully before opening profiles.
  The restored window can appear while adblock engines build. HTTP(S) tabs wait
  for their own profile's engine. Ordinary and automation launches read existing
  Time Machine data on the session writer after reveal. A failed replay leaves
  the original file untouched and disables recording and deletion for that run.
  See [the Windows measurements](benchmarks/windows-startup-2026-12-13.md).
- **Large sessions.** Back up `ContentWorkspaceSession.json` together with
  `ContentWorkspaceSession.json.parts` while the browser is closed. The small
  session format is unchanged. For top-level values over 128 KiB, the
  `session_parts_v1` dictionary maps each field to an uppercase SHA-256 filename
  in the adjacent directory. Readers check each digest and validate the expanded
  session. The index is limited to 16 MiB, each part to 128 MiB and all referenced
  parts together to 256 MiB. The writer commits new parts before atomically
  replacing the index and then removes unreferenced parts. Older builds cannot
  read a split session. Keep a pre-upgrade backup before testing a downgrade.
  Run `python tools/verify_content_large_session.py .chromium/src/out/ZitterWinContent/zitter.exe`
  to check large restores, part reuse and rejection of changed or missing data.
  Ordinary saves take an owned snapshot of tab and pin data. The sequenced
  writer converts titles, builds the JSON values, validates the session and
  commits it. Catalogue operations that edit the dictionary still build it
  synchronously. An unchanged large field is still encoded, hashed and compared
  with the existing file before reuse.
- **Time Machine writes.** Keep `ContentWorkspaceSession.timeline.jsonl.pending`
  with its matching JSONL file if it exists. An append records the base length,
  the SHA-256 of up to 4096 trailing bytes, the delta digest and the delta
  before writing and flushing the JSONL file. Recovery verifies the partial
  suffix and replays the reconstructed timeline before replacing the file.
  A mismatch blocks writes. The hashes detect accidental changes and do not
  authenticate files against the OS user. Marks, pruning, deletion, a prior
  write failure, a base over 32 MiB or a delta over 2 MiB trigger a full
  atomic rewrite. Snapshots share immutable Rust frames until the writer
  releases them. Run `tools/verify_content_timeline_journal.py` with the
  path to the executable to exercise recovery.
- **Window moves.** A move that keeps the window size only translates the
  visible panel windows; the full `PositionPanels()` layout runs 200 ms after
  the last move or when a panel is shown. Measuring every panel on each move
  held the drag loop for about 13 ms a step.
- **UI thread during loading.** Measured with `--trace-startup` on a profile
  with six spaces, one holding about 300 pins, and profile favorites in every
  space:
  - Pinned profile favorites load from a queue, one page about every 120 ms,
    the shown space first (`LoadNextBackgroundPage`). A switch moves its space
    to the front and waits 400 ms, past the switch animation. Before, startup
    created the pages of every space in one task, and a switch created its
    space's pages before the animation.
  - The Metal sidebar surface was removed on 2026-11-20 (`26a41ec`);
    `sidebar_raster.cc` is a stub on every platform, so a switch captures no
    preview scene and `UpdateMetalSidebar()` builds no scene.
  - Sidebar rows more than half a viewport from the visible list skip their
    paint until they scroll near (`RepaintCulledSidebarRows()`).
    `DrawSceneText()` keeps the shaped text of recent paints; shaping
    (HarfBuzz runs and Windows font fallback) was most of a row's cost. A
    switch to the 300-pin space painted for 40-50 ms before; now under 14 ms.
  - When the filter lists update, the ad blocker extracted its scriptlets
    once for every open page in one task: about 0.9 s with 30 pages. The
    thread pool now extracts them once with the engine build, and each page
    updates in its own task (under 1 ms each).
- **Space switch animation.** Chromium's UI compositor (`ui::Compositor`) is
  single-threaded: every animation tick of a `ui::Layer` runs on the browser
  UI thread, and on a 240 Hz display any task over ~4 ms drops a frame. A
  click or shortcut switch (Alt+1/2/3) therefore slides through
  DirectComposition instead (`dcomp_slide_win.cc`): the shell paints the
  sidebar behind the list and the new space's visible rows into two bitmaps,
  puts them in a topmost composition target on the HWND that hosts the
  sidebar (above the GPU process's child window), and hands DWM an ease-out
  cubic for the rows' X offset. DWM evaluates it every composition frame; the
  list beneath is already at rest, and the overlay goes away 20 ms after the
  animation ends. Over a translucent sidebar (Acrylic or the floating
  sidebar's blur) the overlay carries only the rows, and the list layer hides
  meanwhile. DWM shows a commit on its next frame while hiding the list takes a
  Chromium frame (18–38 ms on a fresh start), so the overlay is committed only
  after that frame was presented; committed at once, both drew the new rows.
  The floating sidebar lives in the main window, so there the target
  belongs to the main HWND and the frame is offset by the child widget's
  position; a host change to another HWND recreates the slide. The sidebar
  moves to its host once the settings load, not on its first reveal. RTL, or a
  window that refuses a composition target, falls back to the layer animation.
  Automation
  screenshots read the window's compositor and never show the overlay;
  check it on the real desktop.
- **GPU shader cache.** The browser client returns `ShaderCache`,
  `GrShaderCache`, `GraphiteDawnCache` and `GPUPersistentCache` under the
  workspace root (`lab_clients.cc`), as Chrome does under its user data
  directory. Without them every start compiled its shaders again: the first
  sidebar reveal, blur and space switch each waited 50–60 ms for the GPU
  process, and startup had several 200–320 ms GPU tasks. A temporary root
  (no `--zitter-content-workspace-root`) keeps no cache.
- **Migration from the Chrome-based build.** When `Zitter Content` is still
  empty, the first plain launch imports the Chrome-based profile
  (`legacy_import_win.cc`, the C++ port of `tools/profile_migration_trial.py`):
  spaces, tabs, pins, profiles, passwords, history and settings. It looks in
  `%LOCALAPPDATA%\Zitter` and in `%LOCALAPPDATA%\Chromium\User Data`, where
  0.4.x kept it, and accepts a directory only when `ZitterWorkspaces.json` is
  present. If the old Zitter is still running (its `lockfile` is held open),
  Zitter asks the user to quit it and leaves the directory empty for the next
  start. Spaces and profiles that came from Arc (`arc-space-…`,
  `arc-profile-…`) get stable Content IDs and keep the old ID as
  `import_source`, so a later Arc import updates them. The import opens
  SQLite and therefore runs in `PreBrowserMain`, after Content creates its
  `FeatureList`. To check a migration on a copy:
  `zitter.exe --import-legacy-workspace=<copy> --zitter-content-workspace-root=<empty dir>`.
  An MSIX-packaged parent sees an overlay of `AppData\Local`, so copy the profile
  through `explorer.exe`.
- **Shell integration.** Zitter's icon, version resource and AppUserModelID,
  the taskbar jump list, the design fonts beside `zitter.exe`, popups as
  frameless top-level windows (`LabViewsDelegate::OnBeforeWidgetInit`), the
  Downloads folder, Safe Browsing with a configured key file, bundled Night
  Shift and the startup browser import.
- **Updates.** Installed copies use `WindowsUpdater` from
  `chromium/app/updater_win.cc` (`updates_win.cc`). The interface language is
  saved in `ContentInterfacePreferences.json`.
- **Installable web apps** (`web_apps.cc`, `web_app_window.cc`,
  `web_apps_win.cc`). A page with a manifest (a name, a start URL in its scope,
  an icon) gets an install button in the toolbar, „Zainstaluj …” in the page
  menu and the Command Center; other pages offer „Utwórz skrót do strony…”.
  Apps live per profile in `<profile>\WebApps` (`Apps.json`, a PNG and an
  `.ico` per app). An install adds a Start menu shortcut in `Zitter Apps` that
  runs `zitter.exe --zitter-content-app=<id> --zitter-content-app-profile=<profile>`
  with its own AppUserModelID (`Zitter.Browser.App.<hash>`). The launch becomes
  `--zitter-command=app:<profile>/<id>`, so a running Zitter takes it over
  `WM_COPYDATA`. The app window has no sidebar or tabs; out-of-scope links and
  new tabs open in a space of the app's profile. The Command Center's
  „Zainstalowane aplikacje” opens and uninstalls apps. The site setting
  „Instalowanie aplikacji internetowych” blocks the install offers for a site;
  Content does not expose `navigator.install`.
- **Settings.** Browsing preferences (`browsing_preferences.cc`): referrers, Do
  Not Track, images, JavaScript, link auditing, caret browsing, sound,
  third-party cookies, HTTPS only, text sizes, fonts, site languages,
  preconnect while typing an address, download prompts. App-wide: secure DNS
  and hardware acceleration. Spelling uses the Windows spell checker
  (`spelling_win.cc`).
- **Site permissions.** `ProfilePermissionController` stores a default and
  per-site rules for location, sensors, MIDI, speaker selection, idle
  detection, local fonts, window management, keyboard lock, storage access,
  captured surface control, automatic fullscreen, background sync, payment
  handlers, local network access, XR, JavaScript JIT and optimizer, insecure
  content and automatic downloads, and asks through the Zitter prompt.
  WebUSB, WebHID, Web Serial (`usb_access.cc`, `hid_access.cc`,
  `serial_access.cc`) and Web Bluetooth (`bluetooth_access.cc`) use a shared
  device chooser (`device_chooser.cc`). File System Access has its own context
  (`file_system_access.cc`).
- **Site protocol handlers.** `protocol_handlers.cc` serves
  `navigator.registerProtocolHandler()` with Chrome's
  `components/custom_handlers`. The page delegate asks through the Zitter site
  prompt unless Settings block the "protocol-handler" category. Accepted
  handlers are stored in the profile's site permission store, owned by
  `ProfilePermissionController`. `ProtocolHandlerThrottle` sends mailto: and
  web+… navigations to the handler page, and typed addresses are rewritten
  too. The site panel lists a site's handlers so the user can revoke them.
- **Also in Content:** picture-in-picture (video, document and automatic,
  `picture_in_picture.cc`), FedCM and the Credential Management API with
  automatic sign-in (`federated_identity.cc`, `account_chooser.cc`,
  `page_password_manager.cc`), installable web apps with Start menu shortcuts
  (`web_apps.cc`, `web_app_window.cc`, `web_apps_win.cc`), and Web Bluetooth
  grants that survive a restart.
- **Not in Content.** Settings hide enhanced spell check, because Google's
  spelling service needs Google API keys that Zitter does not ship (the switch
  had no effect in the Chrome-based build either). They also hide the ChromeOS
  and Android categories that desktop Chrome hides.

- **Screen sharing.** From a site's sharing request, select a tab, a Windows
  window or a monitor. For a window or monitor, Zitter lists the sources
  Chromium can capture and starts sharing after the source is confirmed.
- **Notifications.** Sites and extensions share the profile's in-app
  notification center. Open **Notifications** beside **Downloads** in the tab
  panel. **Settings → Appearance → Notifications in the tab panel** controls
  whether the bell appears, and **Windows notifications** whether they also
  go to the Windows notification center. Extensions can create, update, query
  and clear basic notifications and receive close, click and button events.
- **Native messaging.** Extensions with `nativeMessaging` can connect to
  registered Windows executable hosts. Zitter also discovers Chromium and Chrome
  registrations in the 32-bit and 64-bit registry views. The manifest must
  authorize the extension in `allowed_origins`. Private profiles cannot connect
  to a host.
- **UI automation.** `ui.py launch` runs a temporary workspace with a local
  named pipe restricted to the Windows user. It drives Views and page content and
  captures composited windows without moving the system cursor. Check it with
  `python tools/verify_content_automation.py .chromium/src/out/ZitterWinContent/zitter.exe`.

Package and check:

```powershell
python tools/verify_content_windows_bundle.py .chromium/src/out/ZitterWinContent --third-party-licenses build/license-audit/windows-content/THIRD_PARTY_LICENSES.txt --archive build/Zitter-content.zip
python tools/package_win.py --out .chromium/src/out/ZitterWinContent --setup .chromium/src/out/ZitterWinContent/zitter_setup.exe --destination build/content-installer --third-party-licenses build/license-audit/windows-content/THIRD_PARTY_LICENSES.txt
```

The bundle verifier needs `llvm-readobj`; a fresh checkout has only the Linux
one in `Release+Asserts_linux`, which runs through WSL. Do not fetch LLVM's
`objdump` package into a built checkout: it replaces `Release+Asserts` and the
re-downloaded clang rebuilds everything.
