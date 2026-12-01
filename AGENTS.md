# Zitter — agent instructions

- Write documentation in English. Keep original quotes, proper names and exact UI
  labels. This does not change the chat language or the app's localization.
- Zitter builds only on the Content embedder (`//zitter_content:zitter_content`).
- On Windows, follow the `zitter-windows` skill.

## Tests

Run without asking: Rust `sidebar_scene_unittests` (Content output directory),
`zitter_network_policy_tests`, `arc_importer_unittests`, Python tests
(`python3 -m unittest discover -s tests -p 'test_*.py'`) and the
`tools/verify_content_*.py` checks the change needs.

## Shared build directory

Sessions share the staging in `.chromium/src/zitter*` and the output directories.
Before `./build.sh` or ninja, check that no one else is building
(`pgrep -fl "ninja|build.sh"`).

## Build directories and disk space

- Build in the existing output directories: macOS `out/ZitterContentBundle`
  (`--build-only`: `out/ZitterContentDev`), Windows `out/ZitterWinContent`.
- Create a new `.chromium/src/out/*` only after the user agrees, every time:
  it takes 10–40 GB and hours to build and to delete. Give the size and build time
  when asking, and delete it when the task ends unless they want to keep it.
- When a task ends, delete what it left in `build/` (test profiles, Dev packages,
  logs, scratch scripts).
- Never delete with `robocopy /MIR`: it follows junctions and once wiped `.chromium`.

## UI

- Follow the `zitter-ui-style` skill, and finish every UI change with `verify-ui`.
- Drive the running app with the `drive-zitter` skill. Test windows stay off the
  working desktop; ask before running a batch of UI checks there or taking over
  the user's screen.
