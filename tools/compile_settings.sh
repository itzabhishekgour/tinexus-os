#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

bash /workspace/tools/ensure_mounts.sh

chroot /mnt/rootfs /bin/bash << 'EOF'
set -euo pipefail
rm -rf /tmp/build_settings
mkdir -p /tmp/build_settings

MOC_BIN="/usr/lib/qt6/libexec/moc"
PROTO_DIR="/workspace/build/debug/protocols"
if [ ! -f "$PROTO_DIR/org-kde-kwin-blur-client-protocol.h" ]; then
  PROTO_DIR=$(find /workspace/build -name "org-kde-kwin-blur-client-protocol.h" | head -1 | xargs dirname)
fi
BLUR_C="$PROTO_DIR/org-kde-kwin-blur-protocol.c"
if [ ! -f "$BLUR_C" ]; then
  PROTO_XML=$(find /workspace/protocols -name "*blur*.xml" | head -1)
  wayland-scanner client-header "$PROTO_XML" /tmp/build_settings/org-kde-kwin-blur-client-protocol.h
  wayland-scanner private-code "$PROTO_XML" /tmp/build_settings/org-kde-kwin-blur-protocol.c
  PROTO_DIR="/tmp/build_settings"
  BLUR_C="/tmp/build_settings/org-kde-kwin-blur-protocol.c"
fi
gcc -O2 -fPIC -c "$BLUR_C" -o /tmp/build_settings/org-kde-kwin-blur-protocol.o

COMMON_INC="-I/workspace/src/common/include -I/workspace/include -I/workspace/src/ipcd/include -I$PROTO_DIR"
QT6_INC="-I/usr/include/x86_64-linux-gnu/qt6 -I/usr/include/x86_64-linux-gnu/qt6/QtCore -I/usr/include/x86_64-linux-gnu/qt6/QtGui -I/usr/include/x86_64-linux-gnu/qt6/QtWidgets -I/usr/include/x86_64-linux-gnu/qt6/QtQuick -I/usr/include/x86_64-linux-gnu/qt6/QtQml -I/usr/include/x86_64-linux-gnu/qt6/QtSvg -I/usr/include/x86_64-linux-gnu/qt6/QtNetwork -I/usr/include/x86_64-linux-gnu/qt6/QtDBus -I/usr/include/x86_64-linux-gnu/qt6/QtWaylandClient"

echo "[INFO] Running moc on settings-ui..."
$MOC_BIN $QT6_INC $COMMON_INC -I/workspace/src/settings-ui/qt /workspace/src/settings-ui/qt/SettingsBridge.hpp -o /tmp/build_settings/moc_SettingsBridge.cpp
$MOC_BIN $QT6_INC $COMMON_INC -I/workspace/src/settings-ui/include/settings-ui /workspace/src/settings-ui/include/settings-ui/SettingsAdaptor.hpp -o /tmp/build_settings/moc_SettingsAdaptor.cpp

for ctl in DisplayController AudioController NetworkController PersonalizationController SystemController AboutController PrivacyController SearchController BluetoothController UsersController ShortcutsController DockController; do
  $MOC_BIN $QT6_INC $COMMON_INC -I/workspace/src/settings-ui/qt /workspace/src/settings-ui/qt/controllers/${ctl}.hpp -o /tmp/build_settings/moc_${ctl}.cpp
done

echo "[INFO] Compiling tinexus-settings-ui..."
g++ -std=c++20 -O2 \
  $QT6_INC $COMMON_INC \
  -I/workspace/src/guard/include \
  -I/workspace/src/settings-ui \
  -I/workspace/src/settings-ui/qt \
  -I/workspace/src/settings-ui/include \
  -I/tmp/build_settings \
  /workspace/src/settings-ui/qt/main_qt.cpp \
  /workspace/src/settings-ui/qt/SettingsBridge.cpp \
  /workspace/src/settings-ui/qt/SettingsAdaptor.cpp \
  /workspace/src/settings-ui/qt/controllers/*.cpp \
  /workspace/src/settings-ui/WifiManager.cpp \
  /tmp/build_settings/moc_SettingsBridge.cpp \
  /tmp/build_settings/moc_*Controller.cpp \
  /tmp/build_settings/org-kde-kwin-blur-protocol.o \
  -L/workspace/build/lib -L/usr/lib/x86_64-linux-gnu \
  -ltinexus-guard -ltinexus_common -lQt6Core -lQt6Gui -lQt6Widgets -lQt6Quick -lQt6Qml -lQt6Svg -lQt6Network -lQt6DBus -lQt6WaylandClient -lwayland-client -lcrypto \
  -o /workspace/build/bin/tinexus-settings-ui

ls -lh /workspace/build/bin/tinexus-settings-ui
echo "[SUCCESS] tinexus-settings-ui compiled successfully!"
EOF
