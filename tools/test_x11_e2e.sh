#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs test_x11_client against an isolated headless tinexus-comp + XWayland instance.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build/debug}"
COMP_BIN="${TINEXUS_COMP_BIN:-$BUILD_DIR/bin/tinexus-comp}"
X11_BIN="${TINEXUS_X11_CLIENT_BIN:-$BUILD_DIR/bin/test_x11_client}"

if [ ! -x "$COMP_BIN" ]; then
    echo "[FATAL] tinexus-comp binary not found or not executable: $COMP_BIN" >&2
    exit 1
fi
if [ ! -x "$X11_BIN" ]; then
    echo "[FATAL] test_x11_client binary not found or not executable: $X11_BIN" >&2
    exit 1
fi

SANDBOX="$(mktemp -d "${TMPDIR:-/tmp}/tinexus-x11-e2e-XXXXXX")"
COMP_PID=""
X11_PID=""
cleanup() {
    echo "[CLEANUP] Stopping processes..."
    if [ -n "$X11_PID" ]; then
        kill -TERM "$X11_PID" 2>/dev/null || true
        wait "$X11_PID" 2>/dev/null || true
    fi
    if [ -n "$COMP_PID" ]; then
        kill -TERM "$COMP_PID" 2>/dev/null || true
        for _ in $(seq 1 20); do
            kill -0 "$COMP_PID" 2>/dev/null || break
            sleep 0.1
        done
        kill -KILL "$COMP_PID" 2>/dev/null || true
        wait "$COMP_PID" 2>/dev/null || true
    fi
    rm -rf "$SANDBOX"
}
trap cleanup EXIT INT TERM

mkdir -p -m 0700 \
    "$SANDBOX/runtime/tinexus" \
    "$SANDBOX/home" \
    "$SANDBOX/config/tinexus" \
    "$SANDBOX/data" \
    "$SANDBOX/state" \
    "$SANDBOX/cache"
printf 'resolution = "1280x720"\ndisplay_scale = 1.0\n' > "$SANDBOX/config/tinexus/settings.toml"

COMP_LOG="$SANDBOX/comp_x11.log"
X11_LOG="$SANDBOX/x11_client.log"
CAPTURE_PNG="$SANDBOX/x11_capture.png"

echo "[STEP 1] Starting isolated headless tinexus-comp..."
env -i \
    PATH="$PATH" \
    HOME="$SANDBOX/home" \
    LC_ALL="C.UTF-8" \
    XDG_RUNTIME_DIR="$SANDBOX/runtime" \
    XDG_CONFIG_HOME="$SANDBOX/config" \
    XDG_DATA_HOME="$SANDBOX/data" \
    XDG_STATE_HOME="$SANDBOX/state" \
    XDG_CACHE_HOME="$SANDBOX/cache" \
    DBUS_SESSION_BUS_ADDRESS="unix:path=$SANDBOX/runtime/no-session-bus" \
    DBUS_SYSTEM_BUS_ADDRESS="unix:path=$SANDBOX/runtime/no-system-bus" \
    WLR_BACKENDS="headless" \
    WLR_HEADLESS_OUTPUTS="1" \
    WLR_RENDERER="${WLR_RENDERER:-pixman}" \
    WLR_LIBINPUT_NO_DEVICES="1" \
    "$COMP_BIN" > "$COMP_LOG" 2>&1 &
COMP_PID=$!

echo "[STEP 2] Waiting for Wayland socket and sandbox tinexus/env..."
WL_SOCK=""
for _ in $(seq 1 40); do
    if [ -z "$WL_SOCK" ]; then
        for candidate in "$SANDBOX/runtime"/wayland-*; do
            [ -S "$candidate" ] && WL_SOCK="$(basename "$candidate")" && break
        done
    fi
    if [ -n "$WL_SOCK" ] && [ -f "$SANDBOX/runtime/tinexus/env" ]; then
        break
    fi
    kill -0 "$COMP_PID" 2>/dev/null || break
    sleep 0.25
done

if [ -z "$WL_SOCK" ] || [ ! -f "$SANDBOX/runtime/tinexus/env" ]; then
    echo "[ERROR] Wayland socket or tinexus/env was not created!" >&2
    cat "$COMP_LOG" >&2
    exit 1
fi

echo "[STEP 3] Loading DISPLAY safely from sandbox tinexus/env..."
# shellcheck disable=SC1091
. "$SCRIPT_DIR/tinexus-load-env"
tinexus_load_env "$SANDBOX/runtime/tinexus/env" "$(id -u)"
echo "Inherited DISPLAY: ${DISPLAY:-}"
if [ -z "${DISPLAY:-}" ]; then
    echo "[ERROR] DISPLAY is empty!" >&2
    cat "$COMP_LOG" >&2
    exit 1
fi

echo "[STEP 4] Launching real X11 client (test_x11_client)..."
env -i \
    PATH="$PATH" \
    HOME="$SANDBOX/home" \
    XDG_RUNTIME_DIR="$SANDBOX/runtime" \
    DISPLAY="$DISPLAY" \
    "$X11_BIN" --timeout 10 > "$X11_LOG" 2>&1 &
X11_PID=$!

echo "[STEP 5] Waiting for XWayland client to map..."
MAPPED=0
for _ in $(seq 1 40); do
    if grep -q "Toplevel mapped" "$COMP_LOG" 2>/dev/null; then
        MAPPED=1
        break
    fi
    kill -0 "$COMP_PID" 2>/dev/null || break
    sleep 0.25
done

if [ "$MAPPED" -eq 0 ]; then
    echo "[ERROR] X11 window was not mapped in time!" >&2
    echo "=== Compositor Log ===" >&2
    cat "$COMP_LOG" >&2
    echo "=== X11 Client Log ===" >&2
    cat "$X11_LOG" >&2
    exit 1
fi

sleep 0.5
echo "[STEP 6] Compositor XWayland logs:"
grep -E "\[XWayland\]" "$COMP_LOG" || true

if command -v grim >/dev/null 2>&1; then
    echo "[STEP 7] Capturing frame buffer via grim screencopy..."
    env -i \
        PATH="$PATH" \
        XDG_RUNTIME_DIR="$SANDBOX/runtime" \
        WAYLAND_DISPLAY="$WL_SOCK" \
        grim "$CAPTURE_PNG"
    test -s "$CAPTURE_PNG"
    echo "[SUCCESS] X11 window captured inside sandbox ($(stat -c%s "$CAPTURE_PNG") bytes)."
else
    echo "[INFO] grim not installed; skipped optional screencopy capture."
fi

echo "[ALL CHECKS PASSED] Real X11 client rendered via XWayland!"
