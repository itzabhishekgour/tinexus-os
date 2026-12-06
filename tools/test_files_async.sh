#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ============================================================================
# test_files_async.sh — Async Engine Suite: Async File Operations & Telemetry
#
# Builds test-files-async in rootfs chroot and executes all 6 verification checks:
#   ASYNC-1: Main thread event loop latency (< 200ms) under 100MB copy
#   ASYNC-2: Monotonic progress & telemetry
#   ASYNC-3: SHA-256 bitwise file integrity
#   ASYNC-4: Cooperative cancellation & partial file removal
#   ASYNC-5: Safe collision auto-suffixing
#   ASYNC-6: Safe Trash integration
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(dirname "$SCRIPT_DIR")"
LOG_FILE="${WORKSPACE}/build/files_suite_2a.log"
ARTIFACTS_DIR="${ARTIFACTS_OUT:-/tmp/tinexus-artifacts}"

mkdir -p "${WORKSPACE}/build"

echo "======================================================================"
echo "  Tinexus Async Engine Suite: Async File Engine & GUI Non-Blocking Test"
echo "  $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
echo "======================================================================"

# ── 1. Ensure mounts ────────────────────────────────────────────────────────
echo ""
echo "[1/4] Ensuring rootfs mounts..."
bash "${WORKSPACE}/tools/ensure_mounts.sh"
echo "[+] Mounts OK"

# ── 2. Sync / Verify source ──────────────────────────────────────────────────
echo ""
echo "[2/4] Verifying source files in chroot..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/bin:/bin ls /workspace/src/files/test_files_async.cpp 2>&1 && echo "[+] test_files_async.cpp visible in chroot"

# ── 3. Build test-files-async target ───────────────────────────────────────
echo ""
echo "[3/4] Building test-files-async and tinexus-files..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin /usr/bin/bash -c "
    set -euo pipefail
    cd /workspace
    cmake \
        -DENABLE_LEGACY_IPCD=OFF \
        -DBUILD_TESTING=OFF \
        -DTINEXUS_ENABLE_SANITIZERS=OFF \
        -B build/debug \
        -S . \
        2>&1 | tail -5
    cmake --build build/debug --target test-files-async tinexus-files -j\$(nproc) 2>&1
    echo '[+] Build SUCCESS'
    ls -lh /workspace/build/debug/bin/test-files-async /workspace/build/debug/bin/tinexus-files
" 2>&1 | tee "${LOG_FILE}"

# ── 4. Run Verification Suite ───────────────────────────────────────
echo ""
echo "[4/4] Executing automated test suite in chroot..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin /usr/bin/bash -c "
    set -euo pipefail
    export QT_QPA_PLATFORM=offscreen
    export HOME=/root
    mkdir -p /root/.config/tinexus /root/.local/share/Trash/files
    /workspace/build/debug/bin/test-files-async 2>&1
" 2>&1 | tee -a "${LOG_FILE}"

TEST_EXIT=${PIPESTATUS[0]}

# Copy log to artifacts dir so it's accessible from Windows side
mkdir -p "${ARTIFACTS_DIR}"
cp -f "${LOG_FILE}" "${ARTIFACTS_DIR}/files_suite_2a.log" 2>/dev/null || true

echo ""
echo "======================================================================"
if [ "${TEST_EXIT}" -eq 0 ]; then
    echo "  PHASE 2A GATE: ALL VERIFICATIONS PASSED"
else
    echo "  PHASE 2A GATE: FAILED (exit code ${TEST_EXIT})"
    echo "  Full log: ${LOG_FILE}"
    exit 1
fi
echo "======================================================================"
