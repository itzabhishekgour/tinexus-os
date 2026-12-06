## Summary
Explain what this pull request changes and why.

## Component(s) Affected
- [ ] Compositor (`src/comp/`)
- [ ] Core Daemons (`serviced`, `searchd`, `settings`, `clipd`, `notifications`, `session`, `wallpaper`)
- [ ] Desktop Shell / Dock / Launcher / Lock (`src/shell/`, `src/dock/`, `src/launcher/`, `src/lock/`)
- [ ] First-Party Applications (`files`, `terminal`, `monitor`, `settings-ui`, `edit`, `photos`, `calc`, `about`)
- [ ] Build / Packaging / CI / Docs

## Verification
- Out-of-tree CMake build command & compiler warning check:
- `ctest` / headless QML / integration results after the final edit:

## Checklist
- [ ] Core C++20 daemons remain free of Qt dependencies.
- [ ] No `system()`, `popen()`, `/bin/sh`, raw `new`/`delete`, or `0666`/`0777` paths/sockets.
- [ ] License split respected (`GPL-2.0-or-later` core/apps, `Apache-2.0` `sdk/`/`src/common/`/`src/indexer/`/Tinexus protocols).
- [ ] Documentation updated alongside behavioral changes.

