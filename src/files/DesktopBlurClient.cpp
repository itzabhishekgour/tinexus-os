// SPDX-License-Identifier: GPL-2.0-or-later
#include "DesktopBlurClient.hpp"

#include <common/RuntimePaths.hpp>
#include <ipcd/protocol/display_protocol.hpp>
#include <ipcd/protocol/header.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace tinexus::files {

DesktopBlurClient::DesktopBlurClient(QObject* parent)
    : QObject(parent)
{
    refreshBlurState();
}

DesktopBlurClient::~DesktopBlurClient() {
    closeSocket();
}

void DesktopBlurClient::refreshBlurState() {
    const std::string path = tinexus::common::RuntimePaths::get_compositor_blur_state_path();
    bool active = false;
    std::ifstream ifs(path);
    if (ifs.is_open()) {
        std::string line;
        if (std::getline(ifs, line)) {
            active = (!line.empty() && line[0] == '1');
        }
    }
    if (m_blurActive != active) {
        m_blurActive = active;
        emit compositorBlurActiveChanged();
    }
}

bool DesktopBlurClient::ensureConnected() {
    if (m_ipcFd >= 0) return true;
    const std::string sockPath = tinexus::common::RuntimePaths::get_ipc_socket_path();
    if (sockPath.empty() || sockPath.size() >= sizeof(sockaddr_un::sun_path)) return false;

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return false;

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return false;
    }
    m_ipcFd = fd;
    return true;
}

void DesktopBlurClient::closeSocket() {
    if (m_ipcFd >= 0) {
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void DesktopBlurClient::updateMenuBlurRegion(bool visible, int x, int y, int w, int h,
                                             double cornerRadius, double opacity) {
    updateMenuBlurRegions(visible, x, y, w, h, cornerRadius, opacity,
                          false, 0, 0, 0, 0, cornerRadius, 0.0);
}

void DesktopBlurClient::updateMenuBlurRegions(bool mainVisible, int mx, int my, int mw, int mh,
                                              double mainCornerRadius, double mainOpacity,
                                              bool subVisible, int sx, int sy, int sw, int sh,
                                              double subCornerRadius, double subOpacity) {
    if (mainVisible || subVisible) {
        refreshBlurState();
    }
    if (!ensureConnected()) return;

    using tinexus::ipcd::protocol::DisplayMessageType;
    using tinexus::ipcd::protocol::Header;
    using tinexus::ipcd::protocol::SurfaceBlurRegionPayload;
    using tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    using tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;

    SurfaceBlurRegionPayload pld{};
    std::strncpy(pld.wl_namespace, "tinexus-desktop-menu", sizeof(pld.wl_namespace) - 1);
    uint8_t count = 0;
    if (m_blurActive && mainVisible && mw > 0 && mh > 0 && mainOpacity > 0.005) {
        pld.rects[count].x = mx;
        pld.rects[count].y = my;
        pld.rects[count].w = mw;
        pld.rects[count].h = mh;
        pld.rects[count].corner_radius = static_cast<float>(std::max(0.0, mainCornerRadius));
        pld.rects[count].opacity = static_cast<float>(std::clamp(mainOpacity, 0.0, 1.0));
        ++count;
    }
    if (m_blurActive && subVisible && sw > 0 && sh > 0 && subOpacity > 0.005) {
        pld.rects[count].x = sx;
        pld.rects[count].y = sy;
        pld.rects[count].w = sw;
        pld.rects[count].h = sh;
        pld.rects[count].corner_radius = static_cast<float>(std::max(0.0, subCornerRadius));
        pld.rects[count].opacity = static_cast<float>(std::clamp(subOpacity, 0.0, 1.0));
        ++count;
    }
    pld.visible = count > 0 ? 1 : 0;
    pld.count = count;

    Header hdr{};
    hdr.magic = TINEXUS_IPC_MAGIC;
    hdr.version = TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_REGION);
    hdr.sequence_id = m_seq.fetch_add(1, std::memory_order_relaxed) + 1;
    hdr.payload_len = sizeof(pld);

    std::byte buf[sizeof(hdr) + sizeof(pld)];
    std::memcpy(buf, &hdr, sizeof(hdr));
    std::memcpy(buf + sizeof(hdr), &pld, sizeof(pld));

    const ssize_t sent = ::send(m_ipcFd, buf, sizeof(buf), MSG_DONTWAIT | MSG_NOSIGNAL);
    if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        closeSocket();
    }
}

} // namespace tinexus::files
