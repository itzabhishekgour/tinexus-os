// ============================================================================
// LauncherBridge.cpp — C++20 QObject Bridge for tinexus-launcher
// ============================================================================
#include "LauncherBridge.hpp"
#include <QtCore/QProcess>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTextStream>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusConnection>
#include <QtQuick/QQuickWindow>
#include <common/DBusNames.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RuntimePaths.hpp>
#include <common/ui/TinexusAppIconProvider.hpp>
#include <common/ui/WaylandBlurHelper.hpp>
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include <sstream>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tinexus::launcher {

struct LauncherBridge::BlurProtocolState : public tinexus::common::ui::WaylandBlurHelper {};

LauncherBridge::LauncherBridge(QObject* parent)
    : QObject(parent)
    , m_blurState(std::make_unique<BlurProtocolState>())
{
    auto resolveIcon = [](const QString& appKey, const QString& fallbackIcon) -> QString {
        if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(appKey.toStdString())) {
            if (!entry->icon.empty()) {
                return QString::fromStdString(entry->icon);
            }
        }
        return fallbackIcon;
    };

    m_builtInApps = {
        LauncherItem{"Tinexus Terminal", "tinexus-terminal", "Default Wayland GPU Terminal", resolveIcon("tinexus-terminal", "utilities-terminal"), "App", true},
        LauncherItem{"Firefox", "env MOZ_ENABLE_WAYLAND=1 firefox", "Mozilla Firefox Web Browser", resolveIcon("firefox", "firefox"), "App", false},
        LauncherItem{"Tinexus Files", "tinexus-files", "Lightweight Miller Column File Manager", resolveIcon("tinexus-files", "system-file-manager"), "App", false},
        LauncherItem{"Tinexus Settings", "tinexus-settings-ui", "System Configuration & Control Center", resolveIcon("tinexus-settings-ui", "preferences-desktop"), "App", false},
        LauncherItem{"Activity Monitor", "tinexus-monitor", "Platform Resource & Process Monitor", resolveIcon("tinexus-monitor", "utilities-system-monitor"), "App", false},
        LauncherItem{"Tinexus Package Manager", "tinexus-pkg", "Package Installer & Software Manager", resolveIcon("tinexus-pkg", "system-software-install"), "App", false},
        LauncherItem{"Foot Terminal", "foot", "Wayland Lightweight Terminal Emulator", resolveIcon("foot", "utilities-terminal"), "App", false},

        // Restored System Actions (from txui LauncherWidget.cpp §get_system_actions)
        LauncherItem{"Lock Screen", "tinexus-lock", "Lock the current desktop session", "system-lock-screen", "System", false},
        LauncherItem{"Restart", "systemctl reboot", "Reboot the platform", "system-reboot", "System", false},
        LauncherItem{"Shut Down", "systemctl poweroff", "Safely power off the computer", "system-shutdown", "System", false},
        LauncherItem{"Sleep", "systemctl suspend", "Suspend system to RAM", "system-suspend", "System", false},
        LauncherItem{"Log Out", "tinexus-session logout", "End current user session", "system-log-out", "System", false}
    };

    m_appWatchDebounceTimer = new QTimer(this);
    m_appWatchDebounceTimer->setSingleShot(true);
    m_appWatchDebounceTimer->setInterval(250);
    connect(m_appWatchDebounceTimer, &QTimer::timeout, this, &LauncherBridge::reloadAppsAndIcons);
    connect(&m_appWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_appWatchDebounceTimer->start();
    });
    setupAppAndIconWatcher();

    scanDesktopApps();
    refreshResults();
    setupIpcdClient();
}

LauncherBridge::~LauncherBridge() = default;

void LauncherBridge::setLauncherWindow(QQuickWindow* window) {
    m_launcherWindow = window;
}

void LauncherBridge::setAppIconProvider(tinexus::common::ui::AppIconProvider* provider) {
    m_iconProvider = provider;
}

void LauncherBridge::setupAppAndIconWatcher() {
    QStringList dirs = {
        QStringLiteral("/usr/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/usr/share/icons/hicolor"),
        QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
        QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
        QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
        QStringLiteral("/usr/share/icons/hicolor/48x48/apps"),
        QStringLiteral("/usr/share/icons/Papirus/64x64/apps"),
        QStringLiteral("/usr/share/pixmaps"),
    };
    const QString home = QDir::homePath();
    if (!home.isEmpty()) {
        QDir().mkpath(home + QStringLiteral("/.local/share/applications"));
        dirs << (home + QStringLiteral("/.local/share/applications"))
             << (home + QStringLiteral("/.local/share/flatpak/exports/share/applications"))
             << (home + QStringLiteral("/.local/share/icons"))
             << (home + QStringLiteral("/.local/share"));
    }
    const QStringList currentlyWatched = m_appWatcher.directories();
    for (const auto& dir : dirs) {
        if (QFileInfo(dir).isDir() && !currentlyWatched.contains(dir)) {
            m_appWatcher.addPath(dir);
        }
    }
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
    m_allApps = m_builtInApps;

    QStringList appDirs;
    const QByteArray xdgDataHome = qgetenv("XDG_DATA_HOME");
    if (!xdgDataHome.isEmpty()) {
        const QString xdgDir = QString::fromUtf8(xdgDataHome);
        appDirs << (xdgDir + QStringLiteral("/applications"))
                << (xdgDir + QStringLiteral("/flatpak/exports/share/applications"));
    } else {
        const QString home = QDir::homePath();
        appDirs << (home + QStringLiteral("/.local/share/applications"))
                << (home + QStringLiteral("/.local/share/flatpak/exports/share/applications"));
    }
    appDirs << QStringLiteral("/var/lib/flatpak/exports/share/applications")
            << QStringLiteral("/usr/local/share/applications")
            << QStringLiteral("/usr/share/applications");

    for (const auto& dirPath : appDirs) {
        QDir appsDir(dirPath);
        if (!appsDir.exists()) continue;

        const auto entries = appsDir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files);
        for (const auto& info : entries) {
            QFile file(info.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;

            QString name, exec, icon, comment;
            bool noDisplay = false;
            bool hidden = false;
            bool isDesktopEntry = false;
            bool terminal = false;

            QTextStream in(&file);
            while (!in.atEnd()) {
                QString line = in.readLine().trimmed();
                if (line == QStringLiteral("[Desktop Entry]")) {
                    isDesktopEntry = true;
                    continue;
                }
                if (line.startsWith(QLatin1Char('['))) {
                    isDesktopEntry = false;
                }
                if (!isDesktopEntry) continue;

                if (line.startsWith(QStringLiteral("Name=")) && name.isEmpty()) {
                    name = line.mid(5).trimmed();
                } else if (line.startsWith(QStringLiteral("Exec=")) && exec.isEmpty()) {
                    exec = line.mid(5).trimmed();
                    exec.remove(QRegularExpression(QStringLiteral("%[a-zA-Z]")));
                    exec = exec.trimmed();
                } else if (line.startsWith(QStringLiteral("Icon=")) && icon.isEmpty()) {
                    icon = line.mid(5).trimmed();
                } else if (line.startsWith(QStringLiteral("Comment=")) && comment.isEmpty()) {
                    comment = line.mid(8).trimmed();
                } else if (line.startsWith(QStringLiteral("Terminal=true"))) {
                    terminal = true;
                } else if (line.startsWith(QStringLiteral("NoDisplay=true")) || line == QStringLiteral("NoDisplay=1")) {
                    noDisplay = true;
                } else if (line.startsWith(QStringLiteral("Hidden=true")) || line == QStringLiteral("Hidden=1")) {
                    hidden = true;
                }
            }

            if (!noDisplay && !hidden && !name.isEmpty() && !exec.isEmpty()) {
                // Check if already in list
                bool duplicate = false;
                for (const auto& app : m_allApps) {
                    if (app.name.compare(name, Qt::CaseInsensitive) == 0 ||
                        app.exec.compare(exec, Qt::CaseInsensitive) == 0) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    m_allApps.push_back(LauncherItem{
                        name,
                        exec,
                        comment.isEmpty() ? QStringLiteral("Application") : comment,
                        icon.isEmpty() ? QStringLiteral("application-x-executable") : icon,
                        QStringLiteral("App"),
                        terminal
                    });
                }
            }
        }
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
        // Calculator copies result or closes
        closeLauncher();
        return;
    }

    spawnApp(item.exec, item.isTerminal);
    closeLauncher();
}

void LauncherBridge::pinToDock(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_results.size())) return;
    const auto& item = m_results[static_cast<size_t>(idx)];
    if (item.kind == QStringLiteral("Calculator") || item.kind == QStringLiteral("Store")) return;

    QString appId = item.exec;
    if (appId.startsWith(QStringLiteral("env "))) {
        QStringList p = appId.split(QLatin1Char(' '));
        appId = p.last();
    } else {
        QStringList p = appId.split(QLatin1Char(' '));
        if (!p.isEmpty()) appId = p.first();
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

static void enrichEnvironmentWithRuntime(QProcessEnvironment& env) {
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    env.remove(QStringLiteral("QSG_RHI_BACKEND"));
    if (!QFile::exists(QStringLiteral("/run/tinexus/safe_graphics_mode"))) {
        env.remove(QStringLiteral("LIBGL_ALWAYS_SOFTWARE"));
    }
    if (!env.contains(QStringLiteral("DISPLAY")) || !env.contains(QStringLiteral("WAYLAND_DISPLAY"))) {
        QFile envFile(QStringLiteral("/run/tinexus/env"));
        if (envFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!envFile.atEnd()) {
                QByteArray line = envFile.readLine().trimmed();
                int eq = line.indexOf('=');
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

void LauncherBridge::closeLauncher() {
    setQuery(QString());
    notifyVisibilityChanged(false);
    emit closeRequested();
}

void LauncherBridge::notifyVisibilityChanged(bool visible) {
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

void LauncherBridge::spawnApp(const QString& execCmd, bool inTerminal) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    enrichEnvironmentWithRuntime(env);

    if (inTerminal) {
        QProcess process;
        process.setProgram(QStringLiteral("tinexus-terminal"));
        process.setArguments({QStringLiteral("-e"), execCmd});
        process.setProcessEnvironment(env);
        if (process.startDetached()) {
            sendAppLaunchingIpc(QStringLiteral("tinexus-terminal"));
        }
    } else {
        QStringList args = QProcess::splitCommand(execCmd);
        if (!args.isEmpty()) {
            QString prog = args.takeFirst();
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

void LauncherBridge::refreshResults() {
    m_results.clear();
    const QString trimmed = m_query.trimmed();

    // 1. Calculator Check
    double calcResult = 0.0;
    if (!trimmed.isEmpty() && tryEvalCalc(trimmed, calcResult)) {
        LauncherItem calcItem;
        // Format nicely (e.g. 336 instead of 336.0000)
        std::ostringstream oss;
        if (std::floor(calcResult) == calcResult) {
            oss << static_cast<int64_t>(calcResult);
        } else {
            oss << calcResult;
        }
        calcItem.name = QString::fromStdString(oss.str());
        calcItem.exec = calcItem.name;
        calcItem.description = QStringLiteral("Calculation: ") + trimmed;
        calcItem.icon = QStringLiteral("accessories-calculator");
        calcItem.kind = QStringLiteral("Calculator");
        calcItem.isTerminal = false;
        m_results.push_back(calcItem);
    }

    // 2. Filter installed apps (keep empty query empty for sleek single-line Spotlight capsule)
    if (!trimmed.isEmpty()) {
        const QString lowerQ = trimmed.toLower();
        for (const auto& app : m_allApps) {
            if (app.name.toLower().contains(lowerQ) ||
                app.exec.toLower().contains(lowerQ) ||
                app.description.toLower().contains(lowerQ)) {
                m_results.push_back(app);
            }
        }
    }

    // 3. App Store Fallback Search
    if (m_results.empty() && !trimmed.isEmpty()) {
        LauncherItem storeItem;
        storeItem.name = QStringLiteral("Search App Store for \"") + trimmed + QStringLiteral("\"");
        storeItem.exec = QStringLiteral("tinexus-store");
        storeItem.description = QStringLiteral("Find and install \"") + trimmed + QStringLiteral("\" from the package repository");
        storeItem.icon = QStringLiteral("system-software-install");
        storeItem.kind = QStringLiteral("Store");
        storeItem.isTerminal = false;
        m_results.push_back(storeItem);
    }

    emit resultsChanged();
}

QVariantList LauncherBridge::resultsList() const {
    QVariantList list;
    list.reserve(static_cast<int>(m_results.size()));
    for (const auto& item : m_results) {
        QString resolvedIcon = item.icon;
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
        list.append(map);
    }
    return list;
}

} // namespace tinexus::launcher

#include "moc_LauncherBridge.cpp"
