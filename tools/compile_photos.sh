#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

bash /workspace/tools/ensure_mounts.sh >/dev/null

chroot /mnt/rootfs /bin/bash << 'EOF'
set -euo pipefail
rm -rf /tmp/build_photos
mkdir -p /tmp/build_photos

MOC_BIN="/usr/lib/qt6/libexec/moc"
if [ ! -f "$MOC_BIN" ]; then
    MOC_BIN="$(which moc)"
fi

QT6_INC="-I/usr/include/x86_64-linux-gnu/qt6 -I/usr/include/x86_64-linux-gnu/qt6/QtCore -I/usr/include/x86_64-linux-gnu/qt6/QtGui -I/usr/include/x86_64-linux-gnu/qt6/QtQuick -I/usr/include/x86_64-linux-gnu/qt6/QtQml -I/usr/include/x86_64-linux-gnu/qt6/QtWidgets -I/usr/include/x86_64-linux-gnu/qt6/QtSvg -I/usr/include/x86_64-linux-gnu/qt6/QtDBus"
COMMON_INC="-I/workspace/include -I/workspace/src -I/workspace/src/common/include"

"$MOC_BIN" $QT6_INC $COMMON_INC -I/workspace/src/photos /workspace/src/photos/PhotosBridge.hpp -o /tmp/build_photos/moc_PhotosBridge.cpp

mkdir -p /workspace/build/bin
g++ -std=c++20 -O2 -Wall -Wextra \
  $QT6_INC $COMMON_INC -I/workspace/src/photos -I/tmp/build_photos \
  /workspace/src/photos/main.cpp \
  /workspace/src/photos/PhotosBridge.cpp \
  -L/workspace/build/lib -L/usr/lib -L/usr/lib/x86_64-linux-gnu \
  -ltinexus_common -lQt6Core -lQt6Gui -lQt6Quick -lQt6Qml -lQt6Widgets -lQt6Svg -lQt6DBus \
  -o /workspace/build/bin/tinexus-photos

ls -lh /workspace/build/bin/tinexus-photos
echo "[SUCCESS] tinexus-photos compiled cleanly!"
EOF
