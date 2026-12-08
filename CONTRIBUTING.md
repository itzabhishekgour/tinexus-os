# Contributing to Tinexus OS

Thank you for helping improve **Tinexus OS ("Aura")**. Before submitting a pull request, read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md), [`docs/BUILDING.md`](docs/BUILDING.md), and [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md).

## Developer Certificate of Origin (DCO)

Every commit must include a DCO sign-off line certifying you have the right to submit the work under the license of the modified component(s):

```text
Signed-off-by: Your Name <you@example.com>
```

Use `git commit -s` when creating commits. Contributors retain copyright in their own contributions; the project copyright notice is listed in [`LICENSE`](LICENSE).

## Per-Component Licensing

Contributions are licensed under the license of the component directory they touch (see [`LICENSE`](LICENSE) and [`docs/THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md)). Never introduce GPL headers or code into `Apache-2.0` directories, and preserve upstream license headers in third-party files.

| Component / Path | License (SPDX) | Scope |
|---|---|---|
| Core compositor (`src/comp/`), platform daemons (`src/{serviced,ipcd,searchd,session,settings,notifications,clipd,wallpaper,guard,screenshot,splash}/`), shell & UI services (`src/{shell,dock,launcher,lock,polkit-agent,screencast-chooser,ui_helpers}/`), first-party apps (`src/{settings-ui,about,files,terminal,monitor,editor,photos,calc}/`), `CMakeLists.txt`, `Dockerfile`, `protocols/CMakeLists.txt`, `data/sddm/`, `tests/`, `tools/` | `GPL-2.0-or-later` ([`LICENSE-GPL-2.0`](LICENSE-GPL-2.0)) | Default license for core OS components, UI, tests, and tooling unless a file states otherwise. |
| `sdk/`, `src/sdk/`, `src/common/`, `src/indexer/`, `protocols/tinexus-global-shortcut-v1.xml`, `protocols/tinexus-shell-helper-v1.xml` | `Apache-2.0` ([`LICENSE-Apache-2.0`](LICENSE-Apache-2.0)) | Public SDK, shared libraries, indexer helpers, and Tinexus-authored Wayland protocols. |
| `src/dock/wayland/protocol/wlr-foreign-toplevel-management-unstable-v1-protocol.c` | `MIT` | Generated protocol glue retaining upstream license header. |
| `protocols/org-kde-kwin-blur.xml` | `LGPL-2.1-or-later` ([`LICENSES/LGPL-2.1-or-later.txt`](LICENSES/LGPL-2.1-or-later.txt)) | Third-party Wayland protocol specification. |
| `protocols/wlr-layer-shell-unstable-v1.xml`, `protocols/wlr-data-control-unstable-v1.xml`, `protocols/wlr-foreign-toplevel-management-unstable-v1.xml`, `protocols/xdg-shell.xml` | Upstream `MIT` / `ISC` / `HPND` | Upstream Wayland XML specifications (retain original headers). |
| `src/third_party/stb/` (`stb_image.h`, `stb_truetype.h`) | `Unlicense` / `MIT` | Vendored third-party headers. |
| `assets/fonts/` (`assets/fonts/LICENSE.txt`) & Tinexus assets (`assets/icons/`, `assets/logo/`, `assets/sounds/`, `assets/wallpaper/`) | `SIL OFL 1.1` (fonts) / `GPL-2.0-or-later` (Tinexus assets) | Fonts keep upstream `SIL OFL 1.1`; Tinexus icons, logos, sounds, and wallpapers use `GPL-2.0-or-later`. |

## Engineering Standards

- **C++20 Minimum:** All core binaries and Qt bridges use C++20.
- **Qt-Free Core Daemons:** `tinexus-comp`, `tinexus-session`, `tinexus-serviced`, `tinexus-ipcd`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-wallpaper`, `tinexus-screenshot`, `tinexus-splash`, and `tinexus-guard` must never depend on Qt.
- **No Shell Execution:** Never call `system()`, `popen()`, or pass user/external strings to `/bin/sh`; use `fork`/`exec*` with explicit `argv` vectors.
- **Atomic Configuration Writes:** Persist config files via `.tmp` -> `fsync()` -> `rename()`.
- **D-Bus Reverse-Domain Naming:** Register interfaces under `io.tinexus.shell.<Component>` in [`src/common/include/common/DBusNames.hpp`](src/common/include/common/DBusNames.hpp).
- **Formatting & Hygiene:** Format C++ with `.clang-format`, compile with warnings enabled, and never commit `build/` outputs, `.iso` artifacts, logs, debug screenshots, or machine-specific paths.

## Building & Running Tests

Builds target an **Ubuntu 26.04 (Resolute)** class `x86_64` environment providing `wlroots-0.19`, Qt 6, and Qt 6 `LayerShellQt`. Preset definitions live in [`CMakePresets.json`](CMakePresets.json) (`debug`, `release`, `ci`, and test preset `unit`), and helper packaging, ISO, and regression scripts live under [`tools/`](tools/). See [`docs/BUILDING.md`](docs/BUILDING.md) for the full dependency matrix.

```bash
# Configure and build using presets from CMakePresets.json (Ninja)
cmake --preset debug
cmake --build --preset debug

# Run registered unit tests (or run ctest --test-dir build/debug --output-on-failure)
ctest --preset unit --output-on-failure

# Strict sanitizer + -Werror preset matching CI
cmake --preset ci
cmake --build --preset ci
```

If `ninja-build` is unavailable, pass `-G "Unix Makefiles"` (for example `cmake -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON`). When changing packaging or runtime scripts, check the relevant scripts in [`tools/`](tools/) (such as `tools/package_tinexus_debs.sh`, `tools/build_apt_repo.sh`, and `tools/run_full_platform_regression.sh`).

## Security Reports

Do **not** open public GitHub issues for suspected security vulnerabilities. Report vulnerabilities privately per [`SECURITY.md`](SECURITY.md).
