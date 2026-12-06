# Contributing to Tinexus OS

Thank you for helping improve **Tinexus OS ("Aura")**. Before submitting a pull request, read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md), [`docs/BUILDING.md`](docs/BUILDING.md), and our [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md).

## Engineering Standards

- **C++20 Minimum:** All core binaries and Qt bridges use C++20.
- **Qt-Free Core Daemons:** `tinexus-comp`, `tinexus-session`, `tinexus-serviced`, `tinexus-ipcd`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-screenshot`, `tinexus-splash`, and `tinexus-guard` must never depend on Qt.
- **No Shell Execution:** Never call `system()`, `popen()`, or pass user/external strings to `/bin/sh`; use `fork`/`exec*` with explicit `argv` vectors.
- **Atomic Configuration Writes:** Persist config files via `.tmp` -> `fsync()` -> `rename()`.
- **D-Bus Reverse-Domain Naming:** Register interfaces under `io.tinexus.shell.<Component>` in [`src/common/include/common/DBusNames.hpp`](src/common/include/common/DBusNames.hpp).
- **Formatting & Warnings:** Format C++ with `.clang-format`, compile with `-Wall -Wextra`, and avoid introducing compiler or `qmllint` warnings.
- **Root Workspace Hygiene:** Do not commit local `build/` outputs, `.iso` artifacts, logs, debug screenshots, or machine-specific paths.

## Development Workflow

1. Create a topic branch from the active integration branch (`feat/...`, `fix/...`, `docs/...`, `chore/...`).
2. Configure and build out-of-tree:
   ```bash
   cmake -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
   cmake --build build/debug -j"$(nproc)"
   ctest --test-dir build/debug --output-on-failure
   ```
3. Run offscreen Qt/QML verification (`QT_QPA_PLATFORM=offscreen`) and `qmllint` when editing shell or app UI files.
4. Keep pull requests focused and include the exact build and test results you observed.

## Licensing

Contributions follow the repository license split in [`LICENSE`](LICENSE):
- Core compositor, daemons, shell, apps, tests, and tooling: **GPL-2.0-or-later**
- `sdk/`, `src/common/`, `src/indexer/`, and `protocols/tinexus-*-v1.xml`: **Apache-2.0**

For security issues, see [`SECURITY.md`](SECURITY.md) rather than opening a public issue.
