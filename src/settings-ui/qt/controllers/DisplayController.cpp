// SPDX-License-Identifier: GPL-2.0-or-later
#include "DisplayController.hpp"
#include <common/BacklightUtils.hpp>
#include <common/DisplayUtils.hpp>
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ipcd/protocol/header.hpp>
#include <ipcd/protocol/display_protocol.hpp>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <cerrno>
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

bool isBuiltInConnector(const QString& connector) {
    return connector.startsWith(QStringLiteral("eDP"), Qt::CaseInsensitive)
        || connector.startsWith(QStringLiteral("LVDS"), Qt::CaseInsensitive)
        || connector.startsWith(QStringLiteral("DSI"), Qt::CaseInsensitive);
}

QString friendlyDisplayTitle(const QString& connector) {
    if (isBuiltInConnector(connector)) {
        return QStringLiteral("Built-in Display");
    }
    if (connector.startsWith(QStringLiteral("HDMI"), Qt::CaseInsensitive)) {
        return QStringLiteral("HDMI Display");
    }
    if (connector.startsWith(QStringLiteral("DP-"), Qt::CaseInsensitive)
        || connector.startsWith(QStringLiteral("DisplayPort"), Qt::CaseInsensitive)) {
        return QStringLiteral("DisplayPort Display");
    }
    if (connector.startsWith(QStringLiteral("VGA"), Qt::CaseInsensitive)) {
        return QStringLiteral("VGA Display");
    }
    if (connector.isEmpty() || connector == QStringLiteral("Primary Display")) {
        return QStringLiteral("Built-in Display");
    }
    return QStringLiteral("External Display");
}

QString formatRefreshLabel(int mhz) {
    const double hz = static_cast<double>(mhz > 0 ? mhz : 60000) / 1000.0;
    const int rounded = static_cast<int>(std::round(hz));
    return (std::abs(hz - rounded) < 0.08)
        ? QStringLiteral("%1 Hz").arg(rounded)
        : QStringLiteral("%1 Hz").arg(QString::number(hz, 'f', 2));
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

    m_confirmPollTimer = new QTimer(this);
    m_confirmPollTimer->setInterval(500);
    connect(m_confirmPollTimer, &QTimer::timeout, this, [this]() {
        refreshHardware();
        if (!m_pendingConfirm && m_confirmPollTimer) {
            m_confirmPollTimer->stop();
        }
    });

    m_keepTimeoutTimer = new QTimer(this);
    m_keepTimeoutTimer->setSingleShot(true);
    m_keepTimeoutTimer->setInterval(3000);
    connect(m_keepTimeoutTimer, &QTimer::timeout, this, [this]() {
        if (m_keepAwaitingResult) {
            m_keepAwaitingResult = false;
            emit toastRequested(QStringLiteral("Timed out waiting for display save confirmation"), true);
        }
    });

    m_outputsDebounceTimer = new QTimer(this);
    m_outputsDebounceTimer->setSingleShot(true);
    m_outputsDebounceTimer->setInterval(60);
    connect(m_outputsDebounceTimer, &QTimer::timeout, this, &DisplayController::refreshHardware);

    m_outputsWatcher = new QFileSystemWatcher(this);
    connect(m_outputsWatcher, &QFileSystemWatcher::fileChanged,
            this, [this](const QString&) { handleOutputsPathEvent(); });
    connect(m_outputsWatcher, &QFileSystemWatcher::directoryChanged,
            this, [this](const QString&) { handleOutputsPathEvent(); });

    refreshHardware();
    ensureOutputsWatcher();
    m_brightness = hardware::BacklightUtils::get_brightness_percent();
    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());
}

DisplayController::~DisplayController() {
    closeIpcSocket();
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
        m_availableRefreshRates.append(formatRefreshLabel(mhz));
        int diff = std::abs(mhz - activeMhz);
        if (diff < bestDiff) {
            bestDiff = diff;
            m_currentRefreshIndex = static_cast<int>(i);
        }
    }
}

QString DisplayController::resolvedOutputsPath() const {
    const QString userOutputs = QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs");
    if (QFileInfo::exists(userOutputs)) {
        return userOutputs;
    }
    const QString sysOutputs = QStringLiteral("/run/tinexus/outputs");
    if (QFileInfo::exists(sysOutputs)) {
        return sysOutputs;
    }
    return userOutputs;
}

void DisplayController::ensureOutputsWatcher() {
    if (!m_outputsWatcher) return;
    const QString userOutputs = QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs");
    const QString userDir = QFileInfo(userOutputs).absolutePath();
    const QString sysOutputs = QStringLiteral("/run/tinexus/outputs");
    const QString sysDir = QStringLiteral("/run/tinexus");

    const QStringList watchedFiles = m_outputsWatcher->files();
    const QStringList watchedDirs = m_outputsWatcher->directories();

    if (QDir(userDir).exists() && !watchedDirs.contains(userDir)) {
        m_outputsWatcher->addPath(userDir);
    }
    if (QFileInfo::exists(userOutputs) && !watchedFiles.contains(userOutputs)) {
        m_outputsWatcher->addPath(userOutputs);
    } else if (!QFileInfo::exists(userOutputs)) {
        if (QDir(sysDir).exists() && !watchedDirs.contains(sysDir)) {
            m_outputsWatcher->addPath(sysDir);
        }
        if (QFileInfo::exists(sysOutputs) && !watchedFiles.contains(sysOutputs)) {
            m_outputsWatcher->addPath(sysOutputs);
        }
    }
}

void DisplayController::handleOutputsPathEvent() {
    // Atomic rename replaces the inode and drops inotify file watches; re-attach immediately.
    ensureOutputsWatcher();
    const QString path = resolvedOutputsPath();
    QByteArray currentBytes;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        currentBytes = f.readAll();
    }
    if (currentBytes == m_lastOutputsBytes) {
        return;
    }
    if (m_outputsDebounceTimer) {
        m_outputsDebounceTimer->start();
    }
}

void DisplayController::parseOutputsTelemetry() {
    const QString prevConnector = m_connectorName;
    m_outputs.clear();
    m_hasOutputsTelemetry = false;
    int parsedProjection = -1;
    bool sawRevertPending = false;

    const QString outputsPath = resolvedOutputsPath();
    QByteArray rawBytes;
    bool hasFile = false;
    {
        QFile qf(outputsPath);
        if (qf.open(QIODevice::ReadOnly)) {
            rawBytes = qf.readAll();
            hasFile = true;
        }
    }
    m_lastOutputsBytes = rawBytes;

    if (hasFile) {
        std::istringstream ifs(std::string(rawBytes.constData(), static_cast<size_t>(rawBytes.size())));
        std::string line;
        while (std::getline(ifs, line)) {
            if (line.starts_with("revert_pending|")) {
                try {
                    const int secs = std::stoi(line.substr(15));
                    if (secs > 0) {
                        sawRevertPending = true;
                        m_pendingConfirm = true;
                        m_revertSecondsRemaining = secs;
                    }
                } catch (...) {}
                continue;
            }
            if (line.starts_with("projection|")) {
                try {
                    int pm = std::stoi(line.substr(11));
                    if (pm >= 0 && pm <= 3) parsedProjection = pm;
                } catch (...) {}
                continue;
            }
            if (!line.starts_with("output|")) continue;
            std::vector<std::string> cols;
            std::stringstream ss(line);
            std::string item;
            while (std::getline(ss, item, '|')) {
                cols.push_back(item);
            }
            if (cols.size() < 8) continue;

            OutputSnapshot snap;
            snap.connector = QString::fromStdString(cols[1]);
            snap.isBuiltIn = isBuiltInConnector(snap.connector);
            snap.title = friendlyDisplayTitle(snap.connector);

            auto xpos = cols[2].find('x');
            if (xpos != std::string::npos) {
                try {
                    snap.width = std::stoi(cols[2].substr(0, xpos));
                    snap.height = std::stoi(cols[2].substr(xpos + 1));
                } catch (...) {}
            }
            try { snap.refreshMhz = std::stoi(cols[3]); } catch (...) {}
            try {
                float sc = std::stof(cols[4]);
                snap.scaleIndex = nearestScaleIndex(sc);
            } catch (...) {}
            snap.vrrSupported = (cols[5] == "1");
            snap.vrrEnabled = snap.vrrSupported && (cols[6] == "1");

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
                        snap.modes.push_back(mi);
                    } catch (...) {}
                }
            }

            if (cols.size() >= 9) {
                const std::string& pt = cols[8];
                auto mx = pt.find('x');
                auto ma = pt.find('@');
                if (mx != std::string::npos && ma != std::string::npos && ma > mx) {
                    try {
                        snap.prefWidth = std::stoi(pt.substr(0, mx));
                        snap.prefHeight = std::stoi(pt.substr(mx + 1, ma - mx - 1));
                        snap.prefRefreshMhz = std::stoi(pt.substr(ma + 1));
                    } catch (...) {}
                }
            }

            if (cols.size() >= 10) {
                snap.enabled = (cols[9] != "0");
            }
            if (cols.size() >= 12) {
                try { snap.x = std::stoi(cols[10]); } catch (...) {}
                try { snap.y = std::stoi(cols[11]); } catch (...) {}
            }
            if (cols.size() >= 13) {
                try { snap.transform = std::clamp(std::stoi(cols[12]), 0, 7); } catch (...) {}
            }
            if (cols.size() >= 14) {
                snap.isPrimary = (cols[13] == "1");
            }
            if (cols.size() >= 15) {
                snap.mirrorOf = QString::fromStdString(cols[14]);
            }

            m_outputs.push_back(std::move(snap));
            m_hasOutputsTelemetry = true;
        }
        if (!sawRevertPending && (m_pendingConfirm || m_revertSecondsRemaining != 0)) {
            m_pendingConfirm = false;
            m_revertSecondsRemaining = 0;
            emit confirmStateChanged();
        } else if (sawRevertPending) {
            emit confirmStateChanged();
            if (m_confirmPollTimer && !m_confirmPollTimer->isActive()) {
                m_confirmPollTimer->start();
            }
        }
    }

    auto appendDrmModes = [](OutputSnapshot& snap) {
        std::error_code ec;
        if (!std::filesystem::exists("/sys/class/drm", ec)) return;
        const std::string targetConn = snap.connector.toStdString();
        for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
            const std::string fname = entry.path().filename().string();
            const auto dash = fname.find('-');
            if (dash == std::string::npos) continue;
            const std::string conn = fname.substr(dash + 1);
            if (!targetConn.empty() && conn != targetConn) continue;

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
                    mi.refresh_mhz = snap.refreshMhz > 0 ? snap.refreshMhz : 60000;
                    if (firstLine && snap.prefWidth <= 0) {
                        snap.prefWidth = mi.width;
                        snap.prefHeight = mi.height;
                    }
                    firstLine = false;
                    if (mi.width > 0 && mi.height > 0) {
                        bool hasWh = std::any_of(snap.modes.begin(), snap.modes.end(), [&](const ModeInfo& e) {
                            return e.width == mi.width && e.height == mi.height;
                        });
                        if (!hasWh) snap.modes.push_back(mi);
                    }
                } catch (...) {}
            }
            if (!snap.modes.empty()) break;
        }
    };

    for (auto& snap : m_outputs) {
        std::vector<std::pair<int, int>> uniq;
        for (const auto& m : snap.modes) {
            if (std::find_if(uniq.begin(), uniq.end(), [&](const auto& p) { return p.first == m.width && p.second == m.height; }) == uniq.end()) {
                uniq.emplace_back(m.width, m.height);
            }
        }
        if (uniq.size() <= 1) {
            appendDrmModes(snap);
        }
    }

    if (m_outputs.empty()) {
        // Fallback: enumerate connected DRM connectors or primary fallback
        std::error_code ec;
        if (std::filesystem::exists("/sys/class/drm", ec)) {
            for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
                const std::string fname = entry.path().filename().string();
                const auto dash = fname.find('-');
                if (dash == std::string::npos) continue;
                std::ifstream statusF(entry.path() / "status");
                std::string st;
                if (!(statusF >> st) || st != "connected") continue;

                OutputSnapshot snap;
                snap.connector = QString::fromStdString(fname.substr(dash + 1));
                snap.isBuiltIn = isBuiltInConnector(snap.connector);
                snap.title = friendlyDisplayTitle(snap.connector);
                appendDrmModes(snap);
                if (!snap.modes.empty()) {
                    snap.width = snap.modes.front().width;
                    snap.height = snap.modes.front().height;
                    snap.refreshMhz = snap.modes.front().refresh_mhz;
                }
                m_outputs.push_back(std::move(snap));
            }
        }
    }

    if (m_outputs.empty()) {
        OutputSnapshot fallback;
        fallback.connector = (m_connectorName.isEmpty() || m_connectorName == QStringLiteral("Primary Display"))
            ? QStringLiteral("eDP-1")
            : m_connectorName;
        fallback.isBuiltIn = isBuiltInConnector(fallback.connector);
        fallback.title = friendlyDisplayTitle(fallback.connector);
        fallback.width = m_curWidth > 0 ? m_curWidth : 1920;
        fallback.height = m_curHeight > 0 ? m_curHeight : 1080;
        fallback.refreshMhz = m_curRefreshMhz > 0 ? m_curRefreshMhz : 60000;
        fallback.scaleIndex = m_displayScaleIndex;
        fallback.vrrSupported = m_vrrSupported;
        fallback.vrrEnabled = m_vrrEnabled;
        fallback.prefWidth = fallback.width;
        fallback.prefHeight = fallback.height;
        fallback.modes.push_back({fallback.width, fallback.height, fallback.refreshMhz});
        m_outputs.push_back(std::move(fallback));
    }

    std::stable_sort(m_outputs.begin(), m_outputs.end(), [](const OutputSnapshot& a, const OutputSnapshot& b) {
        return a.isBuiltIn && !b.isBuiltIn;
    });

    int chosenIdx = 0;
    if (!prevConnector.isEmpty()) {
        for (size_t i = 0; i < m_outputs.size(); ++i) {
            if (m_outputs[i].connector == prevConnector) {
                chosenIdx = static_cast<int>(i);
                break;
            }
        }
    }
    if (m_outputs.size() <= 1) {
        m_projectionMode = static_cast<int>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend);
    } else if (parsedProjection >= 0) {
        m_projectionMode = static_cast<int>(
            tinexus::ipcd::protocol::normalize_projection_mode_value(static_cast<uint8_t>(std::clamp(parsedProjection, 0, 3))));
    } else {
        m_projectionMode = static_cast<int>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend);
    }
    m_selectedDisplayIndex = chosenIdx;
    applySelectedOutput(false);
    // Track committed scale only when compositor telemetry has no pending confirmation.
    if (m_hasOutputsTelemetry && !sawRevertPending) {
        m_committedScaleIndex = m_displayScaleIndex;
    }
}

void DisplayController::applySelectedOutput(bool emitSideSignals) {
    if (m_outputs.empty()) return;
    m_selectedDisplayIndex = std::clamp(m_selectedDisplayIndex, 0, static_cast<int>(m_outputs.size()) - 1);
    const auto& out = m_outputs[static_cast<size_t>(m_selectedDisplayIndex)];

    m_connectorName = out.connector;
    m_displayTitle = out.title;
    m_isExternalSelected = !out.isBuiltIn;
    m_currentDisplayEnabled = out.enabled;
    m_currentDisplayPrimary = out.isPrimary;
    m_currentDisplayTransform = out.transform % 4;
    m_curWidth = out.width > 0 ? out.width : 1920;
    m_curHeight = out.height > 0 ? out.height : 1080;
    m_curRefreshMhz = out.refreshMhz > 0 ? out.refreshMhz : 60000;
    m_displayScaleIndex = std::clamp(out.scaleIndex, 0, 3);
    m_vrrSupported = out.vrrSupported;
    m_vrrEnabled = out.vrrEnabled;
    m_prefWidth = out.prefWidth;
    m_prefHeight = out.prefHeight;
    m_prefRefreshMhz = out.prefRefreshMhz;
    m_modes = out.modes;

    m_resolution = QStringLiteral("%1 × %2").arg(m_curWidth).arg(m_curHeight);
    m_refreshRate = formatRefreshLabel(m_curRefreshMhz);
    m_displaySubtitle = out.enabled
        ? QStringLiteral("%1 · %2 · %3").arg(m_connectorName, m_resolution, m_refreshRate)
        : QStringLiteral("%1 · Off").arg(m_connectorName);

    rebuildModeLists(m_curWidth, m_curHeight, m_curRefreshMhz);

    if (emitSideSignals) {
        emit displayScaleIndexChanged();
        emit vrrEnabledChanged();
        emit displayHardwareChanged();
    }
}

QVariantList DisplayController::displays() const {
    QVariantList list;
    list.reserve(static_cast<int>(m_outputs.size()));
    for (size_t i = 0; i < m_outputs.size(); ++i) {
        const auto& out = m_outputs[i];
        const QString res = QStringLiteral("%1 × %2").arg(out.width).arg(out.height);
        const QString hz = formatRefreshLabel(out.refreshMhz);
        QVariantMap item;
        item.insert(QStringLiteral("connector"), out.connector);
        item.insert(QStringLiteral("title"), out.title);
        item.insert(QStringLiteral("subtitle"), QStringLiteral("%1 · %2 · %3").arg(out.connector, res, hz));
        item.insert(QStringLiteral("resolution"), res);
        item.insert(QStringLiteral("refreshRate"), hz);
        item.insert(QStringLiteral("scalePercent"), static_cast<int>(kScaleFactors[std::clamp(out.scaleIndex, 0, 3)] * 100));
        item.insert(QStringLiteral("isBuiltIn"), out.isBuiltIn);
        item.insert(QStringLiteral("isPrimary"), out.isPrimary || (i == 0 && std::none_of(m_outputs.begin(), m_outputs.end(), [](const OutputSnapshot& o) { return o.isPrimary; })));
        item.insert(QStringLiteral("enabled"), out.enabled);
        item.insert(QStringLiteral("x"), out.x);
        item.insert(QStringLiteral("y"), out.y);
        item.insert(QStringLiteral("transform"), out.transform);
        item.insert(QStringLiteral("mirrorOf"), out.mirrorOf);
        item.insert(QStringLiteral("vrrSupported"), out.vrrSupported);
        item.insert(QStringLiteral("vrrEnabled"), out.vrrEnabled);
        list.append(item);
    }
    return list;
}

void DisplayController::selectDisplay(int index) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    if (m_selectedDisplayIndex == index) return;
    m_selectedDisplayIndex = index;
    applySelectedOutput(true);
}

int DisplayController::enabledDisplayCount() const {
    int c = 0;
    for (const auto& o : m_outputs) {
        if (o.enabled) ++c;
    }
    return c;
}

void DisplayController::setSingleDisplayOnly(int index) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    for (size_t i = 0; i < m_outputs.size(); ++i) {
        const bool on = (static_cast<int>(i) == index);
        m_outputs[i].enabled = on;
        m_outputs[i].isPrimary = on;
        m_outputs[i].mirrorOf.clear();
        if (on) {
            m_outputs[i].x = 0;
            m_outputs[i].y = 0;
        }
    }
    m_projectionMode = static_cast<int>(tinexus::ipcd::protocol::DisplayProjectionMode::Single);
    m_selectedDisplayIndex = index;
    applySelectedOutput(true);
    applyFullLayout(true);
}

void DisplayController::setOutputEnabled(int index, bool enabled) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    if (!enabled && enabledDisplayCount() <= 1 && m_outputs[static_cast<size_t>(index)].enabled) {
        emit toastRequested(QStringLiteral("Cannot disable the last active display"), true);
        return;
    }
    m_outputs[static_cast<size_t>(index)].enabled = enabled;
    if (!enabled && m_outputs[static_cast<size_t>(index)].isPrimary) {
        m_outputs[static_cast<size_t>(index)].isPrimary = false;
        for (auto& o : m_outputs) {
            if (o.enabled) { o.isPrimary = true; break; }
        }
    }
    applySelectedOutput(true);
    applyFullLayout(true);
}

void DisplayController::setOutputPrimary(int index) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    if (!m_outputs[static_cast<size_t>(index)].enabled) return;
    for (size_t i = 0; i < m_outputs.size(); ++i) {
        m_outputs[i].isPrimary = (static_cast<int>(i) == index);
    }
    applySelectedOutput(true);
    applyFullLayout(false);
}

void DisplayController::setOutputTransform(int index, int transform) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    m_outputs[static_cast<size_t>(index)].transform = std::clamp(transform, 0, 7);
    applySelectedOutput(true);
    applyFullLayout(true);
}

void DisplayController::setOutputPosition(int index, int x, int y) {
    if (index < 0 || index >= static_cast<int>(m_outputs.size())) return;
    m_outputs[static_cast<size_t>(index)].x = x;
    m_outputs[static_cast<size_t>(index)].y = y;
    m_projectionMode = 0;
    applySelectedOutput(true);
    applyFullLayout(true);
}

void DisplayController::applyFullLayout(bool requireConfirm) {
    using namespace tinexus::ipcd::protocol;
    struct {
        Header hdr;
        DisplayLayoutApplyPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = TINEXUS_IPC_MAGIC;
    msg.hdr.version = TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_LAYOUT_APPLY);
    msg.hdr.payload_len = sizeof(DisplayLayoutApplyPayload);
    msg.pld.projection_mode = static_cast<uint8_t>(
        tinexus::ipcd::protocol::normalize_projection_mode_value(static_cast<uint8_t>(std::clamp(m_projectionMode, 0, 3))));
    msg.pld.require_confirm = requireConfirm ? 1 : 0;

    uint8_t cnt = 0;
    for (const auto& o : m_outputs) {
        if (cnt >= kMaxDisplayLayoutOutputs) break;
        auto& e = msg.pld.entries[cnt++];
        std::strncpy(e.connector, o.connector.toStdString().c_str(), sizeof(e.connector) - 1);
        std::strncpy(e.mirror_of, o.mirrorOf.toStdString().c_str(), sizeof(e.mirror_of) - 1);
        e.x = o.x;
        e.y = o.y;
        e.width = o.width;
        e.height = o.height;
        e.refresh_mhz = o.refreshMhz;
        e.scale = kScaleFactors[std::clamp(o.scaleIndex, 0, 3)];
        e.enabled = o.enabled ? 1 : 0;
        e.primary = o.isPrimary ? 1 : 0;
        e.transform = static_cast<uint8_t>(std::clamp(o.transform, 0, 7));
        e.vrr = o.vrrEnabled ? 1 : 0;
    }
    msg.pld.count = cnt;

    if (!sendIpcPacket(&msg, sizeof(msg))) {
        emit toastRequested(QStringLiteral("Couldn't reach compositor to apply layout"), true);
        return;
    }
    if (requireConfirm) {
        m_pendingConfirm = true;
        m_revertSecondsRemaining = 15;
        emit confirmStateChanged();
        if (m_confirmPollTimer) m_confirmPollTimer->start();
    }
    QTimer::singleShot(220, this, &DisplayController::refreshHardware);
}

void DisplayController::keepDisplayChanges() {
    using namespace tinexus::ipcd::protocol;
    Header hdr{};
    hdr.magic = TINEXUS_IPC_MAGIC;
    hdr.version = TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_KEEP_CHANGES);
    hdr.payload_len = 0;
    if (!sendIpcPacket(&hdr, sizeof(hdr))) {
        m_keepAwaitingResult = false;
        if (m_keepTimeoutTimer) m_keepTimeoutTimer->stop();
        emit toastRequested(QStringLiteral("Couldn't reach compositor to save display settings"), true);
        return;
    }
    // Wait for compositor DISPLAY_CONFIG_RESULT before claiming "saved" or committing scale.
    m_keepAwaitingResult = true;
    if (m_keepTimeoutTimer) m_keepTimeoutTimer->start();
}

void DisplayController::revertDisplayChanges() {
    using namespace tinexus::ipcd::protocol;
    m_keepAwaitingResult = false;
    if (m_keepTimeoutTimer) m_keepTimeoutTimer->stop();
    Header hdr{};
    hdr.magic = TINEXUS_IPC_MAGIC;
    hdr.version = TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_REVERT_CHANGES);
    hdr.payload_len = 0;
    if (sendIpcPacket(&hdr, sizeof(hdr))) {
        m_displayScaleIndex = m_committedScaleIndex;
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].scaleIndex = m_committedScaleIndex;
        }
        m_pendingConfirm = false;
        m_revertSecondsRemaining = 0;
        if (m_confirmPollTimer) m_confirmPollTimer->stop();
        emit displayScaleIndexChanged();
        emit displayHardwareChanged();
        emit confirmStateChanged();
        emit toastRequested(QStringLiteral("Reverted display settings"), false);
    }
    QTimer::singleShot(220, this, &DisplayController::refreshHardware);
}

void DisplayController::identifyDisplays() {
    using namespace tinexus::ipcd::protocol;
    Header hdr{};
    hdr.magic = TINEXUS_IPC_MAGIC;
    hdr.version = TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_IDENTIFY_REQ);
    hdr.payload_len = 0;
    sendIpcPacket(&hdr, sizeof(hdr));
}

void DisplayController::setProjectionMode(int mode) {
    using namespace tinexus::ipcd::protocol;
    if (m_outputs.size() < 2) {
        if (m_projectionMode != static_cast<int>(DisplayProjectionMode::Extend)) {
            m_projectionMode = static_cast<int>(DisplayProjectionMode::Extend);
            emit displayHardwareChanged();
        }
        return;
    }
    bool wasLegacyBuiltIn = false;
    const DisplayProjectionMode normMode =
        normalize_projection_mode_value(static_cast<uint8_t>(std::clamp(mode, 0, 3)), &wasLegacyBuiltIn);
    mode = static_cast<int>(normMode);
    if (!wasLegacyBuiltIn && m_projectionMode == mode) return;

    m_projectionMode = mode;

    QString targetConnector;
    if (normMode == DisplayProjectionMode::Single) {
        if (wasLegacyBuiltIn) {
            for (const auto& o : m_outputs) {
                if (o.isBuiltIn) { targetConnector = o.connector; break; }
            }
            if (targetConnector.isEmpty() && !m_outputs.empty()) {
                targetConnector = m_outputs.front().connector;
            }
        } else if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            targetConnector = m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].connector;
        } else if (!m_outputs.empty()) {
            targetConnector = m_outputs.front().connector;
        }
    }

    for (size_t i = 0; i < m_outputs.size(); ++i) {
        auto& o = m_outputs[i];
        if (normMode == DisplayProjectionMode::Single) {
            o.enabled = (o.connector == targetConnector);
            o.isPrimary = o.enabled;
        } else {
            o.enabled = true;
        }
    }

    // Automatically focus an enabled display when switching to single-screen projection
    if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size()) &&
        !m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].enabled) {
        for (size_t i = 0; i < m_outputs.size(); ++i) {
            if (m_outputs[i].enabled) {
                m_selectedDisplayIndex = static_cast<int>(i);
                break;
            }
        }
    }
    applySelectedOutput(true);

    struct {
        Header hdr;
        DisplayProjectionPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = TINEXUS_IPC_MAGIC;
    msg.hdr.version = TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_SET_PROJECTION);
    msg.hdr.payload_len = sizeof(DisplayProjectionPayload);
    msg.pld.mode = static_cast<uint8_t>(normMode);
    if (!targetConnector.isEmpty()) {
        std::strncpy(msg.pld.preferred_external, targetConnector.toStdString().c_str(),
                     sizeof(msg.pld.preferred_external) - 1);
    }

    const bool sent = sendIpcPacket(&msg, sizeof(msg));
    if (!sent) {
        emit toastRequested(QStringLiteral("Couldn't reach compositor to change display mode"), true);
        QTimer::singleShot(80, this, &DisplayController::refreshHardware);
        return;
    }

    static constexpr const char* kModeToast[] = {
        "Displays set to Extend",
        "Displays set to Mirror",
        "Using single screen only"
    };
    emit toastRequested(QString::fromLatin1(kModeToast[static_cast<size_t>(normMode)]), false);
    QTimer::singleShot(260, this, &DisplayController::refreshHardware);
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
        m_resolution = QStringLiteral("1920 × 1080");
        m_refreshRate = QStringLiteral("60 Hz");
        m_connectorName = QStringLiteral("eDP-1");
    }

    parseOutputsTelemetry();

    if (m_pendingVerifyRefresh) {
        m_pendingVerifyRefresh = false;
        const bool modeMatched =
            (m_requestedWidth <= 0 || m_curWidth == m_requestedWidth) &&
            (m_requestedHeight <= 0 || m_curHeight == m_requestedHeight) &&
            (m_requestedRefreshMhz <= 0 || std::abs(m_curRefreshMhz - m_requestedRefreshMhz) <= 1500);
        if (modeMatched) {
            emit toastRequested(QStringLiteral("Display updated to %1 at %2").arg(m_resolution, m_refreshRate), false);
            emit settingModified(QStringLiteral("resolution"), QStringLiteral("%1x%2").arg(m_curWidth).arg(m_curHeight));
            emit settingModified(QStringLiteral("refresh_mhz"), m_curRefreshMhz);
        } else {
            emit toastRequested(
                QStringLiteral("Couldn't apply %1×%2 at %3 Hz (kept %4 at %5)")
                    .arg(m_requestedWidth)
                    .arg(m_requestedHeight)
                    .arg(std::round(m_requestedRefreshMhz / 1000.0))
                    .arg(m_resolution, m_refreshRate),
                true);
        }
    }

    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());

    emit displayScaleIndexChanged();
    emit vrrEnabledChanged();
    emit displayHardwareChanged();
    emit compositorInfoChanged();
}

void DisplayController::closeIpcSocket() {
    m_ipcNotifier.reset();
    m_ipcRxBuffer.clear();
    if (m_ipcFd >= 0) {
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void DisplayController::handleDisplayConfigResult(bool ok,
                                                  bool pendingConfirm,
                                                  int revertSecs,
                                                  bool reverted,
                                                  const QString& message) {
    if (m_keepAwaitingResult) {
        if (ok && !pendingConfirm && !reverted) {
            m_keepAwaitingResult = false;
            if (m_keepTimeoutTimer) m_keepTimeoutTimer->stop();
            m_committedScaleIndex = m_displayScaleIndex;
            m_pendingConfirm = false;
            m_revertSecondsRemaining = 0;
            if (m_confirmPollTimer) m_confirmPollTimer->stop();
            emit confirmStateChanged();
            emit toastRequested(
                message.isEmpty() ? QStringLiteral("Display settings saved") : message,
                false);
            QTimer::singleShot(180, this, &DisplayController::refreshHardware);
            return;
        }
        if (!ok) {
            m_keepAwaitingResult = false;
            if (m_keepTimeoutTimer) m_keepTimeoutTimer->stop();
            m_pendingConfirm = pendingConfirm;
            m_revertSecondsRemaining = revertSecs;
            emit confirmStateChanged();
            emit toastRequested(
                message.isEmpty() ? QStringLiteral("Display settings were not saved") : message,
                true);
            return;
        }
    }

    m_pendingConfirm = pendingConfirm;
    m_revertSecondsRemaining = pendingConfirm ? revertSecs : 0;
    if (!pendingConfirm && m_confirmPollTimer) {
        m_confirmPollTimer->stop();
    }
    emit confirmStateChanged();
    if (!ok && !message.isEmpty()) {
        emit toastRequested(message, true);
    }
}

void DisplayController::readIpcResponses() {
    using namespace tinexus::ipcd::protocol;
    if (m_ipcFd < 0) return;

    char buf[1024];
    for (;;) {
        const ssize_t n = ::recv(m_ipcFd, buf, sizeof(buf), MSG_DONTWAIT);
        if (n > 0) {
            m_ipcRxBuffer.append(buf, static_cast<qsizetype>(n));
        } else if (n == 0) {
            closeIpcSocket();
            return;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;
        } else {
            closeIpcSocket();
            return;
        }
    }

    while (m_ipcRxBuffer.size() >= static_cast<qsizetype>(sizeof(Header))) {
        Header hdr{};
        std::memcpy(&hdr, m_ipcRxBuffer.constData(), sizeof(hdr));
        if (hdr.magic != TINEXUS_IPC_MAGIC || hdr.payload_len > 65536u) {
            m_ipcRxBuffer.clear();
            return;
        }
        const qsizetype frameSize = static_cast<qsizetype>(sizeof(Header)) +
                                    static_cast<qsizetype>(hdr.payload_len);
        if (m_ipcRxBuffer.size() < frameSize) {
            return;
        }
        if (hdr.msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_CONFIG_RESULT) &&
            hdr.payload_len == sizeof(DisplayConfigResultPayload)) {
            DisplayConfigResultPayload pld{};
            std::memcpy(&pld, m_ipcRxBuffer.constData() + sizeof(Header), sizeof(pld));
            pld.message[sizeof(pld.message) - 1] = '\0';
            handleDisplayConfigResult(
                pld.ok != 0,
                pld.pending_confirmation != 0,
                static_cast<int>(pld.revert_seconds_remaining),
                pld.reverted != 0,
                QString::fromUtf8(pld.message));
        }
        m_ipcRxBuffer.remove(0, frameSize);
    }
}

bool DisplayController::sendIpcPacket(const void* data, size_t len) {
    using namespace tinexus::ipcd::protocol;
    const std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (m_ipcFd < 0) {
            m_ipcFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (m_ipcFd < 0) break;
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(m_ipcFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
                closeIpcSocket();
                break;
            }
            struct {
                Header hdr;
                uint16_t topic;
            } __attribute__((packed)) sub{};
            sub.hdr.magic = TINEXUS_IPC_MAGIC;
            sub.hdr.version = TINEXUS_IPC_VERSION_1;
            sub.hdr.msg_type = static_cast<uint16_t>(MessageType::SYS_SUBSCRIBE_TOPIC);
            sub.hdr.payload_len = sizeof(sub.topic);
            sub.topic = static_cast<uint16_t>(DisplayMessageType::DISPLAY_CONFIG_RESULT);
            (void)::send(m_ipcFd, &sub, sizeof(sub), MSG_NOSIGNAL);

            m_ipcNotifier = std::make_unique<QSocketNotifier>(m_ipcFd, QSocketNotifier::Read, this);
            connect(m_ipcNotifier.get(), &QSocketNotifier::activated,
                    this, &DisplayController::readIpcResponses);
        }
        ssize_t n = ::send(m_ipcFd, data, len, MSG_NOSIGNAL);
        if (n == static_cast<ssize_t>(len)) {
            return true;
        }
        closeIpcSocket();
    }
    return false;
}

void DisplayController::sendDisplayIpc(uint8_t flags) {
    using namespace tinexus::ipcd::protocol;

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

    const bool sent = sendIpcPacket(&msg, sizeof(msg));
    if (!sent) {
        emit toastRequested(QStringLiteral("Couldn't reach compositor to apply display settings"), true);
    }

    if ((flags & (DISPLAY_FLAG_MODE | DISPLAY_FLAG_SCALE | DISPLAY_FLAG_VRR)) != 0) {
        QTimer::singleShot(260, this, &DisplayController::refreshHardware);
    }
}

void DisplayController::setDisplayScaleIndex(int index) {
    index = std::clamp(index, 0, 3);
    if (m_displayScaleIndex != index) {
        m_displayScaleIndex = index;
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].scaleIndex = index;
        }
        emit displayScaleIndexChanged();
        emit displayHardwareChanged();
        // displays.toml is the single source of truth: never persist scale before Keep.
        applyFullLayout(true);
    }
}

void DisplayController::applyLoadedScaleIndex(int index) {
    index = std::clamp(index, 0, 3);
    m_committedScaleIndex = index;
    if (m_displayScaleIndex != index) {
        m_displayScaleIndex = index;
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].scaleIndex = index;
        }
        emit displayScaleIndexChanged();
        emit displayHardwareChanged();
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
    m_resolution = QStringLiteral("%1 × %2").arg(m_curWidth).arg(m_curHeight);
    m_refreshRate = formatRefreshLabel(m_curRefreshMhz);
    m_displaySubtitle = QStringLiteral("%1 · %2 · %3").arg(m_connectorName, m_resolution, m_refreshRate);
    if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
        auto& out = m_outputs[static_cast<size_t>(m_selectedDisplayIndex)];
        out.width = m_curWidth;
        out.height = m_curHeight;
        out.refreshMhz = m_curRefreshMhz;
    }

    m_pendingVerifyRefresh = true;
    m_requestedWidth = nw;
    m_requestedHeight = nh;
    m_requestedRefreshMhz = bestMhz;
    rebuildModeLists(m_curWidth, m_curHeight, m_curRefreshMhz);
    emit displayHardwareChanged();
    applyFullLayout(true);
}

void DisplayController::setRefreshIndex(int index) {
    if (index < 0 || index >= static_cast<int>(m_availableRatesMhz.size())) return;
    m_curRefreshMhz = m_availableRatesMhz[static_cast<size_t>(index)];
    m_currentRefreshIndex = index;
    m_refreshRate = (index < m_availableRefreshRates.size()) ? m_availableRefreshRates.at(index) : formatRefreshLabel(m_curRefreshMhz);
    m_displaySubtitle = QStringLiteral("%1 · %2 · %3").arg(m_connectorName, m_resolution, m_refreshRate);
    if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
        m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].refreshMhz = m_curRefreshMhz;
    }
    m_pendingVerifyRefresh = false;
    emit displayHardwareChanged();
    applyFullLayout(true);
}

void DisplayController::applyLoadedMode(const QString& resolution, int refreshMhz) {
    int w = m_curWidth;
    int h = m_curHeight;
    const QString cleaned = resolution.trimmed().toLower();
    const qsizetype xp = cleaned.indexOf(QLatin1Char('x'));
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
        m_resolution = QStringLiteral("%1 × %2").arg(m_curWidth).arg(m_curHeight);
        m_refreshRate = formatRefreshLabel(m_curRefreshMhz);
        m_displaySubtitle = QStringLiteral("%1 · %2 · %3").arg(m_connectorName, m_resolution, m_refreshRate);
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            auto& out = m_outputs[static_cast<size_t>(m_selectedDisplayIndex)];
            out.width = m_curWidth;
            out.height = m_curHeight;
            out.refreshMhz = m_curRefreshMhz;
        }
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
        emit toastRequested(enabled ? QStringLiteral("Night Light turned on (%1K)").arg(m_nightLightTemp)
                                    : QStringLiteral("Night Light turned off"), false);
    }
}

void DisplayController::setNightLightSilent(bool enabled) {
    if (m_nightLight != enabled) {
        m_nightLight = enabled;
        emit nightLightChanged();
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
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].vrrEnabled = enabled;
        }
        sendDisplayIpc(tinexus::ipcd::protocol::DISPLAY_FLAG_VRR);
        emit vrrEnabledChanged();
        emit displayHardwareChanged();
        emit settingModified(QStringLiteral("vrr_enabled"), enabled);
    }
}

void DisplayController::setVrrEnabledSilent(bool enabled) {
    if (m_vrrEnabled != enabled) {
        m_vrrEnabled = enabled;
        if (m_selectedDisplayIndex >= 0 && m_selectedDisplayIndex < static_cast<int>(m_outputs.size())) {
            m_outputs[static_cast<size_t>(m_selectedDisplayIndex)].vrrEnabled = enabled;
        }
        emit vrrEnabledChanged();
        emit displayHardwareChanged();
    }
}

} // namespace tinexus::settings_ui
