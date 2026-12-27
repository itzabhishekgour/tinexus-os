# Building & Packaging Tinexus OS

## Supported Build Environments

| Environment | Status | Notes |
|---|---|---|
| **Ubuntu 26.04 (Resolute) / Tinexus Build Rootfs** | Supported | Ships `wlroots-0.19`, Qt `6.10.x`, `LayerShellQt` (Qt 6), `PolkitQt6-1`, `libvterm`. |
| **Ubuntu 24.04 LTS (Noble)** | Partial / Not Supported for Full Build | Apt repositories only provide `libwlroots-dev` (`0.17.x`) and Qt 5 `liblayershellqtinterface-dev` (`5.27.x`), whereas [`src/comp/CMakeLists.txt`](../src/comp/CMakeLists.txt) requires `wlroots-0.19` and shell components target Qt 6 `LayerShellQt`. |

---

## Dependencies

Install toolchain and platform libraries (Resolute / Ubuntu package names):

```bash
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential cmake ninja-build pkg-config \
  wayland-protocols libwayland-dev libwayland-bin \
  libwlroots-0.19-dev libdrm-dev libgbm-dev libegl-dev libgles2-mesa-dev \
  libvulkan-dev libxkbcommon-dev libpixman-1-dev libinput-dev libudev-dev \
  libseat-dev libdisplay-info-dev libliftoff-dev \
  libxcb1-dev libxcb-composite0-dev libxcb-ewmh-dev libxcb-icccm4-dev \
  libxcb-errors-dev libxcb-res0-dev libxcb-xfixes0-dev \
  libsystemd-dev libsqlite3-dev libssl-dev libpam0g-dev libcurl4-openssl-dev \
  qt6-base-dev qt6-base-private-dev qt6-declarative-dev qt6-wayland-dev qt6-svg-dev \
  qt6-wayland-private-dev qml6-module-qtquick-shapes qml6-module-qtquick-effects \
  layer-shell-qt liblayershellqtinterface-dev \
  libpolkit-qt6-1-dev libvterm-dev
```

*(If `ninja-build` is not installed in a minimal chroot, omit `-G Ninja` so CMake uses `Unix Makefiles`.)*

---

## Configuring & Building Out-of-Tree

In-source builds are forbidden by [`CMakeLists.txt`](../CMakeLists.txt).

```bash
# 1. Configure (or use `cmake --preset debug` when Ninja is installed)
cmake -B build/debug -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON

# 2. Build all targets
cmake --build build/debug -j"$(nproc)"
```

### Build Options

| Option | Default | Effect |
|---|---|---|
| `BUILD_TESTING` | `ON` | Enables `tests/` targets and `ctest` registration. |
| `TINEXUS_ENABLE_SANITIZERS` | `OFF` | Adds `-fsanitize=address,undefined` via `tinexus_sanitizers`. |
| `TINEXUS_WARNINGS_AS_ERRORS` | `OFF` | Adds `-Werror` to `tinexus_warnings`. |
| `TINEXUS_ENABLE_LTO` | `OFF` | Enables LTO in Release builds. |
| `TINEXUS_BUILD_QT_APPS` | `OFF` | Enables `tests/qt6_popup_test` (core `src/` Qt apps build whenever `Qt6` is discovered). |
| `ENABLE_LEGACY_IPCD` | `ON` | Builds `src/ipcd/` (`tinexus-ipcd`). |

---

## Running Tests

```bash
# Full CTest suite (headless/offscreen Qt tests work without a live display)
ctest --test-dir build/debug --output-on-failure

# Unit tests only
ctest --test-dir build/debug --output-on-failure -R "^unit_"

# QML static verification
/usr/lib/qt6/bin/qmllint -I /usr/lib/x86_64-linux-gnu/qt6/qml -I src/common/qml src/shell/qml/*.qml
```

Note: Terminal PTY tests (`integration_test_terminal`, `unit_test_qt_app_fixes`) require a mounted `/dev/pts` inside chroot containers.

---

## Debian Packages, APT Repo, & Live ISO

```bash
# Package core, compositor, desktop shell, and app .debs into build/debs/
BIN_DIR=build/debug/bin LIB_DIR=build/debug/lib bash tools/package_tinexus_debs.sh

# Generate static APT repository metadata under build/apt-repo/
bash tools/build_apt_repo.sh

# Incremental ISO rebuild (run from WSL/Linux host with /mnt/rootfs setup)
sudo bash tools/update_system_iso.sh
```

---

## Snap-Free Policy, Chromium, & Opting Back Into Snap

Tinexus ships snap-free by default (`data/apt/tinexus-no-snap`, installed to `/etc/apt/preferences.d/tinexus-no-snap` via `tinexus-core` and the ISO builder). It pins `snapd` and Ubuntu's transitional Chromium snap-stub packages (`chromium`, `chromium-browser`, `chromium-chromedriver`, `chromium-codecs-ffmpeg`, `chromium-codecs-ffmpeg-extra` from `o=Ubuntu`) to priority `-1`.

With the pin active, `apt install chromium` outputs:

```
Package chromium is a virtual package provided by:
  chromium-browser 2:1snap1-0ubuntu4 [Not candidate version]

E: Package 'chromium' has no installation candidate
```

### Installing Chromium Without Snap
- **Flatpak:** `sudo apt install flatpak && flatpak remote-add --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo && flatpak install flathub org.chromium.Chromium`
- **Alternative Chromium-based browser (native `.deb`):** install Google Chrome or another vendor's official `.deb` repository.

### Opting Back Into Snap (Optional)
If you intentionally want Ubuntu Snap packages, remove or rename the pin file (note `tinexus-core` treats it as a `conffile`, so deleting or commenting it out persists across upgrades):

```bash
sudo mv /etc/apt/preferences.d/tinexus-no-snap /etc/apt/preferences.d/tinexus-no-snap.disabled
sudo apt update
sudo apt install snapd
```
