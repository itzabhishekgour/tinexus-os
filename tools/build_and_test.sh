#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -e

echo "[+] Terminating lingering background daemons..."
pkill -9 -f tinexus-serviced || true
pkill -9 -f tinexus-ipcd || true
pkill -9 -f tinexus-searchd || true
pkill -9 -f tinexus-comp || true

cd /tmp
mkdir -p ~/tinexus/build/debug

cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/src" ~/tinexus/
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/sdk" ~/tinexus/
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/protocols" ~/tinexus/
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/tests" ~/tinexus/
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/tools" ~/tinexus/
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/examples" ~/tinexus/ || true
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/benchmarks" ~/tinexus/ || true
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/include" ~/tinexus/ || true
cp -r "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/Temp" ~/tinexus/ || true
cp "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/CMakeLists.txt" ~/tinexus/
cp "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/CMakePresets.json" ~/tinexus/
cp "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/VERSION" ~/tinexus/

echo "[+] Building all targets in WSL (skipping tests, sanitizers disabled for live ISO)..."
cd ~/tinexus
cmake --preset debug -DBUILD_TESTING=OFF -DTINEXUS_ENABLE_SANITIZERS=OFF -B ~/tinexus/build/debug
cmake --build ~/tinexus/build/debug -j2

echo "[+] Build completed successfully."
mkdir -p "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/bin"
mkdir -p "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/lib"

echo "[+] Syncing all binaries and libraries to the workspace build folder..."
cp -a ~/tinexus/build/debug/bin/* "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/bin/" 2>/dev/null || true
cp -a ~/tinexus/build/debug/bin/* "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/" 2>/dev/null || true
cp -a ~/tinexus/build/debug/lib/* "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/lib/" 2>/dev/null || true
cp -a ~/tinexus/build/debug/lib/* "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/" 2>/dev/null || true

# Catch any remaining binaries/libraries from subdirectories
find ~/tinexus/build/debug -maxdepth 4 -type f -executable -not -name "*.so*" -exec cp -a {} "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/" \; 2>/dev/null || true
find ~/tinexus/build/debug -maxdepth 4 \( -type f -o -type l \) -name "*.so*" -exec cp -a {} "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/build/" \; 2>/dev/null || true

echo "[+] Successfully copied compiled binaries and shared libraries to the workspace build folder!"
