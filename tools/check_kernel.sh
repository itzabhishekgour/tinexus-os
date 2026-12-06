#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
PROJ="${PROJECT_DIR:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}"
echo "=== Kernel files ==="
ls -lh "$PROJ/build/kernel/"
echo ""
echo "=== vmlinuz type ==="
file "$PROJ/build/kernel/vmlinuz"
echo ""
echo "=== initramfs type ==="
file "$PROJ/build/kernel/initramfs.img"
