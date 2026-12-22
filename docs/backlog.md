# Backlog

Audit of 2026-12-22 against `origin/main` at `8698e37` (v1.3.0) and the pinned
Chromium `159.0.8154.59`, updated the same day after the first round of fixes. It covers
security, speed and missing basics.

**How sure each item is**

- **Confirmed**: read in the code, including Chromium's default where Zitter
  doesn't override it, or seen in a release record.
- **To verify**: follows from the code, but the behavior was not reproduced in
  the running app.

No item was profiled in this audit. Performance items name the measurement that
has to accompany the fix. Sizes: **S** is a local change, **M** spans several
files or needs a new view, **L** is a project of its own.

**Pattern behind most P0 items.** Leaving `//chrome` for the Content embedder also
dropped the setup Chrome did in `SystemNetworkContextManager`,
`ProfileNetworkContextService` and `ChromeContentBrowserClient`. Content's
defaults are deliberately bare, and nothing fails when an embedder forgets one.
Item Q1 closes this class of gaps for good.

## P0: do first

### Security

| ID | Task | Evidence | Done when | Size |
| --- | --- | --- | --- | --- |
| S1 | **Ship the current Chromium patch release.** | v1.3.0, published 2026-12-20, contains `.59`. Stable had reached `.113` on 2026-12-17. The 15 December update alone was reported to carry 236 security fixes, 22 of them critical. Confirmed. | The pin is on the newest stable patch and both platforms are released. | M |
| S2 | **Set an engine patch deadline and automate it.** Watch chromiumdash, open the bump, stage, build and test unattended. | The pin moved on 8 November, 25 November and 9 December, by hand. Confirmed. | Critical fixes ship within 72 hours, other stable patches within 7 days. The release script refuses a stale engine. | L |
| S3 | **Give every user working Safe Browsing.** Get a project key and quota, or choose another provider. Settle the non-commercial clause first. | The key comes only from `GOOGLE_API_KEY` or `~/.config/zitter/safe-browsing-api-key`. Without it `NavigationReputation` never starts, and nothing in the UI says so. Confirmed. | A clean install blocks Google's phishing and malware test pages. Settings shows the real protection state. | L |
| S4 | **Deliver certificate revocations and CT data.** Load CRLSet, PKI metadata and the CT log list from a signed feed, or at least with each release. | There is no component updater and no `OnNetworkServiceCreated` override. The CRLSet and PKI components described in the October audit belonged to the removed Chrome build. Confirmed. | A certificate revoked by CRLSet is rejected, and data refreshes without an app update. | L |
| S18 | **Turn on the network service sandbox on Windows.** | `kNetworkServiceSandbox` is off by default. `ConfigureNetworkPolicy`, which would enable it, has no caller outside its unit test. The installer already grants the container access. Confirmed in code, not on a Windows PC. | The network process of an installed build runs in its AppContainer, and cookies, cache and downloads work. | S–M |
| S19 | **Apply or delete the rest of `network_policy.cc`.** | Its list of disabled background features is not applied either. macOS child processes show no such switches. | Every entry is applied by the Content embedder or removed. | S |
| S7 | **Check passwords for leaks** with k-anonymity and consent. | The Passwords panel now says that nothing is checked. `kPasswordLeakDetectionEnabled` is off. | A password from a public breach is reported without sending it or its full hash. | M |

### Speed

| ID | Task | Evidence | Done when | Size |
| --- | --- | --- | --- | --- |
| V3 | **Release with ThinLTO and PGO.** Do it with the S1 build, which recompiles the engine anyway. Also decide on `is_official_build`. | v1.3.0 for Windows records `is_official_build = false` and `chrome_pgo_phase = 0`. macOS `build.sh` writes `use_thin_lto = false` and `chrome_pgo_phase = 0`. `optimized.args.gn` and `windows-official.args.gn` already exist, unused. Confirmed. | Both releases use the optimized arguments, with Speedometer, startup and new-tab results before and after. | M |

### Quality gate

| ID | Task | Evidence | Done when | Size |
| --- | --- | --- | --- | --- |
| Q1 | **Audit the remaining Content defaults against Chrome.** Go through `ContentBrowserClient`, `WebContentsDelegate` and feature flags. | Network context fields are done: `content-defaults.md` and `tools/check_content_defaults.py`. About 510 virtual methods are not. | Those have a table and check too. | M |

## P1: a browser people can rely on

### Missing basics

| ID | Task | Evidence | Size |
| --- | --- | --- | --- |
| B2 | **Finish the PDF viewer on Windows** and add annotations. | The viewer works on macOS. Windows is neither built nor tested. PDFium supports ink and highlights, the toolbar doesn't. | M |
| B13 | **Finish the file previews:** check them on Windows, and add HEIC, charts in Office files and the old `.xls`, `.doc` and `.ppt`. | JSON, CSV, Markdown, code, music, video, Excel, OpenDocument sheets, Word, PowerPoint and ZIP open in a tab on macOS. Word and PowerPoint pages are approximate. Windows is neither built nor tested. | M |
| B14 | **Settle the H.264 and AAC patent question.** Confirm with a lawyer that decoding through the operating system is enough, also for encoding in calls. | Zitter no longer ships its own decoders for either; see `docs/system-codecs.md`. The Windows part is written but not built. | M |
| B3 | **Check several regular windows on Windows,** and dropping a tab on another Zitter window on both systems. | They work on macOS. The Windows part is neither built nor run. | M |
| B4 | **Play protected video.** Decide on a Widevine license and say so publicly until then. | No CDM is registered and Chromium enables Widevine only for branded builds. DRM streaming services won't work. Confirmed. | L |
| B5 | **Support client certificates.** | `SelectClientCertificate` is not overridden, so there is no picker. Blocks some company, bank and government sites. Confirmed. | M |
| B6 | **Autofill addresses,** then cards with OS authentication. | No address or card manager is connected. Confirmed. | L |
| B7 | **Generate passwords and export them.** | `IsGenerationEnabled()` returns false. The panel imports CSV but has no export. Confirmed. | M |
| B8 | **Translate pages,** preferably on the device. | No page translation exists outside the AI assistant. Confirmed. | L |
| B9 | **Restore a tab's state after a restart:** back and forward history, scroll position, form data. | No page state is serialized in the session store. To verify in the app. | M |
| B11 | **Save a complete page** and import or export bookmarks as HTML. | No save-page or bookmark HTML code was found. Confirmed. | M |
| B12 | **Add a task manager** with memory and CPU per tab and extension. | None was found. Confirmed. | M |

### Security and privacy

| ID | Task | Evidence | Size |
| --- | --- | --- | --- |
| S9 | **Block third-party cookies by default,** with a per-site exception. | The option exists but has no exceptions, so turning it on for everyone would break some sign-ins. The tracking request now also sends Global Privacy Control; it stays off by default. | M |
| S12 | **Sign the Windows installer with Authenticode.** | The v1.3.0 record says `NotSigned` for the installer and the browser. Confirmed. | M |
| S14 | **Red-team the assistant for prompt injection.** Background browsing uses signed-in profiles, so enforce purchase, send and delete limits in code. | The approval rule for such steps is in `system.txt`; click confirmation is native but can be turned off. Confirmed. | L |
| S15 | **Compile test probes out of releases.** | `workspace_lab.cc` has about 100 probe methods, roughly 6,500 of its 23,000 lines. Automation is limited to probe workspaces, but the code still ships. Confirmed. | L |
| S17 | **Fuzz the parsers that take outside data:** sync, session, imports, extension packages, filter lists. | No fuzz targets were found. Confirmed. | M |

### Speed and memory

| ID | Task | Evidence | Size |
| --- | --- | --- | --- |
| V8 | **Send only changes from `RefreshShell()`.** | Title and load events are now joined into one refresh per 50 ms. Each refresh still rebuilds the whole state and visits every tab. Measure with 500 tabs. | M |
| V9 | **Move ad-block matching off the browser UI thread.** | `BlockingFactory` proxies page subresource requests and runs the matcher synchronously, with lookups in `WebContents`. Measure request delay and UI jank first. | L |
| V10 | **Prerender likely pages** and support speculation rules. | `IsPrerender2Supported` keeps the unsupported default. Address-bar preconnect already exists. Confirmed. | M |
| V11 | **Review features Chrome enables through field trials.** | Variations and the field-trial test config are both disabled, so Zitter runs raw compiled defaults. Confirmed. | M |
| V12 | **Track performance on every release.** Speedometer, startup, new tab, memory at 10, 50 and 200 tabs, and battery against Chrome. | `performance.md` measures the removed Chrome build. The Content startup benchmark covers Windows only. Confirmed. | M |

### Reliability

| ID | Task | Evidence | Size |
| --- | --- | --- | --- |
| Q3 | **Keep symbols for every release** in private storage. | Release arguments use `symbol_level = 0`, so crash reports can't be read properly. Confirmed. | S |
| Q4 | **Offer opt-in crash reporting** with a preview of what is sent. | Crash logs stay on the computer and there is no uploader. Confirmed. | L |
| Q5 | **Run the open Windows checks.** | The migration document marks native Windows execution as open in many sections. Some may be done but not recorded. | L |
| Q6 | **Make Enter reliable in background UI automation.** From the third time the address bar opens, `ui.py key return` does nothing, while clicking the suggestion works. | Reproduced on `a847a5d` without the 2026-12-22 changes. Not checked with a real keyboard. Done when ten addresses in a row open with Enter. | S |

## P2: from good to best

| ID | Task | Why | Size |
| --- | --- | --- | --- |
| X1 | **Widen extension support:** `tabGroups`, `bookmarks`, `history`, `sessions`, `management`, `proxy`, `tts`, `debugger`, `tabCapture`. Order by the 100 most used extensions. | They are missing from `IsSupportedExtensionApi`, and one unsupported permission rejects the whole package. | L |
| X2 | **Sync history, passwords and settings,** end to end encrypted. | Sync covers spaces, tabs, pins, favorites and extension IDs. | L |
| X3 | **Add reader mode.** | None exists. | M |
| X4 | **Add a mobile companion,** at least for sending tabs. | A desktop-only browser loses people at the door. | L |
| X5 | **Support Intel Macs, Windows on ARM and Linux,** or state clearly that they are out of scope. | Releases cover Apple silicon and Windows x64. | L |
| X6 | **Test with VoiceOver, NVDA and keyboard only.** | Much of the interface is drawn by a custom scene. Roles exist, but no end-to-end check was found. | M |
| X7 | **Add more interface languages.** | Polish and English only, and Windows reports `en-US` as the application locale. | M |
| X8 | **Follow the Arc shutdown with a landing page and migration guide.** | Arc's announced end date is 22 December 2026, and Zitter already imports it. | S |
| D1 | **Split `workspace_lab.cc` and `workspace_shell.cc`** by feature. | About 23,000 lines each. This slows every change, review and build. | L |
| D2 | **Format the code automatically** with checked-in clang-format and rustfmt settings. | Neither config exists. `sidebar_scene.rs` has 351 lines longer than 300 characters. | S |
| D3 | **Reduce Chromium patches.** List each with its reason, owner and upstream status. | Eight patch scripts and one patch file make S2 harder. | M |
| D4 | **Clean up the docs.** Separate current guides from history. | `content-embedder-migration.md` is 530 KB. `feature-audit.md` and `performance.md` describe a removed build. | M |
| D5 | **Rename "Lab" and "prototype" in production code.** | The shipping browser is still built from `LabBrowserClientBase` and `chromium/prototype`. | M |

## Suggested order

1. **Overnight:** S1 with V3 and Q3, in one engine build.
2. **Windows:** S18 and S19, then check there what was changed on 2026-12-22.
3. **Safety net:** the rest of Q1, V12.
4. **Standing protection:** S2, S3, S4 and S12. Start on the Safe Browsing key and
   signing certificate early, since both depend on third parties.
5. **Daily use:** S9, B7, B9, then B2, B3 and B13.

## Done on 2026-12-22, not released

- S5, V1, V2, V4, V5: HSTS, the HTTP cache, V8's code cache, zstd and server
  properties.
- S6, S10: secure DNS survives a network service restart and is automatic by
  default.
  This also fixed a released bug: choosing any secure DNS mode asked for a
  resolver that exists only on Android, and the network service crashed in a loop.
- S8: HTTPS is the default. When it fails, the error page offers HTTP and the
  choice lasts until the app closes. Local names and form submissions are exempt.
- S11: the unsafe-site page is localized and themed, names the threat and offers a
  way on.
- S13: the assistant's token is passed in the environment, not in the arguments.
- S16, Q2: `SECURITY.md` and `.github/workflows/checks.yml`. Both start to work
  after a push; private vulnerability reporting must be enabled on GitHub.
- B1: a toast offers to stop a page that doesn't respond.
- B2, on macOS: PDFs open in a tab, in frames and from the disk, with thumbnails,
  outline, search, printing, passwords and filled-in forms. PDFium runs in a
  process of its own. `tools/verify_content_pdf.py` checks it.
- B3, on macOS: several regular windows over the same spaces and tabs. A tab shown in
  two windows has a page of its own in each, with its own address, history and form
  text. A page that only one window needs moves there without reloading. The session,
  sync and extensions follow the page of the window used last, so after a restart both
  windows open that address. `tools/verify_content_windows.py` checks it.
- B13, on macOS: JSON, CSV, Markdown, code, music, MOV and MKV video, Excel, OpenDocument
  sheets, Word, PowerPoint and ZIP open in a tab, from the web and from the disk. Archives
  from the web still download. The readers are Zitter's own scripts in
  `chromium/file_preview`, plus Chromium's copy of Marked. All but the players run with
  an opaque origin and no network. `tools/verify_content_previews.py` checks them.
- Pages that ask for `monospace`, `serif` or `sans-serif` get the engine's font when the
  person set none. They fell back to Times, so code blocks weren't monospaced.
- B14, on macOS: H.264 and AAC play through the system's decoders, and FFmpeg's own
  are out of the package. `tools/verify_content_codecs.py` checks it.
- Zoom commands scale a PDF instead of the viewer's toolbar, and a PDF ignores the
  zoom saved for its site.
- An H.264 or AAC video keeps playing after a GPU process crash.
- On macOS the sidebar and the window's top bar come back only after the animation out
  of full screen, so the sidebar no longer leaves a hole.
- Escape always leaves a page's full screen; the page used to be able to block it.
- Preferences fit a narrow window; the theme previews used to push them off its edge.
- HTTP downloads follow the same rule as HTTP pages: allowed from local hosts and
  from sites the person chose to open over HTTP.
- B10: the setup step on macOS asks the system to make Zitter the default browser.
- V6: tabs unused for 3 hours are unloaded, and earlier under critical memory
  pressure. Pinned tabs and favorites stay loaded.

## Already in place

Don't schedule these again: strict site isolation, encrypted cookies, back/forward
cache, background loading of favorites (by design), GPU shader cache on disk,
address-bar preconnect, lazy tab restoration,
third-party cookie blocking as an option, find in page, printing, spell check,
picture in picture, passkeys on macOS, signed Windows update manifests, macOS
notarization and end-to-end encrypted workspace sync.

Location access is in progress in the working tree (five of the uncommitted files)
and was left out.

## Sources

- [Chromium release dashboard](https://chromiumdash.appspot.com/releases)
- [Malwarebytes: 236 fixes, 22 critical](https://www.malwarebytes.com/blog/bugs/2026/12/chrome-update-fixes-236-security-flaws-22-of-them-critical)
- [Cyber Security News: Chrome 159 update](https://cybersecuritynews.com/google-chrome-159-security-update/)
- [Google Safe Browsing usage terms](https://developers.google.com/safe-browsing/reference/Appropriate.Usage)
