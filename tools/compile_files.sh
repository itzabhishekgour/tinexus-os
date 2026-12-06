#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

bash /workspace/tools/ensure_mounts.sh >/dev/null

chroot /mnt/rootfs /bin/bash << 'EOF'
set -euo pipefail
rm -rf /tmp/build_files
mkdir -p /tmp/build_files

MOC_BIN="/usr/lib/qt6/libexec/moc"
if [ ! -f "$MOC_BIN" ]; then
    MOC_BIN="$(which moc)"
fi

QT6_INC="-I/usr/include/x86_64-linux-gnu/qt6 -I/usr/include/x86_64-linux-gnu/qt6/QtCore -I/usr/include/x86_64-linux-gnu/qt6/QtGui -I/usr/include/x86_64-linux-gnu/qt6/QtQuick -I/usr/include/x86_64-linux-gnu/qt6/QtQml -I/usr/include/x86_64-linux-gnu/qt6/QtSvg -I/usr/include/x86_64-linux-gnu/qt6/QtNetwork -I/usr/include/x86_64-linux-gnu/qt6/QtDBus -I/usr/include/x86_64-linux-gnu/qt6/QtWaylandClient"
COMMON_INC="-I/workspace/include -I/workspace/src -I/workspace/src/common/include"

"$MOC_BIN" $QT6_INC $COMMON_INC -I/workspace/src/files /workspace/src/files/FilesBridge.hpp -o /tmp/build_files/moc_FilesBridge.cpp

mkdir -p /workspace/build/bin
/usr/bin/g++ -std=c++20 -O2 -Wall -Wextra \
  $QT6_INC $COMMON_INC -I/workspace/src/files -I/workspace/src/files/include -I/tmp/build_files \
  /workspace/src/files/main.cpp \
  /workspace/src/files/FilesBridge.cpp \
  /workspace/src/files/TagManager.cpp \
  /workspace/src/files/trash_manager.cpp \
  /workspace/src/files/file_model.cpp \
  /workspace/src/files/column_view_model.cpp \
  /workspace/src/files/file_operations.cpp \
  -L/workspace/build/lib -L/usr/lib -L/usr/lib/x86_64-linux-gnu \
  -ltinexus_common -lQt6Core -lQt6Gui -lQt6Quick -lQt6Qml -lQt6Svg -lQt6Network -lQt6DBus \
  -o /workspace/build/bin/tinexus-files

ls -lh /workspace/build/bin/tinexus-files
echo "[SUCCESS] tinexus-files compiled cleanly!"
EOF
