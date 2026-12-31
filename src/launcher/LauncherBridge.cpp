// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LauncherBridge.cpp — C++20 QObject Bridge for tinexus-launcher
// ============================================================================
#include "LauncherBridge.hpp"
#include <QtCore/QProcess>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTextStream>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QLocalSocket>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusConnection>
#include <QtQuick/QQuickWindow>
#include <common/AppearanceUtils.hpp>
#include <common/AppId.hpp>
#include <common/DBusNames.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RestoreClient.hpp>
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <ui_helpers/WaylandBlurHelper.hpp>
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include <sstream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace tinexus::launcher {

struct LauncherBridge::BlurProtocolState : public tinexus::common::ui::WaylandBlurHelper {};

LauncherBridge::LauncherBridge(QObject* parent)
    : QObject(parent)
    , m_blurState(std::make_unique<BlurProtocolState>())
{
    // Desktop applications are sourced exclusively from XDG .desktop files in scanDesktopApps().
    // Keep only real system power & session actions here.
    m_systemActions = {
        LauncherItem{"Lock Screen", "tinexus-lock", "Lock the current desktop session", "system-lock-screen", "System", false},
        LauncherItem{"Restart", "systemctl reboot", "Reboot the platform", "system-reboot", "System", false},
        LauncherItem{"Shut Down", "systemctl poweroff", "Safely power off the computer", "system-shutdown", "System", false},
        LauncherItem{"Sleep", "systemctl suspend", "Suspend system to RAM", "system-suspend", "System", false},
        LauncherItem{"Log Out", "tinexus-session logout", "End current user session", "system-log-out", "System", false}
    };

    m_settingsEntries = {
        LauncherItem{"Display & Night Light Settings", "tinexus-settings-ui --page display", "Resolution, scaling, brightness & color temperature", "preferences-desktop-display", "Settings", false, "display screen monitor resolution scale brightness night light vrr refresh rate"},
        LauncherItem{"Sound & Audio Settings", "tinexus-settings-ui --page sound", "Volume, output sink, microphone & alert sounds", "preferences-desktop-sound", "Settings", false, "sound audio volume mute speaker headphones microphone pipewire"},
        LauncherItem{"Appearance & Wallpaper Settings", "tinexus-settings-ui --page personalization", "Theme mode, accent colors & desktop wallpaper", "preferences-desktop-theme", "Settings", false, "appearance personalization theme dark light wallpaper background accent"},
        LauncherItem{"Wi-Fi & Network Settings", "tinexus-settings-ui --page network", "Wireless networks, Ethernet & IP status", "network-wireless", "Settings", false, "wifi wi-fi network internet ip ethernet wireless"},
        LauncherItem{"Power & Battery Settings", "tinexus-settings-ui --page system", "Screen timeout, sleep & battery profile", "preferences-system-power", "Settings", false, "power battery sleep timeout energy lock charging"},
        LauncherItem{"Keyboard Shortcuts", "tinexus-settings-ui --page shortcuts", "View and customize desktop keybindings", "preferences-desktop-keyboard", "Settings", false, "shortcuts keyboard hotkeys keybindings"},
        LauncherItem{"Privacy & Security Settings", "tinexus-settings-ui --page privacy", "App sandbox, guard & trust permissions", "preferences-system-privacy", "Settings", false, "privacy security guard sandbox permissions"},
        LauncherItem{"About This System", "tinexus-settings-ui --page about", "Hardware specs, OS version & software updates", "help-about", "Settings", false, "about system info hardware cpu gpu version updates"},
        LauncherItem{"Bluetooth Settings", "tinexus-settings-ui --page bluetooth", "Pair and manage wireless accessories", "preferences-system-bluetooth", "Settings", false, "bluetooth pairing wireless headphones audio"},
        LauncherItem{"Users & Accounts", "tinexus-settings-ui --page users", "Manage local accounts & authentication", "system-users", "Settings", false, "users accounts profile password"},
        LauncherItem{"Dock Settings", "tinexus-settings-ui --page dock", "Icon size, hover magnification, auto-hide & indicators", "user-desktop", "Settings", false, "dock taskbar icon size magnification auto-hide indicators"}
    };

    m_appWatchDebounceTimer = new QTimer(this);
    m_appWatchDebounceTimer->setSingleShot(true);
    m_appWatchDebounceTimer->setInterval(250);
    connect(m_appWatchDebounceTimer, &QTimer::timeout, this, &LauncherBridge::reloadAppsAndIcons);
    connect(&m_appWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_appWatchDebounceTimer->start();
    });
    setupAppAndIconWatcher();

    reloadAppearance();
    QTimer::singleShot(500, this, &LauncherBridge::refreshCompositorBlurState);
    QTimer::singleShot(2000, this, &LauncherBridge::refreshCompositorBlurState);
    if (auto bus = QDBusConnection::sessionBus(); bus.isConnected()) {
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
    }

    scanDesktopApps();
    indexUserFilesAsync();
    refreshResults();
    setupIpcdClient();
}

void LauncherBridge::refreshCompositorBlurState() {
    bool nextBlur = false;
    const std::string blurPath = tinexus::common::RuntimePaths::get_compositor_blur_state_path();
    QFile blurFile(QString::fromStdString(blurPath));
    if (blurFile.open(QIODevice::ReadOnly)) {
        const QByteArray val = blurFile.readAll().trimmed();
        nextBlur = (val == "1");
    }
    if (m_compositorBlurActive != nextBlur) {
        m_compositorBlurActive = nextBlur;
        emit compositorBlurActiveChanged();
    }
}

bool LauncherBridge::jellyFrameTraceEnabled() const {
    return qEnvironmentVariableIntValue("TINEXUS_JELLY_FRAME_TRACE") == 1;
}

void LauncherBridge::reloadAppearance() {
    refreshCompositorBlurState();
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    setReducedMotion(st.reduced_motion);
    if (m_darkMode != st.dark_mode || m_accentColor != nextAccent ||
        m_accentIndex != st.accent_index || m_accentBtnText != nextBtnText) {
        m_darkMode = st.dark_mode;
        m_accentColor = nextAccent;
        m_accentIndex = st.accent_index;
        m_accentBtnText = nextBtnText;
        emit appearanceChanged();
    }
}

LauncherBridge::~LauncherBridge() {
    if (m_fileIndexCancel) {
        m_fileIndexCancel->store(true, std::memory_order_relaxed);
    }
}

void LauncherBridge::setLauncherWindow(QQuickWindow* window) {
    m_launcherWindow = window;
}

void LauncherBridge::setAppIconProvider(tinexus::common::ui::AppIconProvider* provider) {
    m_iconProvider = provider;
}

void LauncherBridge::setupAppAndIconWatcher() {
    tinexus::common::ui::AppIconProvider::populateDesktopAndIconWatcher(m_appWatcher);
}

void LauncherBridge::reloadAppsAndIcons() {
    setupAppAndIconWatcher();
    tinexus::common::DesktopEntryResolver::instance().reload();
    tinexus::common::ui::AppIconProvider::reloadSystemIconThemes();
    if (m_iconProvider) {
        m_iconProvider->clearCache();
    }
    ++m_iconRevision;
    scanDesktopApps();
    refreshResults();
}

void LauncherBridge::setupIpcdClient() {
    m_ipcSocket = new QLocalSocket(this);
    m_ipcReconnectTimer = new QTimer(this);
    m_ipcReconnectTimer->setSingleShot(true);

    connect(m_ipcSocket, &QLocalSocket::connected, this, [this]() {
        m_ipcReconnectTimer->stop();
        m_ipcBackoffMs = 500;
        const QRect r = m_lastBlurRegion.isEmpty() ? QRect(0, 0, 0, 0) : m_lastBlurRegion.boundingRect();
        sendLauncherBlurIpc(r.x(), r.y(), r.width(), r.height(), m_lastBlurRadius, m_lastBlurVisible);
    });
    connect(m_ipcSocket, &QLocalSocket::disconnected, this, [this]() {
        if (!m_ipcReconnectTimer->isActive()) {
            m_ipcReconnectTimer->start(m_ipcBackoffMs);
            m_ipcBackoffMs = std::min(5000, m_ipcBackoffMs * 2);
        }
    });
    connect(m_ipcSocket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError) {
        if (!m_ipcReconnectTimer->isActive()) {
            m_ipcReconnectTimer->start(m_ipcBackoffMs);
            m_ipcBackoffMs = std::min(5000, m_ipcBackoffMs * 2);
        }
    });
    connect(m_ipcReconnectTimer, &QTimer::timeout, this, &LauncherBridge::tryConnectIpcd);
    tryConnectIpcd();
}

void LauncherBridge::tryConnectIpcd() {
    if (!m_ipcSocket) return;
    if (m_ipcSocket->state() == QLocalSocket::ConnectedState ||
        m_ipcSocket->state() == QLocalSocket::ConnectingState) {
        return;
    }
    const QString sockPath = QString::fromStdString(tinexus::common::RuntimePaths::get_ipc_socket_path());
    m_ipcSocket->connectToServer(sockPath);
}

void LauncherBridge::sendLauncherBlurIpc(int x, int y, int w, int h, double cornerRadius, bool visible) {
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) {
        tryConnectIpcd();
        return;
    }
    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::LauncherBlurRegionPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::LAUNCHER_BLUR_REGION);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld.x = x;
    msg.pld.y = y;
    msg.pld.w = w;
    msg.pld.h = h;
    msg.pld.corner_radius = static_cast<float>(cornerRadius);
    msg.pld.visible = visible ? 1 : 0;

    const char* raw = reinterpret_cast<const char*>(&msg);
    m_ipcSocket->write(raw, sizeof(msg));
    m_ipcSocket->flush();
    m_hasSentBlurOnce = true;
}

void LauncherBridge::syncBlurRegion(int x, int y, int width, int height, bool visible, double cornerRadius) {
    QRegion region;
    if (visible && width > 0 && height > 0) {
        region = QRegion(std::max(0, x), std::max(0, y), width, height);
    }
    const QRect rect = region.isEmpty() ? QRect(0, 0, 0, 0) : region.boundingRect();
    if (m_hasSentBlurOnce &&
        m_lastBlurVisible == visible &&
        m_lastBlurRegion == region &&
        std::abs(m_lastBlurRadius - cornerRadius) < 0.1) {
        return;
    }
    m_lastBlurVisible = visible;
    m_lastBlurRegion = region;
    m_lastBlurRadius = cornerRadius;
    sendLauncherBlurIpc(rect.x(), rect.y(), rect.width(), rect.height(), cornerRadius, visible);
    if (m_blurState) {
        m_blurState->applyToWindow(m_launcherWindow, visible, region);
    }
}

void LauncherBridge::scanDesktopApps() {
    m_allApps.clear();

    const auto appDirs = tinexus::common::desktop::standard_desktop_dirs();
    const auto effectiveFiles = tinexus::common::desktop::collect_effective_desktop_files(appDirs);

    std::unordered_set<std::string> seenDesktopIds;
    for (const auto& entryPath : effectiveFiles) {
        auto parsed = tinexus::common::desktop::parse_desktop_entry(entryPath);
        if (!parsed) continue;

        const std::string desktopFileName = !parsed->desktop_file_name.empty()
            ? parsed->desktop_file_name
            : entryPath.filename().string();
        const std::string dedupKey = tinexus::common::desktop::to_lower(desktopFileName);
        if (!seenDesktopIds.insert(dedupKey).second) {
            continue;
        }

        const QString name = QString::fromStdString(parsed->name);
        const QString exec = QString::fromStdString(parsed->exec);
        const QString icon = parsed->icon.empty()
            ? QStringLiteral("application-x-executable")
            : QString::fromStdString(parsed->icon);
        const QString comment = parsed->comment.empty()
            ? QStringLiteral("Application")
            : QString::fromStdString(parsed->comment);
        const QString desktopId = QString::fromStdString(desktopFileName);

        m_allApps.push_back(LauncherItem{
            name,
            exec,
            comment,
            icon,
            QStringLiteral("App"),
            parsed->terminal,
            {},
            desktopId
        });
    }

    for (const auto& action : m_systemActions) {
        m_allApps.push_back(action);
    }
}

void LauncherBridge::setAllApps(const std::vector<LauncherItem>& apps) {
    m_allApps = apps;
    refreshResults();
}

void LauncherBridge::setReducedMotion(bool rm) {
    if (m_reducedMotion != rm) {
        m_reducedMotion = rm;
        emit reducedMotionChanged();
    }
}

void LauncherBridge::setQuery(const QString& q) {
    if (m_query != q) {
        m_query = q;
        emit queryChanged();
        refreshResults();
        setSelectedIndex(0);
    }
}

void LauncherBridge::setSelectedIndex(int idx) {
    if (m_results.empty()) {
        m_selectedIndex = 0;
    } else {
        m_selectedIndex = std::clamp(idx, 0, static_cast<int>(m_results.size()) - 1);
    }
    emit selectedIndexChanged();
}

void LauncherBridge::selectNext() {
    if (m_results.empty()) return;
    setSelectedIndex((m_selectedIndex + 1) % static_cast<int>(m_results.size()));
}

void LauncherBridge::selectPrev() {
    if (m_results.empty()) return;
    setSelectedIndex((m_selectedIndex - 1 + static_cast<int>(m_results.size())) % static_cast<int>(m_results.size()));
}

void LauncherBridge::tabComplete() {
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_results.size())) {
        setQuery(m_results[static_cast<size_t>(m_selectedIndex)].name);
    }
}

void LauncherBridge::launchSelected() {
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_results.size())) {
        launchIndex(m_selectedIndex);
    }
}

void LauncherBridge::launchIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return;
    const auto& item = m_results[static_cast<size_t>(idx)];

    if (item.kind == QStringLiteral("Calculator")) {
        closeLauncher();
        return;
    }

    if (item.kind == QStringLiteral("System")) {
        if (item.exec == QStringLiteral("systemctl poweroff") ||
            item.exec == QStringLiteral("systemctl reboot") ||
            item.exec == QStringLiteral("systemctl suspend") ||
            item.exec == QStringLiteral("tinexus-session logout")) {
            m_confirmExec = item.exec;
            if (item.exec == QStringLiteral("systemctl poweroff")) {
                m_confirmTitle = QStringLiteral("Shut Down Computer");
                m_confirmMessage = QStringLiteral("Are you sure you want to shut down your computer now?");
                m_confirmButtonLabel = QStringLiteral("Shut Down");
                m_confirmDanger = true;
            } else if (item.exec == QStringLiteral("systemctl reboot")) {
                m_confirmTitle = QStringLiteral("Restart Computer");
                m_confirmMessage = QStringLiteral("Are you sure you want to restart your computer now?");
                m_confirmButtonLabel = QStringLiteral("Restart");
                m_confirmDanger = false;
            } else if (item.exec == QStringLiteral("systemctl suspend")) {
                m_confirmTitle = QStringLiteral("Put Computer to Sleep");
                m_confirmMessage = QStringLiteral("Are you sure you want to suspend the computer to RAM now?");
                m_confirmButtonLabel = QStringLiteral("Sleep");
                m_confirmDanger = false;
            } else {
                m_confirmTitle = QStringLiteral("Log Out of Tinexus");
                m_confirmMessage = QStringLiteral("Unsaved work in open applications may be lost. End session now?");
                m_confirmButtonLabel = QStringLiteral("Log Out");
                m_confirmDanger = false;
            }
            m_confirmOpen = true;
            emit confirmChanged();
            return;
        }
    }

    if (item.kind == QStringLiteral("File") || item.kind == QStringLiteral("Web")) {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QProcess proc;
        proc.setProgram(QStringLiteral("xdg-open"));
        proc.setArguments({item.exec});
        proc.setProcessEnvironment(env);
        proc.startDetached();
        closeLauncher();
        return;
    }

    const bool allowRestore = (item.kind == QStringLiteral("App")) &&
                              tinexus::common::is_plain_app_launch(item.exec.toStdString(), item.isTerminal);
    spawnApp(item.exec, item.isTerminal, item.desktopId, allowRestore);
    closeLauncher();
}

void LauncherBridge::confirmPendingAction() {
    if (!m_confirmOpen || m_confirmExec.isEmpty()) return;
    const QString execCmd = m_confirmExec;
    m_confirmOpen = false;
    m_confirmExec.clear();
    emit confirmChanged();

    QString mappedAction;
    if (execCmd == QLatin1String("systemctl reboot")) {
        mappedAction = QStringLiteral("reboot");
    } else if (execCmd == QLatin1String("systemctl poweroff")) {
        mappedAction = QStringLiteral("shutdown");
    } else if (execCmd == QLatin1String("systemctl suspend")) {
        mappedAction = QStringLiteral("sleep");
    } else if (execCmd == QLatin1String("tinexus-session logout")) {
        mappedAction = QStringLiteral("logout");
    }

    if (!mappedAction.isEmpty()) {
        if (m_ipcSocket && m_ipcSocket->state() == QLocalSocket::ConnectedState) {
            struct {
                tinexus::ipcd::protocol::Header hdr;
                tinexus::ipcd::protocol::PowerActionRequestPayload pld;
            } __attribute__((packed)) msg{};
            msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
            msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
            msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::POWER_ACTION_REQUEST);
            msg.hdr.payload_len = sizeof(msg.pld);
            const QByteArray actBytes = mappedAction.toLatin1();
            std::memcpy(msg.pld.action, actBytes.constData(),
                        std::min<size_t>(static_cast<size_t>(actBytes.size()), sizeof(msg.pld.action) - 1));
            msg.pld.skip_confirm = 1;
            m_ipcSocket->write(reinterpret_cast<const char*>(&msg), sizeof(msg));
            m_ipcSocket->flush();
            closeLauncher();
            return;
        }
        if (qEnvironmentVariable("TINEXUS_POWER_ACTION_DRY_RUN") == QLatin1String("1")) {
            closeLauncher();
            return;
        }
    }

    spawnApp(execCmd, false);
    closeLauncher();
}

void LauncherBridge::cancelPendingAction() {
    if (!m_confirmOpen && m_confirmExec.isEmpty()) return;
    m_confirmOpen = false;
    m_confirmExec.clear();
    emit confirmChanged();
}

void LauncherBridge::pinToDock(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return;
    const auto& item = m_results[static_cast<size_t>(idx)];
    if (item.kind == QStringLiteral("Calculator") ||
        item.kind == QStringLiteral("Store") ||
        item.kind == QStringLiteral("Settings") ||
        item.kind == QStringLiteral("File") ||
        item.kind == QStringLiteral("Web")) {
        return;
    }

    QString appId = item.desktopId;
    if (appId.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        appId.chop(8);
    }
    if (appId.isEmpty()) {
        appId = item.exec;
        if (appId.startsWith(QStringLiteral("env "))) {
            QStringList p = appId.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            appId = p.isEmpty() ? QString() : p.last();
        } else {
            QStringList p = appId.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            appId = p.isEmpty() ? QString() : QFileInfo(p.first()).fileName();
        }
    }

    pinToDockByAppId(appId);
}

void LauncherBridge::pinToDockByAppId(const QString& appId) {
    if (appId.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Dock(),
        tinexus::common::dbus::qpath::Dock(),
        tinexus::common::dbus::qinterface::Dock(),
        QStringLiteral("PinApp")
    );
    msg << appId;
    QDBusConnection::sessionBus().send(msg);
}

static void enrichEnvironmentWithRuntime(QProcessEnvironment& env);

QString LauncherBridge::findInstallerAppId(const LauncherItem& item) const {
    if (item.kind != QLatin1String("App") || item.desktopId.isEmpty()) {
        return {};
    }
    const QString dataHome = qEnvironmentVariable("XDG_DATA_HOME").trimmed().isEmpty()
        ? (QDir::homePath() + QStringLiteral("/.local/share"))
        : qEnvironmentVariable("XDG_DATA_HOME").trimmed();
    const QDir manifestDir(dataHome + QStringLiteral("/tinexus/app-installer/manifests"));
    if (!manifestDir.exists()) {
        return {};
    }

    QString targetDesktop = item.desktopId;
    QString baseId = targetDesktop;
    if (baseId.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        baseId.chop(8);
    }
    if (baseId.startsWith(QLatin1String("tinexus-user-"))) {
        baseId = baseId.mid(QStringLiteral("tinexus-user-").size());
    }
    if (!baseId.isEmpty() && !baseId.contains(QLatin1Char('/')) && !baseId.contains(QLatin1String(".."))) {
        const QString directManifest = manifestDir.filePath(baseId + QStringLiteral(".json"));
        if (QFileInfo::exists(directManifest)) {
            return baseId;
        }
    }

    // Fallback: match manifest desktop_file basename (covers .deb entries tracked by App Installer).
    const QFileInfoList entries = manifestDir.entryInfoList({QStringLiteral("*.json")}, QDir::Files);
    for (const QFileInfo& fi : entries) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject()) continue;
        const QJsonObject obj = doc.object();
        const QString recId = obj.value(QStringLiteral("app_id")).toString();
        const QString recDesktop = obj.value(QStringLiteral("desktop_file")).toString();
        if (!recId.isEmpty() && !recDesktop.isEmpty() &&
            QFileInfo(recDesktop).fileName().compare(targetDesktop, Qt::CaseInsensitive) == 0) {
            return recId;
        }
    }
    return {};
}

bool LauncherBridge::canUninstallIndex(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return false;
    return !findInstallerAppId(m_results[static_cast<size_t>(idx)]).isEmpty();
}

bool LauncherBridge::canOpenNewWindowIndex(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return false;
    const auto& item = m_results[static_cast<size_t>(idx)];
    if (item.kind != QStringLiteral("App")) return false;
    const std::string key = !item.desktopId.isEmpty() ? item.desktopId.toStdString() : item.exec.toStdString();
    return tinexus::common::DesktopEntryResolver::instance().find_new_window_action(key).has_value();
}

void LauncherBridge::openNewWindowIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return;
    const auto& item = m_results[static_cast<size_t>(idx)];
    if (item.kind != QStringLiteral("App")) return;
    const std::string key = !item.desktopId.isEmpty() ? item.desktopId.toStdString() : item.exec.toStdString();
    const auto act = tinexus::common::DesktopEntryResolver::instance().find_new_window_action(key);
    if (!act || act->exec.empty()) return;
    spawnApp(QString::fromStdString(act->exec), false, item.desktopId, false);
    closeLauncher();
}

void LauncherBridge::uninstallIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return;
    const QString appId = findInstallerAppId(m_results[static_cast<size_t>(idx)]);
    if (appId.isEmpty()) return;

    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/tinexus-app-installer");
    QString exe;
    if (QFileInfo::exists(sibling)) {
        exe = sibling;
    } else if (QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-app-installer"))) {
        exe = QStringLiteral("/usr/bin/tinexus-app-installer");
    } else {
        exe = QStandardPaths::findExecutable(QStringLiteral("tinexus-app-installer"));
    }
    if (exe.isEmpty()) return;

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    enrichEnvironmentWithRuntime(env);
    QProcess proc;
    proc.setProgram(exe);
    proc.setArguments({QStringLiteral("--uninstall"), appId});
    proc.setProcessEnvironment(env);
    if (proc.startDetached()) {
        closeLauncher();
    }
}

static void enrichEnvironmentWithRuntime(QProcessEnvironment& env) {
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    env.remove(QStringLiteral("QSG_RHI_BACKEND"));
    if (env.value(QStringLiteral("QT_PLUGIN_PATH")) == QStringLiteral("/usr/lib/x86_64-linux-gnu/qt6/plugins")) {
        env.remove(QStringLiteral("QT_PLUGIN_PATH"));
    }
    if (env.value(QStringLiteral("QML_IMPORT_PATH")).startsWith(QStringLiteral("/usr/lib/x86_64-linux-gnu/qt6/qml"))) {
        env.remove(QStringLiteral("QML_IMPORT_PATH"));
    }
    if (env.value(QStringLiteral("QML2_IMPORT_PATH")).startsWith(QStringLiteral("/usr/lib/x86_64-linux-gnu/qt6/qml"))) {
        env.remove(QStringLiteral("QML2_IMPORT_PATH"));
    }
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland;xcb"));
    if (!env.contains(QStringLiteral("QT_QPA_PLATFORMTHEME")) || env.value(QStringLiteral("QT_QPA_PLATFORMTHEME")).isEmpty()) {
        env.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), QStringLiteral("qt5ct"));
    }
    if (!QFile::exists(QString::fromStdString(
            tinexus::common::RuntimePaths::get_runtime_dir() + "/safe_graphics_mode"))) {
        env.remove(QStringLiteral("LIBGL_ALWAYS_SOFTWARE"));
    }
    if (!env.contains(QStringLiteral("DISPLAY")) || !env.contains(QStringLiteral("WAYLAND_DISPLAY"))) {
        const QStringList envPaths = {
            QStringLiteral("/run/tinexus/hardware.env"),
            QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/env"),
        };
        for (const QString& envPath : envPaths) {
            QFile envFile(envPath);
            if (envFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                while (!envFile.atEnd()) {
                    QByteArray line = envFile.readLine().trimmed();
                    if (line.isEmpty() || line.startsWith('#')) continue;
                    const qsizetype eq = line.indexOf('=');
                    if (eq > 0) {
                        QString k = QString::fromUtf8(line.left(eq));
                        QString v = QString::fromUtf8(line.mid(eq + 1));
                        if (!env.contains(k)) {
                            env.insert(k, v);
                        }
                    }
                }
            }
        }
    }
}

void LauncherBridge::closeLauncher() {
    cancelPendingAction();
    setQuery(QString());
    notifyVisibilityChanged(false);
    emit closeRequested();
}

void LauncherBridge::notifyVisibilityChanged(bool visible) {
    if (visible) {
        refreshCompositorBlurState();
        indexUserFilesAsync();
    }
    if (m_lastBroadcastVisible == visible) return;
    m_lastBroadcastVisible = visible;
    QDBusMessage msg = QDBusMessage::createSignal(
        tinexus::common::dbus::qpath::Launcher(),
        tinexus::common::dbus::qinterface::Launcher(),
        QStringLiteral("LauncherVisibilityChanged"));
    msg << visible;
    QDBusConnection::sessionBus().send(msg);
}

void LauncherBridge::sendAppLaunchingIpc(const QString& appId) {
    if (appId.isEmpty()) return;
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) {
        tryConnectIpcd();
        return;
    }
    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::AppLaunchStartedPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_LAUNCH_STARTED);
    msg.hdr.payload_len = sizeof(msg.pld);
    QByteArray utf8 = appId.toUtf8();
    std::strncpy(msg.pld.app_id, utf8.constData(), sizeof(msg.pld.app_id) - 1);

    const char* raw = reinterpret_cast<const char*>(&msg);
    m_ipcSocket->write(raw, sizeof(msg));
    m_ipcSocket->flush();
}

void LauncherBridge::spawnApp(const QString& execCmd, bool inTerminal, const QString& desktopId, bool allowRestore) {
    if (allowRestore && !inTerminal) {
        QString candidate = desktopId.trimmed();
        if (candidate.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
            candidate.chop(8);
        }
        if (candidate.isEmpty()) {
            const QStringList parts = QProcess::splitCommand(execCmd);
            if (!parts.isEmpty()) {
                candidate = QFileInfo(parts.first()).fileName();
            }
        }
        if (!candidate.isEmpty() &&
            candidate != QStringLiteral("tinexus-lock") &&
            tinexus::common::try_restore_app_via_compositor(candidate.toStdString())) {
            tinexus::log::info("[Launcher] Restored existing window for '{}'", candidate.toStdString());
            return;
        }
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    enrichEnvironmentWithRuntime(env);

    if (inTerminal) {
        QStringList termArgs = {QStringLiteral("-e")};
        const QStringList cmdParts = QProcess::splitCommand(execCmd);
        if (!cmdParts.isEmpty()) {
            termArgs.append(cmdParts);
        }
        QProcess process;
        process.setProgram(QStringLiteral("tinexus-terminal"));
        process.setArguments(termArgs);
        process.setProcessEnvironment(env);
        if (process.startDetached()) {
            sendAppLaunchingIpc(QStringLiteral("tinexus-terminal"));
        }
    } else {
        QStringList args = QProcess::splitCommand(execCmd);
        if (!args.isEmpty()) {
            QString prog = args.takeFirst();
            if (prog == QStringLiteral("tinexus-lock") || prog == QStringLiteral("/usr/bin/tinexus-lock")) {
                tinexus::common::RuntimePaths::request_compositor_lock();
                return;
            }
            QProcess process;
            process.setProgram(prog);
            process.setArguments(args);
            process.setProcessEnvironment(env);
            if (process.startDetached()) {
                sendAppLaunchingIpc(execCmd);
            }
        }
    }
}

bool LauncherBridge::tryEvalCalc(const QString& q, double& outVal) {
    std::string s = q.trimmed().toStdString();
    if (s.empty()) return false;

    // Check for arithmetic operator: +, -, *, /
    size_t op_pos = std::string::npos;
    char op = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '+' || c == '-' || c == '*' || c == '/') {
            if (i > 0 && i < s.size() - 1) {
                op_pos = i;
                op = c;
                break;
            }
        }
    }
    if (op_pos == std::string::npos) return false;

    std::string lhs = s.substr(0, op_pos);
    std::string rhs = s.substr(op_pos + 1);

    try {
        size_t idx1 = 0, idx2 = 0;
        double a = std::stod(lhs, &idx1);
        double b = std::stod(rhs, &idx2);
        if (op == '+') outVal = a + b;
        else if (op == '-') outVal = a - b;
        else if (op == '*') outVal = a * b;
        else if (op == '/') {
            if (b == 0.0) return false;
            outVal = a / b;
        }
        return true;
    } catch (...) {
        return false;
    }
}

void LauncherBridge::indexUserFilesAsync() {
    if (m_fileIndexRunning.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    const QString home = QDir::homePath();
    if (home.isEmpty()) {
        m_fileIndexRunning.store(false, std::memory_order_release);
        return;
    }

    QPointer<LauncherBridge> self(this);
    auto cancelFlag = m_fileIndexCancel;
    auto runningFlag = &m_fileIndexRunning;
    std::thread([self, home, cancelFlag, runningFlag]() {
        struct RootDef {
            QString path;
            QString label;
        };
        const QList<RootDef> roots = {
            {home + QStringLiteral("/Documents"), QStringLiteral("Documents")},
            {home + QStringLiteral("/Downloads"), QStringLiteral("Downloads")},
            {home + QStringLiteral("/Desktop"), QStringLiteral("Desktop")},
            {home + QStringLiteral("/Pictures"), QStringLiteral("Pictures")},
            {home + QStringLiteral("/Videos"), QStringLiteral("Videos")}
        };

        auto iconForEntry = [](const QFileInfo& fi) -> QString {
            if (fi.isDir()) return QStringLiteral("folder");
            const QString ext = fi.suffix().toLower();
            if (ext == QStringLiteral("pdf")) return QStringLiteral("application-pdf");
            if (ext == QStringLiteral("png") || ext == QStringLiteral("jpg") ||
                ext == QStringLiteral("jpeg") || ext == QStringLiteral("webp") ||
                ext == QStringLiteral("svg") || ext == QStringLiteral("bmp")) {
                return QStringLiteral("image-x-generic");
            }
            if (ext == QStringLiteral("mp4") || ext == QStringLiteral("mkv") ||
                ext == QStringLiteral("webm") || ext == QStringLiteral("mov")) {
                return QStringLiteral("video-x-generic");
            }
            if (ext == QStringLiteral("mp3") || ext == QStringLiteral("flac") ||
                ext == QStringLiteral("wav") || ext == QStringLiteral("ogg")) {
                return QStringLiteral("audio-x-generic");
            }
            if (ext == QStringLiteral("zip") || ext == QStringLiteral("tar") ||
                ext == QStringLiteral("gz") || ext == QStringLiteral("xz") ||
                ext == QStringLiteral("7z")) {
                return QStringLiteral("package-x-generic");
            }
            return QStringLiteral("text-x-generic");
        };

        std::vector<IndexedFileEntry> collected;
        collected.reserve(512);
        constexpr size_t kMaxIndexedFiles = 2500;

        for (const auto& r : roots) {
            if (cancelFlag->load(std::memory_order_relaxed)) break;
            QDir rootDir(r.path);
            if (!rootDir.exists()) continue;

            QDirIterator it(r.path,
                            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                            QDirIterator::Subdirectories);
            while (it.hasNext() && collected.size() < kMaxIndexedFiles) {
                if (cancelFlag->load(std::memory_order_relaxed)) break;
                it.next();
                const QFileInfo fi = it.fileInfo();
                const QString name = fi.fileName();
                if (name.startsWith(QLatin1Char('.'))) continue;

                const QString rel = rootDir.relativeFilePath(fi.absoluteFilePath());
                if (rel.count(QLatin1Char('/')) > 2) continue;

                IndexedFileEntry entry;
                entry.name = name;
                entry.lowerName = name.toLower();
                entry.fullPath = fi.absoluteFilePath();
                entry.lowerRelPath = (r.label + QLatin1Char('/') + rel).toLower();
                entry.description = (fi.isDir() ? QStringLiteral("Folder  •  ~/") : QStringLiteral("File  •  ~/"))
                                  + r.label + (rel.contains(QLatin1Char('/')) ? (QLatin1Char('/') + rel.left(rel.lastIndexOf(QLatin1Char('/')))) : QString());
                entry.icon = iconForEntry(fi);
                collected.push_back(std::move(entry));
            }
        }

        if (!cancelFlag->load(std::memory_order_relaxed) && self) {
            QMetaObject::invokeMethod(self, [self, data = std::move(collected)]() mutable {
                if (!self) return;
                std::lock_guard<std::mutex> lock(self->m_filesMutex);
                self->m_indexedFiles = std::move(data);
            }, Qt::QueuedConnection);
        }
        if (!cancelFlag->load(std::memory_order_relaxed)) {
            runningFlag->store(false, std::memory_order_release);
        }
    }).detach();
}

void LauncherBridge::refreshResults() {
    m_results.clear();
    const QString trimmed = m_query.trimmed();

    // 1. Calculator Check
    double calcResult = 0.0;
    const bool isCalc = !trimmed.isEmpty() && tryEvalCalc(trimmed, calcResult);
    if (isCalc) {
        LauncherItem calcItem;
        std::ostringstream oss;
        if (std::floor(calcResult) == calcResult) {
            oss << static_cast<int64_t>(calcResult);
        } else {
            oss << calcResult;
        }
        calcItem.name = QString::fromStdString(oss.str());
        calcItem.exec = calcItem.name;
        calcItem.description = QStringLiteral("Calculation: ") + trimmed;
        calcItem.icon = QStringLiteral("tinexus-calc");
        calcItem.kind = QStringLiteral("Calculator");
        calcItem.isTerminal = false;
        m_results.push_back(calcItem);
    }

    if (!trimmed.isEmpty()) {
        const QString lowerQ = trimmed.toLower();

        // 2. Installed Apps (prefix matches first, then substring matches)
        std::vector<LauncherItem> appSubstringHits;
        for (const auto& app : m_allApps) {
            const QString lowerName = app.name.toLower();
            if (lowerName.startsWith(lowerQ)) {
                m_results.push_back(app);
            } else if (lowerName.contains(lowerQ) ||
                       app.exec.toLower().contains(lowerQ) ||
                       app.description.toLower().contains(lowerQ)) {
                appSubstringHits.push_back(app);
            }
        }
        for (const auto& app : appSubstringHits) {
            m_results.push_back(app);
        }

        // 3. Tinexus Settings Pages (up to 4)
        int settingsHits = 0;
        for (const auto& setting : m_settingsEntries) {
            if (setting.name.toLower().contains(lowerQ) ||
                setting.description.toLower().contains(lowerQ) ||
                setting.keywords.contains(lowerQ)) {
                m_results.push_back(setting);
                if (++settingsHits >= 4) break;
            }
        }

        // 4. Local User Files (up to 5 matches, non-blocking snapshot under mutex)
        std::vector<IndexedFileEntry> filesSnapshot;
        {
            std::lock_guard<std::mutex> lock(m_filesMutex);
            filesSnapshot = m_indexedFiles;
        }
        int fileHits = 0;
        for (const auto& f : filesSnapshot) {
            if (f.lowerName.startsWith(lowerQ)) {
                m_results.push_back(LauncherItem{f.name, f.fullPath, f.description, f.icon, QStringLiteral("File"), false});
                if (++fileHits >= 5) break;
            }
        }
        if (fileHits < 5) {
            for (const auto& f : filesSnapshot) {
                if (!f.lowerName.startsWith(lowerQ) &&
                    (f.lowerName.contains(lowerQ) || f.lowerRelPath.contains(lowerQ))) {
                    m_results.push_back(LauncherItem{f.name, f.fullPath, f.description, f.icon, QStringLiteral("File"), false});
                    if (++fileHits >= 5) break;
                }
            }
        }

        // 5. Web Search fallback / action
        if (!isCalc && trimmed.length() >= 2) {
            const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(trimmed));
            LauncherItem webItem;
            webItem.name = QStringLiteral("Search Web for \"") + trimmed + QStringLiteral("\"");
            webItem.exec = QStringLiteral("https://duckduckgo.com/?q=") + encoded;
            webItem.description = QStringLiteral("Open web search in default browser");
            webItem.icon = QStringLiteral("internet-web-browser");
            webItem.kind = QStringLiteral("Web");
            webItem.isTerminal = false;
            m_results.push_back(webItem);
        }
    }

    emit resultsChanged();
}

QVariantList LauncherBridge::resultsList() const {
    QVariantList list;
    list.reserve(static_cast<int>(m_results.size()));
    for (const auto& item : m_results) {
        QString resolvedIcon = item.icon;
        if ((resolvedIcon.isEmpty() || !tinexus::common::ui::AppIconProvider::canResolveIcon(resolvedIcon)) &&
            !item.desktopId.isEmpty()) {
            if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(item.desktopId.toStdString())) {
                if (!entry->icon.empty()) {
                    resolvedIcon = QString::fromStdString(entry->icon);
                }
            }
        }
        if ((resolvedIcon.isEmpty() || !tinexus::common::ui::AppIconProvider::canResolveIcon(resolvedIcon)) &&
            !item.exec.isEmpty()) {
            if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(item.exec.toStdString())) {
                if (!entry->icon.empty()) {
                    resolvedIcon = QString::fromStdString(entry->icon);
                }
            }
        }
        if (resolvedIcon.isEmpty() || !tinexus::common::ui::AppIconProvider::canResolveIcon(resolvedIcon)) {
            if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(item.name.toStdString())) {
                if (!entry->icon.empty()) {
                    resolvedIcon = QString::fromStdString(entry->icon);
                }
            }
        }

        QString iconUrl;
        if (!resolvedIcon.isEmpty() && tinexus::common::ui::AppIconProvider::canResolveIcon(resolvedIcon)) {
            iconUrl = QStringLiteral("image://tinexus/") + resolvedIcon;
            if (m_iconRevision > 0) {
                iconUrl += QStringLiteral("?rev=") + QString::number(m_iconRevision);
            }
        }

        QVariantMap map;
        map[QStringLiteral("name")]        = item.name;
        map[QStringLiteral("exec")]        = item.exec;
        map[QStringLiteral("description")] = item.description;
        map[QStringLiteral("icon")]        = resolvedIcon;
        map[QStringLiteral("iconUrl")]     = iconUrl;
        map[QStringLiteral("kind")]        = item.kind;
        map[QStringLiteral("isTerminal")]  = item.isTerminal;
        map[QStringLiteral("desktopId")]   = item.desktopId;
        list.append(map);
    }
    return list;
}

} // namespace tinexus::launcher

#include "moc_LauncherBridge.cpp"
