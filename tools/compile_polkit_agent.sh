#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

bash /workspace/tools/ensure_mounts.sh >/dev/null

chroot /mnt/rootfs /bin/bash << 'EOF'
set -euo pipefail
rm -rf /tmp/build_polkit
mkdir -p /tmp/build_polkit

MOC_BIN="/usr/lib/qt6/libexec/moc"
if [ ! -f "$MOC_BIN" ]; then
    MOC_BIN="$(which moc)"
fi

QT6_INC="-I/usr/include/x86_64-linux-gnu/qt6 -I/usr/include/x86_64-linux-gnu/qt6/QtCore -I/usr/include/x86_64-linux-gnu/qt6/QtGui -I/usr/include/x86_64-linux-gnu/qt6/QtQuick -I/usr/include/x86_64-linux-gnu/qt6/QtQml -I/usr/include/x86_64-linux-gnu/qt6/QtDBus -I/usr/include/x86_64-linux-gnu/qt6/QtWaylandClient -I/usr/include/LayerShellQt -I/usr/include/polkit-qt6-1"
COMMON_INC="-I/workspace/include -I/workspace/src -I/workspace/src/common/include"

"$MOC_BIN" $QT6_INC $COMMON_INC -I/workspace/src/polkit-agent /workspace/src/polkit-agent/PolkitAgentBridge.hpp -o /tmp/build_polkit/moc_PolkitAgentBridge.cpp

mkdir -p /workspace/build/bin
g++ -std=c++20 -O2 \
  $QT6_INC $COMMON_INC -I/workspace/src/polkit-agent -I/tmp/build_polkit -DHAVE_LAYERSHELL=1 \
  /workspace/src/polkit-agent/main.cpp \
  /workspace/src/polkit-agent/PolkitAgentBridge.cpp \
  /tmp/build_polkit/moc_PolkitAgentBridge.cpp \
  -L/workspace/build/lib -L/usr/lib -L/usr/lib/x86_64-linux-gnu \
  -ltinexus_common -lpolkit-qt6-agent-1 -lpolkit-qt6-core-1 -lQt6Core -lQt6Gui -lQt6Quick -lQt6Qml -lQt6DBus -lQt6WaylandClient -lLayerShellQtInterface -lsystemd -lwayland-client \
  -o /workspace/build/bin/tinexus-polkit-agent

ls -lh /workspace/build/bin/tinexus-polkit-agent
echo "[SUCCESS] tinexus-polkit-agent compiled cleanly!"
EOF
