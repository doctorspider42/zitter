# Windows Content startup, 2026-12-13

The original executable was the existing static release build in
`out/ZitterWinContent`. Its precise source revision was not recorded. The
working tree started at `14b0f60` with local adblock scriptlet changes.
The rebuilt executable includes those changes. Neither build uses PGO or
ThinLTO.

Run from the repository root on Windows.

```powershell
python tools/benchmark_content_startup_win.py .chromium/src/out/ZitterWinContent/zitter.exe --runs 5
```

Each run starts a new process with a disposable probe profile on an isolated
desktop. The OS cache is uncontrolled. The window milestone is the first
visible main window reported by automation. Capture includes PNG encoding and
writing the image. Neither measures actual presentation on the input desktop.
CPU time and working set cover the browser process after 20 automation pings.
Ping includes the transport and polling overhead. The probe bypasses the
ordinary launch path that reads the GPU preference.

| Empty profile, median of five | Window ms | Capture ms | CPU ms | Working MiB | Ping ms |
|---|---:|---:|---:|---:|---:|
| Existing executable | 950 | 1629 | 1328 | 79.2 | 35.6 |
| Session lock, preconnect, pin search and timeline algorithms | 1109 | 1714 | 1313 | 79.3 | 36.8 |
| Deferred replay and shared filter data | 1214 | 2157 | 1609 | 76.7 | 36.6 |
| Per-profile navigation gate, updater verification | 791 | 1525 | 1188 | 77.1 | 36.8 |

The five samples for the per-profile navigation gate were 791, 960, 811, 652 and 723 ms. The sample
is too small to attribute the difference to one change. Repeat with interleaved
builds under comparable system load. The last series predates the parallel
database checks. A fresh profile would take the synchronous new-key path.

With `--scenario large`, the harness creates 3,000 frames of 100 tabs each.
One synchronous replay run during compilation took 2282 ms to the window
milestone. After moving replay behind reveal, three runs took 744, 728 and
697 ms. The workloads were not controlled closely enough to estimate a
speedup. With `--scenario invalid`, the window opened and the record with
the mismatched profile remained on disk. This checks startup and preservation
through capture, not a clean shutdown.

## Release measurements before replay list sharing

The 263,954,944-byte executable ran with no concurrent build or
other agent-started probe. Each row is a median of five independent
launches. The `reopen` scenario first completes a separate clean launch
against a loopback server and restores two encrypted profiles. The
database fixture is small. Only the empty scenario has a five-run
baseline from before the changes.

| Scenario | Window ms | Capture ms | CPU ms | Working MiB | Ping ms |
|---|---:|---:|---:|---:|---:|
| Empty | 988 | 1537 | 1406 | 77.0 | 36.9 |
| Large timeline | 820 | 1480 | 2406 | 115.2 | 36.8 |
| Reopen | 865 | 1534 | 1719 | 104.0 | 36.8 |

The five empty window times in this series were 988, 731, 1320, 991 and 874 ms.
Compared with the initial medians, the window took 38 ms longer and the
capture finished 92 ms earlier. CPU rose by 78 ms, working set fell by
2.2 MiB and the ping took 1.3 ms longer. The spread is too large to
conclude that startup improved across the board. Deferred history still
consumes CPU and memory after reveal. A separate invalid-profile replay
retained the original record. These measurements do not establish cold
disk performance or the time to the first interactive web page.

## Paired replay and pin measurements

Each scenario used five trials per build, alternating the order in each
pair. The comparison executable was a byte-for-byte copy of the preceding
263,954,944-byte Content release, SHA-256
`6ed107a06cb908b0ed5f03e7a46ea40bc776eb19922f7abc3ea28b59f5c23e2f`.
Both executables ran beside the same resources in the existing output.
The first comparison used the 263,970,304-byte replay build. Subsequent
comparisons used 263,971,328-byte builds including the pin changes.
The final probe-only change aligns the shared favorites check with
background loading after reveal. All these builds have PGO and ThinLTO off.

| Scenario | Build | Window ms | Capture ms | CPU ms | Working MiB | Ping ms |
|---|---|---:|---:|---:|---:|---:|
| large | Before | 1244 | 2081 | 2844 | 129.3 | 36.8 |
| large | After | 1103 | 1933 | 1641 | 78.1 | 36.9 |
| changing | Before | 697 | 1322 | 2281 | 115.1 | 36.8 |
| changing | After | 686 | 1327 | 1312 | 115.1 | 36.8 |
| pins | Before | 1271 | 2065 | 2422 | 170.1 | 36.8 |
| pins | After | 1371 | 1877 | 2266 | 172.5 | 36.8 |
| empty | Before | 682 | 1373 | 1078 | 76.9 | 36.9 |
| empty | After | 686 | 1373 | 1078 | 77.0 | 36.9 |

- `large` changes the active tab while keeping all 100 URLs and titles
  identical for 3,000 frames. Adjacent frames now share an immutable list.
  Retention continues to count the full logical size of each frame.
- `changing` replaces one URL and changes a second title per frame. The
  reader still validates changed URLs. Reusing the remaining canonical
  URLs reduced sampled CPU here. Entire lists differ, so memory stayed
  around 115 MiB.
- `pins` starts with 600 pins of about 30 KB each and blank tabs. The
  validation pass now decodes current-format local pins once and checks
  legacy favorites separately. Existing large session parts are compared
  in 128 KiB chunks during saves. This is a startup test, not a save
  throughput measurement.
- `empty` is a control. Its CPU medians were equal, and the window
  medians differed by 4 ms. In contrast, the range for `large` was
  689–2948 ms before and 790–2850 ms after. Do not compare absolute
  times between different runs as if system load were fixed.

The CPU and working-set samples use the same ping milestone as the
original measurements. They include other browser activity and may
precede the end of replay. They are not peak memory or timings of the
decoder alone. For reproduction, pass `--scenario` and the scenario name,
then `--compare-exe` with the second build to the benchmark command above.

## Functional checks

`tools/verify_content_startup_adblock.py` seeds a cached list with 25,000
padding rules and restores a loopback document. In a control run both scripts
reached the server. With an additional script rule, the allowed script and
its completion request arrived in both Work and Personal, while the blocked
request never arrived. The window can start once all profiles have queued
their first builds. A pending HTTP(S) navigation resumes after that profile's
first engine and renderer preference updates.

For existing Windows keys, two startup jobs now check the cookie and login
database copies while Chromium starts its threads. The main thread joins both
before opening any profile. The trace events are `Zitter.VerifyCookies`,
`Zitter.VerifyLogins` and `Zitter.WaitForStoreVerification`. The workspace
session probe checks missing, invalid and unrelated keys, damaged login
ciphertext, preservation of the rejected databases and absence of tab requests.
The additional-profile probe checks isolated storage across restart and rejects
damaged encrypted cookies.

## Release and official configuration

The active output uses a static x64 release build with symbols disabled,
`is_official_build=false` and `chrome_pgo_phase=0`. The repository's
`chromium/windows-official.args.gn` keeps those CPU, component and symbol
settings and sets `is_official_build=true` and `chrome_pgo_phase=2`.
The checkout's `build/config/compiler/compiler.gni` enables ThinLTO for
Windows Clang under those conditions. The profile named by
`chrome/build/win64.pgo.txt` exists in `chrome/build/pgo_profiles`.
These are configuration checks only. The historical Chrome-based timings
in the Windows port notes do not measure the Content embedder.

No separate official Content output was available. Keep release defaults
until both outputs are built from the same source and measured on the same
host. Use the same Siso settings, codecs and probe flags. Use `--compare-exe PATH` to alternate builds
for each scenario, record binary size and repeat the privacy, restoration
and first-navigation tests before changing distribution defaults.

## Verification record

- Windows Content built in the existing output. The packaged runtime passed
  `verify_content_windows_bundle.py` with the native LLVM PE reader and the
  separate `--ui-suite` run passed. The Command Center probe initially left
  Downloads open. It now closes the extra tab before the restart phase.
- The six native suites passed with 540 sidebar, 17 content blocking, 6 text
  layout, 9 updater, 4 Arc importer and 3 network policy tests. Python
  discovery ran 180 tests including 32 platform skips.
- `verify_content_large_session.py` restored over 16 MiB of pins twice,
  checked unchanged part timestamps and rejected corrupt, missing and
  correctly hashed but invalid data. The shared favorites probe checked
  migration from inline profile pins and cross-profile rejection.
  `verify_content_timeline_journal.py` covered partial, absent, complete
  and mismatched suffixes. A clean save preserved the original prefix
  and file ID while appending new frames.
- `verify_content_bookmark_sync.py` passed legacy reconciliation.
  `verify_content_encrypted_sync.py` exercised two profiles using a shared
  key, optional tabs and URL parameters, wrong and missing keys and index
  corruption in light and dark mode. It uses a disposable folder and
  supplies its path in preferences after testing the setup dialog.
- No live Dropbox account, production signing identity or portable
  Chrome-backed migration executable was used. The production public
  update key remains unprovisioned. No release was published.
