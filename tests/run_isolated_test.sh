#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs a single CTest command inside an isolated temporary XDG/HOME/IPC/D-Bus sandbox
# so tests can never touch the live desktop session, Wayland socket, or user settings.
set -euo pipefail

if [ "$#" -lt 1 ]; then
    echo "Usage: run_isolated_test.sh <command> [args...]" >&2
    exit 2
fi

# Keep LD_PRELOAD out of helper coreutils (e.g. Rust mktemp triggers LSan under global libasan preload).
# Prefer TINEXUS_TEST_LD_PRELOAD so wrapper shells (bash) are not preloaded either.
ORIG_LD_PRELOAD_SET=0
ORIG_LD_PRELOAD=""
if [ "${TINEXUS_TEST_LD_PRELOAD+x}" = "x" ]; then
    ORIG_LD_PRELOAD_SET=1
    ORIG_LD_PRELOAD="$TINEXUS_TEST_LD_PRELOAD"
elif [ "${LD_PRELOAD+x}" = "x" ]; then
    ORIG_LD_PRELOAD_SET=1
    ORIG_LD_PRELOAD="$LD_PRELOAD"
fi
unset LD_PRELOAD

SANDBOX="$(mktemp -d "${TMPDIR:-/tmp}/tinexus-test-XXXXXX")"
cleanup() {
    unset LD_PRELOAD
    rm -rf "$SANDBOX"
}
trap cleanup EXIT
trap 'cleanup; exit 130' INT
trap 'cleanup; exit 143' TERM

mkdir -p -m 0700 \
    "$SANDBOX/runtime" \
    "$SANDBOX/home" \
    "$SANDBOX/config" \
    "$SANDBOX/data" \
    "$SANDBOX/state" \
    "$SANDBOX/cache" \
    "$SANDBOX/render"

unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY XAUTHORITY SSH_AUTH_SOCK PIPEWIRE_REMOTE TINEXUS_IPC_SOCKET TINEXUS_COMP_CMD

export XDG_RUNTIME_DIR="$SANDBOX/runtime"
export HOME="$SANDBOX/home"
export XDG_CONFIG_HOME="$SANDBOX/config"
export XDG_DATA_HOME="$SANDBOX/data"
export XDG_STATE_HOME="$SANDBOX/state"
export XDG_CACHE_HOME="$SANDBOX/cache"
export TINEXUS_RENDER_OUT_DIR="$SANDBOX/render"

# Point D-Bus and audio at nonexistent sandbox paths so fallback helpers cannot hit /run/user/<uid>.
export DBUS_SESSION_BUS_ADDRESS="unix:path=$SANDBOX/runtime/no-session-bus"
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$SANDBOX/runtime/no-system-bus"
export PULSE_SERVER="unix:$SANDBOX/runtime/no-pulse"

# Run without exec so the EXIT trap always deletes the sandbox directory.
rc=0
if [ "$ORIG_LD_PRELOAD_SET" -eq 1 ]; then
    LD_PRELOAD="$ORIG_LD_PRELOAD" "$@" || rc=$?
else
    "$@" || rc=$?
fi
exit "$rc"
