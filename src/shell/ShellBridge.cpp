// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ShellBridge.cpp — C++20 QObject Bridge for tinexus-shell
// ============================================================================
#include "ShellBridge.hpp"
#include "TinexusIconProvider.hpp"
#include "WindowThumbnailProvider.hpp"
#include <common/AppGridOrderStore.hpp>
#include <common/AppearanceUtils.hpp>
#include <common/AudioUtils.hpp>
#include <common/BacklightUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/NetUtils.hpp>
#include <common/RuntimePaths.hpp>
#include <common/ShutdownState.hpp>
#include <common/RestoreClient.hpp>
#include <common/AppId.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/OverviewSpreadLayout.hpp>
#include <common/dbus_power.hpp>
#include <common/logger.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <ui_helpers/WaylandBlurHelper.hpp>
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/display_protocol.hpp"

#include <QtCore/QProcess>
#include <QtCore/QFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QUrl>
#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QMimeData>
#include <QtGui/QDrag>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QPixmap>
#include <QtQuick/QQuickWindow>
#include <QtNetwork/QLocalSocket>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>

#include <sys/reboot.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <linux/reboot.h>
#include <unistd.h>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <sstream>
#include <thread>
#include <unordered_set>

namespace fs = std::filesystem;

namespace tinexus::shell {

struct ShellBridge::BlurProtocolState : public tinexus::common::ui::WaylandBlurHelper {};

namespace {
std::string run_shell_nmcli(const std::vector<std::string>& args, int timeout_ms = 5000, int* rc_out = nullptr) {
    if (!fs::exists("/usr/bin/nmcli")) {
        if (rc_out) *rc_out = 127;
        return {};
    }
    int pipefd[2]{-1, -1};
    if (::pipe2(pipefd, O_CLOEXEC) != 0) {
        if (rc_out) *rc_out = 1;
        return {};
    }
    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        if (rc_out) *rc_out = 1;
        return {};
    }
    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        int devnull = ::open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > 2) ::close(devnull);
        }
        if (pipefd[1] > 2) ::close(pipefd[1]);
        std::vector<char*> c_args;
        c_args.reserve(args.size() + 2);
        c_args.push_back(const_cast<char*>("/usr/bin/nmcli"));
        for (const auto& a : args) c_args.push_back(const_cast<char*>(a.c_str()));
        c_args.push_back(nullptr);
        ::execv("/usr/bin/nmcli", c_args.data());
        _exit(127);
    }
    ::close(pipefd[1]);
    int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

    std::string out;
    char buf[1024];
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    bool eof = false;
    while (!eof) {
        int rem = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()).count());
        if (rem <= 0) {
            ::kill(pid, SIGKILL);
            break;
        }
        struct pollfd pfd{pipefd[0], POLLIN, 0};
        int pr = ::poll(&pfd, 1, rem);
        if (pr > 0) {
            while (true) {
                ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
                if (n > 0) out.append(buf, static_cast<size_t>(n));
                else if (n == 0) { eof = true; break; }
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else if (errno == EINTR) continue;
                else { eof = true; break; }
            }
        } else if (pr == 0) {
            ::kill(pid, SIGKILL);
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    ::close(pipefd[0]);
    int st = 0;
    while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    if (rc_out) *rc_out = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    return out;
}

std::vector<std::string> split_nmcli_line(const std::string& line) {
    std::vector<std::string> cols;
    std::string cur;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size() && (line[i + 1] == ':' || line[i + 1] == '\\')) {
            cur.push_back(line[i + 1]);
            ++i;
        } else if (line[i] == ':') {
            cols.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(line[i]);
        }
    }
    cols.push_back(cur);
    return cols;
}

constexpr qint64 kMaxScreenshotPreviewBytes = 200LL * 1024LL * 1024LL; // 200 MiB safety cap
constexpr int kScreenshotPreviewTimeoutMs = 5500;

bool isValidScreenshotPngPath(const QString& rawPath, QString* canonicalOut = nullptr) {
    if (rawPath.isEmpty()) return false;
    QFileInfo fi(rawPath);
    if (!fi.isAbsolute() || !fi.exists() || !fi.isFile() || !fi.isReadable()) return false;
    const QString canonical = fi.canonicalFilePath();
    if (canonical.isEmpty() || !canonical.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) return false;
    const qint64 sz = fi.size();
    if (sz <= 0 || sz > kMaxScreenshotPreviewBytes) return false;
    if (canonicalOut) *canonicalOut = canonical;
    return true;
}

std::string trim_shell_str(std::string s) {
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}
} // namespace

ShellBridge::ShellBridge(QObject* parent)
    : QObject(parent)
    , m_blurState(std::make_unique<BlurProtocolState>())
    , m_altTabBlurState(std::make_unique<BlurProtocolState>())
{
    // Initialize fast lightweight defaults for immediate zero-lag mapping
    m_volume = 75;
    m_soundMuted = false;
    m_brightness = 45;

    resolveLogoUrl();
    reloadAppearance();
    rebuildWorkspaceCards();

    // Defer all I/O, subprocess audio probing, .desktop scanning, and D-Bus subscription
    // until immediately after the TopBar maps cleanly onto the compositor output.
    QTimer::singleShot(0, this, [this]() {
        auto bus = QDBusConnection::sessionBus();
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), QString(), tinexus::common::dbus::qinterface::Wallpaper(),
                    QStringLiteral("WallpaperChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), QString(), tinexus::common::dbus::qinterface::legacy::Wallpaper(),
                    QStringLiteral("WallpaperChanged"), this, SLOT(reloadAppearance()));
        bool addedOk = bus.connect(
            QString(),
            QStringLiteral("/org/freedesktop/Notifications"),
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("NotificationAdded"),
            this,
            SLOT(onNotificationAdded(uint,QString,QString,QString,QString,int))
        );
        bus.connect(
            QString(),
            QStringLiteral("/org/freedesktop/Notifications"),
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("NotificationClosed"),
            this,
            SLOT(onNotificationClosed(uint,uint))
        );
        if (!addedOk) {
            tinexus::log::warn("[Shell] Failed to connect to org.freedesktop.Notifications NotificationAdded signal");
        } else {
            tinexus::log::info("[Shell] Connected to org.freedesktop.Notifications signals");
        }

        if (bus.isConnected()) {
            new ShellDBusAdaptor(this);
            if (!bus.registerService(QStringLiteral("io.tinexus.shell"))) {
                tinexus::log::warn("[Shell] Could not register D-Bus service io.tinexus.shell");
            }
            if (!bus.registerObject(QStringLiteral("/io/tinexus/shell"), this)) {
                tinexus::log::warn("[Shell] Could not register D-Bus object /io/tinexus/shell");
            }
        }

        syncActiveNotifications();
        setupIpcdClient();
        pollBattery();
        syncAudioState();
        syncWifiState(false);
        syncBluetoothState();
        syncEnergySaverState();
        syncBrightnessState();
        syncMediaState();
        refreshClipboardHistory();
        QTimer::singleShot(1500, this, &ShellBridge::refreshClipboardHistory);
        QTimer::singleShot(500, this, &ShellBridge::refreshCompositorBlurState);
        QTimer::singleShot(2000, this, &ShellBridge::refreshCompositorBlurState);
        scanApplications();

        bus.connect(
            tinexus::common::dbus::qservice::Clipboard(),
            tinexus::common::dbus::qpath::Clipboard(),
            tinexus::common::dbus::qinterface::Clipboard(),
            QStringLiteral("HistoryChanged"),
            this,
            SLOT(onClipboardHistoryChanged(int))
        );

        // Realtime UPower, BlueZ & NetworkManager D-Bus signal listeners (instant TopBar icon sync)
        auto sysBus = QDBusConnection::systemBus();
        if (sysBus.isConnected()) {
            sysBus.connect(
                QStringLiteral("org.bluez"),
                QString(),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(syncBluetoothState())
            );
            sysBus.connect(
                QStringLiteral("net.hadess.PowerProfiles"),
                QStringLiteral("/net/hadess/PowerProfiles"),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(syncEnergySaverState())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.UPower"),
                QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(pollBattery())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("/org/freedesktop/NetworkManager"),
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("StateChanged"),
                this,
                SLOT(onNetworkManagerSignal())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("/org/freedesktop/NetworkManager"),
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(onNetworkManagerSignal())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("/org/freedesktop/NetworkManager"),
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"),
                this,
                SLOT(onNetworkManagerSignal())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("/org/freedesktop/NetworkManager"),
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("DeviceAdded"),
                this,
                SLOT(onNetworkManagerSignal())
            );
            sysBus.connect(
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("/org/freedesktop/NetworkManager"),
                QStringLiteral("org.freedesktop.NetworkManager"),
                QStringLiteral("DeviceRemoved"),
                this,
                SLOT(onNetworkManagerSignal())
            );
        }

        QPointer<ShellBridge> self(this);
        std::thread([self]() {
            int bri = hardware::BacklightUtils::get_brightness_percent();
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, bri]() {
                if (!self) return;
                if (!self->m_draggingBrightness && self->m_brightness != bri) {
                    self->m_brightness = bri;
                    emit self->brightnessChanged();
                }
            }, Qt::QueuedConnection);
        }).detach();
    });

    m_clockTimer.setSingleShot(true);
    connect(&m_clockTimer, &QTimer::timeout, this, &ShellBridge::updateClock);
    updateClock();

    connect(&m_batteryTimer, &QTimer::timeout, this, &ShellBridge::pollBattery);
    m_batteryTimer.start(5000);

    connect(&m_audioTimer, &QTimer::timeout, this, &ShellBridge::syncAudioState);
    m_audioTimer.start(8000);

    m_nmDebounceTimer.setSingleShot(true);
    m_nmDebounceTimer.setInterval(150);
    connect(&m_nmDebounceTimer, &QTimer::timeout, this, [this]() {
        if (!m_wifiInputActive && !m_wifiConnecting) {
            syncWifiState(false);
        }
    });

    connect(&m_wifiTimer, &QTimer::timeout, this, [this]() {
        // Lightweight passive 10s check ONLY — zero periodic rescan thrashing
        if (m_wifiInputActive || m_wifiConnecting) {
            return;
        }
        syncWifiState(false);
    });
    m_wifiTimer.start(10000);

    m_volumeApplyTimer.setSingleShot(true);
    m_volumeApplyTimer.setInterval(35);
    connect(&m_volumeApplyTimer, &QTimer::timeout, this, [this]() {
        if (m_pendingVolume < 0 || m_audioWriting->exchange(true)) {
            if (m_pendingVolume >= 0 && !m_volumeApplyTimer.isActive()) {
                m_volumeApplyTimer.start(35);
            }
            return;
        }
        const int targetVol = m_pendingVolume;
        const bool persistNow = m_pendingPersist || !m_draggingVolume;
        const uint64_t writeEpoch = m_volumeEpoch->load();
        m_pendingVolume = -1;
        m_pendingPersist = false;
        m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
        QPointer<ShellBridge> self(this);
        auto writingFlag = m_audioWriting;
        auto volEpoch = m_volumeEpoch;
        std::thread([self, writingFlag, volEpoch, writeEpoch, targetVol, persistNow]() {
            // m_volumeApplyTimer already coalesces at 35ms; never let AudioUtils silently skip a write.
            hardware::AudioUtils::set_volume_percent(targetVol, /*persist=*/persistNow, /*throttle=*/false);
            if (!self) {
                writingFlag->store(false);
                return;
            }
            QMetaObject::invokeMethod(self, [self, writingFlag, volEpoch, writeEpoch]() {
                writingFlag->store(false);
                if (!self) return;
                self->m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
                if (self->m_pendingVolume >= 0 && !self->m_volumeApplyTimer.isActive()) {
                    self->m_volumeApplyTimer.start(0);
                    return;
                }
                Q_UNUSED(volEpoch);
                Q_UNUSED(writeEpoch);
            }, Qt::QueuedConnection);
        }).detach();
    });

    m_brightnessApplyTimer.setSingleShot(true);
    m_brightnessApplyTimer.setInterval(40);
    connect(&m_brightnessApplyTimer, &QTimer::timeout, this, [this]() {
        if (m_pendingBrightness < 0 || m_brightnessWriting->exchange(true)) {
            if (m_pendingBrightness >= 0 && !m_brightnessApplyTimer.isActive()) {
                m_brightnessApplyTimer.start(40);
            }
            return;
        }
        const int targetBri = m_pendingBrightness;
        const bool dragActive = m_draggingBrightness;
        m_pendingBrightness = -1;
        QPointer<ShellBridge> self(this);
        auto writingFlag = m_brightnessWriting;
        std::thread([self, writingFlag, targetBri, dragActive]() {
            hardware::BacklightUtils::set_brightness_percent(targetBri, /*persist=*/!dragActive, /*throttle=*/false);
            if (!self) {
                writingFlag->store(false);
                return;
            }
            QMetaObject::invokeMethod(self, [self, writingFlag]() {
                writingFlag->store(false);
                if (!self) return;
                if (self->m_pendingBrightness >= 0 && !self->m_brightnessApplyTimer.isActive()) {
                    self->m_brightnessApplyTimer.start(0);
                }
            }, Qt::QueuedConnection);
        }).detach();
    });

    m_toastTimer.setSingleShot(true);
    connect(&m_toastTimer, &QTimer::timeout, this, &ShellBridge::dismissToast);

    m_screenshotTimer.setSingleShot(true);
    connect(&m_screenshotTimer, &QTimer::timeout, this, &ShellBridge::dismissScreenshotPreview);

    m_appWatchDebounceTimer.setSingleShot(true);
    m_appWatchDebounceTimer.setInterval(250);
    connect(&m_appWatchDebounceTimer, &QTimer::timeout, this, &ShellBridge::onAppOrIconDirChanged);
    connect(&m_appWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        if (!m_appWatchDebounceTimer.isActive()) {
            m_appWatchDebounceTimer.start();
        } else {
            m_appWatchDebounceTimer.start();
        }
    });
    setupAppAndIconWatcher();

    // Watch compositor_blur_active (and its parent directory for atomic recreate) so
    // blur toggle updates immediately without any per-frame file read (D-021).
    const QString blurStatePath = QString::fromStdString(
        tinexus::common::RuntimePaths::get_compositor_blur_state_path());
    const QString blurStateDir = QFileInfo(blurStatePath).absolutePath();
    if (!blurStateDir.isEmpty() && QFileInfo(blurStateDir).isDir()) {
        m_blurStateWatcher.addPath(blurStateDir);
    }
    if (QFileInfo::exists(blurStatePath)) {
        m_blurStateWatcher.addPath(blurStatePath);
    }
    auto handleBlurStateFsChange = [this, blurStatePath](const QString&) {
        if (QFileInfo::exists(blurStatePath) && !m_blurStateWatcher.files().contains(blurStatePath)) {
            m_blurStateWatcher.addPath(blurStatePath);
        }
        refreshCompositorBlurState();
    };
    connect(&m_blurStateWatcher, &QFileSystemWatcher::fileChanged, this, handleBlurStateFsChange);
    connect(&m_blurStateWatcher, &QFileSystemWatcher::directoryChanged, this, handleBlurStateFsChange);
}

ShellBridge::~ShellBridge() = default;

void ShellBridge::setIconProviders(TinexusIconProvider* shellIcons,
                                   tinexus::common::ui::AppIconProvider* appIcons) {
    m_shellIconProvider = shellIcons;
    m_appIconProvider = appIcons;
}

void ShellBridge::setWindowThumbnailProvider(WindowThumbnailProvider* provider) {
    m_windowThumbProvider = provider;
}

void ShellBridge::setupAppAndIconWatcher() {
    tinexus::common::ui::AppIconProvider::populateDesktopAndIconWatcher(m_appWatcher);
}

void ShellBridge::onAppOrIconDirChanged() {
    setupAppAndIconWatcher();
    tinexus::common::DesktopEntryResolver::instance().reload();
    tinexus::common::ui::AppIconProvider::reloadSystemIconThemes();
    if (m_shellIconProvider) m_shellIconProvider->clearCache();
    if (m_appIconProvider) m_appIconProvider->clearCache();
    ++m_iconRevision;
    scanApplications();
}

void ShellBridge::hookPreviewWindowSync(QQuickWindow* window) {
    if (!window) return;
    connect(window, &QQuickWindow::afterSynchronizing, this,
            &ShellBridge::publishLivePreviewSlotsFromSync, Qt::DirectConnection);
}

void ShellBridge::sendPreviewShmInfo() {
    if (!m_previewShmWriter.is_open()) {
        const std::string name = tinexus::common::shm::make_window_preview_shm_name(::getpid());
        if (!m_previewShmWriter.init(name)) {
            tinexus::log::warn("[Shell] Failed to init live preview slot SHM '{}'", name);
            return;
        }
    }
    tinexus::ipcd::protocol::PreviewSlotsShmInfoPayload pld{};
    std::strncpy(pld.shm_name, m_previewShmWriter.shm_name().c_str(), sizeof(pld.shm_name) - 1);
    pld.slot_count = tinexus::common::shm::kMaxPreviewSlots;
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_SLOTS_SHM_INFO),
                 &pld, sizeof(pld));
}

void ShellBridge::registerPreviewItem(QQuickItem* item,
                                      const QString& windowId,
                                      double cornerRadius,
                                      bool aspectCrop,
                                      bool highRate,
                                      int zOrder,
                                      const QString& kind,
                                      QQuickItem* clipItem,
                                      double clipLeft,
                                      double clipRight) {
    if (!item) return;
    const uint64_t wid = windowId.toULongLong();
    QMutexLocker locker(&m_previewMutex);
    for (auto& e : m_previewItems) {
        if (e.item == item) {
            e.clipItem = clipItem;
            e.ownerWindow = item->window();
            e.windowId = wid;
            e.cornerRadius = static_cast<float>(std::max(0.0, cornerRadius));
            e.clipLeft = static_cast<float>(std::max(0.0, clipLeft));
            e.clipRight = static_cast<float>(std::max(0.0, clipRight));
            e.aspectCrop = aspectCrop;
            e.highRate = highRate;
            e.zOrder = static_cast<int32_t>(zOrder);
            e.isAltTab = (kind == QLatin1String("alttab"));
            return;
        }
    }
    if (wid == 0) return;
    RegisteredPreview e;
    e.item = item;
    e.clipItem = clipItem;
    e.ownerWindow = item->window();
    e.windowId = wid;
    e.cornerRadius = static_cast<float>(std::max(0.0, cornerRadius));
    e.clipLeft = static_cast<float>(std::max(0.0, clipLeft));
    e.clipRight = static_cast<float>(std::max(0.0, clipRight));
    e.aspectCrop = aspectCrop;
    e.highRate = highRate;
    e.zOrder = static_cast<int32_t>(zOrder);
    e.isAltTab = (kind == QLatin1String("alttab"));
    m_previewItems.push_back(std::move(e));
}

void ShellBridge::unregisterPreviewItem(QQuickItem* item) {
    if (!item) return;
    QMutexLocker locker(&m_previewMutex);
    std::erase_if(m_previewItems, [item](const RegisteredPreview& e) {
        return !e.item || e.item == item;
    });
}

void ShellBridge::publishLivePreviewSlotsFromSync() {
    if (!m_previewShmWriter.is_open()) return;
    tinexus::common::shm::PreviewSlotEntry out[tinexus::common::shm::kMaxPreviewSlots]{};
    uint32_t count = 0;

    QMutexLocker locker(&m_previewMutex);
    std::erase_if(m_previewItems, [](const RegisteredPreview& e) { return !e.item; });

    const bool overviewOpen = m_appGridOpen || m_appGridVisualOpen;
    const bool altTabOpen = m_alttabVisible;
    for (const auto& e : m_previewItems) {
        if (count >= tinexus::common::shm::kMaxPreviewSlots) break;
        if (!e.item || e.windowId == 0) continue;
        if (e.isAltTab ? !altTabOpen : !overviewOpen) continue;
        if (!e.item->isVisible()) continue;
        QQuickWindow* win = e.ownerWindow ? e.ownerWindow.data() : e.item->window();
        if (!win || !win->isVisible()) continue;

        // Compute effective animated opacity up ancestor chain
        qreal effOp = e.item->opacity();
        bool anyHidden = false;
        for (QQuickItem* cur = e.item->parentItem(); cur; cur = cur->parentItem()) {
            if (!cur->isVisible()) { anyHidden = true; break; }
            effOp *= cur->opacity();
        }
        if (anyHidden || effOp <= 0.01) continue;

        const QRectF sceneRect = e.item->mapRectToScene(e.item->boundingRect());
        if (sceneRect.width() <= 2.0 || sceneRect.height() <= 2.0) continue;

        QRectF clipRect = sceneRect;
        if (e.clipItem && e.clipItem->isVisible()) {
            clipRect = clipRect.intersected(e.clipItem->mapRectToScene(e.clipItem->boundingRect()));
        }
        // Apply explicit occluder edge trims (e.g. Alt+Tab Jelly Stage front card overlap)
        if (e.clipLeft > 0.0f) {
            clipRect.setLeft(std::max(clipRect.left(), sceneRect.left() + static_cast<qreal>(e.clipLeft)));
        }
        if (e.clipRight > 0.0f) {
            clipRect.setRight(std::min(clipRect.right(), sceneRect.right() - static_cast<qreal>(e.clipRight)));
        }
        if (clipRect.width() <= 1.0 || clipRect.height() <= 1.0) continue;

        auto& s = out[count++];
        s.window_id = e.windowId;
        s.x = static_cast<float>(sceneRect.x());
        s.y = static_cast<float>(sceneRect.y());
        s.w = static_cast<float>(sceneRect.width());
        s.h = static_cast<float>(sceneRect.height());
        s.clip_x = static_cast<float>(clipRect.x());
        s.clip_y = static_cast<float>(clipRect.y());
        s.clip_w = static_cast<float>(clipRect.width());
        s.clip_h = static_cast<float>(clipRect.height());
        s.corner_radius = e.cornerRadius;
        s.opacity = static_cast<float>(std::clamp(effOp, 0.0, 1.0));
        s.z_order = e.zOrder;
        s.flags = (e.aspectCrop ? tinexus::common::shm::kPreviewSlotAspectCrop
                                : tinexus::common::shm::kPreviewSlotAspectFit) |
                  (e.highRate ? tinexus::common::shm::kPreviewSlotHighRate : 0u) |
                  (e.isAltTab ? tinexus::common::shm::kPreviewSlotAltTab
                              : (tinexus::common::shm::kPreviewSlotOverview |
                                 tinexus::common::shm::kPreviewSlotSquareTop));
    }
    float pubSceneW = 0.0f;
    float pubSceneH = 0.0f;
    if (QQuickWindow* refWin = (altTabOpen && m_altTabWindow) ? m_altTabWindow.data() : m_shellWindow.data()) {
        pubSceneW = static_cast<float>(refWin->width());
        pubSceneH = static_cast<float>(refWin->height());
    }
    m_previewShmWriter.publish(out, count, (overviewOpen || altTabOpen) && count > 0, pubSceneW, pubSceneH);

    // One-shot diagnostic snapshot when Overview preview slot set changes (never spams per frame)
    static bool s_lastDiagOvOpen = false;
    static uint32_t s_lastDiagCount = 0;
    static uint64_t s_lastDiagFirstWid = 0;
    const uint64_t firstWid = (count > 0) ? out[0].window_id : 0;
    if (overviewOpen && count > 0 &&
        (!s_lastDiagOvOpen || s_lastDiagCount != count || s_lastDiagFirstWid != firstWid)) {
        tinexus::log::info("[OverviewMaskDiag] shm_publish slots={} scene={}x{} liveGpu={}",
                           count, static_cast<int>(pubSceneW), static_cast<int>(pubSceneH),
                           m_livePreviewGpuActive);
        for (uint32_t i = 0; i < count && i < 12; ++i) {
            const auto& s = out[i];
            tinexus::log::info("[OverviewMaskDiag]   slot[{}] wid={} rect=({:.1f},{:.1f} {:.1f}x{:.1f}) clip=({:.1f},{:.1f} {:.1f}x{:.1f}) r={:.1f} op={:.2f} z={}",
                               i, s.window_id, s.x, s.y, s.w, s.h,
                               s.clip_x, s.clip_y, s.clip_w, s.clip_h,
                               s.corner_radius, s.opacity, s.z_order);
        }
    }
    s_lastDiagOvOpen = overviewOpen;
    s_lastDiagCount = count;
    s_lastDiagFirstWid = firstWid;
}

void ShellBridge::setShellWindow(QQuickWindow* window) {
    m_shellWindow = window;
    hookPreviewWindowSync(window);
}

void ShellBridge::setAltTabWindow(QQuickWindow* window) {
    m_altTabWindow = window;
    hookPreviewWindowSync(window);
}

void ShellBridge::syncAltTabBlur(bool visible, int x, int y, int width, int height, double opacity) {
    QRegion reg;
    QVector<SurfaceBlurRect> rects;
    const float effOp = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
    if (visible && m_blurEnabled && width > 0 && height > 0 && effOp > 0.005f) {
        reg = QRegion(x, y, width, height);
        rects.push_back(SurfaceBlurRect{x, y, width, height, 28.0f, effOp});
    }
    const bool visNow = !rects.isEmpty();
    m_lastAltTabBlurVisible = visNow;
    m_lastAltTabBlurRects = rects;
    syncSurfaceBlurRects("tinexus-alttab", visNow, rects);
    if (m_altTabBlurState && m_altTabWindow) {
        m_altTabBlurState->applyToWindow(m_altTabWindow, visNow, reg);
    }
}

void ShellBridge::refreshCompositorBlurState() {
    bool nextBlur = false;
    const std::string blurPath = tinexus::common::RuntimePaths::get_compositor_blur_state_path();
    QFile blurFile(QString::fromStdString(blurPath));
    if (blurFile.open(QIODevice::ReadOnly)) {
        const QByteArray val = blurFile.readAll().trimmed();
        nextBlur = (val == "1");
    }
    if (m_compositorBlurActive != nextBlur) {
        m_compositorBlurActive = nextBlur;
        tinexus::log::info("[Shell] compositorBlurActive updated to {} (state={})",
                           nextBlur, blurPath);
        emit compositorBlurActiveChanged();
    }
}

void ShellBridge::reloadAppearance() {
    refreshCompositorBlurState();
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const int nextAccentIdx = st.accent_index;
    const QString nextAccentBtnText = QString::fromStdString(st.accent_btn_text);
    const QString nextThemeMode = QString::fromStdString(st.theme_mode);
    const bool nextDark = st.dark_mode;
    int nextPctMode = m_batteryPctMode;
    bool nextClock24h = m_clock24h;
    QString nextAlttabStyle = m_alttabStyle;
    {
        const char* xdg = std::getenv("XDG_CONFIG_HOME");
        const char* home = std::getenv("HOME");
        const std::string cfg = (xdg && *xdg)
            ? (std::string(xdg) + "/tinexus/settings.toml")
            : (std::string(home && *home ? home : "/root") + "/.config/tinexus/settings.toml");
        std::ifstream in(cfg);
        std::string line;
        while (in.is_open() && std::getline(in, line)) {
            if (line.rfind("battery_pct_mode", 0) == 0) {
                auto eq = line.find('=');
                if (eq != std::string::npos) {
                    try { nextPctMode = std::clamp(std::stoi(line.substr(eq + 1)), 0, 2); } catch (...) {}
                }
            } else if (line.rfind("clock_24h", 0) == 0) {
                auto eq = line.find('=');
                if (eq != std::string::npos) {
                    nextClock24h = (line.find("true", eq + 1) != std::string::npos ||
                                    line.find("1", eq + 1) != std::string::npos);
                }
            } else if (line.rfind("alttab_style", 0) == 0) {
                auto eq = line.find('=');
                if (eq != std::string::npos) {
                    nextAlttabStyle = (line.find("stage", eq + 1) != std::string::npos)
                        ? QStringLiteral("stage") : QStringLiteral("grid");
                }
            }
        }
    }
    if (m_clock24h != nextClock24h) {
        m_clock24h = nextClock24h;
        updateClock();
    }
    const QString nextWall = QString::fromStdString(st.wallpaper_path);
    const bool nextReducedMotion = st.reduced_motion;
    if (m_accentColor != nextAccent || m_accentIndex != nextAccentIdx ||
        m_accentBtnText != nextAccentBtnText || m_themeMode != nextThemeMode ||
        m_darkMode != nextDark || m_batteryPctMode != nextPctMode ||
        m_wallpaperPath != nextWall || m_alttabStyle != nextAlttabStyle ||
        m_reducedMotion != nextReducedMotion) {
        m_accentColor = nextAccent;
        m_accentIndex = nextAccentIdx;
        m_accentBtnText = nextAccentBtnText;
        m_themeMode = nextThemeMode;
        m_darkMode = nextDark;
        m_batteryPctMode = nextPctMode;
        m_wallpaperPath = nextWall;
        m_alttabStyle = nextAlttabStyle;
        m_reducedMotion = nextReducedMotion;
        emit appearanceChanged();
    }
}

void ShellBridge::syncSurfaceBlurRects(const char* wlNamespace,
                                       bool visible,
                                       const QVector<SurfaceBlurRect>& rects) {
    if (!wlNamespace || wlNamespace[0] == '\0') return;
    tinexus::ipcd::protocol::SurfaceBlurRegionPayload pld{};
    std::strncpy(pld.wl_namespace, wlNamespace, sizeof(pld.wl_namespace) - 1);
    const bool effVis = visible && m_blurEnabled && !rects.isEmpty();
    pld.visible = effVis ? 1 : 0;
    const uint32_t cnt = effVis
        ? std::min<uint32_t>(static_cast<uint32_t>(rects.size()),
                               tinexus::ipcd::protocol::kMaxBlurRegionRects)
        : 0u;
    pld.count = static_cast<uint8_t>(cnt);
    for (uint32_t i = 0; i < cnt; ++i) {
        pld.rects[i].x = rects[i].x;
        pld.rects[i].y = rects[i].y;
        pld.rects[i].w = rects[i].w;
        pld.rects[i].h = rects[i].h;
        pld.rects[i].corner_radius = rects[i].cornerRadius;
        pld.rects[i].opacity = std::clamp(rects[i].opacity, 0.0f, 1.0f);
    }
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_REGION),
                 &pld, sizeof(pld));
}

void ShellBridge::syncShellBlurRectsDirect(bool visible, const QVector<SurfaceBlurRect>& rects) {
    tinexus::ipcd::protocol::SurfaceBlurRegionPayload pld{};
    std::strncpy(pld.wl_namespace, "tinexus-shell", sizeof(pld.wl_namespace) - 1);
    const bool effVis = visible && m_blurEnabled && !rects.isEmpty();
    pld.visible = effVis ? 1 : 0;
    const uint32_t cnt = effVis
        ? std::min<uint32_t>(static_cast<uint32_t>(rects.size()),
                               tinexus::ipcd::protocol::kMaxBlurRegionRects)
        : 0u;
    pld.count = static_cast<uint8_t>(cnt);
    for (uint32_t i = 0; i < cnt; ++i) {
        pld.rects[i].x = rects[i].x;
        pld.rects[i].y = rects[i].y;
        pld.rects[i].w = rects[i].w;
        pld.rects[i].h = rects[i].h;
        pld.rects[i].corner_radius = rects[i].cornerRadius;
        pld.rects[i].opacity = std::clamp(rects[i].opacity, 0.0f, 1.0f);
    }
    tinexus::ipcd::protocol::Header hdr{};
    hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_REGION);
    hdr.sequence_id = m_ipcSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    hdr.payload_len = sizeof(pld);

    std::byte buf[sizeof(hdr) + sizeof(pld)];
    std::memcpy(buf, &hdr, sizeof(hdr));
    std::memcpy(buf + sizeof(hdr), &pld, sizeof(pld));

    std::lock_guard<std::mutex> lk(m_ipcFdMutex);
    m_lastShellBlurVisible = visible;
    m_lastShellBlurRects = rects;
    if (m_ipcRawFd >= 0) {
        (void)::send(static_cast<int>(m_ipcRawFd), buf, sizeof(buf), MSG_DONTWAIT | MSG_NOSIGNAL);
    }
}

void ShellBridge::syncShellBlurRects(bool visible, const QVector<SurfaceBlurRect>& rects) {
    {
        std::lock_guard<std::mutex> lk(m_ipcFdMutex);
        m_lastShellBlurVisible = visible;
        m_lastShellBlurRects = rects;
    }
    syncSurfaceBlurRects("tinexus-shell", visible, rects);
    QRegion reg;
    if (visible) {
        for (const auto& r : rects) {
            if (r.w > 0 && r.h > 0 && r.opacity > 0.005f) {
                reg += QRect(r.x, r.y, r.w, r.h);
            }
        }
    }
    m_lastBlurRegion = reg;
    if (m_blurState && m_shellWindow) {
        m_blurState->applyToWindow(m_shellWindow, visible && m_blurEnabled, reg);
    }
}

void ShellBridge::syncBlurRegion(const QRegion& region) {
    m_lastBlurRegion = region;
    QVector<SurfaceBlurRect> rects;
    for (const QRect& r : region) {
        if (r.width() > 0 && r.height() > 0) {
            const float cr = (r.y() == 0 && r.height() <= 36) ? 0.0f : 28.0f;
            rects.push_back(SurfaceBlurRect{r.x(), r.y(), r.width(), r.height(), cr, 1.0f});
        }
    }
    m_lastShellBlurVisible = !rects.isEmpty();
    m_lastShellBlurRects = rects;
    syncSurfaceBlurRects("tinexus-shell", m_lastShellBlurVisible, rects);
    if (!m_blurState) return;
    m_blurState->applyToWindow(m_shellWindow, m_blurEnabled, region);
}

void ShellBridge::syncOverlayGeometry() {
    emit overlayGeometrySyncRequested();
}

bool ShellBridge::storeAvailable() const {
    return !QStandardPaths::findExecutable(QStringLiteral("tinexus-store")).isEmpty();
}

void ShellBridge::resolveLogoUrl() {
    const QStringList candidates = {
        QStringLiteral("/usr/share/icons/hicolor/32x32/apps/tinexus-logo.png"),
        QStringLiteral("/usr/share/tinexus/tinexus-logo.png"),
        QStringLiteral("/usr/share/pixmaps/tinexus-logo.png"),
        QStringLiteral("assets/logo/tinexus-logo-32.png"),
        QStringLiteral("../assets/logo/tinexus-logo-32.png"),
        QStringLiteral("../../assets/logo/tinexus-logo-32.png"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/logo/tinexus-logo-32.png"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/logo/tinexus-logo-32.png"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/logo/tinexus-logo-32.png"),
        QStringLiteral("assets/logo/tinexus-logo.svg")
    };

    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            m_logoUrl = QUrl::fromLocalFile(QFileInfo(cand).absoluteFilePath()).toString();
            break;
        }
    }
}

void ShellBridge::scanApplications() {
    if (m_appsScanning->exchange(true)) {
        return;
    }

    struct DesktopEntryRaw {
        std::string name;
        std::string exec;
        std::string exec_key;
        std::string icon;
        std::string comment;
        std::string categories;
        std::string desktop_id;
        bool is_tinexus{false};
    };

    QPointer<ShellBridge> self(this);
    auto scanningFlag = m_appsScanning;
    const int iconRev = m_iconRevision;

    std::thread([self, scanningFlag, iconRev]() {
        std::vector<DesktopEntryRaw> scanned;

        const std::vector<fs::path> dirs = tinexus::common::desktop::standard_desktop_dirs();
        const std::vector<fs::path> effective_files = tinexus::common::desktop::collect_effective_desktop_files(dirs);

        std::unordered_set<std::string> seen_desktop_ids;
        for (const auto& entry_path : effective_files) {
            const std::string base_id = entry_path.filename().string();
            const std::string dedup_key = tinexus::common::desktop::to_lower(base_id);
            if (tinexus::common::desktop::is_blocked_desktop_entry(base_id)) continue;
            if (!seen_desktop_ids.insert(dedup_key).second) continue;

            auto parsed = tinexus::common::desktop::parse_desktop_entry(entry_path);
            if (!parsed) continue;

            const bool is_tinexus_entry = (dedup_key.rfind("tinexus-", 0) == 0);
            scanned.push_back({std::move(parsed->name), std::move(parsed->exec), std::move(parsed->exec_key),
                               std::move(parsed->icon), std::move(parsed->comment),
                               std::move(parsed->categories_raw), base_id, is_tinexus_entry});
        }

        if (!self) {
            scanningFlag->store(false);
            return;
        }

        QMetaObject::invokeMethod(self, [self, scanningFlag, iconRev, scanned = std::move(scanned)]() {
            scanningFlag->store(false);
            ShellBridge* bridge = self.data();
            if (!bridge) return;

            QVariantList newList;
            newList.reserve(static_cast<int>(scanned.size()));
            for (const auto& e : scanned) {
                QVariantMap item;
                item[QStringLiteral("type")] = QStringLiteral("app");
                item[QStringLiteral("name")] = QString::fromStdString(e.name);
                item[QStringLiteral("exec")] = QString::fromStdString(e.exec);
                item[QStringLiteral("desktopId")] = QString::fromStdString(e.desktop_id);
                item[QStringLiteral("categories")] = QString::fromStdString(e.categories);
                QString iconStr = QString::fromStdString(e.icon);
                if (iconStr.isEmpty()) {
                    iconStr = QStringLiteral("application-x-executable");
                }
                if (iconRev > 0) {
                    iconStr += QStringLiteral("?rev=") + QString::number(iconRev);
                }
                item[QStringLiteral("icon")] = iconStr;
                item[QStringLiteral("comment")] = QString::fromStdString(e.comment);
                newList.append(item);
            }

            std::sort(newList.begin(), newList.end(), [](const QVariant& a, const QVariant& b) {
                return a.toMap().value(QStringLiteral("name")).toString().toLower() <
                       b.toMap().value(QStringLiteral("name")).toString().toLower();
            });

            // Group system/utility tools into clean App Folders while keeping primary desktop apps ungrouped
            QVariantList topApps;
            QVariantList systemFolderApps;
            QVariantList utilityFolderApps;

            auto isPrimaryRootApp = [](const QVariantMap& m) {
                const QString did = m.value(QStringLiteral("desktopId")).toString().toLower();
                const QString nm = m.value(QStringLiteral("name")).toString().toLower();
                return did == QLatin1String("tinexus-files.desktop") ||
                       did == QLatin1String("tinexus-terminal.desktop") ||
                       did == QLatin1String("tinexus-settings.desktop") ||
                       did == QLatin1String("tinexus-photos.desktop") ||
                       did == QLatin1String("firefox.desktop") ||
                       nm.contains(QLatin1String("files")) ||
                       nm.contains(QLatin1String("firefox")) ||
                       nm == QLatin1String("tinexus terminal") ||
                       nm == QLatin1String("settings");
            };

            auto classifyFolder = [](const QVariantMap& m) -> int {
                const QString cats = m.value(QStringLiteral("categories")).toString().toLower();
                const QString nm = m.value(QStringLiteral("name")).toString().toLower();
                const QString did = m.value(QStringLiteral("desktopId")).toString().toLower();
                if (cats.contains(QLatin1String("system")) ||
                    cats.contains(QLatin1String("settings")) ||
                    cats.contains(QLatin1String("packagemanager")) ||
                    nm.contains(QLatin1String("monitor")) ||
                    nm.contains(QLatin1String("install")) ||
                    nm.contains(QLatin1String("about")) ||
                    did.contains(QLatin1String("calamares"))) {
                    return 1; // System & Admin
                }
                if (cats.contains(QLatin1String("utility")) ||
                    cats.contains(QLatin1String("accessories")) ||
                    cats.contains(QLatin1String("calculator")) ||
                    cats.contains(QLatin1String("texteditor")) ||
                    nm.contains(QLatin1String("calculator")) ||
                    nm.contains(QLatin1String("screenshot")) ||
                    nm.contains(QLatin1String("editor"))) {
                    return 2; // Utilities
                }
                return 0; // Top-level app
            };

            QHash<QString, QVariantMap> rootAppById;
            QHash<QString, QHash<QString, QVariantMap>> folderAppsById;
            const QString sysFolder = QStringLiteral("System & Admin");
            const QString utilFolder = QStringLiteral("Utilities");

            for (const QVariant& entryVar : newList) {
                const QVariantMap entry = entryVar.toMap();
                const QString did = entry.value(QStringLiteral("desktopId")).toString();
                if (isPrimaryRootApp(entry)) {
                    rootAppById.insert(did, entry);
                    continue;
                }
                const int bucket = classifyFolder(entry);
                if (bucket == 1) folderAppsById[sysFolder].insert(did, entry);
                else if (bucket == 2) folderAppsById[utilFolder].insert(did, entry);
                else rootAppById.insert(did, entry);
            }

            const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
            const std::filesystem::path orderPath =
                std::filesystem::path(cfgDir.toStdString()) / "tinexus" / "app-grid-order.toml";
            bool orderDirty = false;

            auto persistOrder = [&]() {
                if (!orderDirty || cfgDir.isEmpty()) return;
                tinexus::common::appgrid::AppGridOrder outOrder;
                outOrder.root_order.reserve(static_cast<size_t>(bridge->m_appGridRootOrder.size()));
                for (const QString& key : std::as_const(bridge->m_appGridRootOrder)) {
                    outOrder.root_order.push_back(key.toStdString());
                }
                for (auto it = bridge->m_appGridFolderOrders.cbegin();
                     it != bridge->m_appGridFolderOrders.cend(); ++it) {
                    std::vector<std::string> ids;
                    ids.reserve(static_cast<size_t>(it.value().size()));
                    for (const QString& id : it.value()) {
                        ids.push_back(id.toStdString());
                    }
                    outOrder.folder_orders.emplace(it.key().toStdString(), std::move(ids));
                }
                std::string err;
                if (!tinexus::common::appgrid::save_order_atomic(orderPath, outOrder, &err)) {
                    tinexus::log::warn("[Shell] Failed to persist app grid order: {}", err);
                }
            };

            auto buildKnownFolderLookup = [&]() {
                QHash<QString, QString> lookup;
                for (auto it = bridge->m_appGridFolderOrders.cbegin();
                     it != bridge->m_appGridFolderOrders.cend(); ++it) {
                    for (const QString& id : it.value()) {
                        lookup.insert(id, it.key());
                    }
                }
                return lookup;
            };

            // First scan loads persisted order from XDG_CONFIG_HOME (preserving uninstalled/hidden
            // entries in place so reinstalled apps return to their old slot and folder). If no file
            // exists yet, seed deterministic alphabetical order & folder grouping and persist it.
            if (!bridge->m_appGridOrderSeeded) {
                bridge->m_appGridOrderSeeded = true;
                tinexus::common::appgrid::AppGridOrder saved;
                if (!cfgDir.isEmpty() && tinexus::common::appgrid::load_order(orderPath, saved)) {
                    bridge->m_appGridRootOrder.clear();
                    bridge->m_appGridFolderOrders.clear();
                    for (const auto& key : saved.root_order) {
                        bridge->m_appGridRootOrder.append(QString::fromStdString(key));
                    }
                    for (const auto& [title, ids] : saved.folder_orders) {
                        QStringList qIds;
                        for (const auto& id : ids) qIds.append(QString::fromStdString(id));
                        bridge->m_appGridFolderOrders.insert(QString::fromStdString(title), std::move(qIds));
                    }
                } else {
                    bridge->m_appGridRootOrder.clear();
                    bridge->m_appGridFolderOrders.clear();
                    for (const QVariant& entryVar : newList) {
                        const QString did = entryVar.toMap().value(QStringLiteral("desktopId")).toString();
                        if (rootAppById.contains(did)) {
                            bridge->m_appGridRootOrder.append(did);
                        }
                    }
                    auto seedFolder = [&](const QString& title) {
                        const auto map = folderAppsById.value(title);
                        if (map.size() >= 2) {
                            QStringList ids;
                            for (const QVariant& entryVar : newList) {
                                const QString did = entryVar.toMap().value(QStringLiteral("desktopId")).toString();
                                if (map.contains(did)) ids.append(did);
                            }
                            bridge->m_appGridFolderOrders.insert(title, ids);
                            bridge->m_appGridRootOrder.append(QStringLiteral("folder:") + title);
                        } else {
                            for (auto it = map.cbegin(); it != map.cend(); ++it) {
                                rootAppById.insert(it.key(), it.value());
                                bridge->m_appGridRootOrder.append(it.key());
                            }
                        }
                    };
                    seedFolder(sysFolder);
                    seedFolder(utilFolder);
                    orderDirty = true;
                }
            }

            // Reconcile scanned entries against saved/seeded order:
            // - Any app previously assigned to a folder or root keeps its exact slot/folder.
            // - Missing apps are skipped when rendering gridList, NEVER erased from order state.
            // - Brand-new apps are appended without moving existing entries.
            const QHash<QString, QString> knownFolderByApp = buildKnownFolderLookup();
            QHash<QString, QVariantMap> finalRootById;
            QHash<QString, QHash<QString, QVariantMap>> finalFolderByTitle;
            for (const QVariant& entryVar : newList) {
                const QVariantMap entry = entryVar.toMap();
                const QString did = entry.value(QStringLiteral("desktopId")).toString();
                if (knownFolderByApp.contains(did)) {
                    finalFolderByTitle[knownFolderByApp.value(did)].insert(did, entry);
                    continue;
                }
                if (bridge->m_appGridRootOrder.contains(did)) {
                    finalRootById.insert(did, entry);
                    continue;
                }
                const int bucket = isPrimaryRootApp(entry) ? 0 : classifyFolder(entry);
                const QString targetFolder = (bucket == 1) ? sysFolder : (bucket == 2 ? utilFolder : QString());
                if (!targetFolder.isEmpty() && bridge->m_appGridFolderOrders.contains(targetFolder)) {
                    finalFolderByTitle[targetFolder].insert(did, entry);
                    QStringList& fOrder = bridge->m_appGridFolderOrders[targetFolder];
                    if (!fOrder.contains(did)) {
                        fOrder.append(did);
                        orderDirty = true;
                    }
                } else {
                    finalRootById.insert(did, entry);
                    bridge->m_appGridRootOrder.append(did);
                    orderDirty = true;
                }
            }
            persistOrder();

            QVariantList gridList;
            for (const QString& key : std::as_const(bridge->m_appGridRootOrder)) {
                if (key.startsWith(QLatin1String("folder:"))) {
                    const QString title = key.mid(7);
                    const auto fOrder = bridge->m_appGridFolderOrders.value(title);
                    const auto map = finalFolderByTitle.value(title);
                    QVariantList bucketApps;
                    for (const QString& did : fOrder) {
                        if (map.contains(did)) bucketApps.append(map.value(did));
                    }
                    if (!bucketApps.isEmpty()) {
                        QVariantMap folder;
                        folder[QStringLiteral("type")] = QStringLiteral("folder");
                        folder[QStringLiteral("name")] = title;
                        folder[QStringLiteral("apps")] = bucketApps;
                        QStringList previewIcons;
                        for (qsizetype i = 0; i < std::min<qsizetype>(4, bucketApps.size()); ++i) {
                            previewIcons.append(bucketApps[i].toMap().value(QStringLiteral("icon")).toString());
                        }
                        folder[QStringLiteral("previewIcons")] = previewIcons;
                        gridList.append(folder);
                    }
                } else if (finalRootById.contains(key)) {
                    gridList.append(finalRootById.value(key));
                }
            }

            bridge->m_applicationsList = std::move(newList);
            bridge->m_appGridModel = std::move(gridList);
            emit bridge->applicationsListChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::pollBattery() {
    int new_pct = -1;
    bool new_charging = false;

    // 1. Query UPower DisplayDevice if present
    QDBusInterface upower(QStringLiteral("org.freedesktop.UPower"),
                          QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                          QStringLiteral("org.freedesktop.DBus.Properties"),
                          QDBusConnection::systemBus());
    if (upower.isValid()) {
        QDBusReply<QDBusVariant> present = upower.call(QStringLiteral("Get"),
                                                       QStringLiteral("org.freedesktop.UPower.Device"),
                                                       QStringLiteral("IsPresent"));
        if (present.isValid() && present.value().variant().toBool()) {
            QDBusReply<QDBusVariant> typeR = upower.call(QStringLiteral("Get"),
                                                         QStringLiteral("org.freedesktop.UPower.Device"),
                                                         QStringLiteral("Type"));
            if (!typeR.isValid() || typeR.value().variant().toUInt() == 2) {
                QDBusReply<QDBusVariant> pctR = upower.call(QStringLiteral("Get"),
                                                            QStringLiteral("org.freedesktop.UPower.Device"),
                                                            QStringLiteral("Percentage"));
                if (pctR.isValid()) {
                    new_pct = std::clamp(static_cast<int>(pctR.value().variant().toDouble() + 0.5), 0, 100);
                }
                QDBusReply<QDBusVariant> stR = upower.call(QStringLiteral("Get"),
                                                           QStringLiteral("org.freedesktop.UPower.Device"),
                                                           QStringLiteral("State"));
                if (stR.isValid()) {
                    const uint st = stR.value().variant().toUInt();
                    // UPower states: 1 = Charging, 4 = Fully Charged, 5 = Pending Charge
                    if (st == 1 || st == 4 || st == 5) {
                        new_charging = true;
                    }
                }
            }
        }
    }

    // 2. Supplement / fallback from /sys/class/power_supply/* (Charging wins cleanly over Discharging)
    if (fs::exists("/sys/class/power_supply")) {
        double total_cap = 0.0;
        int battery_count = 0;
        bool ac_online = false;
        bool bat_charging = false;

        try {
            for (const auto& entry : fs::directory_iterator("/sys/class/power_supply")) {
                if (!entry.is_directory()) continue;
                std::string type;
                fs::path type_file = entry.path() / "type";
                if (fs::exists(type_file)) {
                    std::ifstream tf(type_file);
                    tf >> type;
                }

                if (type == "Mains" || type == "USB" || type == "USB_PD") {
                    std::ifstream onf(entry.path() / "online");
                    int online = 0;
                    if ((onf >> online) && online == 1) {
                        ac_online = true;
                    }
                    continue;
                }

                std::string name = entry.path().filename().string();
                bool is_battery = (type == "Battery" || name.rfind("BAT", 0) == 0 || name.find("battery") != std::string::npos);
                if (!is_battery) continue;

                fs::path present_file = entry.path() / "present";
                if (fs::exists(present_file)) {
                    std::ifstream pf(present_file);
                    int present = 1;
                    if (pf >> present && present == 0) continue;
                }

                fs::path cap_file = entry.path() / "capacity";
                if (fs::exists(cap_file)) {
                    std::ifstream cf(cap_file);
                    int cap = -1;
                    if (cf >> cap && cap >= 0 && cap <= 100) {
                        total_cap += cap;
                        battery_count++;
                    }
                }

                fs::path status_file = entry.path() / "status";
                if (fs::exists(status_file)) {
                    std::ifstream sf(status_file);
                    std::string st;
                    if (std::getline(sf, st)) {
                        if (st.find("Charging") != std::string::npos || st.find("Full") != std::string::npos) {
                            bat_charging = true;
                        }
                    }
                }
            }
        } catch (...) {}

        if (new_pct < 0 && battery_count > 0) {
            new_pct = static_cast<int>(total_cap / battery_count);
        }
        if (ac_online || bat_charging) {
            new_charging = true;
        }
    }

    const bool had_init = m_batteryInitialized;
    const bool charging_changed = had_init && (new_pct >= 0) && (m_batteryCharging != new_charging);
    if (!had_init && new_pct >= 0) {
        m_batteryInitialized = true;
    }

    if (m_batteryPercent != new_pct || m_batteryCharging != new_charging) {
        m_batteryPercent = new_pct;
        m_batteryCharging = new_charging;
        emit batteryChanged();
    }

    if (charging_changed) {
        std::thread([new_charging]() {
            if (!hardware::AudioUtils::is_muted()) {
                hardware::AudioUtils::play_chime(new_charging ? "charger_connected.wav" : "charger_disconnected.wav");
            }
        }).detach();
    }

    evaluateBatteryWarnings(new_pct, new_charging);
}

void ShellBridge::evaluateBatteryWarnings(int pct, bool charging) {
    if (pct < 0) return;

    if (charging) {
        m_warnedLow20 = false;
        m_warnedCritical10 = false;
        return;
    }

    // Hysteresis prevents flip-flop spam if reported percentage fluctuates by 1-2%
    if (pct >= 23) m_warnedLow20 = false;
    if (pct >= 13) m_warnedCritical10 = false;

    if (pct <= 10 && !m_warnedCritical10) {
        m_warnedCritical10 = true;
        m_warnedLow20 = true;
        dispatchBatteryWarning(
            QStringLiteral("Critically Low Battery (%1%)").arg(pct),
            QStringLiteral("Critically Low Battery — Plug in charger soon"),
            QStringLiteral("battery-caution-symbolic"),
            2,
            8000);
    } else if (pct <= 20 && !m_warnedLow20) {
        m_warnedLow20 = true;
        dispatchBatteryWarning(
            QStringLiteral("Low Battery (%1%)").arg(pct),
            QStringLiteral("Battery is below 20%. Plug in charger soon."),
            QStringLiteral("battery-low-symbolic"),
            1,
            6000);
    }
}

void ShellBridge::dispatchBatteryWarning(const QString& title,
                                         const QString& body,
                                         const QString& icon,
                                         uint8_t urgency,
                                         int toastDurationMs) {
    m_toastTitle = title;
    m_toastMessage = body;
    m_toastIcon = icon;
    emit toastContentChanged();
    if (!m_toastVisible) {
        m_toastVisible = true;
        emit toastVisibleChanged();
    }
    m_toastTimer.start(toastDurationMs);

    // Publish asynchronously to org.freedesktop.Notifications for notification history
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("/org/freedesktop/Notifications"),
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("Notify"));
        QVariantMap hints;
        hints.insert(QStringLiteral("urgency"), QVariant::fromValue<uchar>(urgency));
        hints.insert(QStringLiteral("category"), QStringLiteral("device"));
        msg << QStringLiteral("Tinexus Power")
            << static_cast<uint>(0)
            << icon
            << title
            << body
            << QStringList()
            << hints
            << (urgency >= 2 ? 0 : 8000);
        bus.asyncCall(msg);
    }

    // Play alert/error chime on a detached worker thread without stalling UI
    std::thread([urgency]() {
        if (!tinexus::hardware::AudioUtils::is_muted()) {
            tinexus::hardware::AudioUtils::play_chime(urgency >= 2 ? "error.wav" : "notification.wav");
        }
    }).detach();
}

void ShellBridge::syncAudioState() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_draggingVolume || m_pendingVolume >= 0 || m_audioWriting->load() ||
        (nowMs - m_lastVolumeWriteMs) < 1200 || m_audioPolling->exchange(true)) {
        return;
    }

    const uint64_t pollEpoch = m_volumeEpoch->load();
    QPointer<ShellBridge> self(this);
    auto pollingFlag = m_audioPolling;
    auto volEpoch = m_volumeEpoch;

    std::thread([self, pollingFlag, volEpoch, pollEpoch]() {
        int cur_vol = hardware::AudioUtils::get_volume_percent();
        bool cur_muted = hardware::AudioUtils::is_muted() || (cur_vol == 0);
        QString dev_name = QStringLiteral("Audio Output");
        auto devs = hardware::AudioUtils::get_output_devices();
        int idx = hardware::AudioUtils::get_current_output_device_index();
        if (!devs.empty() && idx >= 0 && idx < static_cast<int>(devs.size())) {
            const auto& d = devs[static_cast<size_t>(idx)];
            if (!d.empty() && d != "No Audio Output Devices Available") {
                dev_name = QString::fromStdString(d);
            }
        }
        if (!self) {
            pollingFlag->store(false);
            return;
        }
        QMetaObject::invokeMethod(self, [self, pollingFlag, volEpoch, pollEpoch, cur_vol, cur_muted, dev_name]() {
            pollingFlag->store(false);
            if (!self) return;
            const qint64 cbNowMs = QDateTime::currentMSecsSinceEpoch();
            if (self->m_draggingVolume || self->m_pendingVolume >= 0 || self->m_audioWriting->load() ||
                pollEpoch != volEpoch->load() || (cbNowMs - self->m_lastVolumeWriteMs) < 1200) {
                if (self->m_outputDeviceName != dev_name) {
                    self->m_outputDeviceName = dev_name;
                    emit self->volumeChanged();
                }
                return;
            }
            if (self->m_volume != cur_vol || self->m_soundMuted != cur_muted || self->m_outputDeviceName != dev_name) {
                self->m_volume = cur_vol;
                self->m_soundMuted = cur_muted;
                self->m_outputDeviceName = dev_name;
                emit self->volumeChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    const QString newTime = now.toString(m_clock24h ? QStringLiteral("HH:mm:ss") : QStringLiteral("h:mm:ss AP"));
    const QString newDate = now.toString(QStringLiteral("ddd, MMM d"));

    if (newTime != m_currentTime || newDate != m_currentDate) {
        m_currentTime = newTime;
        m_currentDate = newDate;
        emit timeChanged();
    }

    // Align next tick to whole-second boundary (+5ms safety margin) for crisp 1s updates
    const int ms_remaining = 1005 - now.time().msec();
    m_clockTimer.start(std::clamp(ms_remaining, 50, 1050));
}

void ShellBridge::setVolume(int vol) {
    vol = std::clamp(vol, 0, 100);
    ++(*m_volumeEpoch);
    m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
    const bool newMuted = (vol == 0);
    if (m_volume != vol || m_soundMuted != newMuted) {
        m_volume = vol;
        m_soundMuted = newMuted;
        emit volumeChanged();
    }
    m_pendingVolume = vol;
    if (!m_draggingVolume) {
        m_pendingPersist = true;
    }
    if (!m_volumeApplyTimer.isActive()) {
        m_volumeApplyTimer.start(m_draggingVolume ? 35 : 0);
    }
}

void ShellBridge::setSoundMuted(bool muted) {
    ++(*m_volumeEpoch);
    m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
    if (m_soundMuted != muted) {
        m_soundMuted = muted;
        emit volumeChanged();
    }
    const uint64_t muteEpoch = m_volumeEpoch->load();
    auto volEpoch = m_volumeEpoch;
    QPointer<ShellBridge> self(this);
    std::thread([self, volEpoch, muteEpoch, muted]() {
        const int curVol = hardware::AudioUtils::get_volume_percent();
        if (!muted && curVol == 0) {
            hardware::AudioUtils::set_volume_percent(25, /*persist=*/true, /*throttle=*/false);
        } else if (hardware::AudioUtils::is_muted() != muted) {
            hardware::AudioUtils::toggle_mute(/*persist=*/true);
        }
        const int actualVol = hardware::AudioUtils::get_volume_percent();
        const bool actualMuted = hardware::AudioUtils::is_muted() || (actualVol == 0);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, volEpoch, muteEpoch, actualVol, actualMuted]() {
            if (!self || self->m_draggingVolume || muteEpoch != volEpoch->load()) return;
            if (self->m_volume != actualVol || self->m_soundMuted != actualMuted) {
                self->m_volume = actualVol;
                self->m_soundMuted = actualMuted;
                emit self->volumeChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::syncBrightnessState() {
    if (m_draggingBrightness || m_brightnessWriting->load()) return;
    QPointer<ShellBridge> self(this);
    std::thread([self]() {
        const int bri = hardware::BacklightUtils::get_brightness_percent();
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, bri]() {
            if (!self || self->m_draggingBrightness) return;
            if (self->m_brightness != bri) {
                self->m_brightness = bri;
                emit self->brightnessChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::setBrightness(int bri) {
    bri = std::clamp(bri, 5, 100);
    if (m_brightness != bri) {
        m_brightness = bri;
        emit brightnessChanged();
    }
    m_pendingBrightness = bri;
    if (!m_brightnessApplyTimer.isActive()) {
        m_brightnessApplyTimer.start(40);
    }
}

void ShellBridge::beginVolumeDrag() {
    ++(*m_volumeEpoch);
    m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
    m_draggingVolume = true;
}

void ShellBridge::endVolumeDrag() {
    ++(*m_volumeEpoch);
    m_lastVolumeWriteMs = QDateTime::currentMSecsSinceEpoch();
    m_draggingVolume = false;
    m_pendingVolume = m_volume;
    m_pendingPersist = true;
    m_volumeApplyTimer.start(0);
}

void ShellBridge::beginBrightnessDrag() {
    m_draggingBrightness = true;
}

void ShellBridge::endBrightnessDrag() {
    m_draggingBrightness = false;
    m_pendingBrightness = m_brightness;
    m_brightnessApplyTimer.start(0);
}

void ShellBridge::setFullscreenBarPeeking(bool peeking) {
    if (m_fullscreenBarPeeking != peeking) {
        m_fullscreenBarPeeking = peeking;
        emit fullscreenBarPeekingChanged();
    }
}

void ShellBridge::setActiveAppName(const QString& name) {
    if (m_activeAppName != name) {
        m_activeAppName = name;
        emit activeAppChanged();
    }
}

void ShellBridge::closeAllFlyouts() {
    bool changed = m_logoMenuOpen || m_appMenuOpen || m_appGridOpen || m_calendarOpen || m_notificationsOpen ||
                   m_volumeFlyoutOpen || m_brightnessFlyoutOpen || m_wifiFlyoutOpen ||
                   m_auraHubOpen || m_clipboardHistoryOpen ||
                   m_rebootConfirmationOpen || m_shutdownConfirmationOpen ||
                   !m_pendingPowerAction.isEmpty() ||
                   m_powerMenuOpen || (m_aptUpdateOpen && !m_aptUpdateRunning);
    bool notchChanged = m_notchExpanded;

    if (m_brightnessFlyoutOpen || m_auraHubOpen) {
        const int targetBri = m_brightness;
        std::thread([targetBri]() {
            hardware::BacklightUtils::set_brightness_percent(targetBri, /*persist=*/true, /*throttle=*/false);
        }).detach();
    }

    m_logoMenuOpen             = false;
    m_appMenuOpen              = false;
    m_appGridOpen              = false;
    m_calendarOpen             = false;
    m_notificationsOpen        = false;
    m_volumeFlyoutOpen         = false;
    m_brightnessFlyoutOpen     = false;
    m_wifiFlyoutOpen           = false;
    m_auraHubOpen              = false;
    m_clipboardHistoryOpen     = false;
    m_rebootConfirmationOpen   = false;
    m_shutdownConfirmationOpen = false;
    m_pendingPowerAction.clear();
    m_powerMenuOpen            = false;
    m_notchExpanded            = false;
    if (!m_aptUpdateRunning) {
        m_aptUpdateOpen        = false;
    }
    m_wifiInputActive          = false;

    if (notchChanged) {
        emit notchExpandedChanged();
    }
    if (changed) {
        emit flyoutStateChanged();
    }
}

void ShellBridge::setLogoMenuOpen(bool open) {
    if (open) closeAllFlyouts();
    m_logoMenuOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setAppMenuOpen(bool open) {
    if (open) closeAllFlyouts();
    m_appMenuOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setAppGridOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        requestWorkspaceSnapshot();
        rebuildWorkspaceCards();
        m_appGridVisualOpen = true;
    }
    if (m_appGridOpen != open) {
        m_appGridOpen = open;
        emit flyoutStateChanged();
    }
}

void ShellBridge::setAppGridVisualOpen(bool visible) {
    m_appGridVisualOpen = visible;
    if (!visible && !m_appGridOpen) {
        // Flush an immediate empty slot publish when Overview exit finishes.
        publishLivePreviewSlotsFromSync();
    }
}

void ShellBridge::setCalendarOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        syncActiveNotifications();
    }
    m_calendarOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setNotificationsOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        syncActiveNotifications();
    }
    m_notificationsOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setVolumeFlyoutOpen(bool open) {
    if (open) {
        refreshCompositorBlurState();
        closeAllFlyouts();
        dismissToast();
        syncAudioState();
    }
    m_volumeFlyoutOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setBrightnessFlyoutOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        syncBrightnessState();
    }
    m_brightnessFlyoutOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setWifiFlyoutOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        m_wifiErrorMessage.clear();
        if (!m_wifiInputActive && !m_wifiConnecting) {
            syncWifiState(true);
        }
    } else {
        m_wifiInputActive = false;
    }
    m_wifiFlyoutOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setAuraHubOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        syncWifiState(false);
        syncAudioState();
        syncBrightnessState();
        syncBluetoothState();
        syncEnergySaverState();
    }
    m_auraHubOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::setClipboardHistoryOpen(bool open) {
    if (open) {
        closeAllFlyouts();
        dismissToast();
        refreshClipboardHistory();
    }
    if (m_clipboardHistoryOpen != open) {
        m_clipboardHistoryOpen = open;
        emit flyoutStateChanged();
    }
}

void ShellBridge::setRebootConfirmationOpen(bool open) {
    if (open) closeAllFlyouts();
    m_rebootConfirmationOpen = open;
    m_pendingPowerAction = open ? QStringLiteral("reboot") : QString();
    emit flyoutStateChanged();
}

void ShellBridge::setShutdownConfirmationOpen(bool open) {
    if (open) closeAllFlyouts();
    m_shutdownConfirmationOpen = open;
    m_pendingPowerAction = open ? QStringLiteral("shutdown") : QString();
    emit flyoutStateChanged();
}

void ShellBridge::setPowerMenuOpen(bool open) {
    if (open) closeAllFlyouts();
    m_powerMenuOpen = open;
    emit flyoutStateChanged();
}

void ShellBridge::toggleLogoMenu() {
    bool next = !m_logoMenuOpen;
    closeAllFlyouts();
    m_logoMenuOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleAppMenu() {
    bool next = !m_appMenuOpen;
    closeAllFlyouts();
    m_appMenuOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleAppGrid() {
    if (m_appGridOpen) {
        closeAllFlyouts();
        return;
    }
    closeAllFlyouts();
    dismissToast();
    requestWorkspaceSnapshot();
    m_appGridOpen = true;
    emit flyoutStateChanged();
}

void ShellBridge::toggleCalendar() {
    bool next = !m_calendarOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        syncActiveNotifications();
    }
    m_calendarOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleNotifications() {
    bool next = !m_notificationsOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        syncActiveNotifications();
    }
    m_notificationsOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleVolume() {
    bool next = !m_volumeFlyoutOpen;
    closeAllFlyouts();
    if (next) {
        refreshCompositorBlurState();
        dismissToast();
        syncAudioState();
    }
    m_volumeFlyoutOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleBrightness() {
    bool next = !m_brightnessFlyoutOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        syncBrightnessState();
    }
    m_brightnessFlyoutOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleWifiFlyout() {
    bool next = !m_wifiFlyoutOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        m_wifiErrorMessage.clear();
        if (!m_wifiInputActive && !m_wifiConnecting) {
            syncWifiState(true);
        }
    }
    m_wifiFlyoutOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleAuraHub() {
    const bool next = !m_auraHubOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        syncWifiState(false);
        syncAudioState();
        syncBrightnessState();
        syncBluetoothState();
        syncEnergySaverState();
    }
    m_auraHubOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::toggleClipboardHistory() {
    const bool next = !m_clipboardHistoryOpen;
    closeAllFlyouts();
    if (next) {
        dismissToast();
        refreshClipboardHistory();
    }
    m_clipboardHistoryOpen = next;
    emit flyoutStateChanged();
}

void ShellBridge::onClipboardHistoryChanged(int /*count*/) {
    refreshClipboardHistory();
}

void ShellBridge::refreshClipboardHistory() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Clipboard(),
        tinexus::common::dbus::qpath::Clipboard(),
        tinexus::common::dbus::qinterface::Clipboard(),
        QStringLiteral("GetHistory")
    );
    auto pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            return;
        }
        const QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
        QVariantList loaded;
        arg.beginArray();
        while (!arg.atEnd()) {
            arg.beginStructure();
            qint32 index = 0;
            QString primaryMime;
            QString summary;
            quint32 totalBytes = 0;
            arg >> index >> primaryMime >> summary >> totalBytes;
            arg.endStructure();

            QVariantMap row;
            row[QStringLiteral("index")] = index;
            row[QStringLiteral("mime")] = primaryMime;
            row[QStringLiteral("summary")] = summary.simplified().trimmed();
            row[QStringLiteral("bytes")] = static_cast<uint>(totalBytes);
            row[QStringLiteral("isImage")] = primaryMime.startsWith(QStringLiteral("image/"));
            row[QStringLiteral("isUri")] = (primaryMime == QStringLiteral("text/uri-list"));
            loaded.append(row);
        }
        arg.endArray();
        if (m_clipboardHistory != loaded) {
            m_clipboardHistory = std::move(loaded);
            emit clipboardHistoryChanged();
        }
    });
}

bool ShellBridge::selectClipboardEntry(int index) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Clipboard(),
        tinexus::common::dbus::qpath::Clipboard(),
        tinexus::common::dbus::qinterface::Clipboard(),
        QStringLiteral("SelectEntry")
    );
    msg << static_cast<qint32>(index);
    QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 600);
    bool ok = (reply.type() == QDBusMessage::ReplyMessage &&
               !reply.arguments().isEmpty() &&
               reply.arguments().at(0).toBool());
    closeAllFlyouts();
    if (ok) {
        refreshClipboardHistory();
        sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLIPBOARD_PASTE_REQUEST),
                     nullptr, 0);
    }
    return ok;
}

void ShellBridge::clearClipboardHistory() {
    m_clipboardHistory.clear();
    emit clipboardHistoryChanged();
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Clipboard(),
        tinexus::common::dbus::qpath::Clipboard(),
        tinexus::common::dbus::qinterface::Clipboard(),
        QStringLiteral("ClearHistory")
    );
    QDBusConnection::sessionBus().asyncCall(msg);
}

void ShellBridge::syncBluetoothState() {
    QPointer<ShellBridge> self(this);
    std::thread([self]() {
        bool avail = false;
        bool powered = false;
        bool softBlocked = false;
        QString adapterName;
        std::error_code ec;
        if (fs::exists("/sys/class/bluetooth", ec)) {
            for (const auto& entry : fs::directory_iterator("/sys/class/bluetooth", ec)) {
                const std::string name = entry.path().filename().string();
                if (name.rfind("hci", 0) == 0 && name.find(':') == std::string::npos) {
                    avail = true;
                    adapterName = QString::fromStdString(name);
                    break;
                }
            }
        }
        if (fs::exists("/sys/class/rfkill", ec)) {
            for (const auto& entry : fs::directory_iterator("/sys/class/rfkill", ec)) {
                std::ifstream tf(entry.path() / "type");
                std::string rtype;
                if ((tf >> rtype) && rtype == "bluetooth") {
                    avail = true;
                    std::ifstream sf(entry.path() / "soft");
                    int s = 0;
                    if ((sf >> s) && s != 0) {
                        softBlocked = true;
                    }
                }
            }
        }
        bool resolved = false;
        if (avail && !adapterName.isEmpty()) {
            const QString objPath = QStringLiteral("/org/bluez/") + adapterName;
            QDBusInterface props(QStringLiteral("org.bluez"),
                                 objPath,
                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                 QDBusConnection::systemBus());
            if (props.isValid()) {
                QDBusReply<QDBusVariant> rep = props.call(
                    QStringLiteral("Get"),
                    QStringLiteral("org.bluez.Adapter1"),
                    QStringLiteral("Powered"));
                if (rep.isValid()) {
                    powered = rep.value().variant().toBool();
                    resolved = true;
                }
            }
        }
        if (!resolved && QDBusConnection::systemBus().isConnected() &&
            fs::exists("/usr/bin/bluetoothctl", ec)) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/bluetoothctl"), {QStringLiteral("show")});
            if (p.waitForFinished(800) && p.exitCode() == 0) {
                const QString out = QString::fromUtf8(p.readAllStandardOutput());
                if (out.contains(QStringLiteral("Controller "), Qt::CaseInsensitive)) {
                    avail = true;
                    powered = out.contains(QStringLiteral("Powered: yes"), Qt::CaseInsensitive);
                }
            } else if (p.state() != QProcess::NotRunning) {
                p.kill();
                p.waitForFinished(200);
            }
        }
        if (softBlocked) powered = false;
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, avail, powered]() {
            if (!self) return;
            if (self->m_bluetoothAvailable != avail || self->m_bluetoothEnabled != powered) {
                self->m_bluetoothAvailable = avail;
                self->m_bluetoothEnabled = powered;
                emit self->bluetoothChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::openBluetoothSettings() {
    tinexus::log::info("[Shell] Opening Bluetooth Settings in tinexus-settings-ui");
    launchApp(QStringLiteral("tinexus-settings-ui --page bluetooth"));
    closeAllFlyouts();
}

void ShellBridge::toggleBluetooth() {
    if (!m_bluetoothAvailable) {
        openBluetoothSettings();
        return;
    }
    const bool next = !m_bluetoothEnabled;
    m_bluetoothEnabled = next;
    emit bluetoothChanged();

    QPointer<ShellBridge> self(this);
    std::thread([self, next]() {
        std::error_code ec;
        if (next) {
            const char* rfkillBin = fs::exists("/usr/sbin/rfkill", ec) ? "/usr/sbin/rfkill"
                                 : (fs::exists("/usr/bin/rfkill", ec) ? "/usr/bin/rfkill" : nullptr);
            if (rfkillBin) {
                QProcess rf;
                rf.start(QString::fromLatin1(rfkillBin), {QStringLiteral("unblock"), QStringLiteral("bluetooth")});
                rf.waitForFinished(800);
            }
        }
        QString adapterName;
        if (fs::exists("/sys/class/bluetooth", ec)) {
            for (const auto& entry : fs::directory_iterator("/sys/class/bluetooth", ec)) {
                const std::string name = entry.path().filename().string();
                if (name.rfind("hci", 0) == 0 && name.find(':') == std::string::npos) {
                    adapterName = QString::fromStdString(name);
                    break;
                }
            }
        }
        bool updated = false;
        if (!adapterName.isEmpty()) {
            const QString objPath = QStringLiteral("/org/bluez/") + adapterName;
            QDBusInterface props(QStringLiteral("org.bluez"),
                                 objPath,
                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                 QDBusConnection::systemBus());
            if (props.isValid()) {
                QDBusMessage reply = props.call(
                    QStringLiteral("Set"),
                    QStringLiteral("org.bluez.Adapter1"),
                    QStringLiteral("Powered"),
                    QVariant::fromValue(QDBusVariant(next)));
                updated = (reply.type() != QDBusMessage::ErrorMessage);
            }
        }
        if (!updated && QDBusConnection::systemBus().isConnected() &&
            fs::exists("/usr/bin/bluetoothctl", ec)) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/bluetoothctl"),
                    {QStringLiteral("power"), next ? QStringLiteral("on") : QStringLiteral("off")});
            if (!p.waitForFinished(1500) && p.state() != QProcess::NotRunning) {
                p.kill();
                p.waitForFinished(200);
            }
        }
        if (self) {
            QMetaObject::invokeMethod(self.data(), [self]() {
                if (self) self->syncBluetoothState();
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void ShellBridge::syncEnergySaverState() {
    QPointer<ShellBridge> self(this);
    std::thread([self]() {
        bool saver = false;
        struct Target { const char* svc; const char* path; const char* iface; };
        const Target targets[] = {
            {"net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
            {"org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
        };
        bool resolved = false;
        for (const auto& t : targets) {
            QDBusInterface props(QString::fromLatin1(t.svc),
                                 QString::fromLatin1(t.path),
                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                 QDBusConnection::systemBus());
            if (!props.isValid()) continue;
            QDBusReply<QDBusVariant> rep = props.call(
                QStringLiteral("Get"),
                QString::fromLatin1(t.iface),
                QStringLiteral("ActiveProfile"));
            if (rep.isValid()) {
                const QString prof = rep.value().variant().toString().trimmed();
                saver = (prof == QStringLiteral("power-saver"));
                resolved = true;
                break;
            }
        }
        std::error_code ec;
        if (!resolved && fs::exists("/usr/bin/powerprofilesctl", ec)) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/powerprofilesctl"), {QStringLiteral("get")});
            if (p.waitForFinished(600) && p.exitCode() == 0) {
                const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                saver = (out == QStringLiteral("power-saver"));
                resolved = true;
            } else if (p.state() != QProcess::NotRunning) {
                p.kill();
                p.waitForFinished(200);
            }
        }
        if (!resolved) {
            std::ifstream pp("/sys/firmware/acpi/platform_profile");
            if (pp.is_open()) {
                std::string mode;
                pp >> mode;
                saver = (mode == "low-power" || mode == "quiet");
                resolved = true;
            }
        }
        if (!resolved) {
            std::ifstream gov("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
            if (gov.is_open()) {
                std::string g;
                gov >> g;
                saver = (g == "powersave" || g == "conservative");
                resolved = true;
            }
        }
        if (!resolved) {
            const std::string cfgPath = tinexus::common::settings_toml_path();
            std::ifstream cfgIn(cfgPath);
            std::string line;
            while (cfgIn.is_open() && std::getline(cfgIn, line)) {
                if (line.rfind("power_profile_idx", 0) == 0) {
                    const auto eq = line.find('=');
                    if (eq != std::string::npos) {
                        try {
                            saver = (std::stoi(line.substr(eq + 1)) == 0);
                            resolved = true;
                        } catch (...) {}
                    }
                    break;
                }
            }
        }
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, saver]() {
            if (!self) return;
            if (self->m_energySaverEnabled != saver) {
                self->m_energySaverEnabled = saver;
                emit self->energySaverChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::toggleEnergySaver() {
    const bool next = !m_energySaverEnabled;
    m_energySaverEnabled = next;
    emit energySaverChanged();

    if (next) {
        m_preEnergySaverBrightness = m_brightness;
        if (m_brightness > 35) {
            m_brightness = 35;
            emit brightnessChanged();
            std::thread([]() {
                hardware::BacklightUtils::set_brightness_percent(35, /*persist=*/false, /*throttle=*/false);
            }).detach();
        }
    } else if (m_preEnergySaverBrightness >= 5 && m_preEnergySaverBrightness != m_brightness) {
        const int restoreBri = std::clamp(m_preEnergySaverBrightness, 5, 100);
        m_preEnergySaverBrightness = -1;
        m_brightness = restoreBri;
        emit brightnessChanged();
        std::thread([restoreBri]() {
            hardware::BacklightUtils::set_brightness_percent(restoreBri, /*persist=*/false, /*throttle=*/false);
        }).detach();
    } else {
        m_preEnergySaverBrightness = -1;
    }

    const QString targetProfile = next ? QStringLiteral("power-saver") : QStringLiteral("balanced");
    const std::string acpiMode = next ? "low-power" : "balanced";
    const int profileIdx = next ? 0 : 1;

    // Persist active power profile to settings daemon so Settings UI stays in sync
    if (auto sessBus = QDBusConnection::sessionBus(); sessBus.isConnected()) {
        QDBusMessage smsg = QDBusMessage::createMethodCall(
            tinexus::common::dbus::qservice::Settings(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("SetValue"));
        smsg << QStringLiteral("power_profile_idx") << QVariant::fromValue(QDBusVariant(profileIdx));
        sessBus.asyncCall(smsg);
    }

    QPointer<ShellBridge> self(this);
    std::thread([self, targetProfile, acpiMode, next]() {
        bool ok = false;
        struct Target { const char* svc; const char* path; const char* iface; };
        const Target targets[] = {
            {"net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
            {"org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
        };
        for (const auto& t : targets) {
            QDBusInterface props(QString::fromLatin1(t.svc),
                                 QString::fromLatin1(t.path),
                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                 QDBusConnection::systemBus());
            if (!props.isValid()) continue;
            QDBusMessage reply = props.call(
                QStringLiteral("Set"),
                QString::fromLatin1(t.iface),
                QStringLiteral("ActiveProfile"),
                QVariant::fromValue(QDBusVariant(targetProfile)));
            if (reply.type() != QDBusMessage::ErrorMessage) {
                ok = true;
                break;
            }
        }
        if (!ok) {
            for (const QDBusConnection& bus : {QDBusConnection::systemBus(), QDBusConnection::sessionBus()}) {
                if (!bus.isConnected()) continue;
                QDBusInterface sup(tinexus::common::dbus::qservice::Supervisor(),
                                   tinexus::common::dbus::qpath::Supervisor(),
                                   tinexus::common::dbus::qinterface::Supervisor(),
                                   bus);
                if (!sup.isValid()) continue;
                QDBusMessage reply = sup.call(QStringLiteral("SetPowerProfile"), targetProfile);
                if (reply.type() != QDBusMessage::ErrorMessage && !reply.arguments().isEmpty() &&
                    reply.arguments().at(0).toBool()) {
                    ok = true;
                    break;
                }
            }
        }
        std::error_code ec;
        if (!ok && fs::exists("/usr/bin/powerprofilesctl", ec)) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/powerprofilesctl"), {QStringLiteral("set"), targetProfile});
            if (p.waitForFinished(1500) && p.exitCode() == 0) {
                ok = true;
            } else if (p.state() != QProcess::NotRunning) {
                p.kill();
                p.waitForFinished(200);
            }
        }
        if (!ok) {
            std::ofstream pp("/sys/firmware/acpi/platform_profile");
            if (pp.is_open()) {
                pp << acpiMode << "\n";
                pp.flush();
                ok = !pp.fail();
            }
        }
        if (!ok && fs::exists("/sys/devices/system/cpu", ec)) {
            const char* govCands[2] = { next ? "powersave" : "schedutil", next ? "conservative" : "ondemand" };
            for (const auto& entry : fs::directory_iterator("/sys/devices/system/cpu", ec)) {
                const std::string name = entry.path().filename().string();
                if (name.rfind("cpu", 0) != 0 || name.size() < 4 || !std::isdigit(static_cast<unsigned char>(name[3]))) continue;
                const fs::path cpufreq = entry.path() / "cpufreq";
                if (!fs::exists(cpufreq, ec)) continue;
                std::string avail;
                std::ifstream af(cpufreq / "scaling_available_governors");
                if (af.is_open()) std::getline(af, avail);
                for (const char* g : govCands) {
                    if (!avail.empty() && avail.find(g) == std::string::npos) continue;
                    std::ofstream gf(cpufreq / "scaling_governor");
                    if (gf.is_open()) {
                        gf << g << "\n";
                        gf.flush();
                        break;
                    }
                }
                std::ofstream epf(cpufreq / "energy_performance_preference");
                if (epf.is_open()) {
                    epf << (next ? "power\n" : "balance_performance\n");
                    epf.flush();
                }
            }
            std::ofstream nt("/sys/devices/system/cpu/intel_pstate/no_turbo");
            if (nt.is_open()) {
                nt << (next ? "1\n" : "0\n");
                nt.flush();
            }
            std::ofstream boost("/sys/devices/system/cpu/cpufreq/boost");
            if (boost.is_open()) {
                boost << (next ? "0\n" : "1\n");
                boost.flush();
            }
        }
        if (self) {
            QMetaObject::invokeMethod(self.data(), [self]() {
                if (self) self->syncEnergySaverState();
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void ShellBridge::onNetworkManagerSignal() {
    if (!m_nmDebounceTimer.isActive()) {
        m_nmDebounceTimer.start();
    }
}

void ShellBridge::syncWifiState(bool activeRescan) {
    if (m_wifiPolling->exchange(true)) {
        m_wifiResyncPending = true;
        return;
    }
    if (activeRescan && !m_wifiScanning) {
        m_wifiScanning = true;
        emit wifiChanged();
    }

    QPointer<ShellBridge> self(this);
    auto pollingFlag = m_wifiPolling;

    std::thread([self, pollingFlag, activeRescan]() {
        int rc = 1;
        std::string gen = run_shell_nmcli({"-t", "-f", "RUNNING", "general"}, 1200, &rc);
        if (rc != 0 || gen.find("running") == std::string::npos) {
            if (self) {
                QMetaObject::invokeMethod(self, [self, pollingFlag]() {
                    pollingFlag->store(false);
                    if (!self) return;
                    self->m_wifiScanning = false;
                    self->m_wifiStatusMessage = QStringLiteral("NetworkManager unavailable");
                    emit self->wifiChanged();
                    if (self->m_wifiResyncPending) {
                        self->m_wifiResyncPending = false;
                        self->syncWifiState(false);
                    }
                }, Qt::QueuedConnection);
            } else {
                pollingFlag->store(false);
            }
            return;
        }

        int radio_rc = 1;
        std::string radio = trim_shell_str(run_shell_nmcli({"radio", "wifi"}, 1200, &radio_rc));
        bool enabled = (radio_rc != 0 || radio != "disabled");

        bool anyConnected = false;
        bool wifiConnected = false;
        bool ethConnected = false;
        int wifiBars = 0;
        int wifiSigPct = 0;
        QString wifiBand;
        QString wifiLinkSpeed;
        std::string activeWifiIface;
        std::string activeWifiConn;
        QString ethSummary;
        static std::unordered_set<std::string> autoTriedUsb;

        std::string dev_raw = run_shell_nmcli({"-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "dev"}, 1200, &rc);
        if (rc == 0) {
            std::istringstream diss(dev_raw);
            std::string dline;
            while (std::getline(diss, dline)) {
                auto cols = split_nmcli_line(dline);
                if (cols.size() < 4) continue;
                const std::string& devName = cols[0];
                const std::string& devType = cols[1];
                const std::string& devState = cols[2];
                const std::string& devConn = cols[3];
                const bool isConn = (devState == "connected" || devState.rfind("connected (", 0) == 0);
                if (isConn) {
                    anyConnected = true;
                    if (devType == "ethernet") {
                        ethConnected = true;
                        int erc = 1;
                        std::string ip_raw = run_shell_nmcli({"-g", "IP4.ADDRESS", "dev", "show", devName}, 900, &erc);
                        std::string eth_ip = tinexus::net::parse_nmcli_ipv4_output(erc, ip_raw);
                        const bool isUsb = (devName.rfind("usb", 0) == 0 || devName.rfind("enx", 0) == 0 ||
                                            fs::weakly_canonical(fs::path("/sys/class/net") / devName / "device").string().find("/usb") != std::string::npos);
                        ethSummary = (isUsb ? QStringLiteral("USB Tethering (%1)") : QStringLiteral("Wired (%1)")).arg(QString::fromStdString(devName));
                        if (!eth_ip.empty()) {
                            ethSummary += QStringLiteral(" • ") + QString::fromStdString(eth_ip);
                        }
                    }
                    if (devType == "wifi") {
                        wifiConnected = true;
                        if (activeWifiIface.empty()) activeWifiIface = devName;
                        if (activeWifiConn.empty() && !devConn.empty() && devConn != "--") activeWifiConn = devConn;
                    }
                } else if (devType == "ethernet") {
                    std::error_code uec;
                    const bool isUsb = (devName.rfind("usb", 0) == 0 || devName.rfind("enx", 0) == 0 ||
                                        fs::weakly_canonical(fs::path("/sys/class/net") / devName / "device", uec).string().find("/usb") != std::string::npos);
                    if (isUsb && (devState == "unmanaged" || devState == "disconnected") && autoTriedUsb.insert(devName).second) {
                        std::string err;
                        if (tinexus::net::nmcli_set_device_connected(devName, true, err)) {
                            ethConnected = true;
                            anyConnected = true;
                            ethSummary = QStringLiteral("USB Tethering (%1)").arg(QString::fromStdString(devName));
                        }
                    }
                }
            }
        }
        // Physical NIC fallback if kernel brings up wired/USB tethering outside NetworkManager
        if (!ethConnected) {
            std::string routeIface;
            bool routeWired = false;
            if (tinexus::net::has_internet_connectivity(&routeIface, &routeWired) && routeWired && !routeIface.empty()) {
                ethConnected = true;
                anyConnected = true;
                ethSummary = QStringLiteral("Wired (%1)").arg(QString::fromStdString(routeIface));
            }
        }

        QVariantList nets;
        QString activeSsid;
        QString ipAddr;
        QString statusMsg;

        auto sigToBars = [](int sig) -> int {
            if (sig >= 75) return 4;
            if (sig >= 50) return 3;
            if (sig >= 25) return 2;
            return 1;
        };
        auto parseFreqBand = [](const std::string& rawFreq) -> QString {
            try {
                int mhz = std::stoi(rawFreq);
                if (mhz >= 5925) return QStringLiteral("6 GHz");
                if (mhz >= 4900) return QStringLiteral("5 GHz");
                if (mhz >= 2400) return QStringLiteral("2.4 GHz");
            } catch (...) {}
            return QString();
        };

        if (!enabled) {
            statusMsg = QStringLiteral("Wi-Fi is turned off");
        } else {
            std::vector<std::string> listArgs = {"-t", "-f", "ACTIVE,SSID,BSSID,SIGNAL,SECURITY,FREQ,RATE", "dev", "wifi", "list"};
            if (activeRescan) {
                listArgs.push_back("--rescan");
                listArgs.push_back("yes");
            }
            std::string raw = run_shell_nmcli(listArgs, activeRescan ? 6500 : 2500, &rc);
            if (rc == 0) {
                struct NetTmp {
                    QString ssid;
                    QString bssid;
                    int signal{0};
                    int bars{1};
                    bool secured{false};
                    QString security;
                    QString band;
                    QString rate;
                    bool connected{false};
                };
                std::vector<NetTmp> parsed;
                std::istringstream iss(raw);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.empty()) continue;
                    auto cols = split_nmcli_line(line);
                    if (cols.size() < 5) continue;
                    const bool isAct = (cols[0] == "yes");
                    const std::string ssid = cols[1];
                    if (ssid.empty()) continue;
                    int sig = 50;
                    try { sig = std::clamp(std::stoi(cols[3]), 0, 100); } catch (...) {}
                    int bars = sigToBars(sig);
                    QString sec = QString::fromStdString((cols[4].empty() || cols[4] == "--") ? "Open" : cols[4]);
                    bool isSec = (sec != QStringLiteral("Open"));
                    QString band = (cols.size() >= 6) ? parseFreqBand(cols[5]) : QString();
                    QString rate = (cols.size() >= 7 && cols[6] != "--") ? QString::fromStdString(trim_shell_str(cols[6])) : QString();
                    QString qSsid = QString::fromStdString(ssid);

                    if (isAct) {
                        activeSsid = qSsid;
                        anyConnected = true;
                        wifiConnected = true;
                        wifiBars = std::max(wifiBars, bars);
                        wifiSigPct = std::max(wifiSigPct, sig);
                        if (!band.isEmpty()) wifiBand = band;
                        if (!rate.isEmpty()) wifiLinkSpeed = rate;
                    }

                    auto it = std::find_if(parsed.begin(), parsed.end(), [&](const NetTmp& n) { return n.ssid == qSsid; });
                    if (it == parsed.end()) {
                        parsed.push_back({qSsid, QString::fromStdString(cols[2]), sig, bars, isSec, sec, band, rate, isAct});
                    } else if (isAct || (!it->connected && sig > it->signal)) {
                        it->bssid = QString::fromStdString(cols[2]);
                        it->signal = sig;
                        it->bars = bars;
                        it->secured = isSec;
                        it->security = sec;
                        if (!band.isEmpty()) it->band = band;
                        if (!rate.isEmpty()) it->rate = rate;
                        it->connected = it->connected || isAct;
                    }
                }
                std::sort(parsed.begin(), parsed.end(), [](const NetTmp& a, const NetTmp& b) {
                    if (a.connected != b.connected) return a.connected > b.connected;
                    return a.signal > b.signal;
                });
                for (const auto& n : parsed) {
                    QVariantMap m;
                    m[QStringLiteral("ssid")] = n.ssid;
                    m[QStringLiteral("bssid")] = n.bssid;
                    m[QStringLiteral("signal")] = n.signal;
                    m[QStringLiteral("bars")] = n.bars;
                    m[QStringLiteral("secured")] = n.secured;
                    m[QStringLiteral("security")] = n.security;
                    m[QStringLiteral("band")] = n.band;
                    m[QStringLiteral("rate")] = n.rate;
                    m[QStringLiteral("connected")] = n.connected;
                    nets.append(m);
                }
            }

            // Fallback when connected to Wi-Fi but scan list omitted ACTIVE=yes (roaming, cached miss, or rescan lag)
            if (wifiConnected && activeSsid.isEmpty() && !activeWifiConn.empty()) {
                activeSsid = QString::fromStdString(activeWifiConn);
            }
            if (wifiConnected && wifiBars <= 0) {
                // Query NetworkManager (nl80211-backed) instead of /proc/net/wireless
                // so tinexus-shell never invokes deprecated Linux wireless extensions.
                std::vector<std::string> sigArgs = {"-t", "-f", "ACTIVE,SIGNAL", "dev", "wifi", "list", "--rescan", "no"};
                if (!activeWifiIface.empty()) {
                    sigArgs.push_back("ifname");
                    sigArgs.push_back(activeWifiIface);
                }
                int sig_rc = 1;
                std::string sig_raw = run_shell_nmcli(sigArgs, 1200, &sig_rc);
                if (sig_rc == 0) {
                    std::istringstream siss(sig_raw);
                    std::string sline;
                    while (std::getline(siss, sline)) {
                        auto cols = split_nmcli_line(sline);
                        if (cols.size() >= 2 && cols[0] == "yes") {
                            try {
                                int pct = std::clamp(std::stoi(cols[1]), 1, 100);
                                wifiSigPct = pct;
                                wifiBars = sigToBars(pct);
                                break;
                            } catch (...) {}
                        }
                    }
                }
                if (wifiBars <= 0) {
                    wifiBars = 3; // Safe non-zero floor while actively associated
                    if (wifiSigPct <= 0) wifiSigPct = 65;
                }
            }

            if (!activeSsid.isEmpty() || wifiConnected) {
                if (!activeWifiIface.empty()) {
                    int drc = 1;
                    std::string ip_raw = run_shell_nmcli({"-g", "IP4.ADDRESS", "dev", "show", activeWifiIface}, 1200, &drc);
                    std::string ip = tinexus::net::parse_nmcli_ipv4_output(drc, ip_raw);
                    if (!ip.empty()) ipAddr = QString::fromStdString(ip);
                }
                statusMsg = ipAddr.isEmpty() ? QStringLiteral("Connected") : (QStringLiteral("Connected • ") + ipAddr);
            } else {
                statusMsg = nets.isEmpty() ? QStringLiteral("No Wi-Fi networks found") : QStringLiteral("Not connected");
            }
        }

        const QString netType = ethConnected
            ? QStringLiteral("wired")
            : (wifiConnected ? QStringLiteral("wifi") : QStringLiteral("none"));
        const int finalBars = wifiConnected ? std::max(1, wifiBars) : (ethConnected ? 4 : 0);
        if (!self) {
            pollingFlag->store(false);
            return;
        }
        QMetaObject::invokeMethod(self, [self, pollingFlag, enabled, anyConnected, wifiConnected, ethConnected, netType, ethSummary, finalBars, wifiSigPct, wifiBand, wifiLinkSpeed, activeSsid, ipAddr, statusMsg, nets]() {
            pollingFlag->store(false);
            if (!self) return;
            self->m_wifiScanning = false;
            self->m_wifiEnabled = enabled;
            if (self->m_networkConnected != anyConnected ||
                self->m_wifiConnected != wifiConnected ||
                self->m_ethernetConnected != ethConnected ||
                self->m_activeNetworkType != netType ||
                self->m_ethernetSummary != ethSummary ||
                self->m_networkBars != finalBars) {
                self->m_networkConnected = anyConnected;
                self->m_wifiConnected = wifiConnected;
                self->m_ethernetConnected = ethConnected;
                self->m_activeNetworkType = netType;
                self->m_ethernetSummary = ethSummary;
                self->m_networkBars = finalBars;
                emit self->networkChanged();
            }
            const bool metaChanged = (self->m_connectedSsid != activeSsid ||
                                      self->m_wifiIpAddress != ipAddr ||
                                      self->m_wifiSignalPercent != wifiSigPct ||
                                      self->m_wifiBand != wifiBand ||
                                      self->m_wifiLinkSpeed != wifiLinkSpeed ||
                                      (!self->m_wifiConnecting && self->m_wifiErrorMessage.isEmpty() && self->m_wifiStatusMessage != statusMsg));
            self->m_connectedSsid = activeSsid;
            self->m_wifiIpAddress = ipAddr;
            self->m_wifiSignalPercent = wifiSigPct;
            self->m_wifiBand = wifiBand;
            self->m_wifiLinkSpeed = wifiLinkSpeed;
            if (!self->m_wifiConnecting && self->m_wifiErrorMessage.isEmpty()) {
                self->m_wifiStatusMessage = statusMsg;
            }
            if (!activeSsid.isEmpty()) {
                self->m_wifiErrorMessage.clear();
            }
            if (!self->m_wifiInputActive && !self->m_wifiConnecting && self->m_wifiNetworks != nets) {
                self->m_wifiNetworks = nets;
                emit self->wifiNetworksChanged();
            }
            if (metaChanged) {
                emit self->wifiChanged();
            } else if (!self->m_wifiScanning) {
                emit self->wifiChanged();
            }
            if (self->m_wifiResyncPending) {
                self->m_wifiResyncPending = false;
                self->syncWifiState(false);
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::setWifiEnabled(bool enabled) {
    m_wifiErrorMessage.clear();
    if (m_wifiEnabled != enabled) {
        m_wifiEnabled = enabled;
        m_wifiStatusMessage = enabled ? QStringLiteral("Turning Wi-Fi on...") : QStringLiteral("Wi-Fi is turned off");
        if (!enabled) {
            m_connectedSsid.clear();
            m_wifiNetworks.clear();
            if (m_wifiConnected) {
                m_wifiConnected = false;
                m_networkConnected = m_ethernetConnected;
                m_networkBars = m_ethernetConnected ? 4 : 0;
                emit networkChanged();
            }
            emit wifiNetworksChanged();
        }
        emit wifiChanged();
    }
    QPointer<ShellBridge> self(this);
    std::thread([self, enabled]() {
        int rc = 1;
        run_shell_nmcli({"radio", "wifi", enabled ? "on" : "off"}, 2500, &rc);
        if (enabled && rc != 0) {
            std::error_code ec;
            const char* rfkillBin = fs::exists("/usr/sbin/rfkill", ec) ? "/usr/sbin/rfkill"
                                 : (fs::exists("/usr/bin/rfkill", ec) ? "/usr/bin/rfkill" : nullptr);
            if (rfkillBin) {
                QProcess rf;
                rf.start(QString::fromLatin1(rfkillBin), {QStringLiteral("unblock"), QStringLiteral("wifi")});
                rf.waitForFinished(800);
                run_shell_nmcli({"radio", "wifi", "on"}, 2500, &rc);
            }
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, enabled, rc]() {
            if (!self) return;
            if (rc != 0 && enabled) {
                self->m_wifiErrorMessage = QStringLiteral("Unable to enable Wi-Fi radio");
                self->m_wifiStatusMessage = self->m_wifiErrorMessage;
                emit self->wifiChanged();
            }
            self->syncWifiState(enabled && rc == 0);
            if (enabled) {
                QTimer::singleShot(1500, self, [self]() {
                    if (self && self->m_wifiEnabled) {
                        self->syncWifiState(true);
                    }
                });
                QTimer::singleShot(3000, self, [self]() {
                    if (self && self->m_wifiEnabled && self->m_wifiNetworks.isEmpty()) {
                        self->syncWifiState(true);
                    }
                });
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::scanWifiNetworks() {
    m_wifiErrorMessage.clear();
    syncWifiState(true);
}

void ShellBridge::connectWifi(const QString& ssid, const QString& password) {
    if (ssid.isEmpty() || m_wifiConnectingFlag->exchange(true)) return;
    m_wifiConnecting = true;
    m_connectingSsid = ssid;
    m_wifiErrorMessage.clear();
    m_wifiStatusMessage = QStringLiteral("Connecting to ") + ssid + QStringLiteral("...");
    emit wifiChanged();

    QPointer<ShellBridge> self(this);
    auto connFlag = m_wifiConnectingFlag;
    std::string s_ssid = ssid.toStdString();
    std::string s_pw = password.toStdString();

    std::thread([self, connFlag, ssid, s_ssid, s_pw]() {
        std::string errStr;
        const bool ok = tinexus::net::nmcli_connect_wifi(s_ssid, s_pw, {}, errStr, 25000);
        QString errMsg = QString::fromStdString(errStr);
        if (!self) {
            connFlag->store(false);
            return;
        }
        QMetaObject::invokeMethod(self, [self, connFlag, ssid, ok, errMsg]() {
            connFlag->store(false);
            if (!self) return;
            self->m_wifiConnecting = false;
            self->m_connectingSsid.clear();
            if (ok) {
                self->m_wifiErrorMessage.clear();
                self->m_connectedSsid = ssid;
                self->m_wifiConnected = true;
                self->m_networkConnected = true;
                if (self->m_networkBars <= 0) self->m_networkBars = 4;
                self->m_wifiStatusMessage = QStringLiteral("Connected to ") + ssid;
                emit self->networkChanged();
                emit self->wifiChanged();
                self->syncWifiState(false);
            } else {
                self->m_wifiErrorMessage = errMsg.isEmpty() ? QStringLiteral("Connection failed. Check password.") : errMsg;
                self->m_wifiStatusMessage = self->m_wifiErrorMessage;
                emit self->wifiChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::disconnectWifi() {
    m_wifiErrorMessage.clear();
    QPointer<ShellBridge> self(this);
    std::thread([self]() {
        int rc = 1;
        std::string ifaces = run_shell_nmcli({"-t", "-f", "DEVICE,TYPE,STATE", "dev"}, 1200, &rc);
        if (rc == 0) {
            std::istringstream iss(ifaces);
            std::string line;
            while (std::getline(iss, line)) {
                auto cols = split_nmcli_line(line);
                if (cols.size() >= 3 && cols[1] == "wifi" && cols[2] == "connected") {
                    int drc = 1;
                    run_shell_nmcli({"dev", "disconnect", cols[0]}, 3000, &drc);
                    break;
                }
            }
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self]() {
            if (!self) return;
            self->m_connectedSsid.clear();
            self->m_wifiIpAddress.clear();
            self->m_wifiSignalPercent = 0;
            self->m_wifiBand.clear();
            self->m_wifiLinkSpeed.clear();
            self->m_wifiConnected = false;
            self->m_networkConnected = self->m_ethernetConnected;
            self->m_networkBars = self->m_ethernetConnected ? 4 : 0;
            self->m_wifiStatusMessage = QStringLiteral("Not connected");
            emit self->networkChanged();
            emit self->wifiChanged();
            self->syncWifiState(false);
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::forgetWifi(const QString& ssid) {
    if (ssid.isEmpty()) return;
    m_wifiErrorMessage.clear();
    QPointer<ShellBridge> self(this);
    std::string target = ssid.toStdString();
    std::thread([self, ssid, target]() {
        int rc = 1;
        run_shell_nmcli({"connection", "delete", "id", target}, 3000, &rc);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, ssid, rc]() {
            if (!self) return;
            if (rc == 0 && self->m_connectedSsid == ssid) {
                self->m_connectedSsid.clear();
                self->m_wifiIpAddress.clear();
                self->m_wifiSignalPercent = 0;
                self->m_wifiBand.clear();
                self->m_wifiLinkSpeed.clear();
                self->m_wifiConnected = false;
                self->m_networkConnected = self->m_ethernetConnected;
                self->m_networkBars = self->m_ethernetConnected ? 4 : 0;
                self->m_wifiStatusMessage = QStringLiteral("Not connected");
                emit self->networkChanged();
                emit self->wifiChanged();
            }
            self->syncWifiState(false);
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::setWifiInputActive(bool active) {
    m_wifiInputActive = active;
}

void ShellBridge::clearNotifications() {
    m_notifications.clear();
    emit notificationsChanged();
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("ClearAll")
    );
    QDBusConnection::sessionBus().asyncCall(msg);
}

void ShellBridge::launchApp(const QString& execCmd) {
    launchAppInternal(execCmd, QString(), true);
}

void ShellBridge::launchAppWithId(const QString& execCmd, const QString& appId) {
    launchAppInternal(execCmd, appId, true);
}

bool ShellBridge::hasNewWindowAction(const QString& desktopId) const {
    if (desktopId.trimmed().isEmpty()) return false;
    return tinexus::common::DesktopEntryResolver::instance()
        .find_new_window_action(desktopId.trimmed().toStdString())
        .has_value();
}

void ShellBridge::launchNewWindow(const QString& desktopId) {
    if (desktopId.trimmed().isEmpty()) return;
    const auto act = tinexus::common::DesktopEntryResolver::instance()
        .find_new_window_action(desktopId.trimmed().toStdString());
    if (!act || act->exec.empty()) return;
    launchAppInternal(QString::fromStdString(act->exec), desktopId.trimmed(), false);
}

void ShellBridge::launchAppInternal(const QString& execCmd, const QString& appId, bool allowRestore) {
    tinexus::log::info("[Shell] launchApp: exec='{}' appId='{}' allowRestore={}",
                       execCmd.toStdString(), appId.toStdString(), allowRestore);
    QStringList parts = QProcess::splitCommand(execCmd);
    if (parts.isEmpty()) return;
    QString prog = parts.takeFirst();
    if (prog == QStringLiteral("tinexus-lock") || prog == QStringLiteral("/usr/bin/tinexus-lock")) {
        if (!tinexus::common::RuntimePaths::request_compositor_lock()) {
            tinexus::log::warn("[Shell] Failed to request lock via compositor FIFO.");
        }
        return;
    }

    if (allowRestore &&
        tinexus::common::try_restore_single_instance_on_launch(
            appId.toStdString(), execCmd.toStdString(), false, false)) {
        tinexus::log::info("[Shell] Restored existing single-instance window for '{}'",
                           appId.isEmpty() ? prog.toStdString() : appId.toStdString());
        return;
    }

    // Resolve full path if binary is in /usr/bin or /usr/local/bin
    if (!prog.startsWith('/')) {
        if (QFile::exists(QStringLiteral("/usr/bin/") + prog)) {
            prog = QStringLiteral("/usr/bin/") + prog;
        } else if (QFile::exists(QStringLiteral("/usr/local/bin/") + prog)) {
            prog = QStringLiteral("/usr/local/bin/") + prog;
        }
    }

    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    env.remove(QStringLiteral("QSG_RHI_BACKEND"));
    // Keep third-party Qt5/Qt6 apps free of Tinexus's Qt6-only plugin/QML paths
    if (!prog.contains(QStringLiteral("tinexus-"))) {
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
    }
    if (!env.contains(QStringLiteral("QT_QPA_PLATFORMTHEME")) || env.value(QStringLiteral("QT_QPA_PLATFORMTHEME")).isEmpty()) {
        env.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), QStringLiteral("qt5ct"));
    }
    if (!fs::exists(tinexus::common::RuntimePaths::get_runtime_dir() + "/safe_graphics_mode")) {
        env.remove(QStringLiteral("LIBGL_ALWAYS_SOFTWARE"));
    }
    if (!env.contains(QStringLiteral("DISPLAY")) || !env.contains(QStringLiteral("WAYLAND_DISPLAY"))) {
        QFile envFile(QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/env"));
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
    QString pathEnv = env.value(QStringLiteral("PATH"));
    if (pathEnv.isEmpty()) {
        env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"));
    }
    proc.setProcessEnvironment(env);
    proc.setProgram(prog);
    proc.setArguments(parts);
    bool started = proc.startDetached();
    tinexus::log::info("[Shell] App '{}' startDetached result: {}", prog.toStdString(), started);
}

void ShellBridge::openWifiSettings() {
    tinexus::log::info("[Shell] Opening Network Settings in tinexus-settings-ui");
    launchApp(QStringLiteral("tinexus-settings-ui --page wifi"));
    closeAllFlyouts();
}

void ShellBridge::toggleDarkMode() {
    const bool nextDark = !m_darkMode;
    const QString nextTheme = nextDark ? QStringLiteral("Dark") : QStringLiteral("Light");
    m_darkMode = nextDark;
    m_themeMode = nextTheme;
    const auto stPreview = tinexus::common::load_appearance_settings();
    const std::string& candWall = nextDark ? stPreview.wallpaper_dark_path : stPreview.wallpaper_light_path;
    if (!candWall.empty()) {
        m_wallpaperPath = QString::fromStdString(candWall);
    }
    emit appearanceChanged();

    auto bus = QDBusConnection::sessionBus();
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Settings(),
        tinexus::common::dbus::qpath::Settings(),
        tinexus::common::dbus::qinterface::Settings(),
        QStringLiteral("SetValue"));
    msg << QStringLiteral("theme") << QVariant::fromValue(QDBusVariant(nextTheme));
    QDBusMessage reply = bus.call(msg);
    bool dbusOk = (reply.type() != QDBusMessage::ErrorMessage);
    if (!dbusOk) {
        QDBusMessage legacyMsg = QDBusMessage::createMethodCall(
            tinexus::common::dbus::qservice::legacy::Settings(),
            tinexus::common::dbus::qpath::legacy::Settings(),
            tinexus::common::dbus::qinterface::legacy::Settings(),
            QStringLiteral("SetValue"));
        legacyMsg << QStringLiteral("theme") << QVariant::fromValue(QDBusVariant(nextTheme));
        QDBusMessage legacyReply = bus.call(legacyMsg);
        dbusOk = (legacyReply.type() != QDBusMessage::ErrorMessage);
    }
    tinexus::common::sync_system_portal_theme(nextDark);
    if (dbusOk) {
        reloadAppearance();
    }
}

void ShellBridge::toggleLauncher() {
    onNotchCenterClicked();
}

void ShellBridge::onNotchCenterClicked() {
    tinexus::log::info("[Shell] Apps/Launcher trigger clicked -> toggling launcher");
    QLocalSocket socket;
    socket.connectToServer(QString::fromStdString(
        tinexus::common::RuntimePaths::get_runtime_dir() + "/tinexus-launcher-single"));
    if (socket.waitForConnected(250)) {
        socket.write("toggle\n");
        socket.waitForBytesWritten(250);
        socket.flush();
    } else {
        launchApp(QStringLiteral("tinexus-launcher"));
    }
}

void ShellBridge::requestReboot() {
    closeAllFlyouts();
    m_rebootConfirmationOpen = true;
    m_pendingPowerAction = QStringLiteral("reboot");
    emit flyoutStateChanged();
}

void ShellBridge::requestShutdown() {
    closeAllFlyouts();
    m_shutdownConfirmationOpen = true;
    m_pendingPowerAction = QStringLiteral("shutdown");
    emit flyoutStateChanged();
}

void ShellBridge::requestLogout() {
    closeAllFlyouts();
    m_pendingPowerAction = QStringLiteral("logout");
    emit flyoutStateChanged();
}

void ShellBridge::requestSleep() {
    closeAllFlyouts();
    m_pendingPowerAction = QStringLiteral("sleep");
    emit flyoutStateChanged();
}

void ShellBridge::powerReboot() {
    beginGracefulPowerAction(QStringLiteral("reboot"));
}

void ShellBridge::powerShutdown() {
    beginGracefulPowerAction(QStringLiteral("shutdown"));
}

void ShellBridge::powerSleep() {
    tinexus::log::info("[Shell] Executing system Suspend");
    closeAllFlyouts();
    auto doSuspend = []() {
        if (qEnvironmentVariable("TINEXUS_POWER_ACTION_DRY_RUN") == QLatin1String("1")) {
            tinexus::log::info("[Shell][DRY-RUN] Would execute power action: sleep");
            const QString logPath = qEnvironmentVariable("TINEXUS_POWER_DRY_RUN_LOG");
            if (!logPath.isEmpty()) {
                QFile lf(logPath);
                if (lf.open(QIODevice::Append | QIODevice::Text)) {
                    lf.write("sleep\n");
                    lf.flush();
                }
            }
            return;
        }
        bool dbusSuccess = false;
        QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                              QStringLiteral("/org/freedesktop/login1"),
                              QStringLiteral("org.freedesktop.login1.Manager"),
                              QDBusConnection::systemBus());
        if (login1.isValid()) {
            QDBusMessage reply = login1.call(QStringLiteral("Suspend"), false);
            if (reply.type() != QDBusMessage::ErrorMessage) {
                dbusSuccess = true;
            } else {
                tinexus::log::warn("[Shell] logind Suspend D-Bus call returned error: {}",
                                  reply.errorMessage().toStdString());
            }
        }
        if (!dbusSuccess) {
            tinexus::log::info("[Shell] Falling back to systemctl suspend");
            bool ok = QProcess::startDetached(QStringLiteral("sudo"), {QStringLiteral("/bin/systemctl"), QStringLiteral("suspend")});
            if (!ok) {
                QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("suspend")});
            }
        }
    };
    if (tinexus::common::dbus_power::is_lock_on_sleep_enabled()) {
        if (!tinexus::common::RuntimePaths::request_compositor_lock()) {
            tinexus::log::warn("[Shell] Failed to request pre-sleep lock via compositor FIFO; aborting sleep for security.");
            return;
        }
        // Non-blocking delay so lock surface commits before suspend without stalling GUI thread.
        QTimer::singleShot(200, this, doSuspend);
        return;
    }
    doSuspend();
}

void ShellBridge::powerLock() {
    tinexus::log::info("[Shell] Locking session via compositor FIFO");
    closeAllFlyouts();
    if (!tinexus::common::RuntimePaths::request_compositor_lock()) {
        tinexus::log::warn("[Shell] Failed to request lock via compositor FIFO.");
    }
}

void ShellBridge::powerLogout() {
    beginGracefulPowerAction(QStringLiteral("logout"));
}

void ShellBridge::sendCloseWindowRaw(quint64 winId) {
    if (winId == 0) return;
    tinexus::ipcd::protocol::CloseWindowPayload pld{};
    pld.window_id = static_cast<uint64_t>(winId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLOSE_WINDOW_REQUEST),
                 &pld, sizeof(pld));
}

void ShellBridge::beginGracefulPowerAction(const QString& action) {
    if (action != QLatin1String("reboot") &&
        action != QLatin1String("shutdown") &&
        action != QLatin1String("logout")) {
        return;
    }
    if (m_shutdownPhase == QLatin1String("executing")) {
        return;
    }
    tinexus::log::info("[Shell] Starting graceful power action '{}'", action.toStdString());
    ++m_shutdownEpoch;
    closeAllFlyouts();
    m_shutdownAction = action;
    m_shutdownPhase = QStringLiteral("closing");
    m_shutdownBlockers.clear();
    m_shutdownCloseSentIds.clear();
    m_shutdownGotSnapshot = false;
    m_shutdownElapsed.start();

    const bool ipcConnected = m_ipcSocket && m_ipcSocket->state() == QLocalSocket::ConnectedState;
    if (ipcConnected) {
        requestWorkspaceSnapshot();
    } else {
        m_shutdownGotSnapshot = true;
    }

    m_shutdownPollTimer.stop();
    disconnect(&m_shutdownPollTimer, &QTimer::timeout, nullptr, nullptr);
    connect(&m_shutdownPollTimer, &QTimer::timeout, this, &ShellBridge::updateShutdownBlockersAndCheck);
    m_shutdownPollTimer.setInterval(200);
    m_shutdownPollTimer.start();

    emit shutdownStateChanged();
    emit flyoutStateChanged();

    // Immediately issue graceful close requests to currently known windows (without removing them locally).
    updateShutdownBlockersAndCheck();
}

void ShellBridge::updateShutdownBlockersAndCheck() {
    if (m_shutdownPhase != QLatin1String("closing") &&
        m_shutdownPhase != QLatin1String("blocked")) {
        m_shutdownPollTimer.stop();
        return;
    }

    const qint64 elapsedMs = m_shutdownElapsed.isValid() ? m_shutdownElapsed.elapsed() : 0;
    const bool ipcConnected = m_ipcSocket && m_ipcSocket->state() == QLocalSocket::ConnectedState;

    // Wait briefly for at least one fresh snapshot when IPC is connected so we never
    // mistakenly declare zero open windows before the compositor replies.
    if (ipcConnected && !m_shutdownGotSnapshot && elapsedMs < 450) {
        return;
    }

    QVariantList nextBlockers;
    for (const QVariant& v : m_workspaceWindowsRaw) {
        const QVariantMap wm = v.toMap();
        const QString winIdStr = wm.value(QStringLiteral("windowId")).toString();
        bool ok = false;
        const quint64 winId = winIdStr.toULongLong(&ok);
        if (!ok || winId == 0) continue;

        if (!m_shutdownCloseSentIds.contains(winId)) {
            m_shutdownCloseSentIds.insert(winId);
            sendCloseWindowRaw(winId);
        }

        const QString appId = wm.value(QStringLiteral("appId")).toString();
        QString appName = appId;
        if (!appId.isEmpty()) {
            if (auto resolved = tinexus::common::DesktopEntryResolver::instance().resolve(appId.toStdString())) {
                if (!resolved->name.empty()) {
                    appName = QString::fromStdString(resolved->name);
                }
            }
        }
        if (appName.isEmpty()) {
            appName = QStringLiteral("Application");
        }

        QVariantMap b;
        b[QStringLiteral("windowId")] = winIdStr;
        b[QStringLiteral("appId")] = appId;
        b[QStringLiteral("appName")] = appName;
        b[QStringLiteral("title")] = wm.value(QStringLiteral("title")).toString();
        b[QStringLiteral("iconName")] = wm.value(QStringLiteral("iconName")).toString();
        nextBlockers.append(b);
    }

    const bool blockersChanged = (nextBlockers != m_shutdownBlockers);
    m_shutdownBlockers = std::move(nextBlockers);

    tinexus::common::shutdown_state::write_open_window_count(
        std::filesystem::path(tinexus::common::RuntimePaths::get_runtime_dir()).parent_path(),
        static_cast<int>(m_shutdownBlockers.size()));

    if (m_shutdownBlockers.isEmpty()) {
        enterExecutingPowerPhase();
        return;
    }

    // Never force automatically: after the 3.5s grace period, show the blocking apps modal.
    constexpr qint64 kGraceTimeoutMs = 3500;
    if (m_shutdownPhase == QLatin1String("closing") && elapsedMs >= kGraceTimeoutMs) {
        m_shutdownPhase = QStringLiteral("blocked");
        m_shutdownPollTimer.setInterval(450);
        tinexus::log::info("[Shell] Graceful '{}' blocked by {} open window(s)",
                           m_shutdownAction.toStdString(), m_shutdownBlockers.size());
        emit shutdownStateChanged();
        emit flyoutStateChanged();
        return;
    }

    if (blockersChanged) {
        emit shutdownStateChanged();
    }
}

void ShellBridge::enterExecutingPowerPhase() {
    m_shutdownPollTimer.stop();
    const quint64 epoch = ++m_shutdownEpoch;
    const QString action = m_shutdownAction.isEmpty() ? QStringLiteral("shutdown") : m_shutdownAction;
    m_shutdownBlockers.clear();
    m_shutdownCloseSentIds.clear();
    m_shutdownPhase = QStringLiteral("executing");
    emit shutdownStateChanged();
    emit flyoutStateChanged();

    // Give the fullscreen executing curtain ~350 ms to render on screen before ending the session.
    QTimer::singleShot(350, this, [this, epoch, action]() {
        if (m_shutdownEpoch != epoch || m_shutdownPhase != QLatin1String("executing")) {
            return;
        }
        executePowerActionNow(action);
    });
}

void ShellBridge::executePowerActionNow(const QString& action) {
    if (qEnvironmentVariable("TINEXUS_POWER_ACTION_DRY_RUN") == QLatin1String("1")) {
        tinexus::log::info("[Shell][DRY-RUN] Would execute power action: {}", action.toStdString());
        const QString logPath = qEnvironmentVariable("TINEXUS_POWER_DRY_RUN_LOG");
        if (!logPath.isEmpty()) {
            QFile lf(logPath);
            if (lf.open(QIODevice::Append | QIODevice::Text)) {
                lf.write(action.toUtf8());
                lf.write("\n");
                lf.flush();
            }
        }
        return;
    }

    if (action == QLatin1String("logout")) {
        tinexus::log::info("[Shell] Executing session Log Out");
        const QString sessionBin = QStandardPaths::findExecutable(QStringLiteral("tinexus-session"));
        QProcess::startDetached(sessionBin.isEmpty() ? QStringLiteral("tinexus-session") : sessionBin,
                                {QStringLiteral("logout")});
        return;
    }

    const bool isReboot = (action == QLatin1String("reboot"));
    const QString dbusMethod = isReboot ? QStringLiteral("Reboot") : QStringLiteral("PowerOff");
    const QString sysArg = isReboot ? QStringLiteral("reboot") : QStringLiteral("poweroff");
    tinexus::log::info("[Shell] Executing system {}", dbusMethod.toStdString());

    tinexus::common::shutdown_state::write_ui_power_action_marker(
        std::filesystem::path(tinexus::common::RuntimePaths::get_runtime_dir()).parent_path(),
        action.toStdString());

    bool dbusSuccess = false;
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage reply = login1.call(dbusMethod, false);
        if (reply.type() != QDBusMessage::ErrorMessage) {
            dbusSuccess = true;
        } else {
            tinexus::log::warn("[Shell] logind {} D-Bus call returned error: {}",
                               dbusMethod.toStdString(), reply.errorMessage().toStdString());
        }
    }
    if (!dbusSuccess) {
        tinexus::log::info("[Shell] Falling back to systemctl {}", sysArg.toStdString());
        bool ok = QProcess::startDetached(QStringLiteral("sudo"), {QStringLiteral("/bin/systemctl"), sysArg});
        if (!ok) {
            QProcess::startDetached(QStringLiteral("systemctl"), {sysArg});
        }
    }
}

void ShellBridge::focusBlockerWindow(const QString& windowIdStr) {
    bool ok = false;
    const quint64 winId = windowIdStr.toULongLong(&ok);
    if (!ok || winId == 0) return;
    tinexus::log::info("[Shell] Switching to blocking window {} and cancelling '{}'",
                       winId, m_shutdownAction.toStdString());
    cancelPowerAction();
    tinexus::ipcd::protocol::CloseWindowPayload pld{};
    pld.window_id = static_cast<uint64_t>(winId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUS_WINDOW_REQUEST),
                 &pld, sizeof(pld));
}

void ShellBridge::cancelPowerAction() {
    if (m_shutdownPhase == QLatin1String("idle") && !powerConfirmationOpen() && !m_powerMenuOpen) {
        return;
    }
    tinexus::log::info("[Shell] Cancelled power action '{}'", m_shutdownAction.toStdString());
    ++m_shutdownEpoch;
    m_shutdownPollTimer.stop();
    tinexus::common::shutdown_state::clear_ui_power_action_marker(
        std::filesystem::path(tinexus::common::RuntimePaths::get_runtime_dir()).parent_path());
    tinexus::common::shutdown_state::clear_open_window_count(
        std::filesystem::path(tinexus::common::RuntimePaths::get_runtime_dir()).parent_path());
    m_shutdownPhase = QStringLiteral("idle");
    m_shutdownAction.clear();
    m_shutdownBlockers.clear();
    m_shutdownCloseSentIds.clear();
    m_shutdownGotSnapshot = false;
    m_rebootConfirmationOpen = false;
    m_shutdownConfirmationOpen = false;
    m_pendingPowerAction.clear();
    m_powerMenuOpen = false;
    emit shutdownStateChanged();
    emit flyoutStateChanged();
}

void ShellBridge::forcePowerAction() {
    if (m_shutdownPhase == QLatin1String("idle") || m_shutdownPhase == QLatin1String("executing")) {
        return;
    }
    tinexus::log::info("[Shell] User chose Force for '{}' ({} blocker(s))",
                       m_shutdownAction.toStdString(), m_shutdownBlockers.size());
    enterExecutingPowerPhase();
}

void ShellBridge::closeAptUpdate() {
    m_aptUpdateCancelled = true;
    if (m_aptProcess) {
        QObject::disconnect(m_aptProcess, nullptr, this, nullptr);
        if (m_aptProcess->state() != QProcess::NotRunning) {
            m_aptProcess->terminate();
        }
    }
    m_aptUpdateRunning = false;
    m_aptUpdateOpen = false;
    emit aptUpdateChanged();
    emit flyoutStateChanged();
}

void ShellBridge::requestAptUpdate() {
    if (m_aptUpdateRunning) {
        m_aptUpdateOpen = true;
        emit flyoutStateChanged();
        return;
    }

    m_aptUpdateCancelled = false;

    closeAllFlyouts();
    // Keep AptUpdateDialog closed while pkexec/Polkit authentication runs so
    // LayerTop AptUpdateDialog never overlaps behind or steals focus from PolkitAuthDialog.
    m_aptUpdateOpen = false;
    m_aptUpdateRunning = true;
    m_aptUpdateSuccess = false;
    m_aptUpdateOnline = (m_wifiConnected || m_ethernetConnected || m_networkConnected);
    m_aptUpdateStatus = QStringLiteral("Checking internet connection...");
    m_aptUpdateLog.clear();
    emit aptUpdateChanged();
    emit flyoutStateChanged();

    QPointer<ShellBridge> self(this);
    std::thread([self]() {
        const bool online = tinexus::net::has_internet_connectivity(nullptr, nullptr);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, online]() {
            if (!self) return;
            const bool anyOnline = online || self->m_wifiConnected || self->m_ethernetConnected;
            self->m_aptUpdateOnline = anyOnline;

            if (!anyOnline) {
                self->m_aptUpdateOpen = true;
                self->m_aptUpdateRunning = false;
                self->m_aptUpdateSuccess = false;
                self->m_aptUpdateStatus = QStringLiteral("Internet is offline — connect to Wi-Fi or Ethernet first");
                self->m_aptUpdateLog = QStringLiteral("Offline: No active Wi-Fi, Ethernet, or USB tethering connection detected.");
                emit self->aptUpdateChanged();
                emit self->flyoutStateChanged();

                // Also emit desktop notification toast so offline state is impossible to miss
                self->m_toastTitle = QStringLiteral("APT Update Unavailable");
                self->m_toastMessage = self->m_aptUpdateStatus;
                self->m_toastIcon = QStringLiteral("network-wireless-offline-symbolic");
                emit self->toastContentChanged();
                self->setToastVisible(true);
                self->m_toastTimer.start(5000);
                return;
            }

            self->m_aptUpdateStatus = QStringLiteral("Authenticating to check for updates...");
            self->m_aptUpdateLog = QStringLiteral("$ pkexec /usr/bin/tinexus-apt-refresh\n");
            emit self->aptUpdateChanged();

            if (self->m_aptProcess) {
                self->m_aptProcess->deleteLater();
                self->m_aptProcess = nullptr;
            }

            self->m_aptProcess = new QProcess(self);
            self->m_aptProcess->setProcessChannelMode(QProcess::MergedChannels);

            QObject::connect(self->m_aptProcess, &QProcess::readyReadStandardOutput, self, [self]() {
                if (!self || !self->m_aptProcess) return;
                const QString chunk = QString::fromUtf8(self->m_aptProcess->readAllStandardOutput());
                if (chunk.isEmpty()) return;
                if (!self->m_aptUpdateOpen) {
                    // Authentication succeeded and apt-get is producing output — reveal AptUpdateDialog now.
                    self->m_aptUpdateOpen = true;
                    emit self->flyoutStateChanged();
                }
                self->m_aptUpdateLog.append(chunk);
                if (self->m_aptUpdateLog.size() > 24000) {
                    self->m_aptUpdateLog = self->m_aptUpdateLog.right(20000);
                }
                const QStringList lines = chunk.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                if (!lines.isEmpty()) {
                    self->m_aptUpdateStatus = lines.last().trimmed();
                }
                emit self->aptUpdateChanged();
            });

            QObject::connect(self->m_aptProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                             self, [self](int exitCode, QProcess::ExitStatus exitStatus) {
                if (!self || self->m_aptUpdateCancelled) return;
                self->m_aptUpdateRunning = false;
                self->m_aptUpdateSuccess = (exitStatus == QProcess::NormalExit && exitCode == 0);
                if (self->m_aptUpdateSuccess) {
                    self->m_aptUpdateStatus = QStringLiteral("APT package index updated successfully");
                } else if (exitCode == 126 || exitCode == 127) {
                    self->m_aptUpdateStatus = QStringLiteral("Authentication cancelled or pkexec unavailable (exit %1)").arg(exitCode);
                } else {
                    self->m_aptUpdateStatus = QStringLiteral("apt-get update failed (exit %1)").arg(exitCode);
                }
                if (!self->m_aptUpdateOpen && exitCode != 126) {
                    self->m_aptUpdateOpen = true;
                    emit self->flyoutStateChanged();
                }
                emit self->aptUpdateChanged();

                self->m_toastTitle = self->m_aptUpdateSuccess
                    ? QStringLiteral("APT Update Complete")
                    : QStringLiteral("APT Update Failed");
                self->m_toastMessage = self->m_aptUpdateStatus;
                self->m_toastIcon = self->m_aptUpdateSuccess
                    ? QStringLiteral("system-software-update-symbolic")
                    : QStringLiteral("dialog-warning-symbolic");
                emit self->toastContentChanged();
                self->setToastVisible(true);
                self->m_toastTimer.start(5000);
            });

            QObject::connect(self->m_aptProcess, &QProcess::errorOccurred, self, [self](QProcess::ProcessError) {
                if (!self || self->m_aptUpdateCancelled) return;
                self->m_aptUpdateRunning = false;
                self->m_aptUpdateSuccess = false;
                self->m_aptUpdateStatus = QStringLiteral("Failed to launch update check helper");
                emit self->aptUpdateChanged();
            });

            if (!fs::exists("/usr/bin/pkexec") || !fs::exists("/usr/bin/tinexus-apt-refresh")) {
                self->m_aptUpdateRunning = false;
                self->m_aptUpdateSuccess = false;
                self->m_aptUpdateOpen = true;
                self->m_aptUpdateStatus = !fs::exists("/usr/bin/pkexec")
                    ? QStringLiteral("Update check unavailable: /usr/bin/pkexec is missing")
                    : QStringLiteral("Update check unavailable: /usr/bin/tinexus-apt-refresh is missing");
                self->m_aptUpdateLog = self->m_aptUpdateStatus + QLatin1Char('\n');
                emit self->aptUpdateChanged();
                emit self->flyoutStateChanged();

                self->m_toastTitle = QStringLiteral("APT Update Failed");
                self->m_toastMessage = self->m_aptUpdateStatus;
                self->m_toastIcon = QStringLiteral("dialog-warning-symbolic");
                emit self->toastContentChanged();
                self->setToastVisible(true);
                self->m_toastTimer.start(5000);
                return;
            }
            self->m_aptProcess->start(QStringLiteral("/usr/bin/pkexec"),
                                      {QStringLiteral("/usr/bin/tinexus-apt-refresh")});
        }, Qt::QueuedConnection);
    }).detach();
}

void ShellBridge::requestBlur(bool enable, int radius) {
    if (m_blurEnabled == enable && m_blurRadius == radius) {
        return;
    }
    m_blurEnabled = enable;
    m_blurRadius = radius;
    tinexus::log::debug("[Shell] Surface requested compositor backdrop blur: enable={}, radius={}", enable, radius);
    syncBlurRegion(m_lastBlurRegion);
}

bool ShellBridge::jellyFrameTraceEnabled() const {
    return qEnvironmentVariableIntValue("TINEXUS_JELLY_FRAME_TRACE") == 1;
}

void ShellBridge::setNotchExpanded(bool exp) {
    if (exp) {
        closeAllFlyouts();
        syncMediaState();
    }
    if (m_notchExpanded != exp) {
        m_notchExpanded = exp;
        emit notchExpandedChanged();
    }
}

void ShellBridge::syncActiveNotifications() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("GetActiveNotifications")
    );
    auto pending = QDBusConnection::sessionBus().asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            return;
        }
        const QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
        QVariantList loaded;
        arg.beginArray();
        while (!arg.atEnd()) {
            arg.beginStructure();
            quint32 id = 0;
            QString appName, appIcon, summary, body;
            qint32 expireTimeout = 0;
            arg >> id >> appName >> appIcon >> summary >> body >> expireTimeout;
            arg.endStructure();

            QVariantMap item;
            item[QStringLiteral("id")] = id;
            item[QStringLiteral("title")] = summary.isEmpty() ? (appName.isEmpty() ? QStringLiteral("Notification") : appName) : summary;
            item[QStringLiteral("message")] = body;
            item[QStringLiteral("time")] = QStringLiteral("Active");
            item[QStringLiteral("appId")] = appName;
            item[QStringLiteral("icon")] = appIcon.isEmpty() ? QStringLiteral("dialog-information-symbolic") : appIcon;
            loaded.prepend(item);
        }
        arg.endArray();
        if (m_notifications != loaded) {
            m_notifications = loaded;
            emit notificationsChanged();
        }
    });
}

void ShellBridge::dismissNotification(int index) {
    if (index >= 0 && index < m_notifications.size()) {
        const QVariantMap item = m_notifications.at(index).toMap();
        const uint id = item.value(QStringLiteral("id")).toUInt();
        m_notifications.removeAt(index);
        emit notificationsChanged();

        if (id > 0) {
            QDBusMessage msg = QDBusMessage::createMethodCall(
                QStringLiteral("org.freedesktop.Notifications"),
                QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"),
                QStringLiteral("CloseNotification")
            );
            msg << id;
            QDBusConnection::sessionBus().asyncCall(msg);
        }
    }
}

void ShellBridge::onNotificationClosed(uint id, uint /*reason*/) {
    if (id == 0) return;
    for (int i = 0; i < m_notifications.size(); ++i) {
        if (m_notifications.at(i).toMap().value(QStringLiteral("id")).toUInt() == id) {
            m_notifications.removeAt(i);
            emit notificationsChanged();
            break;
        }
    }
}

void ShellBridge::setToastVisible(bool visible) {
    if (m_toastVisible != visible) {
        m_toastVisible = visible;
        if (!visible) {
            m_toastTimer.stop();
        }
        emit toastVisibleChanged();
    }
}

void ShellBridge::dismissToast() {
    setToastVisible(false);
}

ShellDBusAdaptor::ShellDBusAdaptor(ShellBridge* bridge)
    : QDBusAbstractAdaptor(bridge), m_bridge(bridge) {}

bool ShellDBusAdaptor::ShowScreenshotPreview(const QString& filePath,
                                             int x,
                                             int y,
                                             int w,
                                             int h,
                                             bool isArea,
                                             bool copied) {
    return m_bridge && m_bridge->showScreenshotPreview(filePath, x, y, w, h, isArea, copied);
}

bool ShellBridge::showScreenshotPreview(const QString& filePath,
                                        int x,
                                        int y,
                                        int w,
                                        int h,
                                        bool isArea,
                                        bool copied) {
    QString canonical;
    if (!isValidScreenshotPngPath(filePath, &canonical)) {
        tinexus::log::warn("[Shell] Rejected invalid screenshot preview path: '{}'", filePath.toStdString());
        return false;
    }

    const int screenW = (m_shellWindow && m_shellWindow->width() > 0)
        ? m_shellWindow->width()
        : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size().width() : 1920);
    const int screenH = (m_shellWindow && m_shellWindow->height() > 0)
        ? m_shellWindow->height()
        : (QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size().height() : 1080);

    int capX = 0;
    int capY = 0;
    int capW = std::max(1, screenW);
    int capH = std::max(1, screenH);
    bool area = false;
    if (isArea && w > 0 && h > 0) {
        capX = std::clamp(x, 0, std::max(0, screenW - 1));
        capY = std::clamp(y, 0, std::max(0, screenH - 1));
        capW = std::clamp(w, 1, std::max(1, screenW - capX));
        capH = std::clamp(h, 1, std::max(1, screenH - capY));
        area = true;
    }

    ++m_screenshotPreviewSeq;
    m_screenshotPreviewPath = canonical;
    m_screenshotPreviewUrl = QUrl::fromLocalFile(canonical).toString() +
                             QStringLiteral("?rev=%1").arg(m_screenshotPreviewSeq);
    m_screenshotCaptureX = capX;
    m_screenshotCaptureY = capY;
    m_screenshotCaptureW = capW;
    m_screenshotCaptureH = capH;
    m_screenshotIsArea = area;
    m_screenshotCopied = copied;
    m_screenshotHovered = false;
    m_screenshotPreviewVisible = true;
    emit screenshotPreviewChanged();

    // Hide any overlapping text toast so screenshot feedback stays clean.
    if (m_toastVisible) {
        dismissToast();
    }

    m_screenshotTimer.start(kScreenshotPreviewTimeoutMs);
    tinexus::log::info("[Shell] Showing screenshot preview seq={} area={} rect=({},{} {}x{}) copied={}",
                       m_screenshotPreviewSeq, area ? 1 : 0, capX, capY, capW, capH, copied ? 1 : 0);
    return true;
}

void ShellBridge::dismissScreenshotPreview() {
    m_screenshotTimer.stop();
    m_screenshotHovered = false;
    if (m_screenshotPreviewVisible) {
        m_screenshotPreviewVisible = false;
        emit screenshotPreviewChanged();
    }
}

void ShellBridge::setScreenshotPreviewHovered(bool hovered) {
    if (m_screenshotHovered == hovered) return;
    m_screenshotHovered = hovered;
    if (!m_screenshotPreviewVisible) return;
    if (hovered) {
        m_screenshotTimer.stop();
    } else if (!m_screenshotDragActive) {
        m_screenshotTimer.start(2500);
    }
}

void ShellBridge::openScreenshot() {
    QString canonical;
    if (!isValidScreenshotPngPath(m_screenshotPreviewPath, &canonical)) {
        dismissScreenshotPreview();
        return;
    }
    QProcess::startDetached(QStringLiteral("xdg-open"), {canonical});
    dismissScreenshotPreview();
}

void ShellBridge::showScreenshotInFiles() {
    QString canonical;
    if (!isValidScreenshotPngPath(m_screenshotPreviewPath, &canonical)) {
        dismissScreenshotPreview();
        return;
    }
    const QString parentDir = QFileInfo(canonical).absolutePath();
    if (QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-files"))) {
        QProcess::startDetached(QStringLiteral("/usr/bin/tinexus-files"), {parentDir});
    } else {
        QProcess::startDetached(QStringLiteral("xdg-open"), {parentDir});
    }
    dismissScreenshotPreview();
}

void ShellBridge::copyScreenshot() {
    QString canonical;
    if (!isValidScreenshotPngPath(m_screenshotPreviewPath, &canonical)) {
        dismissScreenshotPreview();
        return;
    }
    const QString wlCopyBin = QFileInfo::exists(QStringLiteral("/usr/bin/wl-copy"))
        ? QStringLiteral("/usr/bin/wl-copy")
        : QStringLiteral("wl-copy");
    auto* proc = new QProcess(this);
    proc->setStandardInputFile(canonical);
    proc->setStandardOutputFile(QProcess::nullDevice());
    proc->setStandardErrorFile(QProcess::nullDevice());
    QPointer<ShellBridge> self(this);
    const int seq = m_screenshotPreviewSeq;
    connect(proc, &QProcess::errorOccurred, this, [self, proc, seq](QProcess::ProcessError) {
        if (!self || self->m_screenshotPreviewSeq != seq) {
            proc->deleteLater();
            return;
        }
        tinexus::log::warn("[Shell] wl-copy failed to launch for screenshot copy");
        proc->deleteLater();
    });
    connect(proc, &QProcess::finished, this, [self, proc, seq](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (!self || self->m_screenshotPreviewSeq != seq) return;
        if (status == QProcess::NormalExit && exitCode == 0) {
            if (!self->m_screenshotCopied) {
                self->m_screenshotCopied = true;
                emit self->screenshotPreviewChanged();
            }
            self->dismissScreenshotPreview();
        }
    });
    proc->start(wlCopyBin, {QStringLiteral("--type"), QStringLiteral("image/png")});
}

void ShellBridge::startScreenshotDrag() {
    if (m_screenshotDragActive || !m_screenshotPreviewVisible) return;
    QString canonical;
    if (!isValidScreenshotPngPath(m_screenshotPreviewPath, &canonical)) {
        dismissScreenshotPreview();
        return;
    }

    m_screenshotDragActive = true;
    m_screenshotTimer.stop();
    const int seq = m_screenshotPreviewSeq;
    QPointer<ShellBridge> self(this);

    // Defer QDrag::exec() out of QML's MouseArea onPositionChanged handler so a
    // nested event loop cannot destroy the emitting MouseArea while its signal
    // handler is still on the stack.
    QMetaObject::invokeMethod(this, [self, seq, canonical]() {
        if (!self) return;
        if (self->m_screenshotPreviewSeq != seq || !self->m_screenshotPreviewVisible) {
            self->m_screenshotDragActive = false;
            return;
        }
        if (!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
            self->m_screenshotDragActive = false;
            if (!self->m_screenshotHovered) {
                self->m_screenshotTimer.start(2500);
            }
            return;
        }

        constexpr qint64 kMaxDragInlineBytes = 32LL * 1024LL * 1024LL;
        auto mime = std::make_unique<QMimeData>();
        mime->setUrls({QUrl::fromLocalFile(canonical)});

        QImage img;
        QFile f(canonical);
        if (f.size() > 0 && f.size() <= kMaxDragInlineBytes && f.open(QIODevice::ReadOnly)) {
            const QByteArray pngBytes = f.readAll();
            f.close();
            if (!pngBytes.isEmpty()) {
                mime->setData(QStringLiteral("image/png"), pngBytes);
                img.loadFromData(pngBytes, "PNG");
                if (!img.isNull()) {
                    mime->setImageData(img);
                }
            }
        }

        QPointer<QDrag> drag(new QDrag(self.data()));
        drag->setMimeData(mime.release());
        if (!img.isNull()) {
            const QSize targetSize = img.size().scaled(220, 140, Qt::KeepAspectRatio);
            QPixmap dragPm(targetSize);
            dragPm.fill(Qt::transparent);
            QPainter p(&dragPm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            QPainterPath clipPath;
            clipPath.addRoundedRect(QRectF(0, 0, targetSize.width(), targetSize.height()), 12, 12);
            p.setClipPath(clipPath);
            p.drawImage(QRectF(0, 0, targetSize.width(), targetSize.height()), img);
            p.setClipping(false);
            p.setPen(QPen(QColor(255, 255, 255, 90), 1.5));
            p.drawRoundedRect(QRectF(0.75, 0.75, targetSize.width() - 1.5, targetSize.height() - 1.5), 11.5, 11.5);
            p.end();
            drag->setPixmap(dragPm);
            drag->setHotSpot(dragPm.rect().center());
        }

        const Qt::DropAction action = drag->exec(Qt::CopyAction);
        if (drag) drag->deleteLater();
        if (!self) return;

        self->m_screenshotDragActive = false;
        if (self->m_screenshotPreviewSeq != seq) return;
        if (action != Qt::IgnoreAction) {
            self->dismissScreenshotPreview();
        } else if (self->m_screenshotPreviewVisible && !self->m_screenshotHovered) {
            self->m_screenshotTimer.start(2500);
        }
    }, Qt::QueuedConnection);
}

void ShellBridge::deleteScreenshot() {
    QString canonical;
    if (isValidScreenshotPngPath(m_screenshotPreviewPath, &canonical)) {
        if (!QFile::remove(canonical)) {
            tinexus::log::warn("[Shell] Failed to delete screenshot '{}'", canonical.toStdString());
        }
    }
    dismissScreenshotPreview();
}

void ShellBridge::onNotificationAdded(uint id, const QString& appName, const QString& appIcon,
                                     const QString& summary, const QString& body, int expireTimeout) {
    tinexus::log::info("[Shell] Received NotificationAdded: id={}, app='{}', summary='{}'",
                       id, appName.toStdString(), summary.toStdString());

    QVariantMap item;
    item[QStringLiteral("id")] = id;
    item[QStringLiteral("title")] = summary.isEmpty() ? (appName.isEmpty() ? QStringLiteral("Notification") : appName) : summary;
    item[QStringLiteral("message")] = body;
    item[QStringLiteral("time")] = QDateTime::currentDateTime().toString(QStringLiteral("h:mm AP"));
    item[QStringLiteral("appId")] = appName;
    item[QStringLiteral("icon")] = appIcon.isEmpty() ? QStringLiteral("dialog-information-symbolic") : appIcon;

    // Replace existing notification with same ID if replaces_id was used
    for (int i = 0; i < m_notifications.size(); ++i) {
        if (m_notifications.at(i).toMap().value(QStringLiteral("id")).toUInt() == id) {
            m_notifications.removeAt(i);
            break;
        }
    }

    m_notifications.prepend(item);
    emit notificationsChanged();

    // Show popup toast and chime when the notifications panel is closed
    if (!m_notificationsOpen) {
        m_toastTitle = item[QStringLiteral("title")].toString();
        m_toastMessage = body;
        m_toastIcon = item[QStringLiteral("icon")].toString();
        emit toastContentChanged();

        setToastVisible(true);

        int duration = (expireTimeout > 0) ? expireTimeout : 5000;
        m_toastTimer.start(duration);

        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        if (appName != QLatin1String("Tinexus Power") && (nowMs - m_lastNotifChimeMs) >= 800) {
            m_lastNotifChimeMs = nowMs;
            std::thread([]() {
                if (!tinexus::hardware::AudioUtils::is_muted()) {
                    tinexus::hardware::AudioUtils::play_chime("notification.wav");
                }
            }).detach();
        }
    }
}

void ShellBridge::syncMediaState() {
    auto bus = QDBusConnection::sessionBus();
    QString service;
    if (bus.isConnected() && bus.interface()) {
        const QStringList names = bus.interface()->registeredServiceNames().value();
        for (const QString& n : names) {
            if (n.startsWith(QStringLiteral("org.mpris.MediaPlayer2."))) {
                service = n;
                break;
            }
        }
    }
    m_activeMprisService = service;
    if (service.isEmpty()) {
        const bool ch = m_mediaPlaying || m_mediaTitle != QStringLiteral("No Media Playing");
        m_mediaPlaying = false;
        m_mediaTitle = QStringLiteral("No Media Playing");
        m_mediaArtist = QStringLiteral("No active media player");
        m_mediaProgress = 0.0;
        m_mediaTimeStr = QStringLiteral("--:--");
        if (ch) emit mediaStateChanged();
        return;
    }

    QDBusInterface props(service,
                         QStringLiteral("/org/mpris/MediaPlayer2"),
                         QStringLiteral("org.freedesktop.DBus.Properties"),
                         bus);
    QDBusReply<QDBusVariant> statusRep = props.call(
        QStringLiteral("Get"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("PlaybackStatus"));
    const QString status = statusRep.isValid() ? statusRep.value().variant().toString() : QString();
    const bool playing = (status == QStringLiteral("Playing"));

    QDBusReply<QDBusVariant> metaRep = props.call(
        QStringLiteral("Get"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("Metadata"));
    QVariantMap meta;
    if (metaRep.isValid()) {
        const QVariant v = metaRep.value().variant();
        if (v.canConvert<QDBusArgument>()) {
            v.value<QDBusArgument>() >> meta;
        } else {
            meta = v.toMap();
        }
    }
    QString title = meta.value(QStringLiteral("xesam:title")).toString();
    if (title.isEmpty()) title = service.section(QLatin1Char('.'), 3);
    const QStringList artists = meta.value(QStringLiteral("xesam:artist")).toStringList();
    QString artist = artists.isEmpty() ? meta.value(QStringLiteral("xesam:artist")).toString() : artists.join(QStringLiteral(", "));
    if (artist.isEmpty()) artist = QStringLiteral("Media Player");

    const qint64 lenUs = meta.value(QStringLiteral("mpris:length")).toLongLong();
    QDBusReply<QDBusVariant> posRep = props.call(
        QStringLiteral("Get"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("Position"));
    const qint64 posUs = posRep.isValid() ? posRep.value().variant().toLongLong() : 0;
    auto fmtTime = [](qint64 sec) -> QString {
        if (sec < 0) sec = 0;
        return QStringLiteral("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QLatin1Char('0'));
    };
    const qreal prog = (lenUs > 0) ? std::clamp<qreal>(static_cast<qreal>(posUs) / static_cast<qreal>(lenUs), 0.0, 1.0) : 0.0;
    const QString timeStr = (lenUs > 0)
        ? (fmtTime(posUs / 1000000) + QStringLiteral(" / ") + fmtTime(lenUs / 1000000))
        : (playing ? QStringLiteral("Playing") : QStringLiteral("Paused"));

    m_mediaPlaying = playing;
    m_mediaTitle = title;
    m_mediaArtist = artist;
    m_mediaProgress = prog;
    m_mediaTimeStr = timeStr;
    emit mediaStateChanged();
}

void ShellBridge::toggleMediaPlayback() {
    syncMediaState();
    if (m_activeMprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_activeMprisService,
        QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("PlayPause"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(150, this, &ShellBridge::syncMediaState);
}

void ShellBridge::nextMediaTrack() {
    syncMediaState();
    if (m_activeMprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_activeMprisService,
        QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("Next"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(200, this, &ShellBridge::syncMediaState);
}

void ShellBridge::prevMediaTrack() {
    syncMediaState();
    if (m_activeMprisService.isEmpty()) return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        m_activeMprisService,
        QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.mpris.MediaPlayer2.Player"),
        QStringLiteral("Previous"));
    QDBusConnection::sessionBus().asyncCall(msg);
    QTimer::singleShot(200, this, &ShellBridge::syncMediaState);
}

void ShellBridge::setupIpcdClient() {
    if (m_ipcSocket) return;
    m_ipcSocket = new QLocalSocket(this);
    m_ipcSocket->setReadBufferSize(32768);
    connect(m_ipcSocket, &QLocalSocket::connected, this, &ShellBridge::onIpcdConnected);
    connect(m_ipcSocket, &QLocalSocket::readyRead, this, &ShellBridge::onIpcdReadyRead);

    auto scheduleReconnect = [this]() {
        if (!m_ipcReconnectTimer.isActive()) {
            m_ipcReconnectTimer.start(m_ipcBackoffMs);
            m_ipcBackoffMs = std::min(m_ipcBackoffMs * 2, 30000);
        }
    };
    connect(m_ipcSocket, &QLocalSocket::disconnected, this, [this, scheduleReconnect]() {
        {
            std::lock_guard<std::mutex> lk(m_ipcFdMutex);
            m_ipcRawFd = -1;
        }
        m_ipcReadBuf.clear();
        scheduleReconnect();
    });
    connect(m_ipcSocket, &QLocalSocket::errorOccurred, this, [scheduleReconnect](QLocalSocket::LocalSocketError) {
        scheduleReconnect();
    });

    m_ipcBackoffMs = 500;
    m_ipcReconnectTimer.setInterval(m_ipcBackoffMs);
    m_ipcReconnectTimer.setSingleShot(true);
    connect(&m_ipcReconnectTimer, &QTimer::timeout, this, &ShellBridge::tryConnectIpcd);
    tryConnectIpcd();
}

void ShellBridge::tryConnectIpcd() {
    if (!m_ipcSocket) return;
    if (m_ipcSocket->state() == QLocalSocket::ConnectedState ||
        m_ipcSocket->state() == QLocalSocket::ConnectingState) {
        return;
    }
    const QString sockPath = QString::fromStdString(tinexus::common::RuntimePaths::get_ipc_socket_path());
    m_ipcSocket->connectToServer(sockPath);
}

void ShellBridge::onIpcdConnected() {
    m_ipcReconnectTimer.stop();
    m_ipcBackoffMs = 500;
    m_ipcReadBuf.clear();
    {
        std::lock_guard<std::mutex> lk(m_ipcFdMutex);
        m_ipcRawFd = m_ipcSocket ? m_ipcSocket->socketDescriptor() : -1;
    }

    const uint16_t topics[] = {
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_STATE_CHANGED),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SPACES_LIST),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_WINDOWS_STATE),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_STATE_CHANGED),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_THUMB_REVS),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::POWER_DIALOG_REQUEST),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::POWER_ACTION_REQUEST),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUSED_WINDOW_CHANGED),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLIPBOARD_HISTORY_TOGGLE),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_TOGGLE),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_GESTURE_ACTION),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WINDOW_THUMB_SHM_INFO),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_MODE_STATE),
        static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_IDENTIFY_STATE)
    };
    for (uint16_t topic : topics) {
        sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::MessageType::SYS_SUBSCRIBE_TOPIC),
                     &topic, sizeof(topic));
    }
    sendPreviewShmInfo();
    requestWorkspaceSnapshot();
    if (!m_lastShellBlurRects.isEmpty() || m_lastShellBlurVisible) {
        syncSurfaceBlurRects("tinexus-shell", m_lastShellBlurVisible, m_lastShellBlurRects);
    }
    if (m_lastAltTabBlurVisible && !m_lastAltTabBlurRects.isEmpty()) {
        syncSurfaceBlurRects("tinexus-alttab", true, m_lastAltTabBlurRects);
    }
    tinexus::log::info("[Shell] Connected to ipcd socket for Spaces and Alt+Tab HUD telemetry");
}

void ShellBridge::onIpcdReadyRead() {
    if (!m_ipcSocket) return;
    m_ipcReadBuf.append(m_ipcSocket->readAll());

    constexpr qsizetype kHdrSize = static_cast<qsizetype>(sizeof(tinexus::ipcd::protocol::Header));
    while (m_ipcReadBuf.size() >= kHdrSize) {
        tinexus::ipcd::protocol::Header hdr{};
        std::memcpy(&hdr, m_ipcReadBuf.constData(), sizeof(hdr));
        if (hdr.magic != tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC ||
            hdr.version != tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1 ||
            hdr.payload_len > 65536) {
            m_ipcReadBuf.remove(0, 1);
            continue;
        }
        const qsizetype frameSize = kHdrSize + static_cast<qsizetype>(hdr.payload_len);
        if (m_ipcReadBuf.size() < frameSize) break;

        if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_STATE_CHANGED) &&
            hdr.payload_len >= sizeof(tinexus::ipcd::protocol::WorkspaceStatePayload)) {
            tinexus::ipcd::protocol::WorkspaceStatePayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            char safeLabel[65]{};
            std::memcpy(safeLabel, pld.label, sizeof(pld.label));
            const QString label = (safeLabel[0] != '\0')
                ? QString::fromUtf8(safeLabel)
                : (pld.is_fullscreen ? QStringLiteral("Fullscreen") : QStringLiteral("Desktop %1").arg(pld.active_id));

            const bool fs = (pld.is_fullscreen != 0);
            const int deskCnt = std::clamp(static_cast<int>(pld.desktop_count > 0 ? pld.desktop_count : 4), 1, 9);
            if (m_activeWorkspaceId != static_cast<int>(pld.active_id) ||
                m_activeWorkspaceSlot != static_cast<int>(pld.active_slot) ||
                m_activeSpacesCount != static_cast<int>(pld.active_spaces) ||
                m_desktopCount != deskCnt ||
                m_activeSpaceFullscreen != fs ||
                m_activeSpaceLabel != label) {
                m_activeWorkspaceId = static_cast<int>(pld.active_id);
                m_activeWorkspaceSlot = static_cast<int>(pld.active_slot);
                m_activeSpacesCount = static_cast<int>(pld.active_spaces);
                m_desktopCount = deskCnt;
                m_activeSpaceFullscreen = fs;
                m_activeSpaceLabel = label;
                if (!fs && m_fullscreenBarPeeking) {
                    m_fullscreenBarPeeking = false;
                    emit fullscreenBarPeekingChanged();
                }
                emit workspaceStateChanged();
                rebuildWorkspaceCards();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SPACES_LIST) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::WorkspaceSpacesPayload)) {
            tinexus::ipcd::protocol::WorkspaceSpacesPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            if (pld.active_id > 0) {
                m_activeWorkspaceId = static_cast<int>(pld.active_id);
            }
            if (pld.desktop_count > 0) {
                m_desktopCount = std::clamp(static_cast<int>(pld.desktop_count), 1, 9);
            }
            QVariantList nextSpaces;
            const uint32_t cnt = std::min<uint32_t>(pld.total_count, tinexus::ipcd::protocol::kMaxSpaceListEntries);
            for (uint32_t i = 0; i < cnt; ++i) {
                const auto& ent = pld.entries[i];
                if (ent.space_id == 0) continue;
                char safeLabel[49]{};
                std::memcpy(safeLabel, ent.label, sizeof(ent.label));
                QVariantMap sp;
                sp[QStringLiteral("spaceId")] = static_cast<int>(ent.space_id);
                sp[QStringLiteral("restoreWsId")] = static_cast<int>(ent.restore_workspace_id);
                sp[QStringLiteral("ownerWinId")] = QString::number(static_cast<qulonglong>(ent.owner_window_id));
                sp[QStringLiteral("isFullscreen")] = (ent.kind != 0);
                sp[QStringLiteral("label")] = QString::fromUtf8(safeLabel).trimmed();
                nextSpaces.append(sp);
            }
            if (m_orderedSpaces != nextSpaces) {
                m_orderedSpaces = std::move(nextSpaces);
                emit workspaceStateChanged();
                rebuildWorkspaceCards();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_WINDOWS_STATE) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::WorkspaceWindowsPayload)) {
            tinexus::ipcd::protocol::WorkspaceWindowsPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            m_wsOutputW = pld.output_width > 0 ? pld.output_width : 1920;
            m_wsOutputH = pld.output_height > 0 ? pld.output_height : 1080;
            if (pld.active_workspace_id > 0) {
                m_activeWorkspaceId = static_cast<int>(pld.active_workspace_id);
            }
            m_workspaceWindowsRaw.clear();
            QVariantMap nextThumbRevs = m_thumbRevs;
            const int cnt = std::min<int>(pld.count, 24);
            for (int i = 0; i < cnt; ++i) {
                const auto& ent = pld.entries[i];
                char safeApp[49]{};
                char safeTitle[65]{};
                std::memcpy(safeApp, ent.app_id, sizeof(ent.app_id));
                std::memcpy(safeTitle, ent.title, sizeof(ent.title));
                const QString appId = QString::fromUtf8(safeApp).trimmed();
                const QString title = QString::fromUtf8(safeTitle).trimmed();
                QString iconName = appId;
                if (auto resolved = tinexus::common::DesktopEntryResolver::instance().resolve(appId.toStdString())) {
                    if (!resolved->icon.empty()) {
                        iconName = QString::fromStdString(resolved->icon);
                    }
                }
                if (iconName == appId) {
                    const QString lowApp = appId.toLower();
                    if (lowApp.contains(QStringLiteral("settings"))) {
                        iconName = QStringLiteral("tinexus-settings");
                    } else if (lowApp.contains(QStringLiteral("files"))) {
                        iconName = QStringLiteral("tinexus-files");
                    } else if (lowApp.contains(QStringLiteral("monitor"))) {
                        iconName = QStringLiteral("tinexus-monitor");
                    } else if (lowApp.contains(QStringLiteral("calc"))) {
                        iconName = QStringLiteral("tinexus-calc");
                    } else if (lowApp.contains(QStringLiteral("edit"))) {
                        iconName = QStringLiteral("tinexus-edit");
                    } else if (lowApp.contains(QStringLiteral("photos"))) {
                        iconName = QStringLiteral("tinexus-photos");
                    } else if (lowApp.contains(QStringLiteral("about"))) {
                        iconName = QStringLiteral("tinexus-about");
                    }
                }
                const QString winIdStr = QString::number(static_cast<qulonglong>(ent.window_id));
                if (ent.thumb_rev > 0 && ent.window_id != 0) {
                    nextThumbRevs[winIdStr] = static_cast<uint>(ent.thumb_rev);
                }
                QVariantMap wm;
                wm[QStringLiteral("windowId")] = winIdStr;
                wm[QStringLiteral("workspaceId")] = static_cast<int>(ent.workspace_id);
                wm[QStringLiteral("x")] = ent.x;
                wm[QStringLiteral("y")] = ent.y;
                wm[QStringLiteral("width")] = ent.width;
                wm[QStringLiteral("height")] = ent.height;
                wm[QStringLiteral("isFocused")] = (ent.is_focused != 0);
                wm[QStringLiteral("isMinimized")] = (ent.is_minimized != 0);
                wm[QStringLiteral("isFullscreen")] = (ent.is_fullscreen != 0);
                wm[QStringLiteral("isMaximized")] = (ent.reserved & tinexus::ipcd::protocol::kWsWinFlagMaximized) != 0;
                wm[QStringLiteral("hasSsd")] = (ent.reserved & tinexus::ipcd::protocol::kWsWinFlagHasSsd) != 0;
                wm[QStringLiteral("appId")] = appId;
                wm[QStringLiteral("iconName")] = iconName.isEmpty() ? QStringLiteral("application-x-executable") : iconName;
                wm[QStringLiteral("title")] = title.isEmpty() ? appId : title;
                m_workspaceWindowsRaw.append(wm);
            }
            if (m_thumbRevs != nextThumbRevs) {
                m_thumbRevs = std::move(nextThumbRevs);
                emit thumbRevsChanged();
            }
            rebuildWorkspaceCards();
            if (m_shutdownPhase == QLatin1String("closing") || m_shutdownPhase == QLatin1String("blocked")) {
                m_shutdownGotSnapshot = true;
                updateShutdownBlockersAndCheck();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_STATE_CHANGED) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::AltTabStatePayload)) {
            tinexus::ipcd::protocol::AltTabStatePayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            const bool nextVisible = (pld.visible != 0 && pld.count > 0);
            const int nextIndex = static_cast<int>(pld.active_index);
            QVariantList nextEntries;
            QVariantMap nextThumbRevs = m_thumbRevs;
            auto resolveAltTabIconUrl = [](const QString& appId) -> QString {
                QStringList candidates;
                if (!appId.isEmpty()) {
                    if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(appId.toStdString())) {
                        if (!entry->icon.empty()) {
                            candidates << QString::fromStdString(entry->icon);
                        }
                    }
                    const QString low = appId.toLower();
                    if (low.contains(QStringLiteral("terminal")) || low.contains(QStringLiteral("foot"))) {
                        candidates << QStringLiteral("utilities-terminal");
                    } else if (low.contains(QStringLiteral("files"))) {
                        candidates << QStringLiteral("tinexus-files") << QStringLiteral("system-file-manager");
                    } else if (low.contains(QStringLiteral("settings"))) {
                        candidates << QStringLiteral("tinexus-settings") << QStringLiteral("preferences-system");
                    } else if (low.contains(QStringLiteral("monitor"))) {
                        candidates << QStringLiteral("tinexus-monitor") << QStringLiteral("utilities-system-monitor");
                    } else if (low.contains(QStringLiteral("calc"))) {
                        candidates << QStringLiteral("tinexus-calc") << QStringLiteral("accessories-calculator");
                    } else if (low.contains(QStringLiteral("edit"))) {
                        candidates << QStringLiteral("tinexus-edit") << QStringLiteral("accessories-text-editor");
                    } else if (low.contains(QStringLiteral("photos"))) {
                        candidates << QStringLiteral("tinexus-photos") << QStringLiteral("image-x-generic");
                    } else if (low.contains(QStringLiteral("firefox"))) {
                        candidates << QStringLiteral("firefox");
                    } else if (low.contains(QStringLiteral("store")) || low.contains(QStringLiteral("pkg")) ||
                               low.contains(QStringLiteral("installer"))) {
                        candidates << QStringLiteral("system-software-install");
                    } else if (low.contains(QStringLiteral("about"))) {
                        candidates << QStringLiteral("tinexus-about") << QStringLiteral("tinexus-logo");
                    }
                    candidates << appId << low;
                }
                for (const QString& cand : candidates) {
                    if (!cand.isEmpty() && tinexus::common::ui::AppIconProvider::canResolveIcon(cand)) {
                        return QStringLiteral("image://tinexus/") + cand;
                    }
                }
                return {};
            };

            auto resolveAltTabAppName = [](const QString& appId) -> QString {
                const QString trimmed = appId.trimmed();
                if (!trimmed.isEmpty()) {
                    if (auto info = tinexus::common::DesktopEntryResolver::instance().resolve(trimmed.toStdString())) {
                        const QString desktopName = QString::fromStdString(info->name).trimmed();
                        if (!desktopName.isEmpty()) {
                            return desktopName;
                        }
                    }
                    // Sensible human-readable fallback from raw app_id (e.g. "my-cool-app.desktop" -> "My Cool App")
                    QString clean = trimmed;
                    if (clean.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
                        clean.chop(8);
                    }
                    clean.replace(QLatin1Char('-'), QLatin1Char(' '));
                    clean.replace(QLatin1Char('_'), QLatin1Char(' '));
                    QStringList parts = clean.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                    for (QString& part : parts) {
                        if (!part.isEmpty()) {
                            part[0] = part[0].toUpper();
                        }
                    }
                    if (!parts.isEmpty()) {
                        return parts.join(QLatin1Char(' '));
                    }
                }
                return QStringLiteral("Window");
            };

            const int cnt = std::min<int>(pld.count, static_cast<int>(tinexus::ipcd::protocol::kMaxAltTabEntries));
            const int nextTotalCount = static_cast<int>(std::max<int>(cnt, pld.total_count));
            for (int i = 0; i < cnt; ++i) {
                char safeApp[49]{};
                char safeTitle[65]{};
                std::memcpy(safeApp, pld.entries[i].app_id, sizeof(pld.entries[i].app_id));
                std::memcpy(safeTitle, pld.entries[i].title, sizeof(pld.entries[i].title));
                const QString appId = QString::fromUtf8(safeApp);
                const QString appName = resolveAltTabAppName(appId);
                const QString winIdStr = QString::number(static_cast<qulonglong>(pld.entries[i].window_id));
                if (pld.entries[i].thumb_rev > 0 && pld.entries[i].window_id != 0) {
                    nextThumbRevs[winIdStr] = static_cast<uint>(pld.entries[i].thumb_rev);
                }
                QVariantMap row;
                row[QStringLiteral("windowId")] = winIdStr;
                row[QStringLiteral("appId")] = appId;
                row[QStringLiteral("appName")] = appName;
                row[QStringLiteral("title")] = QString::fromUtf8(safeTitle);
                row[QStringLiteral("iconUrl")] = resolveAltTabIconUrl(appId);
                bool winMinimized = false;
                for (const QVariant& wv : m_workspaceWindowsRaw) {
                    const QVariantMap wm = wv.toMap();
                    if (wm.value(QStringLiteral("windowId")).toString() == winIdStr) {
                        winMinimized = wm.value(QStringLiteral("isMinimized")).toBool();
                        break;
                    }
                }
                row[QStringLiteral("isMinimized")] = winMinimized;
                nextEntries.append(row);
            }
            if (m_thumbRevs != nextThumbRevs) {
                m_thumbRevs = std::move(nextThumbRevs);
                emit thumbRevsChanged();
            }
            if (m_alttabVisible != nextVisible || m_alttabIndex != nextIndex ||
                m_alttabTotalCount != nextTotalCount || m_alttabEntries != nextEntries) {
                tinexus::log::info("[AltTab-Shell] IPC state visible={} index={} entries={} total={} (prev visible={} entries={})",
                                   nextVisible, nextIndex, nextEntries.size(), nextTotalCount,
                                   m_alttabVisible, m_alttabEntries.size());
                m_alttabVisible = nextVisible;
                m_alttabIndex = nextIndex;
                m_alttabTotalCount = nextTotalCount;
                m_alttabEntries = std::move(nextEntries);
                emit alttabChanged();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_THUMB_REVS) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::AltTabThumbRevsPayload)) {
            tinexus::ipcd::protocol::AltTabThumbRevsPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            const int cnt = std::min<int>(pld.count, static_cast<int>(tinexus::ipcd::protocol::kMaxAltTabEntries));
            bool changed = false;
            for (int i = 0; i < cnt; ++i) {
                if (pld.entries[i].window_id == 0 || pld.entries[i].thumb_rev == 0) continue;
                const QString winIdStr = QString::number(static_cast<qulonglong>(pld.entries[i].window_id));
                const uint rev = static_cast<uint>(pld.entries[i].thumb_rev);
                if (m_thumbRevs.value(winIdStr).toUInt() != rev) {
                    m_thumbRevs[winIdStr] = rev;
                    changed = true;
                }
            }
            if (changed) {
                emit thumbRevsChanged();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WINDOW_THUMB_SHM_INFO) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::WindowThumbShmInfoPayload)) {
            tinexus::ipcd::protocol::WindowThumbShmInfoPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            char safeName[65]{};
            std::memcpy(safeName, pld.shm_name, sizeof(pld.shm_name));
            if (m_windowThumbProvider && safeName[0] != '\0') {
                if (m_windowThumbProvider->setShmName(QString::fromUtf8(safeName))) {
                    tinexus::log::info("[Shell] Opened live window thumbnail SHM '{}'", safeName);
                    ++m_thumbEpoch;
                    emit thumbRevsChanged();
                }
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_MODE_STATE) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::PreviewModePayload)) {
            tinexus::ipcd::protocol::PreviewModePayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            const bool nextGpu = (pld.live_gpu_active != 0);
            const bool changed = (m_livePreviewGpuActive != nextGpu);
            if (changed) {
                m_livePreviewGpuActive = nextGpu;
                emit livePreviewGpuActiveChanged();
            }
            tinexus::ipcd::protocol::PreviewAckPayload ack{};
            ack.live_gpu_active = nextGpu ? 1u : 0u;
            ack.session_id = static_cast<uint32_t>(::getpid());
            sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_CLIENT_ACK),
                         &ack, sizeof(ack));
            tinexus::log::info("[PreviewMode] shell_using={} live_gpu_flag={} reason='{}'",
                               m_livePreviewGpuActive ? "gpu" : "shm",
                               nextGpu,
                               changed ? "mode-switched" : "mode-confirmed");
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_IDENTIFY_STATE) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::DisplayIdentifyStatePayload)) {
            tinexus::ipcd::protocol::DisplayIdentifyStatePayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            m_identifyVisible = (pld.visible != 0);
            m_identifyEntries.clear();
            const uint8_t cnt = std::min<uint8_t>(pld.count, static_cast<uint8_t>(tinexus::ipcd::protocol::kMaxDisplayLayoutOutputs));
            for (uint8_t i = 0; i < cnt; ++i) {
                char safeConn[33]{};
                std::memcpy(safeConn, pld.entries[i].connector, 32);
                QVariantMap m;
                m.insert(QStringLiteral("connector"), QString::fromUtf8(safeConn));
                m.insert(QStringLiteral("index"), static_cast<int>(pld.entries[i].index));
                m.insert(QStringLiteral("primary"), pld.entries[i].primary != 0);
                m_identifyEntries.append(m);
            }
            emit identifyStateChanged();
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::POWER_DIALOG_REQUEST)) {
            tinexus::log::info("[Shell] Received POWER_DIALOG_REQUEST (Alt+F4 on desktop)");
            setPowerMenuOpen(true);
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::POWER_ACTION_REQUEST) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::PowerActionRequestPayload)) {
            tinexus::ipcd::protocol::PowerActionRequestPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            char safeAct[17]{};
            std::memcpy(safeAct, pld.action, sizeof(pld.action));
            const QString act = QString::fromLatin1(safeAct).trimmed().toLower();
            tinexus::log::info("[Shell] Received POWER_ACTION_REQUEST action='{}' skip_confirm={}",
                               act.toStdString(), static_cast<int>(pld.skip_confirm));
            if (act == QLatin1String("sleep")) {
                if (pld.skip_confirm != 0) powerSleep();
                else requestSleep();
            } else if (act == QLatin1String("reboot")) {
                if (pld.skip_confirm != 0) beginGracefulPowerAction(act);
                else requestReboot();
            } else if (act == QLatin1String("shutdown")) {
                if (pld.skip_confirm != 0) beginGracefulPowerAction(act);
                else requestShutdown();
            } else if (act == QLatin1String("logout")) {
                if (pld.skip_confirm != 0) beginGracefulPowerAction(act);
                else requestLogout();
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLIPBOARD_HISTORY_TOGGLE)) {
            tinexus::log::info("[Shell] Received CLIPBOARD_HISTORY_TOGGLE (Super+V)");
            toggleClipboardHistory();
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_TOGGLE)) {
            tinexus::log::info("[Shell] Received APP_GRID_TOGGLE (Single Super tap)");
            toggleAppGrid();
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_GESTURE_ACTION) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::AppGridGesturePayload)) {
            tinexus::ipcd::protocol::AppGridGesturePayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            using Act = tinexus::ipcd::protocol::AppGridGestureAction;
            if (pld.action == static_cast<uint8_t>(Act::Open)) {
                if (!m_appGridOpen) toggleAppGrid();
            } else if (pld.action == static_cast<uint8_t>(Act::Close)) {
                if (m_appGridOpen) closeAllFlyouts();
            } else if (pld.action == static_cast<uint8_t>(Act::PrevCard)) {
                if (m_appGridOpen) emit appGridGestureStep(-1);
            } else if (pld.action == static_cast<uint8_t>(Act::NextCard)) {
                if (m_appGridOpen) emit appGridGestureStep(1);
            }
        } else if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUSED_WINDOW_CHANGED) &&
                   hdr.payload_len >= sizeof(tinexus::ipcd::protocol::FocusedWindowPayload)) {
            tinexus::ipcd::protocol::FocusedWindowPayload pld{};
            std::memcpy(&pld, m_ipcReadBuf.constData() + kHdrSize, sizeof(pld));
            char safeApp[65]{};
            char safeTitle[129]{};
            std::memcpy(safeApp, pld.app_id, sizeof(pld.app_id));
            std::memcpy(safeTitle, pld.title, sizeof(pld.title));

            QString friendlyApp;
            if (pld.is_focused && safeApp[0] != '\0') {
                const QString rawApp = QString::fromUtf8(safeApp).trimmed();
                if (auto entry = tinexus::common::DesktopEntryResolver::instance().resolve(rawApp.toStdString())) {
                    friendlyApp = QString::fromStdString(entry->name);
                }
                if (friendlyApp.isEmpty()) {
                    friendlyApp = rawApp;
                }
            }
            const QString winTitle = pld.is_focused ? QString::fromUtf8(safeTitle).trimmed() : QString();
            if (m_activeAppName != friendlyApp || m_activeWindowTitle != winTitle) {
                m_activeAppName = friendlyApp;
                m_activeWindowTitle = winTitle;
                emit activeAppChanged();
            }
        }
        m_ipcReadBuf.remove(0, frameSize);
    }
}

void ShellBridge::sendIpcFrame(uint16_t msgType, const void* payload, uint32_t payloadLen) {
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) return;
    tinexus::ipcd::protocol::Header hdr{};
    hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    hdr.msg_type = msgType;
    hdr.sequence_id = m_ipcSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    hdr.payload_len = payloadLen;

    QByteArray frame;
    frame.resize(static_cast<qsizetype>(sizeof(hdr) + payloadLen));
    std::memcpy(frame.data(), &hdr, sizeof(hdr));
    if (payloadLen > 0 && payload != nullptr) {
        std::memcpy(frame.data() + sizeof(hdr), payload, payloadLen);
    }
    m_ipcSocket->write(frame);
}

void ShellBridge::setOverviewCardMetrics(double cardWidth, double cardHeight) {
    const double cw = std::max(160.0, cardWidth);
    const double ch = std::max(100.0, cardHeight);
    if (std::fabs(m_ovCardW - cw) >= 1.0 || std::fabs(m_ovCardH - ch) >= 1.0) {
        m_ovCardW = cw;
        m_ovCardH = ch;
        rebuildWorkspaceCards();
    }
}

void ShellBridge::rebuildWorkspaceCards() {
    const double outW = static_cast<double>(std::max(320, m_wsOutputW));
    const double outH = static_cast<double>(std::max(240, m_wsOutputH));
    // Use actual QML stage card inner dimensions (fallback 1040x650 before first layout)
    // so title bar height and 1px/2px border chrome are solved in real logical pixels.
    const double stageRefW = m_ovCardW;
    const double stageRefH = m_ovCardH;

    auto prettyAppName = [](const QString& raw) -> QString {
        QString s = raw.trimmed();
        if (s.isEmpty()) return QStringLiteral("Fullscreen");
        if (auto resolved = tinexus::common::DesktopEntryResolver::instance().resolve(s.toStdString())) {
            if (!resolved->name.empty()) {
                return QString::fromStdString(resolved->name);
            }
        }
        return s;
    };

    auto buildCard = [&](int wsId, const QString& label, bool isFullscreen, int restoreWsId) -> QVariantMap {
        QVariantMap card;
        card[QStringLiteral("wsId")] = wsId;
        card[QStringLiteral("label")] = label;
        card[QStringLiteral("isFullscreen")] = isFullscreen;
        card[QStringLiteral("restoreWsId")] = restoreWsId;
        card[QStringLiteral("isCurrent")] = (m_activeWorkspaceId == wsId);

        QVariantList rawWins;
        std::vector<tinexus::common::overview::SpreadWindowInput> layoutInputs;
        for (const QVariant& v : m_workspaceWindowsRaw) {
            const QVariantMap w = v.toMap();
            if (w.value(QStringLiteral("workspaceId")).toInt() != wsId) continue;
            rawWins.append(w);
            const bool isFocused = w.value(QStringLiteral("isFocused")).toBool();
            layoutInputs.push_back(tinexus::common::overview::SpreadWindowInput{
                w.value(QStringLiteral("windowId")).toString().toULongLong(),
                std::max(120.0, w.value(QStringLiteral("width")).toDouble()),
                std::max(80.0, w.value(QStringLiteral("height")).toDouble()),
                w.value(QStringLiteral("x")).toDouble(),
                w.value(QStringLiteral("y")).toDouble(),
                w.value(QStringLiteral("isMaximized")).toBool(),
                w.value(QStringLiteral("isMinimized")).toBool(),
                w.contains(QStringLiteral("x")) && w.contains(QStringLiteral("y")),
                isFocused ? 2.0 : 1.0
            });
        }

        const auto layout = tinexus::common::overview::compute_overview_workspace_layout(
            stageRefW, stageRefH, outW, outH, isFullscreen ? 0.0 : 32.0,
            layoutInputs, 14.0, 12.0, 26.0, 120.0, 82.0, 2.0);
        const double contentH = std::max(stageRefH, layout.content_height);

        QVariantList wins;
        for (qsizetype i = 0; i < rawWins.size() && static_cast<size_t>(i) < layout.items.size(); ++i) {
            QVariantMap item = rawWins[i].toMap();
            const auto& slot = layout.items[static_cast<size_t>(i)];
            item[QStringLiteral("normX")] = slot.x / stageRefW;
            item[QStringLiteral("normY")] = slot.y / contentH;
            item[QStringLiteral("normW")] = slot.w / stageRefW;
            item[QStringLiteral("normH")] = slot.h / contentH;
            item[QStringLiteral("titleBarH")] = slot.title_bar_h;
            item[QStringLiteral("borderW")] = slot.border_w;
            item[QStringLiteral("normAspect")] = (item.value(QStringLiteral("width")).toDouble() / outW) /
                                                 std::max(0.05, item.value(QStringLiteral("height")).toDouble() / outH);
            wins.append(item);
        }
        if (isFullscreen && !wins.isEmpty()) {
            const QString appId = wins.first().toMap().value(QStringLiteral("appId")).toString();
            const QString appLabel = prettyAppName(appId.isEmpty() ? label : appId);
            card[QStringLiteral("label")] = appLabel;
        } else if (isFullscreen) {
            card[QStringLiteral("label")] = prettyAppName(label);
        }
        card[QStringLiteral("windows")] = wins;
        card[QStringLiteral("windowCount")] = wins.size();
        card[QStringLiteral("spreadNeedsScroll")] = layout.needs_scroll;
        card[QStringLiteral("spreadHeightRatio")] = contentH / stageRefH;
        return card;
    };

    QVariantList cards;
    if (!m_orderedSpaces.isEmpty()) {
        // Determine highest Desktop ID that actually needs a card (populated, active desktop,
        // or originating desktop of an active fullscreen space). Never inflate from fullscreen IDs >= 100!
        int maxVisibleDesktop = 4;
        for (const QVariant& v : m_workspaceWindowsRaw) {
            const int wid = v.toMap().value(QStringLiteral("workspaceId")).toInt();
            if (wid >= 1 && wid < 100) {
                maxVisibleDesktop = std::max(maxVisibleDesktop, wid);
            }
        }
        if (m_activeWorkspaceId >= 1 && m_activeWorkspaceId < 100) {
            maxVisibleDesktop = std::max(maxVisibleDesktop, m_activeWorkspaceId);
        }
        for (const QVariant& sv : m_orderedSpaces) {
            const QVariantMap sp = sv.toMap();
            if (sp.value(QStringLiteral("isFullscreen")).toBool()) {
                const int rws = sp.value(QStringLiteral("restoreWsId")).toInt();
                if (rws >= 1 && rws < 100) {
                    maxVisibleDesktop = std::max(maxVisibleDesktop, rws);
                }
            }
        }
        maxVisibleDesktop = std::clamp(maxVisibleDesktop, 4, std::max(4, m_desktopCount));

        // Emit desktops and dedicated fullscreen spaces in compositor order (each fullscreen
        // space immediately follows the desktop it came from).
        for (const QVariant& sv : m_orderedSpaces) {
            const QVariantMap sp = sv.toMap();
            const int spId = sp.value(QStringLiteral("spaceId")).toInt();
            const bool isFs = sp.value(QStringLiteral("isFullscreen")).toBool();
            if (spId <= 0) continue;
            if (!isFs && spId > maxVisibleDesktop) continue;
            const QString spLabel = sp.value(QStringLiteral("label")).toString();
            const int restoreWs = sp.value(QStringLiteral("restoreWsId")).toInt();
            cards.append(buildCard(spId,
                                   spLabel.isEmpty() ? (isFs ? QStringLiteral("Fullscreen") : QStringLiteral("Desktop %1").arg(spId)) : spLabel,
                                   isFs, restoreWs));
        }
    }

    if (cards.isEmpty()) {
        const int activeDesk = (m_activeWorkspaceId >= 1 && m_activeWorkspaceId < 100) ? m_activeWorkspaceId : 1;
        int maxDesk = std::max(4, activeDesk);
        for (const QVariant& v : m_workspaceWindowsRaw) {
            const int wid = v.toMap().value(QStringLiteral("workspaceId")).toInt();
            if (wid >= 1 && wid < 100) maxDesk = std::max(maxDesk, wid);
        }
        const int cardCount = std::clamp(maxDesk, 4, 9);
        for (int wsId = 1; wsId <= cardCount; ++wsId) {
            cards.append(buildCard(wsId, QStringLiteral("Desktop %1").arg(wsId), false, 0));
        }
    }

    if (m_workspaceCardsModel != cards) {
        m_workspaceCardsModel = cards;
        emit workspaceCardsChanged();
    }
}

QString ShellBridge::readPrimaryOutputConnector() {
    const std::string path = tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs";
    std::ifstream ifs(path);
    if (!ifs.is_open()) return {};
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.starts_with("output|")) continue;
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string item;
        while (std::getline(ss, item, '|')) cols.push_back(item);
        if (cols.size() >= 14 && cols[13] == "1") {
            return QString::fromStdString(cols[1]);
        }
    }
    return {};
}

void ShellBridge::requestWorkspaceSnapshot() {
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SNAPSHOT_REQUEST),
                 nullptr, 0);
}

void ShellBridge::syncAppGridBlurOpacity(double opacity, bool active) {
    const float clamped = active ? static_cast<float>(std::clamp(opacity, 0.0, 1.0)) : 0.0f;
    if (m_lastAppGridBlurActive == active &&
        std::fabs(m_lastAppGridBlurOpacity - clamped) < 0.002f) {
        return;
    }
    m_lastAppGridBlurActive = active;
    m_lastAppGridBlurOpacity = clamped;
    tinexus::ipcd::protocol::ShellBlurStatePayload pld{};
    pld.opacity = clamped;
    pld.app_grid_active = active ? 1 : 0;
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_STATE),
                 &pld, sizeof(pld));
}

void ShellBridge::switchWorkspace(int workspaceId) {
    if (workspaceId <= 0) return;
    tinexus::ipcd::protocol::WorkspaceSwitchPayload pld{};
    pld.workspace_id = static_cast<uint32_t>(workspaceId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SWITCH_REQUEST),
                 &pld, sizeof(pld));
}

void ShellBridge::moveWindowToWorkspace(const QString& windowIdStr, int workspaceId) {
    bool ok = false;
    const quint64 winId = windowIdStr.toULongLong(&ok);
    if (!ok || winId == 0 || workspaceId <= 0) return;

    // Optimistic local preview update so UI responds instantaneously
    for (int i = 0; i < m_workspaceWindowsRaw.size(); ++i) {
        QVariantMap wm = m_workspaceWindowsRaw[i].toMap();
        if (wm.value(QStringLiteral("windowId")).toString() == windowIdStr) {
            wm[QStringLiteral("workspaceId")] = workspaceId;
            m_workspaceWindowsRaw[i] = wm;
            break;
        }
    }
    rebuildWorkspaceCards();

    tinexus::ipcd::protocol::MoveWindowWorkspacePayload pld{};
    pld.window_id = static_cast<uint64_t>(winId);
    pld.target_workspace_id = static_cast<uint32_t>(workspaceId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::MOVE_WINDOW_TO_WORKSPACE),
                 &pld, sizeof(pld));
}

void ShellBridge::closeWindow(const QString& windowIdStr) {
    bool ok = false;
    const quint64 winId = windowIdStr.toULongLong(&ok);
    if (!ok || winId == 0) return;

    for (int i = 0; i < m_workspaceWindowsRaw.size(); ++i) {
        if (m_workspaceWindowsRaw[i].toMap().value(QStringLiteral("windowId")).toString() == windowIdStr) {
            m_workspaceWindowsRaw.removeAt(i);
            break;
        }
    }
    rebuildWorkspaceCards();

    tinexus::ipcd::protocol::CloseWindowPayload pld{};
    pld.window_id = static_cast<uint64_t>(winId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLOSE_WINDOW_REQUEST),
                 &pld, sizeof(pld));
}

void ShellBridge::focusWindow(const QString& windowIdStr) {
    bool ok = false;
    const quint64 winId = windowIdStr.toULongLong(&ok);
    if (!ok || winId == 0) return;

    tinexus::ipcd::protocol::CloseWindowPayload pld{};
    pld.window_id = static_cast<uint64_t>(winId);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUS_WINDOW_REQUEST),
                 &pld, sizeof(pld));
}

namespace {
QString sanitizeFolderTitle(const QString& raw) {
    QString t = raw.trimmed();
    if (t.isEmpty()) return {};
    if (t.contains(QLatin1Char(':')) || t.contains(QLatin1Char('\n')) || t.contains(QLatin1Char('\r'))) {
        return {};
    }
    for (const QChar ch : t) {
        if (ch.unicode() < 0x20 || ch.unicode() == 0x7F) return {};
    }
    if (t.size() > 40) t.truncate(40);
    return t.trimmed();
}

void removeDesktopIdFromOrder(QStringList& rootOrder,
                              QHash<QString, QStringList>& folderOrders,
                              const QString& desktopId) {
    rootOrder.removeAll(desktopId);
    QStringList emptyOrSingle;
    for (auto it = folderOrders.begin(); it != folderOrders.end(); ++it) {
        it.value().removeAll(desktopId);
        if (it.value().size() <= 1) {
            emptyOrSingle.append(it.key());
        }
    }
    for (const QString& title : emptyOrSingle) {
        const QStringList rem = folderOrders.take(title);
        const QString folderKey = QStringLiteral("folder:") + title;
        const qsizetype idx = rootOrder.indexOf(folderKey);
        if (idx >= 0) {
            rootOrder.removeAt(idx);
            for (qsizetype i = rem.size() - 1; i >= 0; --i) {
                if (!rootOrder.contains(rem[i])) rootOrder.insert(idx, rem[i]);
            }
        } else {
            for (const QString& id : rem) {
                if (!rootOrder.contains(id)) rootOrder.append(id);
            }
        }
    }
}
} // namespace

void ShellBridge::persistAppGridOrderAndRebuild() {
    const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (!cfgDir.isEmpty()) {
        const std::filesystem::path orderPath =
            std::filesystem::path(cfgDir.toStdString()) / "tinexus" / "app-grid-order.toml";
        tinexus::common::appgrid::AppGridOrder outOrder;
        outOrder.root_order.reserve(static_cast<size_t>(m_appGridRootOrder.size()));
        for (const QString& key : std::as_const(m_appGridRootOrder)) {
            outOrder.root_order.push_back(key.toStdString());
        }
        for (auto it = m_appGridFolderOrders.cbegin(); it != m_appGridFolderOrders.cend(); ++it) {
            std::vector<std::string> ids;
            ids.reserve(static_cast<size_t>(it.value().size()));
            for (const QString& id : it.value()) {
                ids.push_back(id.toStdString());
            }
            outOrder.folder_orders.emplace(it.key().toStdString(), std::move(ids));
        }
        std::string err;
        if (!tinexus::common::appgrid::save_order_atomic(orderPath, outOrder, &err)) {
            tinexus::log::warn("[Shell] Failed to persist app grid order: {}", err);
        }
    }

    QHash<QString, QVariantMap> byId;
    for (const QVariant& entryVar : std::as_const(m_applicationsList)) {
        const QVariantMap entry = entryVar.toMap();
        const QString did = entry.value(QStringLiteral("desktopId")).toString();
        if (!did.isEmpty()) byId.insert(did, entry);
    }

    QVariantList gridList;
    for (const QString& key : std::as_const(m_appGridRootOrder)) {
        if (key.startsWith(QLatin1String("folder:"))) {
            const QString title = key.mid(7);
            const QStringList fOrder = m_appGridFolderOrders.value(title);
            QVariantList bucketApps;
            for (const QString& did : fOrder) {
                if (byId.contains(did)) bucketApps.append(byId.value(did));
            }
            if (!bucketApps.isEmpty()) {
                QVariantMap folder;
                folder[QStringLiteral("type")] = QStringLiteral("folder");
                folder[QStringLiteral("name")] = title;
                folder[QStringLiteral("apps")] = bucketApps;
                QStringList previewIcons;
                for (qsizetype i = 0; i < std::min<qsizetype>(4, bucketApps.size()); ++i) {
                    previewIcons.append(bucketApps[i].toMap().value(QStringLiteral("icon")).toString());
                }
                folder[QStringLiteral("previewIcons")] = previewIcons;
                gridList.append(folder);
            }
        } else if (byId.contains(key)) {
            gridList.append(byId.value(key));
        }
    }

    m_appGridModel = std::move(gridList);
    emit applicationsListChanged();
}

bool ShellBridge::createFolderFromApps(const QString& sourceDesktopId, const QString& targetDesktopId) {
    if (sourceDesktopId.isEmpty() || targetDesktopId.isEmpty() || sourceDesktopId == targetDesktopId) {
        return false;
    }
    auto hasAppId = [this](const QString& id) {
        for (const QVariant& v : std::as_const(m_applicationsList)) {
            if (v.toMap().value(QStringLiteral("desktopId")).toString() == id) return true;
        }
        return false;
    };
    if (!hasAppId(sourceDesktopId) || !hasAppId(targetDesktopId)) {
        return false;
    }

    QString title = QStringLiteral("New Folder");
    int suffix = 2;
    while (m_appGridFolderOrders.contains(title)) {
        title = QStringLiteral("New Folder %1").arg(suffix++);
    }
    const QString folderKey = QStringLiteral("folder:") + title;

    removeDesktopIdFromOrder(m_appGridRootOrder, m_appGridFolderOrders, sourceDesktopId);
    const qsizetype targetIdx = m_appGridRootOrder.indexOf(targetDesktopId);
    if (targetIdx >= 0) {
        m_appGridRootOrder[targetIdx] = folderKey;
    } else {
        removeDesktopIdFromOrder(m_appGridRootOrder, m_appGridFolderOrders, targetDesktopId);
        m_appGridRootOrder.append(folderKey);
    }
    m_appGridFolderOrders.insert(title, {targetDesktopId, sourceDesktopId});
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Created app grid folder '{}' with '{}' + '{}'",
                       title.toStdString(), targetDesktopId.toStdString(), sourceDesktopId.toStdString());
    return true;
}

bool ShellBridge::moveAppIntoFolder(const QString& sourceDesktopId, const QString& targetFolderTitle) {
    if (sourceDesktopId.isEmpty() || !m_appGridFolderOrders.contains(targetFolderTitle)) {
        return false;
    }
    bool exists = false;
    for (const QVariant& v : std::as_const(m_applicationsList)) {
        if (v.toMap().value(QStringLiteral("desktopId")).toString() == sourceDesktopId) {
            exists = true;
            break;
        }
    }
    if (!exists) return false;
    if (m_appGridFolderOrders.value(targetFolderTitle).contains(sourceDesktopId)) {
        return true;
    }

    removeDesktopIdFromOrder(m_appGridRootOrder, m_appGridFolderOrders, sourceDesktopId);
    if (!m_appGridFolderOrders.contains(targetFolderTitle)) {
        return false;
    }
    m_appGridFolderOrders[targetFolderTitle].append(sourceDesktopId);
    const QString folderKey = QStringLiteral("folder:") + targetFolderTitle;
    if (!m_appGridRootOrder.contains(folderKey)) {
        m_appGridRootOrder.append(folderKey);
    }
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Moved '{}' into app grid folder '{}'",
                       sourceDesktopId.toStdString(), targetFolderTitle.toStdString());
    return true;
}

bool ShellBridge::removeAppFromFolder(const QString& desktopId) {
    if (desktopId.isEmpty()) return false;
    QString foundFolder;
    for (auto it = m_appGridFolderOrders.cbegin(); it != m_appGridFolderOrders.cend(); ++it) {
        if (it.value().contains(desktopId)) {
            foundFolder = it.key();
            break;
        }
    }
    if (foundFolder.isEmpty()) return false;

    const QString folderKey = QStringLiteral("folder:") + foundFolder;
    const qsizetype folderIdx = m_appGridRootOrder.indexOf(folderKey);
    m_appGridFolderOrders[foundFolder].removeAll(desktopId);

    const qsizetype insertAt = (folderIdx >= 0) ? (folderIdx + 1) : m_appGridRootOrder.size();
    if (!m_appGridRootOrder.contains(desktopId)) {
        m_appGridRootOrder.insert(std::min<qsizetype>(insertAt, m_appGridRootOrder.size()), desktopId);
    }

    if (m_appGridFolderOrders[foundFolder].size() <= 1) {
        const QStringList rem = m_appGridFolderOrders.take(foundFolder);
        const qsizetype curIdx = m_appGridRootOrder.indexOf(folderKey);
        if (curIdx >= 0) {
            m_appGridRootOrder.removeAt(curIdx);
            for (qsizetype i = rem.size() - 1; i >= 0; --i) {
                if (!m_appGridRootOrder.contains(rem[i])) m_appGridRootOrder.insert(curIdx, rem[i]);
            }
        } else {
            for (const QString& id : rem) {
                if (!m_appGridRootOrder.contains(id)) m_appGridRootOrder.append(id);
            }
        }
    }
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Removed '{}' from app grid folder '{}'",
                       desktopId.toStdString(), foundFolder.toStdString());
    return true;
}

bool ShellBridge::renameAppGridFolder(const QString& oldTitle, const QString& newTitle) {
    const QString clean = sanitizeFolderTitle(newTitle);
    if (clean.isEmpty() || clean == oldTitle || !m_appGridFolderOrders.contains(oldTitle)) {
        return false;
    }
    if (m_appGridFolderOrders.contains(clean)) {
        return false;
    }
    const QStringList ids = m_appGridFolderOrders.take(oldTitle);
    m_appGridFolderOrders.insert(clean, ids);
    const QString oldKey = QStringLiteral("folder:") + oldTitle;
    const QString newKey = QStringLiteral("folder:") + clean;
    const qsizetype idx = m_appGridRootOrder.indexOf(oldKey);
    if (idx >= 0) {
        m_appGridRootOrder[idx] = newKey;
    } else {
        m_appGridRootOrder.append(newKey);
    }
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Renamed app grid folder '{}' -> '{}'",
                       oldTitle.toStdString(), clean.toStdString());
    return true;
}

bool ShellBridge::reorderAppGridItem(const QString& sourceKey, const QString& targetKey, bool insertAfter) {
    if (sourceKey.isEmpty() || targetKey.isEmpty() || sourceKey == targetKey) {
        return false;
    }
    const qsizetype srcIdx = m_appGridRootOrder.indexOf(sourceKey);
    if (srcIdx < 0 || !m_appGridRootOrder.contains(targetKey)) {
        return false;
    }
    m_appGridRootOrder.removeAt(srcIdx);
    const qsizetype tgtIdx = m_appGridRootOrder.indexOf(targetKey);
    if (tgtIdx < 0) {
        m_appGridRootOrder.insert(std::min<qsizetype>(srcIdx, m_appGridRootOrder.size()), sourceKey);
        return false;
    }
    const qsizetype insertAt = std::min<qsizetype>(insertAfter ? (tgtIdx + 1) : tgtIdx, m_appGridRootOrder.size());
    m_appGridRootOrder.insert(insertAt, sourceKey);
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Reordered app grid item '{}' {} '{}'",
                       sourceKey.toStdString(), insertAfter ? "after" : "before", targetKey.toStdString());
    return true;
}

bool ShellBridge::reorderFolderApp(const QString& folderTitle,
                                   const QString& sourceDesktopId,
                                   const QString& targetDesktopId,
                                   bool insertAfter) {
    if (folderTitle.isEmpty() || sourceDesktopId.isEmpty() || targetDesktopId.isEmpty() ||
        sourceDesktopId == targetDesktopId || !m_appGridFolderOrders.contains(folderTitle)) {
        return false;
    }
    QStringList& list = m_appGridFolderOrders[folderTitle];
    const qsizetype srcIdx = list.indexOf(sourceDesktopId);
    if (srcIdx < 0 || !list.contains(targetDesktopId)) {
        return false;
    }
    list.removeAt(srcIdx);
    const qsizetype tgtIdx = list.indexOf(targetDesktopId);
    if (tgtIdx < 0) {
        list.insert(std::min<qsizetype>(srcIdx, list.size()), sourceDesktopId);
        return false;
    }
    const qsizetype insertAt = std::min<qsizetype>(insertAfter ? (tgtIdx + 1) : tgtIdx, list.size());
    list.insert(insertAt, sourceDesktopId);
    persistAppGridOrderAndRebuild();
    tinexus::log::info("[Shell] Reordered '{}' {} '{}' inside folder '{}'",
                       sourceDesktopId.toStdString(), insertAfter ? "after" : "before",
                       targetDesktopId.toStdString(), folderTitle.toStdString());
    return true;
}

void ShellBridge::launchAppInWorkspace(const QString& execCmd, int workspaceId) {
    launchAppInWorkspaceWithId(execCmd, QString(), workspaceId);
}

void ShellBridge::launchAppInWorkspaceWithId(const QString& execCmd, const QString& appId, int workspaceId) {
    if (execCmd.trimmed().isEmpty()) return;
    if (workspaceId > 0) {
        QString launchId = appId.trimmed();
        if (launchId.isEmpty()) {
            const QStringList parts = QProcess::splitCommand(execCmd);
            if (!parts.isEmpty()) {
                launchId = QFileInfo(parts.first()).fileName();
            }
        }
        if (!launchId.isEmpty()) {
            tinexus::ipcd::protocol::AppLaunchOnWorkspacePayload pld{};
            const QByteArray utf8 = launchId.toUtf8();
            std::memcpy(pld.app_id, utf8.constData(),
                        std::min<size_t>(static_cast<size_t>(utf8.size()), sizeof(pld.app_id) - 1));
            pld.target_workspace_id = static_cast<uint32_t>(workspaceId);
            sendIpcFrame(
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_LAUNCH_ON_WORKSPACE),
                &pld, sizeof(pld));
            tinexus::log::info("[Shell] launchAppInWorkspace: app='{}' target_ws={}",
                               launchId.toStdString(), workspaceId);
        }
    }
    launchAppInternal(execCmd, appId, workspaceId <= 0);
}

void ShellBridge::selectAltTabIndex(int index, bool commit) {
    if (index < 0 || index >= m_alttabEntries.size()) return;
    if (m_alttabIndex != index) {
        m_alttabIndex = index;
        emit alttabChanged();
    }
    if (commit && m_alttabVisible) {
        m_alttabVisible = false;
        emit alttabChanged();
    }
    tinexus::ipcd::protocol::AltTabSelectPayload pld{};
    pld.index = static_cast<uint8_t>(std::clamp(index, 0, static_cast<int>(tinexus::ipcd::protocol::kMaxAltTabEntries - 1)));
    pld.commit = commit ? 1 : 0;
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_SELECT_INDEX),
                 &pld, sizeof(pld));
}

} // namespace tinexus::shell

#include "moc_ShellBridge.cpp"
