#include "DisplayController.hpp"
#include <common/BacklightUtils.hpp>
#include <common/DisplayUtils.hpp>
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ipcd/protocol/header.hpp>
#include <ipcd/protocol/display_protocol.hpp>
#include <QDateTime>
#include <QTimer>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace tinexus::settings_ui {

namespace {
constexpr float kScaleFactors[] = {1.0f, 1.25f, 1.5f, 2.0f};

int nearestScaleIndex(float scale) {
    int best = 0;
    float bestDiff = 99.0f;
    for (int i = 0; i < 4; ++i) {
        float d = std::abs(scale - kScaleFactors[i]);
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return best;
}
} // namespace

DisplayController::DisplayController(QObject* parent)
    : QObject(parent)
{
    m_nightLightPreviewTimer = new QTimer(this);
    m_nightLightPreviewTimer->setSingleShot(true);
    m_nightLightPreviewTimer->setInterval(35);
    connect(m_nightLightPreviewTimer, &QTimer::timeout, this, [this]() {
        if (m_nightLightPreviewPending) {
            m_nightLightPreviewPending = false;
            if (m_nightLight) {
                sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_NIGHT_LIGHT);
            }
        }
    });

    refreshHardware();
    m_brightness = hardware::BacklightUtils::get_brightness_percent();
    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());
}

DisplayController::~DisplayController() {
    if (m_ipcFd >= 0) {
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void DisplayController::rebuildModeLists(int activeW, int activeH, int activeMhz) {
    m_availableResolutions.clear();
    m_uniqueResolutions.clear();
    for (const auto& m : m_modes) {
        auto it = std::find_if(m_uniqueResolutions.begin(), m_uniqueResolutions.end(), [&](const auto& p) {
            return p.first == m.width && p.second == m.height;
        });
        if (it == m_uniqueResolutions.end()) {
            m_uniqueResolutions.emplace_back(m.width, m.height);
        }
    }
    if (m_uniqueResolutions.empty() && activeW > 0 && activeH > 0) {
        m_uniqueResolutions.emplace_back(activeW, activeH);
    }

    // Sort resolutions largest pixel area first for clean desktop presentation
    std::sort(m_uniqueResolutions.begin(), m_uniqueResolutions.end(), [](const auto& a, const auto& b) {
        const long long pa = static_cast<long long>(a.first) * a.second;
        const long long pb = static_cast<long long>(b.first) * b.second;
        if (pa != pb) return pa > pb;
        return a.first > b.first;
    });

    const int recW = (m_prefWidth > 0 && m_prefHeight > 0) ? m_prefWidth
                   : (!m_uniqueResolutions.empty() ? m_uniqueResolutions.front().first : activeW);
    const int recH = (m_prefWidth > 0 && m_prefHeight > 0) ? m_prefHeight
                   : (!m_uniqueResolutions.empty() ? m_uniqueResolutions.front().second : activeH);

    m_currentResolutionIndex = 0;
    for (size_t i = 0; i < m_uniqueResolutions.size(); ++i) {
        const int rw = m_uniqueResolutions[i].first;
        const int rh = m_uniqueResolutions[i].second;
        QString label = QStringLiteral("%1 × %2").arg(rw).arg(rh);
        if (rw == recW && rh == recH) {
            label += QStringLiteral(" (Recommended)");
        }
        m_availableResolutions.append(label);
        if (rw == activeW && rh == activeH) {
            m_currentResolutionIndex = static_cast<int>(i);
        }
    }

    m_availableRefreshRates.clear();
    m_availableRatesMhz.clear();
    for (const auto& m : m_modes) {
        if (m.width == activeW && m.height == activeH) {
            if (std::find(m_availableRatesMhz.begin(), m_availableRatesMhz.end(), m.refresh_mhz) == m_availableRatesMhz.end()) {
                m_availableRatesMhz.push_back(m.refresh_mhz);
            }
        }
    }
    if (m_availableRatesMhz.empty()) {
        m_availableRatesMhz.push_back(activeMhz > 0 ? activeMhz : 60000);
    }
    std::sort(m_availableRatesMhz.begin(), m_availableRatesMhz.end(), std::greater<int>());

    m_currentRefreshIndex = 0;
    int bestDiff = INT32_MAX;
    for (size_t i = 0; i < m_availableRatesMhz.size(); ++i) {
        const int mhz = m_availableRatesMhz[i];
        const double hz = static_cast<double>(mhz) / 1000.0;
        const int rounded = static_cast<int>(std::round(hz));
        QString label = (std::abs(hz - rounded) < 0.08)
            ? QStringLiteral("%1 Hz").arg(rounded)
            : QStringLiteral("%1 Hz").arg(QString::number(hz, 'f', 2));
        m_availableRefreshRates.append(label);
        int diff = std::abs(mhz - activeMhz);
        if (diff < bestDiff) {
            bestDiff = diff;
            m_currentRefreshIndex = static_cast<int>(i);
        }
    }
}

void DisplayController::parseOutputsTelemetry() {
    m_modes.clear();
    m_prefWidth = 0;
    m_prefHeight = 0;
    m_prefRefreshMhz = 0;
    const std::string userOutputs = tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs";
    std::ifstream ifs(userOutputs);
    if (!ifs.is_open()) {
        ifs.open("/run/tinexus/outputs");
    }

    std::vector<std::vector<std::string>> linesCols;
    if (ifs.is_open()) {
        std::string line;
        while (std::getline(ifs, line)) {
            if (!line.starts_with("output|")) continue;
            std::vector<std::string> cols;
            std::stringstream ss(line);
            std::string item;
            while (std::getline(ss, item, '|')) {
                cols.push_back(item);
            }
            if (cols.size() >= 8) {
                linesCols.push_back(std::move(cols));
            }
        }
    }

    if (!linesCols.empty()) {
        const std::vector<std::string>* chosen = &linesCols.front();
        for (const auto& c : linesCols) {
            if (c[1].rfind("eDP", 0) == 0 || c[1].rfind("LVDS", 0) == 0) {
                chosen = &c;
                break;
            }
        }
        const auto& cols = *chosen;
        m_connectorName = QString::fromStdString(cols[1]);
        auto xpos = cols[2].find('x');
        if (xpos != std::string::npos) {
            try {
                m_curWidth = std::stoi(cols[2].substr(0, xpos));
                m_curHeight = std::stoi(cols[2].substr(xpos + 1));
            } catch (...) {}
        }
        try { m_curRefreshMhz = std::stoi(cols[3]); } catch (...) {}
        try {
            float sc = std::stof(cols[4]);
            m_displayScaleIndex = nearestScaleIndex(sc);
        } catch (...) {}
        m_vrrSupported = (cols[5] == "1");
        if (m_vrrSupported) {
            m_vrrEnabled = (cols[6] == "1");
        }

        std::stringstream mss(cols[7]);
        std::string mtok;
        while (std::getline(mss, mtok, ',')) {
            auto mx = mtok.find('x');
            auto ma = mtok.find('@');
            if (mx != std::string::npos && ma != std::string::npos && ma > mx) {
                try {
                    ModeInfo mi;
                    mi.width = std::stoi(mtok.substr(0, mx));
                    mi.height = std::stoi(mtok.substr(mx + 1, ma - mx - 1));
                    mi.refresh_mhz = std::stoi(mtok.substr(ma + 1));
                    m_modes.push_back(mi);
                } catch (...) {}
            }
        }

        if (cols.size() >= 9) {
            const std::string& pt = cols[8];
            auto mx = pt.find('x');
            auto ma = pt.find('@');
            if (mx != std::string::npos && ma != std::string::npos && ma > mx) {
                try {
                    m_prefWidth = std::stoi(pt.substr(0, mx));
                    m_prefHeight = std::stoi(pt.substr(mx + 1, ma - mx - 1));
                    m_prefRefreshMhz = std::stoi(pt.substr(ma + 1));
                } catch (...) {}
            }
        }
    }

    auto uniqueWhCount = [&]() {
        std::vector<std::pair<int, int>> u;
        for (const auto& m : m_modes) {
            if (std::find_if(u.begin(), u.end(), [&](const auto& p) { return p.first == m.width && p.second == m.height; }) == u.end()) {
                u.emplace_back(m.width, m.height);
            }
        }
        return u.size();
    };

    // Merge DRM sysfs connector modes whenever fewer than 2 unique resolutions are present
    if (uniqueWhCount() <= 1) {
        std::error_code ec;
        if (std::filesystem::exists("/sys/class/drm", ec)) {
            const std::string targetConn = m_connectorName.toStdString();
            for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
                const std::string fname = entry.path().filename().string();
                const auto dash = fname.find('-');
                if (dash == std::string::npos) continue;
                const std::string conn = fname.substr(dash + 1);
                if (!targetConn.empty() && targetConn != "Primary Display" && conn != targetConn) {
                    continue;
                }
                std::ifstream statusF(entry.path() / "status");
                std::string st;
                if (!(statusF >> st) || st != "connected") continue;

                std::ifstream mf(entry.path() / "modes");
                std::string mline;
                bool firstLine = true;
                while (std::getline(mf, mline)) {
                    const auto xp = mline.find('x');
                    if (xp == std::string::npos) continue;
                    try {
                        ModeInfo mi;
                        mi.width = std::stoi(mline.substr(0, xp));
                        mi.height = std::stoi(mline.substr(xp + 1));
                        mi.refresh_mhz = m_curRefreshMhz > 0 ? m_curRefreshMhz : 60000;
                        if (firstLine && m_prefWidth <= 0) {
                            m_prefWidth = mi.width;
                            m_prefHeight = mi.height;
                        }
                        firstLine = false;
                        if (mi.width > 0 && mi.height > 0) {
                            bool hasWh = std::any_of(m_modes.begin(), m_modes.end(), [&](const ModeInfo& e) {
                                return e.width == mi.width && e.height == mi.height;
                            });
                            if (!hasWh) m_modes.push_back(mi);
                        }
                    } catch (...) {}
                }
                if (!m_modes.empty()) break;
            }
        }
    }
}

void DisplayController::refreshHardware() {
    auto disp = hardware::DisplayUtils::get_primary_display();
    if (disp.connected && !disp.resolution.empty() && disp.resolution != "unknown") {
        m_resolution = QString::fromStdString(disp.resolution);
        m_refreshRate = QString::fromStdString(disp.refresh_rate);
        m_connectorName = QString::fromStdString(disp.connector_name);
        auto x = disp.resolution.find("×");
        if (x == std::string::npos) x = disp.resolution.find('x');
        if (x != std::string::npos) {
            try {
                std::string left = disp.resolution.substr(0, x);
                std::string right = disp.resolution.substr(x + (disp.resolution[x] == 'x' ? 1 : 2));
                m_curWidth = std::stoi(left);
                m_curHeight = std::stoi(right);
            } catch (...) {}
        }
        // refresh_rate is a string like "60.00 Hz" or "144" — parse it
        {
            const std::string& rr = disp.refresh_rate;
            size_t end = 0;
            try {
                double hz = std::stod(rr, &end);
                if (hz > 0.0)
                    m_curRefreshMhz = static_cast<int>(std::round(hz * 1000.0));
            } catch (...) {}
        }
    } else {
        m_resolution = QStringLiteral("Native Display");
        m_refreshRate = QStringLiteral("Auto");
        m_connectorName = QStringLiteral("Primary Display");
    }

    parseOutputsTelemetry();
    if (m_curWidth > 0 && m_curHeight > 0) {
        m_resolution = QStringLiteral("%1 × %2").arg(m_curWidth).arg(m_curHeight);
        const double hz = static_cast<double>(m_curRefreshMhz) / 1000.0;
        const int r = static_cast<int>(std::round(hz));
        m_refreshRate = (std::abs(hz - r) < 0.08)
            ? QStringLiteral("%1 Hz").arg(r)
            : QStringLiteral("%1 Hz").arg(QString::number(hz, 'f', 2));
    }

    if (m_connectorName.contains(QStringLiteral("eDP")) || m_connectorName.contains(QStringLiteral("LVDS"))) {
        m_displaySubtitle = QStringLiteral("Built-in Display (%1)  •  %2").arg(m_connectorName, m_refreshRate);
    } else {
        m_displaySubtitle = QStringLiteral("%1  •  %2").arg(m_connectorName, m_refreshRate);
    }

    if (m_pendingVerifyRefresh) {
        m_pendingVerifyRefresh = false;
        const bool modeMatched =
            (m_requestedWidth <= 0 || m_curWidth == m_requestedWidth) &&
            (m_requestedHeight <= 0 || m_curHeight == m_requestedHeight) &&
            (m_requestedRefreshMhz <= 0 || std::abs(m_curRefreshMhz - m_requestedRefreshMhz) <= 1500);
        if (modeMatched) {
            emit toastRequested(QStringLiteral("Display mode active: %1 @ %2").arg(m_resolution, m_refreshRate), false);
            emit settingModified(QStringLiteral("resolution"), QStringLiteral("%1x%2").arg(m_curWidth).arg(m_curHeight));
            emit settingModified(QStringLiteral("refresh_mhz"), m_curRefreshMhz);
        } else {
            emit toastRequested(
                QStringLiteral("Display driver rejected %1×%2 @ %3 Hz (kept %4 @ %5)")
                    .arg(m_requestedWidth)
                    .arg(m_requestedHeight)
                    .arg(std::round(m_requestedRefreshMhz / 1000.0))
                    .arg(m_resolution, m_refreshRate),
                true);
        }
    }

    rebuildModeLists(m_curWidth, m_curHeight, m_curRefreshMhz);
    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());

    emit displayScaleIndexChanged();
    emit displayHardwareChanged();
    emit compositorInfoChanged();
}

void DisplayController::sendDisplayIpc(uint8_t flags) {
    using namespace tinexus::ipcd::protocol;
    const std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();

    struct {
        Header hdr;
        DisplayApplyPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = TINEXUS_IPC_MAGIC;
    msg.hdr.version = TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_SET_CONFIG);
    msg.hdr.payload_len = sizeof(DisplayApplyPayload);

    std::strncpy(msg.pld.connector, m_connectorName.toStdString().c_str(), sizeof(msg.pld.connector) - 1);
    msg.pld.width = m_curWidth;
    msg.pld.height = m_curHeight;
    msg.pld.refresh_mhz = m_curRefreshMhz;
    msg.pld.scale = kScaleFactors[std::clamp(m_displayScaleIndex, 0, 3)];
    msg.pld.vrr_enabled = m_vrrEnabled ? 1 : 0;
    msg.pld.night_light = m_nightLight ? 1 : 0;
    msg.pld.flags = flags;
    msg.pld.night_light_temp = static_cast<uint16_t>(std::clamp(m_nightLightTemp, 2700, 6500));

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (m_ipcFd < 0) {
            m_ipcFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (m_ipcFd < 0) break;
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(m_ipcFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
                ::close(m_ipcFd);
                m_ipcFd = -1;
                break;
            }
        }
        ssize_t n = ::send(m_ipcFd, &msg, sizeof(msg), MSG_NOSIGNAL);
        if (n == static_cast<ssize_t>(sizeof(msg))) {
            break;
        }
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }

    if ((flags & (DISPLAY_FLAG_MODE | DISPLAY_FLAG_SCALE | DISPLAY_FLAG_VRR)) != 0) {
        QTimer::singleShot(260, this, &DisplayController::refreshHardware);
    }
}

void DisplayController::setDisplayScaleIndex(int index) {
    index = std::clamp(index, 0, 3);
    if (m_displayScaleIndex != index) {
        m_displayScaleIndex = index;
        sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_SCALE);
        emit displayScaleIndexChanged();
        emit settingModified(QStringLiteral("display_scale_idx"), index);
        emit toastRequested(QStringLiteral("Display scaling set to %1%").arg(static_cast<int>(kScaleFactors[index] * 100)), false);
    }
}

void DisplayController::setResolutionIndex(int index) {
    if (index < 0 || index >= static_cast<int>(m_uniqueResolutions.size())) return;
    const int nw = m_uniqueResolutions[static_cast<size_t>(index)].first;
    const int nh = m_uniqueResolutions[static_cast<size_t>(index)].second;
    if (nw <= 0 || nh <= 0) return;

    m_curWidth = nw;
    m_curHeight = nh;
    int bestMhz = m_curRefreshMhz;
    int maxMhz = 0;
    for (const auto& m : m_modes) {
        if (m.width == nw && m.height == nh && m.refresh_mhz > maxMhz) {
            maxMhz = m.refresh_mhz;
        }
    }
    if (maxMhz > 0) bestMhz = maxMhz;
    m_curRefreshMhz = bestMhz;
    m_currentResolutionIndex = index;

    m_pendingVerifyRefresh = true;
    m_requestedWidth = nw;
    m_requestedHeight = nh;
    m_requestedRefreshMhz = bestMhz;
    sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_MODE);
    rebuildModeLists(m_curWidth, m_curHeight, m_curRefreshMhz);
    emit displayHardwareChanged();
}

void DisplayController::setRefreshIndex(int index) {
    if (index < 0 || index >= static_cast<int>(m_availableRatesMhz.size())) return;
    m_curRefreshMhz = m_availableRatesMhz[static_cast<size_t>(index)];
    m_currentRefreshIndex = index;
    m_refreshRate = (index < m_availableRefreshRates.size()) ? m_availableRefreshRates.at(index) : QStringLiteral("60 Hz");
    if (m_connectorName.contains(QStringLiteral("eDP")) || m_connectorName.contains(QStringLiteral("LVDS"))) {
        m_displaySubtitle = QStringLiteral("Built-in Display (%1)  •  %2").arg(m_connectorName, m_refreshRate);
    } else {
        m_displaySubtitle = QStringLiteral("%1  •  %2").arg(m_connectorName, m_refreshRate);
    }
    m_pendingVerifyRefresh = true;
    m_requestedWidth = m_curWidth;
    m_requestedHeight = m_curHeight;
    m_requestedRefreshMhz = m_curRefreshMhz;
    sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_MODE);
    emit displayHardwareChanged();
}

void DisplayController::applyLoadedMode(const QString& resolution, int refreshMhz) {
    int w = m_curWidth;
    int h = m_curHeight;
    const QString cleaned = resolution.trimmed().toLower();
    const int xp = cleaned.indexOf(QLatin1Char('x'));
    if (xp > 0) {
        bool okW = false, okH = false;
        const int pw = cleaned.left(xp).trimmed().toInt(&okW);
        const int ph = cleaned.mid(xp + 1).trimmed().toInt(&okH);
        if (okW && okH && pw > 0 && ph > 0) {
            w = pw;
            h = ph;
        }
    }
    if (refreshMhz > 0 && (w != m_curWidth || h != m_curHeight || std::abs(refreshMhz - m_curRefreshMhz) > 1000)) {
        m_curWidth = w;
        m_curHeight = h;
        m_curRefreshMhz = refreshMhz;
        rebuildModeLists(m_curWidth, m_curHeight, m_curRefreshMhz);
        emit displayHardwareChanged();
    }
}

void DisplayController::setBrightness(int percent) {
    percent = std::clamp(percent, 10, 100);
    if (m_brightness != percent) {
        m_brightness = percent;
        hardware::BacklightUtils::set_brightness_percent(percent, true, true);
        emit brightnessChanged();
        emit settingModified(QStringLiteral("brightness"), percent);
    }
}

void DisplayController::setNightLight(bool enabled) {
    if (m_nightLight != enabled) {
        m_nightLight = enabled;
        sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_NIGHT_LIGHT);
        emit nightLightChanged();
        emit settingModified(QStringLiteral("night_light"), enabled);
        emit toastRequested(enabled ? QStringLiteral("Night Light enabled (%1K warm curve)").arg(m_nightLightTemp)
                                    : QStringLiteral("Night Light disabled"), false);
    }
}

void DisplayController::setNightLightDragging(bool dragging) {
    m_nightLightDragging = dragging;
    if (!dragging) {
        m_nightLightSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    }
}

void DisplayController::previewNightLightTemp(int kelvin) {
    kelvin = std::clamp(kelvin, 2700, 6500);
    m_nightLightSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    if (m_nightLightTemp != kelvin) {
        m_nightLightTemp = kelvin;
        emit nightLightTempChanged();
        if (m_nightLight && m_nightLightPreviewTimer) {
            m_nightLightPreviewPending = true;
            if (!m_nightLightPreviewTimer->isActive()) {
                m_nightLightPreviewTimer->start();
            }
        }
    }
}

void DisplayController::setNightLightTemp(int kelvin) {
    kelvin = std::clamp(kelvin, 2700, 6500);
    m_nightLightDragging = false;
    m_nightLightSuppressUntilMs = QDateTime::currentMSecsSinceEpoch() + 300;
    const bool hadPending = m_nightLightPreviewPending;
    m_nightLightPreviewPending = false;
    if (m_nightLightPreviewTimer && m_nightLightPreviewTimer->isActive()) {
        m_nightLightPreviewTimer->stop();
    }
    const bool changed = (m_nightLightTemp != kelvin);
    m_nightLightTemp = kelvin;
    if (m_nightLight && (changed || hadPending)) {
        sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_NIGHT_LIGHT);
    }
    if (changed) {
        emit nightLightTempChanged();
    }
    emit settingModified(QStringLiteral("night_light_temp"), kelvin);
}

void DisplayController::setNightLightTempSilent(int kelvin) {
    kelvin = std::clamp(kelvin, 2700, 6500);
    if (m_nightLightDragging || QDateTime::currentMSecsSinceEpoch() < m_nightLightSuppressUntilMs) {
        return;
    }
    if (m_nightLightTemp != kelvin) {
        m_nightLightTemp = kelvin;
        if (m_nightLight) {
            sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_NIGHT_LIGHT);
        }
        emit nightLightTempChanged();
    }
}

void DisplayController::setVrrEnabled(bool enabled) {
    if (m_vrrEnabled != enabled) {
        m_vrrEnabled = enabled;
        sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_VRR);
        emit vrrEnabledChanged();
        emit settingModified(QStringLiteral("vrr_enabled"), enabled);
    }
}

} // namespace tinexus::settings_ui
