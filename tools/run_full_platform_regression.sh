#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs isolated unit checks and live headless tinexus-comp regression checks
# without touching /workspace, /mnt/rootfs, real HOME, real XDG_RUNTIME_DIR, or displays.
set -euo pipefail

echo "================================================================================"
echo "          TINEXUS PLATFORM FULL REGRESSION VERIFICATION SUITE                   "
echo "================================================================================"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build/debug}"
export BUILD_DIR
export TINEXUS_COMP_BIN="${TINEXUS_COMP_BIN:-$BUILD_DIR/bin/tinexus-comp}"

PASS_COUNT=0
FAIL_COUNT=0
SKIP_COUNT=0

record_pass() {
    echo "[PASS] $1"
    PASS_COUNT=$((PASS_COUNT + 1))
}

record_fail() {
    echo "[FAIL] $1"
    FAIL_COUNT=$((FAIL_COUNT + 1))
}

record_skip() {
    echo "[SKIP] $1"
    SKIP_COUNT=$((SKIP_COUNT + 1))
}

run_isolated() {
    bash "$REPO_ROOT/tests/run_isolated_test.sh" "$@"
}

# ─────────────────────────────────────────────────────────────────────────────
# 1. Global Input & Shortcut Routing Unit Test
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "--- 1. ShortcutEngine Routing ---"
if [ -x "$BUILD_DIR/bin/unit_test_shortcut_engine" ]; then
    if run_isolated "$BUILD_DIR/bin/unit_test_shortcut_engine" >/dev/null 2>&1; then
        record_pass "unit_test_shortcut_engine passed"
    else
        record_fail "unit_test_shortcut_engine failed"
    fi
else
    record_skip "unit_test_shortcut_engine not built in $BUILD_DIR/bin"
fi

# ─────────────────────────────────────────────────────────────────────────────
# 2. Universal Audio Configuration Checks
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "--- 2. Universal Audio Configuration ---"
if grep -q "dsp_driver=0" "$REPO_ROOT/tools/package_tinexus_debs.sh"; then
    record_pass "package_tinexus_debs.sh: dsp_driver=0 configured"
else
    record_fail "package_tinexus_debs.sh: dsp_driver=0 missing"
fi

if grep -q "dsp_driver=0" "$REPO_ROOT/tools/build_release_iso.sh"; then
    record_pass "build_release_iso.sh: dsp_driver=0 configured"
else
    record_fail "build_release_iso.sh: dsp_driver=0 missing"
fi

if grep -q "pipewire" "$REPO_ROOT/src/session/main.cpp"; then
    record_pass "tinexus-session: PipeWire supervision present"
else
    record_fail "tinexus-session: PipeWire supervision missing"
fi

# ─────────────────────────────────────────────────────────────────────────────
# 3. Core Unit Tests & Window State Machine
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "--- 3. Core Unit Tests & Window State Machine ---"
for t in unit_test_common unit_test_serviced unit_test_searchd unit_test_wifi_contracts test_window_state_machine; do
    if [ -x "$BUILD_DIR/bin/$t" ]; then
        if run_isolated "$BUILD_DIR/bin/$t" >/dev/null 2>&1; then
            record_pass "$t passed"
        else
            record_fail "$t failed"
        fi
    else
        record_skip "$t not built in $BUILD_DIR/bin"
    fi
done

# ─────────────────────────────────────────────────────────────────────────────
# 4. Live Headless Compositor Checks (replaces stale build/comp_*.log greps)
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "--- 4. Live Headless Compositor Checks ---"
if [ -x "$TINEXUS_COMP_BIN" ]; then
    if python3 "$REPO_ROOT/tests/integration/test_wayland_unique_globals.py" >/dev/null 2>&1; then
        record_pass "test_wayland_unique_globals.py (live headless tinexus-comp)"
    else
        record_fail "test_wayland_unique_globals.py failed"
    fi

    if [ -x "$BUILD_DIR/bin/test_session_lock_security" ]; then
        if bash "$REPO_ROOT/tools/run_session_lock_security_test.sh" >/dev/null 2>&1; then
            record_pass "run_session_lock_security_test.sh (live headless ext-session-lock-v1)"
        else
            record_fail "run_session_lock_security_test.sh failed"
        fi
    else
        record_skip "test_session_lock_security not built in $BUILD_DIR/bin"
    fi

    if [ -x "$BUILD_DIR/bin/test_x11_client" ]; then
        if bash "$REPO_ROOT/tools/test_x11_e2e.sh" >/dev/null 2>&1; then
            record_pass "test_x11_e2e.sh (live headless XWayland + X11 client)"
        else
            record_fail "test_x11_e2e.sh failed"
        fi
    else
        record_skip "test_x11_client not built in $BUILD_DIR/bin"
    fi
else
    record_fail "tinexus-comp missing from $TINEXUS_COMP_BIN"
fi

# ─────────────────────────────────────────────────────────────────────────────
# 5. Binary Integrity
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "--- 5. Binary Integrity ($BUILD_DIR/bin) ---"
for b in tinexus-comp tinexus-session tinexus-serviced tinexus-monitor tinexus-settings-ui tinexus-files tinexus-launcher tinexus-dock tinexus-shell tinexus-wallpaper tinexus-notifications; do
    if [ -x "$BUILD_DIR/bin/$b" ]; then
        record_pass "Binary $b executable"
    else
        record_fail "Binary $b missing from $BUILD_DIR/bin"
    fi
done

echo ""
echo "--- Uncovered by this script (see CTest / KI-025) ---"
echo "  - Cursor shake animation"
echo "  - DnD / paste synthesis"
echo "  - Native CSD/SSD checks for firefox, foot, vlc, xeyes"
echo "  - Real-hardware DRM output hot-unplug & hybrid-GPU projection switching"
echo "  (Use CTest integration_test_comp_* for multi-output, mirror, gestures, lock, and shutdown.)"

echo "================================================================================"
echo "REGRESSION RESULTS: $PASS_COUNT PASSED, $FAIL_COUNT FAILED, $SKIP_COUNT SKIPPED"
echo "================================================================================"

if [ "$FAIL_COUNT" -gt 0 ]; then
    exit 1
fi
exit 0
