#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs test_session_lock_security against an isolated headless tinexus-comp instance.
set -euo pipefail

echo "=== Running Tinexus Session Lock Security Test ==="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build/debug}"
COMP_BIN="${TINEXUS_COMP_BIN:-$BUILD_DIR/bin/tinexus-comp}"
CLIENT_BIN="${TINEXUS_LOCK_SECURITY_BIN:-$BUILD_DIR/bin/test_session_lock_security}"

if [ ! -x "$COMP_BIN" ]; then
    echo "[FATAL] tinexus-comp binary not found or not executable: $COMP_BIN" >&2
    exit 1
fi
if [ ! -x "$CLIENT_BIN" ]; then
    echo "[FATAL] test_session_lock_security binary not found or not executable: $CLIENT_BIN" >&2
    exit 1
fi

SANDBOX="$(mktemp -d "${TMPDIR:-/tmp}/tinexus-lock-sec-XXXXXX")"
COMP_PID=""
cleanup() {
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
    "$SANDBOX/runtime" \
    "$SANDBOX/home" \
    "$SANDBOX/config/tinexus" \
    "$SANDBOX/data" \
    "$SANDBOX/state" \
    "$SANDBOX/cache"
printf 'resolution = "1280x720"\ndisplay_scale = 1.0\n' > "$SANDBOX/config/tinexus/settings.toml"

COMP_LOG="$SANDBOX/comp_lock_test.log"

echo "[1/3] Starting tinexus-comp in isolated headless mode..."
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
    WLR_LIBINPUT_NO_DEVICES="1" \
    WLR_RENDERER="${WLR_RENDERER:-pixman}" \
    "$COMP_BIN" > "$COMP_LOG" 2>&1 &
COMP_PID=$!

echo "[2/3] Waiting for Wayland socket..."
WL_SOCK=""
for _ in $(seq 1 50); do
    for candidate in "$SANDBOX/runtime"/wayland-*; do
        [ -S "$candidate" ] && WL_SOCK="$(basename "$candidate")" && break
    done
    [ -n "$WL_SOCK" ] && break
    kill -0 "$COMP_PID" 2>/dev/null || break
    sleep 0.1
done

if [ -z "$WL_SOCK" ]; then
    echo "[FATAL] tinexus-comp failed to initialize Wayland socket!" >&2
    cat "$COMP_LOG" >&2
    exit 1
fi
echo "[+] Compositor is up (PID: $COMP_PID, Socket: $WL_SOCK)"

echo "[3/3] Executing security verification client..."
EXIT_CODE=0
env -i \
    PATH="$PATH" \
    HOME="$SANDBOX/home" \
    XDG_RUNTIME_DIR="$SANDBOX/runtime" \
    WAYLAND_DISPLAY="$WL_SOCK" \
    "$CLIENT_BIN" || EXIT_CODE=$?

if [ "$EXIT_CODE" -eq 0 ]; then
    echo ">>> TEST SUCCESS: SESSION LOCK SECURITY VERIFICATION PASSED <<<"
else
    echo ">>> TEST FAILED with exit code $EXIT_CODE <<<" >&2
    echo "--- Compositor Log Snippet ---" >&2
    tail -n 30 "$COMP_LOG" >&2
fi

exit "$EXIT_CODE"
