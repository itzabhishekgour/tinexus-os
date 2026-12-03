# Contributing to Tinexus OS

Thank you for helping build **Tinexus OS ("Aura")** — an Ubuntu-based Linux distribution with a custom C++20 / `wlroots` Wayland compositor (`tinexus-comp`) and native Qt 6 / QML desktop environment (`JellyFluid`).

## Architecture & Engineering Rules

Before opening a pull request, read [`AGENTS.md`](AGENTS.md) and the relevant architecture documents in `docs/`:

- **C++20 Minimum**: Core daemons (`tinexus-comp`, `tinexus-session`, `tinexus-serviced`, `tinexus-ipcd`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`) must remain pure C++20 without Qt dependencies.
- **No Shell Execution**: Never call `system()`, `popen()`, or pass user input to `/bin/sh`. Use `fork`/`exec*` with explicit argument vectors.
- **Atomic Persistence**: All configuration writes must use `.tmp` -> `fsync()` -> `rename()`.
- **D-Bus Reverse-Domain Naming**: Register services under `io.tinexus.shell.<Component>`.
- **Formatting & Warnings**: Format C++ changes with `.clang-format` and ensure clean compilation under `-Wall -Wextra -Wpedantic` with zero new warnings.

## Development Workflow

1. Fork the repository under `https://github.com/itzabhishekgour/TinexusShell` and create a topic branch (`feat/...`, `fix/...`, `docs/...`).
2. Configure and build in an out-of-tree directory:
   ```bash
   cmake -B build/debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
   cmake --build build/debug -j$(nproc)
   ctest --test-dir build/debug --output-on-failure
   ```
3. Run relevant offscreen QML checks (`QT_QPA_PLATFORM=offscreen`) when modifying `src/*/qml/` or Qt bridges.
4. Keep pull requests focused, avoid committing build outputs, `.iso` images, logs, or screenshots, and explain how changes were verified.

## Licensing

Contributions follow the per-directory licensing split documented in [`LICENSE`](LICENSE):
- Core compositor, daemons, and applications: **GPL-2.0-or-later**
- SDKs, `src/common/`, and Tinexus-authored Wayland protocols: **Apache-2.0**
