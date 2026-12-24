# Local releases

Use this workflow to build Zitter on a local machine and publish the resulting
application to `doctorspider42/zitter`. A request for a local build alone does not
authorize GitHub publication. A request to publish a release authorizes creating
the release and uploading its files without another confirmation.

Zitter builds only on Chromium's Content embedder
(`//zitter_content:zitter_content`); the Chrome-based build and its packaging
tools were removed after v0.9.5, which shipped only the macOS Content DMG.

The default macOS download is a signed and notarized **DMG**, containing the
signed/notarized `Zitter.app` and an `Applications` shortcut. Users open the DMG,
drag the app into Applications, eject the image and launch the installed app.
The `.app` is the actual application bundle; the `.dmg` is its distribution disk
image. No privileged installer package is needed for this drag-and-drop install.

## Choose the version by upgrade compatibility

Use `MAJOR.MINOR.PATCH` based on what changes for someone upgrading from the
latest supported release on that platform.

- **Major** for breaking changes. A browser backend change requires a major
  bump when users need a fresh profile, a separate installation, a manual
  migration, or a different updater. This rule applies during 0.x development
  too. For example, an incompatible switch to Content after 0.4.x calls for
  1.0.0.
- **Minor** for backward-compatible features that preserve the in-place upgrade
  and existing user data.
- **Patch** for backward-compatible fixes.

Before choosing a minor or patch version for a backend, installer, or profile
format change, verify an in-place upgrade from the previous published version
on each affected platform. Check profile data, credentials, extensions,
settings, and the updater path where affected. Treat an unverified migration
as breaking for version selection. Keep existing published versions and tags
as they are.

## One version, one release

**Build every operating system's assets for a version from the same source tag
and attach them to the same GitHub release.** macOS can be published first and
Windows added later. Never create an OS-specific release for the same version,
move a published tag, or attach a different source revision under that version.
If Windows requires source fixes, publish a new version for that changed source.

Inspect the working tree, tags and remote releases before choosing a version:

```sh
git status --short
git rev-parse HEAD
git remote -v
gh auth status
gh release list --repo doctorspider42/zitter
git ls-remote --tags origin
```

For an existing version, fetch and inspect the tag. Build it in a clean checkout
or worktree rather than switching a working tree containing unrelated edits:

```sh
git fetch origin tag v0.1.0
git rev-parse 'v0.1.0^{commit}'
gh release view v0.1.0 --repo doctorspider42/zitter \
  --json tagName,targetCommitish,isDraft,isPrerelease,assets,url
```

Examples use `v0.1.0`; substitute the requested version throughout. Compare the
tag's actual commit with the build's recorded commit; `targetCommitish` alone is
not proof because it can contain a branch name. Do not label uncommitted product
changes as a build of a clean published tag. Documentation-only additions do not
require rebuilding an already published binary.

## macOS: build the Content application

`./build.sh` stages the Content embedder into `.chromium/src` with
`tools/stage_content_embedder.py`, generates `out/ZitterContentBundle` with
`--root-target=//zitter_content:zitter_content`, builds with Chromium's own
Ninja, checks that the dependency graph has nothing under `//chrome`, audits the
linked licenses and packages `build/ZitterContentLab.app` with an ad hoc seal and
the bundled notices. Check for another active build before staging into the
shared checkout; do not interrupt it.

```sh
pgrep -fl 'ninja|build.sh'
cat .chromium/src/out/ZitterContentBundle/args.gn
./build.sh
```

On first use the script writes the output's `args.gn` from
`chromium/optimized.args.gn`: a non-component Release build with ThinLTO and
Chromium's PGO profile (gclient custom var `checkout_pgo_profiles`). An older
output keeps the `args.gn` it has, so read the actual GN arguments, not just the
output directory's name. `tools/nightly/fire.py` refuses an output of either
platform without ThinLTO and PGO.
`chromium/optimized.args.gn` also sets `dcheck_always_on = false`: Chromium enables
DCHECKs in every non-official build, and a failed one aborts the whole browser.
Packaging requires `is_debug = false`, `is_component_build = false`,
`dcheck_always_on = false`,
`proprietary_codecs = true`, `ffmpeg_branding = "Chrome"` and
`zitter_system_codecs = true`, so packaged builds play H.264 and AAC through the
operating system and [ship no decoder for them](system-codecs.md).
`ZITTER_CONTENT_OUT` selects another output directory,
`ZITTER_BUILD_JOBS` sets Ninja concurrency (default 6), and `ZITTER_PYTHON`
overrides the depot-tools Python runtime. The license collection is written to
`build/license-audit/mac-content-local/THIRD_PARTY_LICENSES.txt`.

It requires the pinned Chromium checkout; it is not a fresh-checkout toolchain
bootstrap. `./build.sh --run` launches the app with temporary profiles. A local
build does not create a release tag, submit to Apple, or upload distribution
assets.

The build records the Zitter commit, dirty state, Chromium revision, SHA-256 of
the GN arguments and the dependency audit in the sealed bundle metadata
(`Contents/Resources/zitter-build.json`). Content signing and DMG preparation
require that metadata and carry it into the DMG build record. Use the dirty
state to distinguish a local rehearsal from a tagged build.

Publish macOS images as `Zitter-v<version>-macos-content-<architecture>.dmg`.
The Content updater selects this filename from the release feed. In a writable
installation under `/Applications`, the updater checks the replacement against
the current app's designated signing requirement and Gatekeeper before applying
it on restart. When testing an updater change, exercise an actual upgrade from
a signed build that contains the new updater.

Signing uses `ZITTER_CODESIGN_IDENTITY` or `.zitter-signing.json` and the macOS
Keychain; an isolated checkout may lack the local signing configuration, so set
`ZITTER_CODESIGN_IDENTITY` to the configured Developer ID Application identity
there. Do not commit credentials. Signing applies Hardened Runtime to nested code
from the inside out using the Chromium browser/renderer/GPU entitlement split in
`chromium/signing/`; renderer and GPU helpers receive `allow-jit`.

Inspect the audit's unmatched binaries, dependency paths and metadata diagnostics.
The repository's `docs/licenses/supplements.json` covers known metadata gaps;
do not describe scanner output as a complete compliance certificate.
Developer ID signing and Apple notarization are separate: report the actual
notarization status and possible first-launch Gatekeeper block. Do not claim a
notarized installer or working updater unless verified.

For distribution, use the app notarization and DMG workflow below. ZIPs produced
during app notarization are intermediate artifacts and are not uploaded as the
default user download.

## Apple notarization

The existing team is `7L5KF39DAR`; the local Developer ID Application identity
is already configured. Notarization uses the existing certificate and a separate
credential for Apple's service. An App Store listing or a new Developer ID
certificate is not needed. Passkeys need a provisioning profile; see
[Passkey provisioning profile](#passkey-provisioning-profile).

Keep the Mac unlocked from notarization through the DMG, and run
`caffeinate -di` in a Terminal for the duration (it keeps the display on, so the
screen does not lock). A locked Mac hides the `zitter-notary` Keychain profile
from `notarytool` ("No Keychain password item found") and its Finder does not
answer the DMG layout script (AppleEvent -1712). The overnight job
(`tools/nightly/mac_job.py`) starts `caffeinate -di` itself.

### Passkey provisioning profile

macOS lets an app keep passkeys in the keychain only when its signature claims a
keychain access group and an embedded Developer ID profile allows the claim.
Without a profile the build signs as before and sites that ask for a passkey get
`NotSupportedError`. The account holder sets it up once:

1. In [Identifiers](https://developer.apple.com/account/resources/identifiers/list),
   register an explicit macOS App ID `dev.zitter.browser`, if there is none.
2. In [Profiles](https://developer.apple.com/account/resources/profiles/list),
   create a **Developer ID** profile for that App ID and the Developer ID
   Application certificate that signs releases. Download it.
3. Keep the file outside the repository and add its path to
   `.zitter-signing.json` as `"provisioning_profile"`, or set
   `ZITTER_PROVISIONING_PROFILE`. Every checkout that signs releases needs it,
   `~/Projects/zitter-nightly` included.

`tools/notarize_app.py` checks that the profile matches, embeds it and adds the
entitlements. Start the signed app before publishing: macOS kills an app whose
profile and signature disagree. Renew the profile before it expires, and never
change the team or the App ID, because the saved passkeys belong to them.

iCloud Keychain passkeys also need the managed
`com.apple.developer.web-browser.public-key-credential` entitlement, which the
account holder requests from Apple. Once the profile contains it, signing adds it.

### One-time account setup (user action)

1. Open [Apple Account](https://account.apple.com/) and sign in using the same
   developer account. Apple Developer and Apple Account can require separate
   sign-ins. Complete any two-factor authentication yourself.
2. Open **Sign-In and Security**, then **App-Specific Passwords**.
3. Generate an app-specific password named `Zitter notarization`. Complete any
   password confirmation yourself. Keep the generated value private; do not put
   it in chat, a shell command, repository file, environment file or logs.
4. In a local Terminal, run the following command, substituting your Apple
   Account email. Paste the generated app-specific password into its secure
   prompt. This validates and saves it under the `zitter-notary` Keychain profile:

   ```sh
   xcrun notarytool store-credentials zitter-notary \
     --apple-id YOUR_APPLE_ACCOUNT_EMAIL --team-id 7L5KF39DAR
   ```

5. Tell the agent that the Keychain profile is ready. The script needs only its
   name, not the password. App Store Connect API credentials can also be stored
   with `notarytool store-credentials` if the user already has an appropriate key;
   do not create or broaden account access just to avoid the interactive setup.

Apple requires two-factor authentication for app-specific passwords. Changing
the primary Apple Account password revokes those passwords, so repeat setup
when needed. Browser automation can inspect the existing team/certificate and
navigate to the settings, but the user must generate and enter the new credential.

### Prepare, test, submit and resume

Prepare a private copy without contacting Apple:

```sh
python3 tools/notarize_app.py --app build/ZitterContentLab.app \
  --destination build/notarization/v0.1.0 --content-version 0.1.0 \
  --content-release --prepare-only \
  --third-party-licenses build/license-audit/mac-content-local/THIRD_PARTY_LICENSES.txt
python3 tools/verify_content_bundle.py --content-release --preserve-signature \
  build/notarization/v0.1.0/work/Zitter.app
```

`--content-release` sets the display name to Zitter and writes
`work/Zitter.app`. The verifier keeps the Developer ID seal and tests the
relocated Workspace, DevTools, isolated profiles and private windows. Pass
`--crx-signer` with the local Chromium `crx3_build_action` to add the signed
extension registry suite. Pass `--scratch` with an existing directory on another
local volume if the system volume lacks space for the relocated app.

The preparer preserves the source application and build outputs, removes local
development markers, signs all nested code with Hardened Runtime and a timestamp,
then writes `submission.zip` and `notarization-state.json`. The source must
already include its license notices. Use `--sign-identity` only to deliberately
select another configured certificate. No signing credentials are written to
the state file. The tool unregisters the staged bundle from Launch Services
when it exits so the copy does not appear in the default browser picker.

Every physical Mach-O path is signed and checked for Developer ID, secure
timestamp and Hardened Runtime, including duplicate hard-linked library copies.
`codesign` can replace one hard-link path without updating its aliases; inode
deduplication during signing leaves those copies ad-hoc signed. A successful
outer `codesign --verify --deep` alone does not catch this notarization failure.

After the Keychain setup and verification, submit the prepared candidate:

```sh
python3 tools/notarize_app.py --app build/ZitterContentLab.app \
  --destination build/notarization/v0.1.0 --content-release \
  --submit-content-candidate --keychain-profile zitter-notary
```

It validates the Keychain credential, submits the ZIP to Apple, records the
submission ID, polls for acceptance, retrieves Apple's log, staples and validates
the ticket on the `.app`, verifies signatures, checks Gatekeeper, and only then
creates the final `*-notarized.zip` and its SHA-256 file. ZIP archives cannot
themselves be stapled; they must be regenerated after stapling the app.

The default polling timeout is 20 minutes. Exit code 2 means Apple is still
processing; rerun the same command to resume the saved submission without another
upload. Exit code 1 means failure: inspect the error and, for rejection,
`notarization-log.json`. Do not retry rejected submissions without fixing their
cause. Preserve the work directory while a submission is pending. A changed
prepared app/archive is refused; use a new destination when intentionally
preparing another candidate. If an upload is interrupted before its ID is saved,
inspect `notarytool history` and reconcile the submission before rerunning.
The script refuses to upload again after an interrupted upload; pass
`--submission-id THE_MATCHING_ID` to recover it. Before stapling, it checks that
the SHA-256 in Apple's accepted submission log matches the prepared archive.

Keep Apple's logs and state locally; a
public build report may include the submission ID, final checksum, verified
signing/notarization status and checks performed, with local paths omitted.
Do not change app resources or signatures after notarization. The automated
script does not upload or replace GitHub release assets.

### Create the downloadable DMG

After app notarization completes, package the stapled app:

```sh
python3 tools/package_dmg.py --content-release \
  --app build/notarization/v0.1.0/work/Zitter.app \
  --destination build/releases/v0.1.0-dmg --keychain-profile zitter-notary
python3 tools/verify_content_bundle.py --content-release --preserve-signature \
  build/releases/v0.1.0-dmg/Zitter-v0.1.0-macos-content-arm64.dmg
```

This command validates the source app and its ticket, copies it with its
signature intact, adds an `Applications` shortcut and the volume icon, and renders
the "Noc" artwork with the version below the installation heading and the
architecture in the footer. Finder saves the window layout. The script creates
a compressed read-only disk image, signs it with Developer ID, and submits the
DMG itself to Apple. It uses the same submission and resume logic as app
notarization. `--prepare-only` stops before
submission. Use `--submission-id` to recover an interrupted upload after
reconciliation with Apple's history.
The layout step runs `osascript` against Finder, so package in a logged-in
session. The first run asks to let the terminal control Finder. The artwork
uses the same dark palette in Light and Dark appearance. Light fields under the
icons give Finder's dark labels a readable background in both modes.
Transient DNS/connection failures on Apple status reads are retried up to three
times. Persistent failures stop with the submission ID preserved; rerun to resume.
Uploads and authentication failures are never retried automatically.

After acceptance, the script staples the DMG and checks its checksum, signature,
ticket and Gatekeeper assessment. It mounts the final image read-only, verifies
that its app signature and ticket match the original, then copies that app to a
temporary directory, applies browser-download quarantine and runs
`syspolicy_check distribution`. This adds quarantine protection; never remove
quarantine attributes or tell users to bypass Gatekeeper as a packaging fix.
Mounted test volumes are detached automatically.

Publish only these final outputs by default:

- `Zitter-v0.1.0-macos-content-arm64.dmg`
- `SHA256SUMS-macos-content-arm64-dmg.txt`
- `Zitter-v0.1.0-macos-content-arm64-dmg-build.json`

For an existing version, append the DMG to that same release and make its direct
download link prominent in the release notes. Clearly label earlier ZIPs as
legacy; an unnotarized ZIP must never be the recommended download. Do not delete
published assets without authorization. Product source changes still require a
new version; changing distribution packaging alone does not move the source tag.

If a user sees “Apple cannot check it for malicious software”, inspect the exact
downloaded copy with `codesign -dvv` and `stapler validate`, and compare its code
hash with the published build. A valid local development build is not proof that
the downloaded copy is notarized. In v0.1.0, the first ZIP remained available
alongside the later notarized ZIP; the unnotarized copy in Downloads had the
earlier signature and no stapled ticket. Avoid that ambiguity in future releases.

References: [Apple notarization workflow](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow),
[Apple app-specific passwords](https://support.apple.com/en-us/102654).

## macOS: clean-install checks

Run the ordinary startup and system Keychain checks in a disposable macOS
account. The migration plan records the signed replacement and release feed
checks: [Content embedder migration](content-embedder-migration.md).

## Windows: build the same tagged source

Use a Windows machine with Chromium's Windows toolchain and the revision pinned
in `chromium/revision.json`. The macOS `build.sh` does not build or package
Windows. Read `docs/windows-port.md` ("Content on Windows") for the toolchain,
build and validation instructions: the Content build lives in
`out/ZitterWinContent` with `chromium/windows-official.args.gn` and the root
target `//zitter_content:zitter_content`. `tools/package_win.py` writes a
portable ZIP and a standalone setup EXE from it. Prefer the standalone installer
as the user download; include the audited license collection. For an already
built and verified output:

```powershell
python tools/package_win.py --out .chromium/src/out/ZitterWinContent --setup .chromium/src/out/ZitterWinContent/zitter_setup.exe --destination build/content-installer --third-party-licenses build/license-audit/windows-content/THIRD_PARTY_LICENSES.txt
```

Follow [Windows update signing](windows-updates.md#provisioning-a-signed-windows-release)
before computing final checksums. Include the final setup EXE and its
`.exe.update-signature` in the release assets. Ed25519 authenticates updates. Disclose the lack of an Authenticode publisher signature when applicable. If a publisher explicitly chooses a manual
Windows release without signing, disclose the unsigned installer and lack of
in-app updates in the release notes. Do not supply a placeholder signature. Never upload a lone browser EXE without its runtime
resources. Earlier tags, including the original v0.1.0 source, predate this port:
Windows changes on current main require a new product version rather than being
attached as if built from the older tag. The version embedded in the executable
alone does not establish that its source matches the release.

Package and smoke-test the application on Windows with an isolated profile,
including its required DLLs, Chromium resources and license notices. Name files
with the version, platform and architecture, for example
`Zitter-v0.1.0-windows-x64.zip`. Record the exact source commit, Chromium revision,
GN arguments, signature status and checks performed.

## Both platforms overnight

`python tools/nightly/fire.py` on the Windows build PC runs the Windows steps
above there and the macOS build, notarization and DMG on the Mac, from the same
commit, and collects both platforms' release files in
`build/nightly/<run id>/release/`. It publishes nothing. See
[nightly-builds.md](nightly-builds.md).

## Publish or append assets

Create platform-specific checksum and build metadata files, for example
`SHA256SUMS-macos-arm64.txt` and `Zitter-v0.1.0-macos-arm64-build.json`.
Use SHA-256 (`shasum -a 256` on macOS or `Get-FileHash -Algorithm SHA256` in
PowerShell). Include artifact basenames in checksum files. Platform-specific
names let Windows add its checksums without replacing the macOS file.

Write release notes to a file in English and use `--notes-file` to preserve
newlines. Describe included platforms, installation, relevant changes and actual
limitations. Keep artifacts and local logs under ignored `build/releases/`.

If the release does not exist, create it against the exact built commit:

```sh
gh release create v0.1.0 \
  build/releases/v0.1.0-dmg/Zitter-v0.1.0-macos-content-arm64.dmg \
  build/releases/v0.1.0-dmg/SHA256SUMS-macos-content-arm64-dmg.txt \
  build/releases/v0.1.0-dmg/Zitter-v0.1.0-macos-content-arm64-dmg-build.json \
  --repo doctorspider42/zitter --target FULL_SOURCE_COMMIT_SHA \
  --title 'Zitter v0.1.0' --notes-file build/releases/v0.1.0/release-notes.md
```

If it already exists, **upload to that release**. For example, from Windows:

```powershell
gh release upload v0.1.0 build/releases/v0.1.0/Zitter-v0.1.0-windows-x64.zip build/releases/v0.1.0/SHA256SUMS-windows-x64.txt build/releases/v0.1.0/Zitter-v0.1.0-windows-x64-build.json --repo doctorspider42/zitter
```

Do not use `--clobber` or replace another platform's assets by default. Inspect
an asset-name collision: an identical uploaded digest means the file is already
present; a different digest requires resolving the discrepancy before replacing
anything. Preserve existing notes and release flags; update platform availability
in the notes when adding Windows. Do not recreate a published release.

If GitHub rejects an upload, inspect the error and current assets before retrying.
Check `gh api repos/doctorspider42/zitter/immutable-releases` when immutability is
relevant. Published immutable releases cannot accept additional assets: explain
the constraint without changing repository settings or moving tags. For future
immutable versions, collect every platform's assets in a draft before publishing.

Finally, inspect `gh release view` and verify the published tag commit, draft
status, asset sizes and SHA-256 digests against the local files. Report the release
URL, included platform, checks performed and any material packaging limitation.
