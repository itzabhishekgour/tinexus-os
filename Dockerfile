# SPDX-License-Identifier: GPL-2.0-or-later
FROM ubuntu:resolute

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ninja-build pkg-config git ca-certificates \
    wayland-protocols libwayland-dev libwayland-bin \
    libwlroots-0.19-dev libdrm-dev libgbm-dev libegl-dev libgles2-mesa-dev \
    libvulkan-dev libxkbcommon-dev libpixman-1-dev libinput-dev libudev-dev \
    libseat-dev libdisplay-info-dev libliftoff-dev \
    libxcb1-dev libxcb-composite0-dev libxcb-ewmh-dev libxcb-icccm4-dev \
    libxcb-errors-dev libxcb-res0-dev libxcb-xfixes0-dev \
    libsystemd-dev libsqlite3-dev libssl-dev libpam0g-dev libcurl4-openssl-dev \
    qt6-base-dev qt6-declarative-dev qt6-wayland-dev qt6-svg-dev \
    qt6-wayland-private-dev qml6-module-qtquick-shapes qml6-module-qtquick-effects \
    layer-shell-qt liblayershellqtinterface-dev \
    libpolkit-qt6-1-dev libvterm-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
CMD ["/bin/bash"]
