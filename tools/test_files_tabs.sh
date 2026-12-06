#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ============================================================================
# test_files_tabs.sh — Multi-Tab Navigation: Multi-Tab Navigation Verification
#
# Builds test-files-tabs in rootfs chroot and executes all 5 verification checks:
#   TAB-1: Initial State & Tab Invariants
#   TAB-2: Create Tab (Ctrl+T) & Independent Path Isolation
#   TAB-3: Independent History, View Mode, and Sort State Per Tab
#   TAB-4: Close Tab (Ctrl+W) & Seamless Focus Transition
#   TAB-5: Bounds Checking & Rapid Switching
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(dirname "$SCRIPT_DIR")"
LOG_FILE="${WORKSPACE}/build/files_suite_4.log"
ARTIFACTS_DIR="${ARTIFACTS_OUT:-/tmp/tinexus-artifacts}"

mkdir -p "${WORKSPACE}/build"

echo "======================================================================"
echo "  Tinexus Multi-Tab Navigation: Multi-Tab Navigation Automated Gate"
echo "  $(date -u '+%Y-%m-%dT%H:%M:%SZ')"
echo "======================================================================"

# ── 1. Ensure mounts ────────────────────────────────────────────────────────
echo ""
echo "[1/4] Ensuring rootfs mounts..."
bash "${WORKSPACE}/tools/ensure_mounts.sh"
echo "[+] Mounts OK"

# ── 2. Verify source ────────────────────────────────────────────────────────
echo ""
echo "[2/4] Verifying source files in chroot..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/bin:/bin ls /workspace/src/files/test_files_tabs.cpp 2>&1 && echo "[+] test_files_tabs.cpp visible in chroot"

# ── 3. Build test-files-tabs target ──────────────────────────────────────
echo ""
echo "[3/4] Building test-files-tabs and tinexus-files..."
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
    cmake --build build/debug --target test-files-tabs tinexus-files -j\$(nproc) 2>&1
    echo '[+] Build SUCCESS'
    ls -lh /workspace/build/debug/bin/test-files-tabs /workspace/build/debug/bin/tinexus-files
" 2>&1 | tee "${LOG_FILE}"

# ── 4. Run Verification Suite ───────────────────────────────────────
echo ""
echo "[4/4] Executing automated test suite in chroot..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin /usr/bin/bash -c "
    set -euo pipefail
    export QT_QPA_PLATFORM=offscreen
    export XDG_DATA_HOME=/root/.local/share
    export HOME=/root
    /workspace/build/debug/bin/test-files-tabs
" 2>&1 | tee -a "${LOG_FILE}"

echo ""
echo "======================================================================"
echo "  [ALL PHASE 4 CHECKS PASSED] Log written to: ${LOG_FILE}"
echo "======================================================================"

# Copy log to artifacts if accessible
if [ -d "${ARTIFACTS_DIR}" ]; then
    cp -f "${LOG_FILE}" "${ARTIFACTS_DIR}/files_suite_4.log" 2>/dev/null || true
    echo "[+] Log copied to artifacts directory: files_suite_4.log"
fi
