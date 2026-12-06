#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# ============================================================================
# test_files_search.sh — File Operations & Undo: Search & Address Bar Verification
#
# Builds test-files-search in rootfs chroot and executes all 5 verification checks:
#   SRCH-1: Exact & Substring Search Match
#   SRCH-2: Recursive Deep-Tree Search & Relative Path Mapping
#   SRCH-3: Rapid Query Debounce & Cooperative Cancellation
#   SRCH-4: Address Bar Tilde (~), Relative, and Error Path Navigation
#   SRCH-5: View Transparency & Seamless Model Swapping
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(dirname "$SCRIPT_DIR")"
LOG_FILE="${WORKSPACE}/build/files_suite_3.log"
ARTIFACTS_DIR="${ARTIFACTS_OUT:-/tmp/tinexus-artifacts}"

mkdir -p "${WORKSPACE}/build"

echo "======================================================================"
echo "  Tinexus File Operations & Undo: Search & Address Bar Automated Gate"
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
chroot /mnt/rootfs /usr/bin/env PATH=/usr/bin:/bin ls /workspace/src/files/test_files_search.cpp 2>&1 && echo "[+] test_files_search.cpp visible in chroot"

# ── 3. Build test-files-search target ──────────────────────────────────────
echo ""
echo "[3/4] Building test-files-search and tinexus-files..."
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
    cmake --build build/debug --target test-files-search tinexus-files -j\$(nproc) 2>&1
    echo '[+] Build SUCCESS'
    ls -lh /workspace/build/debug/bin/test-files-search /workspace/build/debug/bin/tinexus-files
" 2>&1 | tee "${LOG_FILE}"

# ── 4. Run Verification Suite ───────────────────────────────────────
echo ""
echo "[4/4] Executing automated test suite in chroot..."
chroot /mnt/rootfs /usr/bin/env PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin /usr/bin/bash -c "
    set -euo pipefail
    export QT_QPA_PLATFORM=offscreen
    export XDG_DATA_HOME=/root/.local/share
    export HOME=/root
    /workspace/build/debug/bin/test-files-search
" 2>&1 | tee -a "${LOG_FILE}"

echo ""
echo "======================================================================"
echo "  [ALL PHASE 3 CHECKS PASSED] Log written to: ${LOG_FILE}"
echo "======================================================================"

# Copy log to artifacts if accessible
if [ -d "${ARTIFACTS_DIR}" ]; then
    cp -f "${LOG_FILE}" "${ARTIFACTS_DIR}/files_suite_3.log" 2>/dev/null || true
    echo "[+] Log copied to artifacts directory: files_suite_3.log"
fi
