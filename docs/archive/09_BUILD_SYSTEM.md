# Tinexus Platform -- Build System & Packaging Guide

> **Document:** `09_BUILD_SYSTEM.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `04_FOLDER_STRUCTURE.md`, `00_ARCHITECTURE_REVIEW.md`

---

## Table of Contents

1. [Build System Overview & Rules](#1-build-system-overview--rules)
2. [Compiler & C++20 Configuration](#2-compiler--c20-configuration)
3. [Qt 6 / QML & Wayland Stack Requirements](#3-qt-6--qml--wayland-stack-requirements)
4. [Monorepo CMake Hierarchy (`CMakeLists.txt` & `src/`)](#4-monorepo-cmake-hierarchy-cmakelists-txt--src)
5. [Dependencies Matrix & Fallbacks](#5-dependencies-matrix--fallbacks)
6. [CMake Presets (`CMakePresets.json`)](#6-cmake-presets-cmakepresetsjson)
7. [Continuous Integration (`.github/workflows/ci.yml`)](#7-continuous-integration-githubworkflowsciyml)
8. [Modular Debian (`.deb`) Packaging & APT OTA Repository](#8-modular-debian-deb-packaging--apt-ota-repository)
9. [Hybrid Bootable ISO Construction (`tools/build_release_iso.sh`)](#9-hybrid-bootable-iso-construction-toolsbuild_release_isosh)
10. [Developer Environment Setup](#10-developer-environment-setup)

---

## 1. Build System Overview & Rules

Tinexus builds with **CMake 3.28+**, **Ninja**, and **C++20** (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`).

Core build rules matching `AGENTS.md`:
- Explicit source lists in every `CMakeLists.txt` for Tinexus code (never `file(GLOB ...)` for Tinexus targets).
- Out-of-tree build directories only (`build/debug`, `build/release`, `build/ci`, `build/release_iso`).
- Standardized warning and sanitizer interface targets (`tinexus_warnings`, `tinexus_sanitizers`) defined cleanly at the root `CMakeLists.txt`.
- Non-UI core daemons (`comp`, `serviced`, `searchd`, `settings`, `notifications`, `clipd`, `wallpaper`, `session`, `guard`, `screenshot`, `splash`, `ipcd`) MUST NEVER link `Qt6::*`.

---

## 2. Compiler & C++20 Configuration

| Compiler / Toolchain | Support Status | Notes |
|---|---|---|
| **GCC (13.0+)** | Supported (Primary) | Ubuntu 24.04+ / Resolute toolchain |
| **Clang (16.0+)** | Supported | Compatible C++20 toolchain |
| **MSVC / Non-Linux Toolchains** | Not Supported | Linux/Wayland platform only |

Root `CMakeLists.txt` options:
- `TINEXUS_ENABLE_SANITIZERS` (`OFF` by default; `ON` in `ci` preset -> `-fsanitize=address,undefined`)
- `TINEXUS_WARNINGS_AS_ERRORS` (`OFF` by default; `ON` in `ci` preset -> adds `-Werror`)
- `TINEXUS_ENABLE_LTO` (`ON` in `release` preset)
- `BUILD_TESTING` (`ON` in `base`/`debug`/`ci`, `OFF` in `release`)
- `TINEXUS_BUILD_QT_APPS` (`ON` by default)
- `ENABLE_LEGACY_IPCD` (`ON` in `src/CMakeLists.txt`)

---

## 3. Qt 6 / QML & Wayland Stack Requirements

| Dependency | Usage | Required Status |
|---|---|---|
| `wlroots-0.19` (`wlroots-0.18` fallback) | Wayland compositor (`tinexus-comp`) | Required for compositor |
| `wayland-server` / `wayland-client` / `wayland-scanner` | Wayland IPC & protocol code generation | Required |
| `Qt 6` (`Core`, `Gui`, `Quick`, `Qml`, `Widgets`, `Svg`, `DBus`, `Network`, `WaylandClient`, `QuickControls2`) | Shell pillars and first-party GUI apps | Required when `TINEXUS_BUILD_QT_APPS=ON` |
| `LayerShellQt` (`LayerShellQt::Interface`) | Anchored top bar, dock, launcher, lock, overlays | Required for desktop shell surfaces |
| `PolkitQt6-1` | Graphical authentication agent (`tinexus-polkit-agent`) | Required for Polkit GUI agent |

Root `CMakeLists.txt` probes `wlroots` globally (`pkg_check_modules`) and delegates `Qt6` `find_package` calls cleanly to individual UI component subdirectories so pure C++20 daemon builds never require Qt headers.

---

## 4. Monorepo CMake Hierarchy (`CMakeLists.txt` & `src/`)

Root `CMakeLists.txt` (`project(TinexusPlatform ... HOMEPAGE_URL "https://github.com/itzabhishekgour/TinexusShell")`) reads `VERSION` (`0.1.0`) and loads:
1. `protocols/` (`tinexus_protocols`, `tinexus_protocols_client`)
2. `src/` (29 subdirectories across core infrastructure, shell UI, and desktop applications)
3. `sdk/` (`tinexus-sdk`, `hello_sdk`)
4. `tools/` (`tinexus-search-bench`, `tinexusctl`, `tinexus-comp-inspector`)
5. `tests/` (`unit_test_*`, `integration_test_*`, `smoke_*`, `tests/tier1_gate/`, `tests/qt6_popup_test/`)

Installed targets place user executables in `bin/` (default `/usr/bin` when packaged into `.deb`s) and shared libraries (`libtinexus_common`, `libtinexus-sdk`) in `lib/` (`/usr/lib/x86_64-linux-gnu/`).

---

## 5. Dependencies Matrix & Fallbacks

| Library / Header | Location / Discovery | Notes |
|---|---|---|
| `wlroots-0.19`, `wayland-*`, `libdrm`, `gbm`, `egl`, `GLESv2`, `vulkan`, `pixman-1`, `xkbcommon`, `libinput`, `libudev`, `libsystemd` | `PkgConfig` | Core Wayland compositor, hardware probing & `sd-bus` |
| `OpenSSL::Crypto` | `find_package(OpenSSL REQUIRED)` | Ed25519 + SHA-256 verification (`src/guard/`) |
| `libpam` | `find_library(pam)` | PAM authentication (`src/lock/`, `src/settings-ui/`) |
| `SQLite::SQLite3` | `find_package(SQLite3 REQUIRED)` | Unit test store checks (`tests/`) |
| `vterm` (`libvterm`) | `pkg_check_modules` or `FetchContent` (`neovim/libvterm`) fallback | VT100 terminal emulation (`src/terminal/`) |
| `stb_image.h` (v2.30), `stb_truetype.h` (v1.26) | Vendored headers in `src/common/include/common/` & `src/wallpaper/` | Pure C/C++ image/glyph utilities (Public Domain / MIT) |

See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) for license compatibility across all dependencies.

---

## 6. CMake Presets (`CMakePresets.json`)

| Preset | Build Type | Sanitizers | `-Werror` | LTO | Tests | Output Dir |
|---|---|---|---|---|---|---|
| `debug` | `Debug` | `OFF` | `OFF` | `OFF` | `ON` | `build/debug` |
| `release` | `Release` | `OFF` | `OFF` | `ON` | `OFF` | `build/release` |
| `ci` | `Debug` | `ON` | `ON` | `OFF` | `ON` | `build/ci` |

Test preset: `unit` runs tests matching `unit_.*` against `debug`.

```bash
cmake --preset ci
cmake --build --preset ci -j"$(nproc)"
ctest --test-dir build/ci --output-on-failure -R "unit_test_|test_"
```

---

## 7. Continuous Integration (`.github/workflows/ci.yml`)

Automated GitHub Actions workflow runs `build-and-test` on `ubuntu-24.04`:
1. Installs toolchain & development headers (`cmake`, `ninja-build`, `pkg-config`, `wayland-protocols`, `libwayland-dev`, `libsystemd-dev`, `libsqlite3-dev`, `libssl-dev`, `libpam0g-dev`, `libdrm-dev`, `libgbm-dev`, `libvulkan-dev`, `qt6-*-dev`, etc.).
2. Configures CMake with `-G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON`.
3. Builds unit test binaries (`unit_test_common`, `unit_test_graphics_probe`, `unit_test_wifi_contracts`, `unit_test_searchd`, `unit_test_serviced`, `unit_test_clipd`, `unit_test_calc`, `unit_test_animation_manager`) and core platform daemons (`tinexus-serviced`, `tinexus-ipcd`, `tinexus-searchd`, `tinexus-settings`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-calc`).
4. Runs `ctest --test-dir build/ci --output-on-failure -R "unit_test_|test_"`.

---

## 8. Modular Debian (`.deb`) Packaging & APT OTA Repository

### 8.1 Debian Package Layout (`tools/package_tinexus_debs.sh`)

Produces four modular packages under `build/debs/`:
1. **`tinexus-core`**: `tinexus-serviced`, `tinexus-ipcd`, `tinexus-session`, `tinexus-searchd`, `tinexus-settings`, `tinexus-hardware-probe`, `tx-appimage`, `tinexus-session-prep`, shared `libtinexus*.so*`, SOF/logind system configs.
2. **`tinexus-compositor`**: `tinexus-comp`, `tinexus-splash`, `tinexus-comp-inspector`, `xdg-desktop-portal` configs, `72-tinexus-seat.rules`. Depends on `libwlroots-0.19`, `pipewire`, `xwayland`, `grim`, `slurp`, `wl-clipboard`.
3. **`tinexus-desktop`**: `tinexus-shell`, `tinexus-dock`, `tinexus-launcher`, `tinexus-lock`, `tinexus-switch-login` (`4755`), `tinexus-polkit-agent`, `tinexus-screencast-chooser`, `tinexus-wallpaper`, `tinexus-notifications`, `tinexus-clipd`, `tinexus-screenshot`, QML assets, `Inter` font, wallpapers, PAM, udev, Polkit rules.
4. **`tinexus-apps`**: `tinexus-settings-ui`, `tinexus-user-admin`, `tinexus-files`, `tinexus-about`, `tinexus-monitor`, `tinexus-terminal`, `tinexus-edit`, `tinexus-photos`, `tinexus-calc`, `tinexus-installer`, `.desktop` launchers, and Calamares dependencies.

Pre-packaging verification confirms zero legacy `txui` symbols and verified `libQt6Core` linkage on UI shell binaries.

### 8.2 Signed Static APT Repository (`tools/build_apt_repo.sh`)

Generates an APT archive (`dists/stable/main/binary-amd64/`, `pool/`, `Release`, `InRelease`, `Release.gpg`, and `tinexus-archive-keyring.gpg`) ready for static HTTPS hosting or OTA updates queried by `AptUpdateDialog.qml`.

### 8.3 Future Scope: Graphical Flatpak Store (`tinexus-store`)

Building and distributing sandboxed third-party software via **Flatpak** (`src/store/`) is deferred to future roadmap phases (`v1.2+`); OS system updates ship natively through `.deb` packages and APT.

---

## 9. Hybrid Bootable ISO Construction (`tools/build_release_iso.sh`)

`tools/build_release_iso.sh`:
1. Performs an isolated Release CMake build inside the target chroot toolchain (`build/release_iso`).
2. Bootstraps an **Ubuntu Resolute** `minbase` rootfs via `debootstrap`, installs SDDM Wayland, Calamares, PipeWire, NetworkManager, BlueZ, UDisks2, Mesa/Vulkan, Qt 6, `wlroots-0.19`, and `tinexus-*.deb` packages.
3. Configures GRUB2 (`x86_64-efi` + `i386-pc` El Torito), `tinexus-bwrap-shim`, kernel modules + `linux-firmware`, initramfs, and SquashFS image.
4. Outputs a dual UEFI/BIOS bootable `build/Tinexus-x86_64.iso`.

---

## 10. Developer Environment Setup

- Format C++ sources with `.clang-format`; keep static analysis clean under `.clang-tidy`.
- Test QML UI targets headlessly inside CI/Linux hosts with `QT_QPA_PLATFORM=offscreen`.
- Validate live desktop behavior under QEMU or hardware via `tools/test_live_e2e.py` and `tools/run_full_platform_regression.sh`.

---

*Document End: `09_BUILD_SYSTEM.md`*  
*Next: `10_ROADMAP.md`*
