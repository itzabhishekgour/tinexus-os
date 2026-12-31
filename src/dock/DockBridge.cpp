// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DockBridge.cpp — C++20 QObject Bridge for tinexus-dock
// ============================================================================
#include "dock/DockBridge.hpp"
#include "dock/DockIconProvider.hpp"
#include "dock/DockModel.hpp"
#include "dock/ToplevelTracker.hpp"
#include "dock/DockMenuPopup.hpp"
#include "dock/DockWindow.hpp"
#include "dock/StacksPopup.hpp"
#include "dock/RestInTrayPopup.hpp"
#include "dock/DockAdaptor.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/logger.hpp>
#include <unordered_map>

#include <QtCore/QProcess>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QUrl>
#include <QtCore/QDateTime>
#include <QtCore/QCoreApplication>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtNetwork/QLocalSocket>
#include <common/SingleInstance.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RestoreClient.hpp>
#include <common/DBusNames.hpp>
#include <common/RuntimePaths.hpp>
#include <common/AppId.hpp>
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/dock_protocol.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include <files/trash_manager.hpp>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <csignal>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <filesystem>

namespace fs = std::filesystem;

namespace tinexus::dock {

static fs::path getDockConfigPath() {
    const char* xdgConfig = std::getenv("XDG_CONFIG_HOME");
    if (xdgConfig && *xdgConfig) {
        return fs::path(xdgConfig) / "tinexus" / "dock.toml";
    }
    const std::string home = tinexus::common::RuntimePaths::get_home_dir();
    if (home.empty()) return {};
    return fs::path(home) / ".config" / "tinexus" / "dock.toml";
}

static fs::path getSettingsConfigPath() {
    const char* xdgConfig = std::getenv("XDG_CONFIG_HOME");
    if (xdgConfig && *xdgConfig) {
        return fs::path(xdgConfig) / "tinexus" / "settings.toml";
    }
    const std::string home = tinexus::common::RuntimePaths::get_home_dir();
    if (home.empty()) return {};
    return fs::path(home) / ".config" / "tinexus" / "settings.toml";
}

DockBridge::DockBridge(QObject* parent)
    : QObject(parent)
{
    loadConfig();
    reloadAppearance();

    m_icons = {
        DockIconItem{"tinexus-terminal",  "Terminal",  "tinexus-terminal",    "terminal", DockIconAppState::NotRunning},
        DockIconItem{"tinexus-files",     "Files",     "tinexus-files",       "folder",   DockIconAppState::NotRunning},
        DockIconItem{"tinexus-settings",  "Settings",  "tinexus-settings-ui", "gear",     DockIconAppState::NotRunning},
        DockIconItem{"tinexus-monitor",   "Monitor",   "tinexus-monitor",     "barchart", DockIconAppState::NotRunning},
        DockIconItem{"firefox",           "Firefox",   "env MOZ_ENABLE_WAYLAND=1 firefox", "firefox",  DockIconAppState::NotRunning}
    };

    for (auto& icon : m_icons) {
        icon.scaleSpring.reset(1.0, 1.0);
        icon.bounceSpring.reset(0.0, 0.0);
    }

    recomputeLayout();
    setupDBus();
    setupIpcdClient();

    // Setup live filesystem watcher for Trash
    QString trashFilesPath = QDir::homePath() + QStringLiteral("/.local/share/Trash/files");
    QDir().mkpath(trashFilesPath);
    QDir().mkpath(QDir::homePath() + QStringLiteral("/.local/share/Trash/info"));
    m_trashWatcher.addPath(trashFilesPath);
    connect(&m_trashWatcher, &QFileSystemWatcher::directoryChanged, this, &DockBridge::updateTrashBadge);
    updateTrashBadge();

    m_appWatchDebounceTimer.setSingleShot(true);
    m_appWatchDebounceTimer.setInterval(250);
    QTimer::singleShot(500, this, &DockBridge::refreshCompositorBlurState);
    QTimer::singleShot(2000, this, &DockBridge::refreshCompositorBlurState);
    connect(&m_appWatchDebounceTimer, &QTimer::timeout, this, [this]() {
        setupAppAndIconWatcher();
        if (m_model) {
            m_model->refreshDesktopEntriesAndIcons();
        }
    });
    connect(&m_appWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_appWatchDebounceTimer.start();
    });
    setupAppAndIconWatcher();

    connect(&m_animTimer, &QTimer::timeout, this, &DockBridge::onAnimationTimer);
    // m_animTimer starts strictly on-demand (hover/bounce) and stops when static (0% idle CPU)

    // Guard against stale hover state when pointer exits without firing QML onExited
    m_hoverTimer.setInterval(250);
    m_hoverTimer.setSingleShot(false);
    connect(&m_hoverTimer, &QTimer::timeout, this, [this]() {
        if (m_hoveredIndex < 0 && m_mouseX < 0.0) {
            m_hoverTimer.stop();
            return;
        }
        if (m_autoHideState == 2 || (m_dockWindow && m_dockWindow->mainWindow() && !m_dockWindow->mainWindow()->isVisible())) {
            m_hoverTimer.stop();
            resetHover();
        }
    });

    m_idleHideTimer.setSingleShot(true);
    m_idleHideTimer.setInterval(2400);
    connect(&m_idleHideTimer, &QTimer::timeout, this, [this]() {
        if (effectiveAutoHide() && !m_minimizedList.isEmpty() && !m_trayHovered &&
            (!m_trayPopup || !m_trayPopup->isOpen())) {
            setAutoHideState(2); // Auto-hide after idle until bottom-center tripwire reveals it
        }
    });
}

DockBridge::~DockBridge() = default;

void DockBridge::refreshCompositorBlurState() {
    bool nextBlur = false;
    const std::string blurPath = tinexus::common::RuntimePaths::get_compositor_blur_state_path();
    QFile blurFile(QString::fromStdString(blurPath));
    if (blurFile.open(QIODevice::ReadOnly)) {
        const QByteArray val = blurFile.readAll().trimmed();
        nextBlur = (val == "1");
    }
    if (m_compositorBlurActive != nextBlur) {
        m_compositorBlurActive = nextBlur;
        tinexus::log::info("[Dock] compositorBlurActive updated to {} (state={})",
                           nextBlur, blurPath);
        emit compositorBlurActiveChanged();
    }
}

void DockBridge::reloadAppearance() {
    refreshCompositorBlurState();
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const int nextAccentIdx = st.accent_index;
    const QString nextAccentBtnText = QString::fromStdString(st.accent_btn_text);
    const bool nextDark = st.dark_mode;
    setReducedMotion(st.reduced_motion);
    if (m_accentColor != nextAccent || m_accentIndex != nextAccentIdx ||
        m_accentBtnText != nextAccentBtnText || m_darkMode != nextDark) {
        m_accentColor = nextAccent;
        m_accentIndex = nextAccentIdx;
        m_accentBtnText = nextAccentBtnText;
        m_darkMode = nextDark;
        emit appearanceChanged();
    }
}

bool DockBridge::jellyFrameTraceEnabled() const {
    return qEnvironmentVariableIntValue("TINEXUS_JELLY_FRAME_TRACE") == 1;
}

void DockBridge::setupAppAndIconWatcher() {
    DockIconProvider::populateDesktopAndIconWatcher(m_appWatcher);
}

void DockBridge::requestAnimation() {
    if (!m_reducedMotion && !m_animTimer.isActive()) {
        m_animClock.restart();
        m_animTimer.start(8);
    }
}

void DockBridge::setReducedMotion(bool val) {
    if (m_reducedMotion != val) {
        m_reducedMotion = val;
        emit reducedMotionChanged();
        if (m_reducedMotion) {
            if (m_animTimer.isActive()) {
                m_animTimer.stop();
            }
            for (auto& icon : m_icons) {
                icon.scaleSpring.value = icon.scaleSpring.target;
                icon.scaleSpring.velocity = 0.0;
                icon.bounceSpring.value = icon.bounceSpring.target;
                icon.bounceSpring.velocity = 0.0;
            }
            recomputeLayout();
            emit layoutChanged();
            emit iconsChanged();
        }
    }
}

QVariantList DockBridge::iconsList() const {
    QVariantList list;
    list.reserve(static_cast<int>(m_icons.size()));
    for (size_t i = 0; i < m_icons.size(); ++i) {
        const auto& icon = m_icons[i];
        QVariantMap map;
        map[QStringLiteral("appId")]         = icon.appId;
        map[QStringLiteral("label")]         = icon.label;
        map[QStringLiteral("exec")]          = icon.exec;
        map[QStringLiteral("iconType")]      = icon.iconType;
        map[QStringLiteral("iconUrl")]       = icon.iconUrl.toString();
        map[QStringLiteral("appState")]      = static_cast<int>(icon.appState);
        map[QStringLiteral("scale")]         = icon.scaleSpring.value;
        map[QStringLiteral("bounceOffset")]  = icon.bounceSpring.value;
        map[QStringLiteral("centerX")]       = icon.centerX;
        map[QStringLiteral("toplevelCount")] = icon.toplevelCount;
        map[QStringLiteral("badgeCount")]    = static_cast<quint32>(icon.badgeCount);
        map[QStringLiteral("isRunning")]     = (icon.toplevelCount > 0 || icon.appState != DockIconAppState::NotRunning);
        map[QStringLiteral("isActive")]      = (icon.appState == DockIconAppState::RunningFocused);
        map[QStringLiteral("needsAttention")] = icon.needsAttention;
        map[QStringLiteral("isLaunching")]   = icon.isLaunching;
        map[QStringLiteral("isSeparator")]   = (icon.iconType == QStringLiteral("separator"));
        map[QStringLiteral("isDropTarget")]  = (m_dropTargetIndex == static_cast<int>(i));
        list.append(map);
    }
    return list;
}

void DockBridge::updateLayout(double totalWindowWidth) {
    if (std::abs(m_windowWidth - totalWindowWidth) > 0.5) {
        m_windowWidth = totalWindowWidth;
        recomputeLayout();
        emit layoutChanged();
        emit iconsChanged();
    }
}

void DockBridge::updateScreenGeometry(double totalWindowWidth, double totalWindowHeight,
                                      double screenX, double screenY) {
    bool changed = false;
    if (std::abs(m_windowWidth - totalWindowWidth) > 0.5) {
        m_windowWidth = totalWindowWidth;
        changed = true;
    }
    if (std::abs(m_screenHeight - totalWindowHeight) > 0.5) {
        m_screenHeight = totalWindowHeight;
        changed = true;
    }
    if (std::abs(m_screenX - screenX) > 0.5) {
        m_screenX = screenX;
        changed = true;
    }
    if (std::abs(m_screenY - screenY) > 0.5) {
        m_screenY = screenY;
        changed = true;
    }
    if (changed) {
        recomputeLayout();
        syncMinimizedWindows();
        emit layoutChanged();
        emit iconsChanged();
    }
    if (m_menuPopup) {
        m_menuPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
    }
    if (m_stacksPopup) {
        m_stacksPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
    }
    if (m_trayPopup) {
        m_trayPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
    }
}

void DockBridge::recomputeLayout(bool syncIpc) {
    // Compute total pill width with fixed icon slots (no parabolic neighbor wave shifting)
    double width = DOCK_PAD * 2.0;
    for (const auto& icon : m_icons) {
        if (icon.iconType == QStringLiteral("separator")) {
            width += 1.0;
        } else {
            width += m_baseSize;
        }
    }
    width += GAP * static_cast<double>(std::max(0, static_cast<int>(m_icons.size()) - 1));
    m_pillWidth = width;

    // Distribute centers relative to window along fixed slots
    const double pillX = (m_windowWidth - m_pillWidth) / 2.0;
    double curX = pillX + DOCK_PAD;
    for (auto& icon : m_icons) {
        const double itemW = (icon.iconType == QStringLiteral("separator")) ? 1.0 : m_baseSize;
        icon.centerX = curX + itemW / 2.0;
        curX += itemW + GAP;
    }

    if (m_dockWindow) {
        m_dockWindow->setBaseExclusiveZone(static_cast<int>(exclusiveZone()));
    }
    if (syncIpc) {
        sendAllIconPositions();
    }
}

void DockBridge::handleHover(double mouseX) {
    m_mouseX = mouseX;
    m_hoveredIndex = -1;
    if (m_mouseX >= 0.0 && !m_hoverTimer.isActive()) {
        m_hoverTimer.start();
    }

    const double halfSlot = (m_baseSize / 2.0) + (GAP * 0.50);
    if (m_mouseX >= 0.0) {
        for (size_t i = 0; i < m_icons.size(); ++i) {
            const auto& icon = m_icons[i];
            if (icon.iconType != QStringLiteral("separator") &&
                std::abs(m_mouseX - icon.centerX) <= halfSlot) {
                m_hoveredIndex = static_cast<int>(i);
                break;
            }
        }
    }

    const double elevScale = (m_maxScale > 1.01) ? m_maxScale : MAX_SCALE;
    for (size_t i = 0; i < m_icons.size(); ++i) {
        auto& icon = m_icons[i];
        const bool isFocused = (icon.appState == DockIconAppState::RunningFocused);
        const bool isHovered = (static_cast<int>(i) == m_hoveredIndex && m_magnifyEnabled);
        const double target = (icon.iconType != QStringLiteral("separator") && (isFocused || isHovered))
                                  ? elevScale
                                  : 1.0;

        icon.scaleSpring.target = target;
        if (m_reducedMotion) {
            icon.scaleSpring.value = target;
            icon.scaleSpring.velocity = 0.0;
        }
    }

    emit hoverChanged();
    if (m_reducedMotion) {
        recomputeLayout();
        emit layoutChanged();
        emit iconsChanged();
    } else {
        requestAnimation();
    }
}

void DockBridge::resetHover() {
    m_mouseX = -1.0;
    m_hoveredIndex = -1;
    if (m_hoverTimer.isActive()) {
        m_hoverTimer.stop();
    }
    const double elevScale = (m_maxScale > 1.01) ? m_maxScale : MAX_SCALE;
    for (auto& icon : m_icons) {
        const bool isFocused = (icon.iconType != QStringLiteral("separator") &&
                                icon.appState == DockIconAppState::RunningFocused);
        const double target = isFocused ? elevScale : 1.0;
        icon.scaleSpring.target = target;
        if (m_reducedMotion) {
            icon.scaleSpring.value = target;
            icon.scaleSpring.velocity = 0.0;
        }
    }
    emit hoverChanged();
    if (m_reducedMotion) {
        recomputeLayout();
        emit layoutChanged();
        emit iconsChanged();
    } else {
        requestAnimation();
    }
}

void DockBridge::tickAnimations(double dt) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_reducedMotion) {
        if (m_animTimer.isActive()) {
            m_animTimer.stop();
        }
        bool launchChanged = false;
        for (auto& icon : m_icons) {
            if (icon.isLaunching &&
                (icon.toplevelCount > 0 ||
                 icon.appState != DockIconAppState::NotRunning ||
                 (nowMs - icon.launchStartMs) >= 8000)) {
                icon.isLaunching = false;
                launchChanged = true;
            }
        }
        if (launchChanged) {
            emit iconsChanged();
        }
        return;
    }

    bool animating = false;
    bool launchStateCleared = false;
    for (auto& icon : m_icons) {
        if (icon.isLaunching) {
            if (icon.toplevelCount > 0 ||
                icon.appState != DockIconAppState::NotRunning ||
                (nowMs - icon.launchStartMs) >= 8000) {
                icon.isLaunching = false;
                launchStateCleared = true;
            }
        }
        bool s = icon.scaleSpring.step(dt);
        bool b = icon.bounceSpring.step(dt, 420.0, 12.5);
        if (!s || !b) animating = true;
    }

    if (animating) {
        recomputeLayout(false);
        emit layoutChanged();
        emit iconsChanged();
    } else {
        if (m_animTimer.isActive()) {
            m_animTimer.stop();
        }
        recomputeLayout(true);
        if (launchStateCleared) {
            emit layoutChanged();
            emit iconsChanged();
        } else {
            emit layoutChanged();
            emit iconsChanged();
        }
    }
}

void DockBridge::onAnimationTimer() {
    double dt = 0.016;
    if (m_animClock.isValid()) {
        dt = static_cast<double>(m_animClock.restart()) / 1000.0;
        dt = std::clamp(dt, 0.004, 0.032);
    }
    tickAnimations(dt);
}

void DockBridge::attachModel(DockModel* model) {
    if (m_model == model) return;
    m_model = model;
    if (!m_model) return;

    if (m_hasSettingsAutoHide) {
        m_model->setAutoHideEnabled(m_autoHideEnabled);
    } else {
        m_autoHideEnabled = m_model->autoHideEnabled();
        emit autoHideEnabledChanged(m_autoHideEnabled);
    }

    connect(m_model, &DockModel::dockItemsChanged, this, &DockBridge::syncFromModel);
    connect(m_model, &DockModel::minimizedWindowsChanged, this, &DockBridge::syncMinimizedWindows);
    connect(m_model, &DockModel::hasMaximizedWindowsChanged, this, &DockBridge::onMaximizedWindowsChanged);
    connect(m_model, &QAbstractItemModel::dataChanged, this, &DockBridge::syncFromModel);
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &DockBridge::syncFromModel);
    connect(m_model, &QAbstractItemModel::rowsRemoved, this, &DockBridge::syncFromModel);
    connect(m_model, &QAbstractItemModel::rowsMoved, this, &DockBridge::syncFromModel);
    connect(m_model, &QAbstractItemModel::modelReset, this, &DockBridge::syncFromModel);

    m_hasMaximizedWindows = m_model->hasMaximizedWindows();
    syncFromModel();
    syncMinimizedWindows();
    updateTrashBadge();
    emit effectiveAutoHideChanged();
}

void DockBridge::syncMinimizedWindows() {
    if (!m_model) return;
    const auto& list = m_model->minimizedWindows();
    const int prevMinCount = static_cast<int>(m_minimizedList.size());

    QVariantList flatOut;
    flatOut.reserve(list.size());

    const double chipH = restInTrayChipHeight();
    m_restInTrayHeight = chipH + 14.0;
    const double iconDim = std::clamp(chipH - 12.0, 22.0, 38.0);
    const double slotW = chipH + 4.0;
    const double chipGap = 8.0;
    const double trayPad = 12.0;

    struct GroupAccum {
        QString key;
        QString appId;
        QString displayName;
        QString iconType;
        QString iconUrl;
        qulonglong primaryHandleId{0};
        QString firstTitle;
        QVariantList windows;
    };
    std::vector<GroupAccum> groupOrder;
    std::unordered_map<std::string, size_t> keyToIndex;

    for (int i = 0; i < list.size(); ++i) {
        const auto& w = list.at(i);
        const QString titleText = !w.title.isEmpty() ? w.title : w.displayName;
        const qulonglong handleId = static_cast<qulonglong>(reinterpret_cast<uintptr_t>(w.handle));

        QVariantMap winMap;
        winMap[QStringLiteral("handleId")]    = handleId;
        winMap[QStringLiteral("appId")]       = w.appId;
        winMap[QStringLiteral("displayName")] = w.displayName;
        winMap[QStringLiteral("title")]       = titleText;
        winMap[QStringLiteral("iconType")]    = w.iconType;
        winMap[QStringLiteral("iconUrl")]     = w.iconUrl.toString();
        winMap[QStringLiteral("chipWidth")]   = slotW;
        winMap[QStringLiteral("chipHeight")]  = chipH;
        winMap[QStringLiteral("iconSize")]    = iconDim;
        flatOut.append(winMap);

        QString normKey = w.appId.trimmed().toLower();
        if (normKey.isEmpty()) {
            normKey = w.displayName.trimmed().toLower();
        }
        if (normKey.isEmpty()) {
            normKey = QStringLiteral("window");
        }
        const std::string stdKey = normKey.toStdString();
        auto it = keyToIndex.find(stdKey);
        if (it == keyToIndex.end()) {
            keyToIndex[stdKey] = groupOrder.size();
            GroupAccum g;
            g.key = normKey;
            g.appId = w.appId.isEmpty() ? normKey : w.appId;
            g.displayName = w.displayName.isEmpty() ? titleText : w.displayName;
            g.iconType = w.iconType;
            g.iconUrl = w.iconUrl.toString();
            g.primaryHandleId = handleId;
            g.firstTitle = titleText;
            g.windows.append(winMap);
            groupOrder.push_back(std::move(g));
        } else {
            auto& existing = groupOrder[it->second];
            existing.windows.append(winMap);
            if (existing.iconUrl.isEmpty() && !w.iconUrl.isEmpty()) {
                existing.iconUrl = w.iconUrl.toString();
            }
        }
    }

    QVariantList groupsOut;
    groupsOut.reserve(static_cast<qsizetype>(groupOrder.size()));
    double totalW = groupOrder.empty() ? 0.0 : (trayPad * 2.0);
    for (size_t i = 0; i < groupOrder.size(); ++i) {
        const auto& g = groupOrder[i];
        QVariantMap gm;
        gm[QStringLiteral("groupKey")]        = g.key;
        gm[QStringLiteral("appId")]           = g.appId;
        gm[QStringLiteral("displayName")]     = g.displayName;
        gm[QStringLiteral("title")]           = g.firstTitle;
        gm[QStringLiteral("iconType")]        = g.iconType;
        gm[QStringLiteral("iconUrl")]         = g.iconUrl;
        gm[QStringLiteral("count")]           = static_cast<int>(g.windows.size());
        gm[QStringLiteral("primaryHandleId")] = g.primaryHandleId;
        gm[QStringLiteral("windows")]         = g.windows;
        gm[QStringLiteral("slotWidth")]       = slotW;
        gm[QStringLiteral("slotHeight")]      = chipH;
        gm[QStringLiteral("iconSize")]        = iconDim;
        groupsOut.append(gm);

        totalW += slotW;
        if (i + 1 < groupOrder.size()) {
            totalW += chipGap;
        }
    }

    const double maxAllowedW = std::max(320.0, m_windowWidth - 48.0);
    m_restInTrayWidth = std::min(totalW, maxAllowedW);
    m_minimizedList = std::move(flatOut);
    m_minimizedGroups = std::move(groupsOut);

    if (m_trayPopup) {
        if (m_minimizedList.isEmpty()) {
            m_trayPopup->hideImmediate();
        } else if (m_trayPopup->isOpen()) {
            bool updated = false;
            const QString activePopupKey = m_trayPopup->appId().trimmed().toLower();
            for (const auto& v : m_minimizedGroups) {
                const QVariantMap gm = v.toMap();
                if (gm.value(QStringLiteral("appId")).toString().trimmed().toLower() == activePopupKey &&
                    gm.value(QStringLiteral("count")).toInt() > 1) {
                    m_trayPopup->showGroup(
                        gm.value(QStringLiteral("appId")).toString(),
                        gm.value(QStringLiteral("displayName")).toString(),
                        gm.value(QStringLiteral("iconUrl")).toString(),
                        gm.value(QStringLiteral("windows")).toList(),
                        m_lastPopupAnchorX,
                        m_lastPopupAnchorY);
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                m_trayPopup->hideImmediate();
            }
        }
    }

    if (m_dockWindow) {
        const double trayW = m_restInTrayWidth > 0.0 ? m_restInTrayWidth : 120.0;
        const int tripW = std::max(64, static_cast<int>(std::lround(trayW + 24.0)));
        const int tripX = std::max(0, static_cast<int>(std::lround((m_windowWidth - tripW) * 0.5)));
        m_dockWindow->setTripwireZone(tripX, tripW);
    }

    // Emit QML data & layout signals BEFORE showing/hiding window so QML sees current items
    emit minimizedWindowsChanged();
    emit layoutChanged();
    sendAllIconPositions();

    if (m_minimizedList.isEmpty()) {
        m_trayHovered = false;
        m_idleHideTimer.stop();
        if (m_autoHideState != 0) {
            setAutoHideState(0);
        }
    } else if (static_cast<int>(m_minimizedList.size()) > prevMinCount) {
        // Newly minimized window pops up immediately, then auto-hides after idle if enabled/maximized
        setAutoHideState(0);
        if (effectiveAutoHide() && !m_trayHovered) {
            m_idleHideTimer.start(2400);
        }
    } else if (effectiveAutoHide() && !m_trayHovered &&
               (!m_trayPopup || !m_trayPopup->isOpen()) &&
               !m_idleHideTimer.isActive()) {
        setAutoHideState(2);
    }

    if (m_dockWindow && m_dockWindow->restInTrayMode()) {
        m_dockWindow->setRestInTrayVisible(!m_minimizedList.isEmpty());
    }
}

void DockBridge::onMaximizedWindowsChanged(bool hasMaximized) {
    if (m_hasMaximizedWindows == hasMaximized) return;
    m_hasMaximizedWindows = hasMaximized;
    emit effectiveAutoHideChanged();

    if (m_minimizedList.isEmpty()) {
        m_trayHovered = false;
        m_idleHideTimer.stop();
        if (m_autoHideState != 0) {
            setAutoHideState(0);
        }
        return;
    }

    if (effectiveAutoHide()) {
        if (!m_trayHovered && (!m_trayPopup || !m_trayPopup->isOpen())) {
            m_idleHideTimer.stop();
            setAutoHideState(2);
        }
    } else {
        m_idleHideTimer.stop();
        setAutoHideState(0);
    }
}

void DockBridge::restoreMinimizedWindow(int index) {
    if (m_model) {
        m_model->restoreMinimizedWindow(index);
    }
}

void DockBridge::closeMinimizedWindow(int index) {
    if (m_model) {
        m_model->closeMinimizedWindow(index);
    }
}

void DockBridge::restoreMinimizedByHandle(qulonglong handleId) {
    if (m_model) {
        m_model->restoreMinimizedByHandle(handleId);
    }
}

void DockBridge::closeMinimizedByHandle(qulonglong handleId) {
    if (m_model) {
        m_model->closeMinimizedByHandle(handleId);
    }
}

void DockBridge::onTrayGroupClicked(int groupIndex, double screenCenterX, double screenTopY) {
    if (groupIndex < 0 || groupIndex >= m_minimizedGroups.size()) return;
    const QVariantMap gm = m_minimizedGroups.at(groupIndex).toMap();
    const int cnt = gm.value(QStringLiteral("count")).toInt();
    if (cnt <= 1) {
        if (m_trayPopup) {
            m_trayPopup->hideImmediate();
        }
        restoreMinimizedByHandle(gm.value(QStringLiteral("primaryHandleId")).toULongLong());
        return;
    }
    const QString appId = gm.value(QStringLiteral("appId")).toString();
    if (m_trayPopup) {
        if (m_trayPopup->isOpen() && m_trayPopup->appId() == appId) {
            m_trayPopup->hideImmediate();
        } else {
            refreshCompositorBlurState();
            m_lastPopupAnchorX = screenCenterX;
            m_lastPopupAnchorY = screenTopY;
            m_trayPopup->showGroup(
                appId,
                gm.value(QStringLiteral("displayName")).toString(),
                gm.value(QStringLiteral("iconUrl")).toString(),
                gm.value(QStringLiteral("windows")).toList(),
                screenCenterX,
                screenTopY);
        }
    }
}

void DockBridge::onTrayGroupHovered(int groupIndex, double screenCenterX, double screenTopY) {
    m_trayHovered = true;
    m_idleHideTimer.stop();
    if (groupIndex < 0 || groupIndex >= m_minimizedGroups.size()) {
        if (m_trayPopup) m_trayPopup->scheduleHide(180);
        return;
    }
    const QVariantMap gm = m_minimizedGroups.at(groupIndex).toMap();
    const int cnt = gm.value(QStringLiteral("count")).toInt();
    if (cnt > 1 && m_trayPopup) {
        refreshCompositorBlurState();
        m_lastPopupAnchorX = screenCenterX;
        m_lastPopupAnchorY = screenTopY;
        m_trayPopup->showGroup(
            gm.value(QStringLiteral("appId")).toString(),
            gm.value(QStringLiteral("displayName")).toString(),
            gm.value(QStringLiteral("iconUrl")).toString(),
            gm.value(QStringLiteral("windows")).toList(),
            screenCenterX,
            screenTopY);
    } else if (m_trayPopup && m_trayPopup->isOpen()) {
        m_trayPopup->scheduleHide(120);
    }
}

void DockBridge::onTrayHoverExited() {
    m_trayHovered = false;
    if (m_trayPopup && m_trayPopup->isOpen()) {
        m_trayPopup->scheduleHide(200);
    }
    if (effectiveAutoHide() && !m_minimizedList.isEmpty()) {
        m_idleHideTimer.start(m_hasMaximizedWindows && !m_autoHideEnabled ? 350 : 2400);
    }
}

void DockBridge::setTrayContainerHovered(bool hovered) {
    m_trayHovered = hovered;
    if (hovered) {
        m_idleHideTimer.stop();
        if (m_autoHideState != 0) {
            setAutoHideState(0);
        }
    } else {
        if (m_trayPopup && m_trayPopup->isOpen()) {
            m_trayPopup->scheduleHide(200);
        }
        if (effectiveAutoHide() && !m_minimizedList.isEmpty()) {
            m_idleHideTimer.start(m_hasMaximizedWindows && !m_autoHideEnabled ? 350 : 2400);
        }
    }
}

void DockBridge::syncFromModel() {
    if (!m_model) return;
    const auto& items = m_model->mergedItems();

    struct SavedIconAnim {
        tinexus::animation::SpringState scaleSpring;
        tinexus::animation::SpringState bounceSpring;
        bool isLaunching{false};
        qint64 launchStartMs{0};
        qint64 lastBounceHopMs{0};
    };
    std::unordered_map<std::string, SavedIconAnim> prevSprings;
    for (const auto& old : m_icons) {
        prevSprings[old.appId.toStdString()] = {
            old.scaleSpring, old.bounceSpring,
            old.isLaunching, old.launchStartMs, old.lastBounceHopMs
        };
    }

    std::vector<DockIconItem> newIcons;
    newIcons.reserve(static_cast<size_t>(items.size()));

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    bool anyLaunching = false;
    for (const auto& item : items) {
        DockIconAppState st = DockIconAppState::NotRunning;
        switch (item.appState) {
        case DockAppState::RunningFocused: st = DockIconAppState::RunningFocused; break;
        case DockAppState::RunningBg:      st = DockIconAppState::RunningBg; break;
        case DockAppState::Minimized:      st = DockIconAppState::Minimized; break;
        case DockAppState::NotRunning:
        default:                           st = DockIconAppState::NotRunning; break;
        }

        DockIconItem icon(item.appId, item.displayName, item.execCmd, item.iconType, st,
                          item.toplevelCount, item.badgeCount, item.needsAttention, item.iconUrl);

        auto it = prevSprings.find(item.appId.toStdString());
        if (it != prevSprings.end()) {
            icon.scaleSpring     = it->second.scaleSpring;
            icon.bounceSpring    = it->second.bounceSpring;
            icon.isLaunching     = it->second.isLaunching;
            icon.launchStartMs   = it->second.launchStartMs;
            icon.lastBounceHopMs = it->second.lastBounceHopMs;
            if (icon.isLaunching &&
                (icon.toplevelCount > 0 || icon.appState != DockIconAppState::NotRunning || (nowMs - icon.launchStartMs) >= 8000)) {
                icon.isLaunching = false;
            }
        } else {
            icon.scaleSpring.reset(1.0, 1.0);
            icon.bounceSpring.reset(0.0, 0.0);
        }
        if (icon.iconType != QStringLiteral("separator")) {
            const double elevScale = (m_maxScale > 1.01) ? m_maxScale : MAX_SCALE;
            const bool isFocused = (icon.appState == DockIconAppState::RunningFocused);
            const bool isHovered = (static_cast<int>(newIcons.size()) == m_hoveredIndex && m_magnifyEnabled);
            const double target = (isFocused || isHovered) ? elevScale : 1.0;
            icon.scaleSpring.target = target;
            if (m_reducedMotion) {
                icon.scaleSpring.value = target;
                icon.scaleSpring.velocity = 0.0;
            } else if (std::abs(icon.scaleSpring.value - target) > 0.002) {
                anyLaunching = true;
            }
        }
        if (icon.isLaunching) anyLaunching = true;
        newIcons.push_back(std::move(icon));
    }

    std::vector<QString> oldIds;
    oldIds.reserve(m_icons.size());
    for (const auto& old : m_icons) {
        oldIds.push_back(old.appId);
    }

    m_icons = std::move(newIcons);
    recomputeLayout();
    emit layoutChanged();
    emit iconsChanged();
    bool structureChanged = (oldIds.size() != m_icons.size());
    if (!structureChanged) {
        for (size_t i = 0; i < m_icons.size(); ++i) {
            if (oldIds[i] != m_icons[i].appId) {
                structureChanged = true;
                break;
            }
        }
    }
    if (structureChanged) {
        emit iconStructureChanged();
    }
    if (anyLaunching) {
        requestAnimation();
    }
}

void DockBridge::attachMenuPopup(DockMenuPopup* popup) {
    if (m_menuPopup == popup) return;
    m_menuPopup = popup;
    if (!m_menuPopup) return;

    m_menuPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
    connect(m_menuPopup, &DockMenuPopup::actionTriggered,
            this, &DockBridge::onMenuActionTriggered);
}

void DockBridge::attachDockWindow(DockWindow* dockWindow) {
    if (m_dockWindow == dockWindow) return;
    m_dockWindow = dockWindow;
    if (!m_dockWindow) return;

    if (m_dockWindow->restInTrayMode()) {
        m_dockWindow->setRestInTrayVisible(!m_minimizedList.isEmpty());
    } else if (m_autoHideEnabled) {
        m_dockWindow->setAutoHideEnabled(m_autoHideEnabled);
    }

    connect(m_dockWindow, &DockWindow::revealRequested, this, &DockBridge::requestReveal);
    connect(m_dockWindow, &DockWindow::hideRequested, this, &DockBridge::requestHide);
    connect(m_dockWindow, &DockWindow::pointerLeft, this, &DockBridge::resetHover);
    connect(m_dockWindow, &DockWindow::blurRegionUpdated, this,
            [this](int x, int y, int w, int h, double cornerRadius, bool visible) {
                publishBlurRegion(x, y, w, h, cornerRadius, visible);
            });
    connect(m_dockWindow, &DockWindow::autoHideStateChanged, this, [this](int st) {
        if (m_autoHideState != st) {
            m_autoHideState = st;
            emit autoHideStateChanged(m_autoHideState);
        }
    });
    connect(m_dockWindow, &DockWindow::autoHideEnabledChanged, this, [this](bool en) {
        if (m_autoHideEnabled != en) {
            m_autoHideEnabled = en;
            emit autoHideEnabledChanged(m_autoHideEnabled);
        }
    });
}

void DockBridge::attachStacksPopup(StacksPopup* popup) {
    if (m_stacksPopup == popup) return;
    m_stacksPopup = popup;
    if (!m_stacksPopup) return;

    m_stacksPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
}

void DockBridge::attachTrayPopup(RestInTrayPopup* trayPopup) {
    if (m_trayPopup == trayPopup) return;
    m_trayPopup = trayPopup;
    if (!m_trayPopup) return;
    m_trayPopup->setBlurRegionCallback([this](bool visible, const QRect& rect, float cornerRadius, float opacity) {
        tinexus::ipcd::protocol::SurfaceBlurRegionPayload pld{};
        std::strncpy(pld.wl_namespace, "tinexus-tray-popup", sizeof(pld.wl_namespace) - 1);
        const bool effVis = visible && rect.width() > 0 && rect.height() > 0 && opacity > 0.005f;
        pld.visible = effVis ? 1 : 0;
        pld.count = effVis ? 1 : 0;
        if (effVis) {
            pld.rects[0].x = rect.x();
            pld.rects[0].y = rect.y();
            pld.rects[0].w = rect.width();
            pld.rects[0].h = rect.height();
            pld.rects[0].corner_radius = cornerRadius;
            pld.rects[0].opacity = std::clamp(opacity, 0.0f, 1.0f);
        }
        sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_REGION),
                     &pld, sizeof(pld));
    });
    m_trayPopup->updateScreenGeometry(m_windowWidth, m_screenHeight);
}

void DockBridge::setAutoHideEnabled(bool val) {
    if (m_autoHideEnabled != val) {
        m_autoHideEnabled = val;
        saveConfig();
        emit autoHideEnabledChanged(m_autoHideEnabled);
        emit effectiveAutoHideChanged();
        if (m_dockWindow) {
            m_dockWindow->setAutoHideEnabled(m_autoHideEnabled);
        }
        if (effectiveAutoHide() && !m_minimizedList.isEmpty() && !m_trayHovered) {
            m_idleHideTimer.start(2400);
        } else if (!effectiveAutoHide()) {
            m_idleHideTimer.stop();
            setAutoHideState(0);
        }
        if (!m_applyingFromSettings) {
            QDBusConnection bus = QDBusConnection::sessionBus();
            if (bus.isConnected()) {
                QDBusMessage msg = QDBusMessage::createMethodCall(
                    tinexus::common::dbus::qservice::Settings(),
                    tinexus::common::dbus::qpath::Settings(),
                    tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("SetValue")
                );
                msg << QStringLiteral("dock_auto_hide") << QVariant::fromValue(QDBusVariant(m_autoHideEnabled));
                bus.send(msg);
            }
        }
    }
}

void DockBridge::applyAutoHideFromSettings(bool val) {
    m_hasSettingsAutoHide = true;
    m_applyingFromSettings = true;
    setAutoHideEnabled(val);
    m_applyingFromSettings = false;
}

void DockBridge::setIconSizeInternal(int size) {
    const double clamped = static_cast<double>(std::clamp(size, 36, 72));
    if (std::abs(m_baseSize - clamped) >= 0.5) {
        m_baseSize = clamped;
        recomputeLayout(true);
        syncMinimizedWindows();
        emit layoutChanged();
        emit iconsChanged();
    }
}

void DockBridge::setMagnifyEnabledInternal(bool enabled) {
    if (m_magnifyEnabled != enabled) {
        m_magnifyEnabled = enabled;
        if (!m_magnifyEnabled) {
            for (auto& icon : m_icons) {
                icon.scaleSpring.target = 1.0;
                if (m_reducedMotion) {
                    icon.scaleSpring.value = 1.0;
                    icon.scaleSpring.velocity = 0.0;
                }
            }
            requestAnimation();
        } else if (m_mouseX >= 0.0) {
            handleHover(m_mouseX);
        }
        emit dockPreferencesChanged();
    }
}

void DockBridge::setMaxScaleInternal(double scale) {
    const double clamped = std::clamp(scale, 1.0, 1.8);
    if (std::abs(m_maxScale - clamped) >= 0.005) {
        m_maxScale = clamped;
        if (m_magnifyEnabled && m_mouseX >= 0.0) {
            handleHover(m_mouseX);
        }
        emit dockPreferencesChanged();
    }
}

void DockBridge::setShowHoverTitleInternal(bool enabled) {
    if (m_showHoverTitle != enabled) {
        m_showHoverTitle = enabled;
        emit dockPreferencesChanged();
    }
}

void DockBridge::setShowIndicatorsInternal(bool enabled) {
    if (m_showIndicators != enabled) {
        m_showIndicators = enabled;
        syncMinimizedWindows();
        emit dockPreferencesChanged();
    }
}

void DockBridge::applyDockPreferences(int iconSize, bool magnification, double magnifyScale, bool autoHide, bool showHoverTitle) {
    setIconSizeInternal(iconSize);
    setMagnifyEnabledInternal(magnification);
    setMaxScaleInternal(magnifyScale);
    applyAutoHideFromSettings(autoHide);
    setShowHoverTitleInternal(showHoverTitle);
}

void DockBridge::applyDockDisplayOptions(bool showHoverTitle, bool showRunningIndicators) {
    setShowHoverTitleInternal(showHoverTitle);
    setShowIndicatorsInternal(showRunningIndicators);
}

void DockBridge::setAutoHideState(int val) {
    if (m_autoHideState != val) {
        m_autoHideState = val;
        if (m_autoHideState == 2) {
            m_trayHovered = false;
            resetHover();
        }
        emit autoHideStateChanged(m_autoHideState);
        if (m_dockWindow) {
            m_dockWindow->setAutoHideStateInt(m_autoHideState);
        }
    }
}

void DockBridge::requestHide() {
    setAutoHideState(2); // Hidden
    emit hideRequested();
}

void DockBridge::requestReveal() {
    setAutoHideState(0); // Visible
    if (effectiveAutoHide() && !m_minimizedList.isEmpty() && !m_trayHovered) {
        m_idleHideTimer.start(2200);
    }
    emit revealRequested();
}

void DockBridge::toggleAutoHide() {
    setAutoHideEnabled(!m_autoHideEnabled);
}

void DockBridge::moveItem(int fromIndex, int toIndex) {
    if (m_model) {
        m_model->moveItem(fromIndex, toIndex);
    }
}

void DockBridge::unpinApp(const QString& appId) {
    if (m_model) {
        m_model->unpinApp(appId);
    }
}

void DockBridge::commitMove() {
    tinexus::log::info("[DockBridge] Drag rearrange committed. Saving new layout.");
    if (m_model) {
        m_model->commitMove();
    }
}

void DockBridge::setDropTargetIndex(int idx) {
    if (m_dropTargetIndex != idx) {
        m_dropTargetIndex = idx;
        emit dropTargetChanged(m_dropTargetIndex);
        emit iconsChanged();
    }
}

void DockBridge::launchWithUris(const QString& appId, const QStringList& uris) {
    if (uris.isEmpty()) return;

    if (appId == QStringLiteral("__trash__")) {
        tinexus::log::info("[DockBridge] Moving {} URIs to Trash via TrashManager", uris.size());
        for (const auto& uriStr : uris) {
            QUrl url(uriStr);
            QString localPath = url.isLocalFile() ? url.toLocalFile() : uriStr;
            if (!localPath.isEmpty()) {
                tinexus::files::TrashManager::instance().move_to_trash(localPath.toStdString());
            }
        }
        updateTrashBadge();
        return;
    }

    QString execCmd;
    for (const auto& icon : m_icons) {
        if (icon.appId == appId && !icon.exec.isEmpty()) {
            execCmd = icon.exec;
            break;
        }
    }
    if (execCmd.isEmpty()) {
        execCmd = appId;
    }

    tinexus::log::info("[DockBridge] Launching '{}' with {} URIs via file drop",
                       appId.toStdString(), uris.size());

    launchWithFiles(execCmd, uris);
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

void DockBridge::launchWithFiles(const QString& execLine, const QStringList& uris) {
    QStringList args = QProcess::splitCommand(execLine);
    if (args.isEmpty()) return;

    QString program = args.takeFirst();
    args.append(uris);

    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    enrichEnvironmentWithRuntime(env);
    process.setProcessEnvironment(env);

    qint64 pid = 0;
    bool ok = QProcess::startDetached(program, args, QString(), &pid);
    if (ok) {
        tinexus::log::info("[DockBridge] Successfully launched '{}' (PID={}) with files",
                           program.toStdString(), pid);
    } else {
        tinexus::log::error("[DockBridge] Failed to startDetached for '{}'", program.toStdString());
    }
}

void DockBridge::onIconClicked(int index) {
    if (index < 0 || index >= static_cast<int>(m_icons.size())) return;
    const auto& icon = m_icons[static_cast<size_t>(index)];
    activateApp(icon.appId);
}

void DockBridge::activateApp(const QString& appId) {
    auto it = std::find_if(m_icons.begin(), m_icons.end(), [&](const DockIconItem& item) {
        return item.appId == appId || item.appId.compare(appId, Qt::CaseInsensitive) == 0;
    });
    if (it == m_icons.end()) {
        tinexus::log::warn("[DockBridge] activateApp: app '{}' not found in icons", appId.toStdString());
        return;
    }
    auto& icon = *it;

    tinexus::log::info("[DockBridge] activateApp app='{}' exec='{}' state={} toplevels={}",
                       icon.appId.toStdString(), icon.exec.toStdString(),
                       static_cast<int>(icon.appState), icon.toplevelCount);

    if (icon.iconType == QStringLiteral("separator")) {
        return;
    }

    if (icon.iconType == QStringLiteral("stack") || icon.appId.startsWith(QStringLiteral("__stack_"))) {
        const double screenH = m_screenHeight > 0.0 ? m_screenHeight : 1080.0;
        const double dockPillTop = screenH - DOCK_BOT_MARGIN - pillHeight();
        const double iconScale = icon.scaleSpring.value;
        const double lift = (BASE_SIZE * iconScale - BASE_SIZE) + (icon.bounceSpring.value * 40.0);
        const double targetTopY = dockPillTop - lift - 8.0;

        if (m_stacksPopup) {
            m_stacksPopup->togglePopup(icon.centerX, targetTopY, icon.exec, icon.label);
        }
        if (!m_reducedMotion) { icon.bounceSpring.reset(0.28, 0.0); requestAnimation(); }
        return;
    }

    if (icon.iconType == QStringLiteral("trash")) {
        spawnApp(QStringLiteral("tinexus-files trash://"));
        if (!m_reducedMotion) { icon.bounceSpring.reset(0.25, 0.0); requestAnimation(); }
        return;
    }

    std::string canonical = tinexus::common::get_canonical_app_id(icon.appId.toStdString());
    if (tinexus::common::is_single_instance_app(canonical) && tinexus::common::SingleInstance::is_app_running(canonical)) {
        tinexus::log::info("[DockBridge] Single-instance app '{}' is already running — focusing", canonical);
        tinexus::common::SingleInstance::focus_app(canonical);
        if (m_model) m_model->activateApp(icon.appId);
        if (!m_reducedMotion) { icon.bounceSpring.reset(0.25, 0.0); requestAnimation(); }
        return;
    }

    if (icon.appState != DockIconAppState::NotRunning || icon.toplevelCount > 0) {
        if (m_model) {
            m_model->activateApp(icon.appId);
        }
        sendRaiseAndFocus(icon.appId);
        if (!m_reducedMotion) { icon.bounceSpring.reset(0.22, 0.0); requestAnimation(); }
        return;
    }

    if (tinexus::common::is_plain_app_launch(icon.exec.toStdString(), false)) {
        QString candidate = icon.appId.trimmed();
        if (candidate.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
            candidate.chop(8);
        }
        if (candidate.isEmpty()) {
            const QStringList parts = QProcess::splitCommand(icon.exec);
            if (!parts.isEmpty()) candidate = QFileInfo(parts.first()).fileName();
        }
        if (!candidate.isEmpty() &&
            tinexus::common::try_restore_app_via_compositor(candidate.toStdString())) {
            tinexus::log::info("[DockBridge] Restored existing window for '{}' via comp-ctl", candidate.toStdString());
            if (m_model) m_model->activateApp(icon.appId);
            if (!m_reducedMotion) { icon.bounceSpring.reset(0.25, 0.0); requestAnimation(); }
            return;
        }
    }

    icon.needsAttention = false;
    if (m_model) {
        m_model->setNeedsAttention(icon.appId, false);
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    icon.isLaunching     = true;
    icon.launchStartMs   = nowMs;
    icon.lastBounceHopMs = nowMs;

    spawnApp(icon.exec);
    sendAppLaunchingIpc(!icon.appId.isEmpty() ? icon.appId : icon.exec);
    if (!m_reducedMotion) {
        icon.bounceSpring.reset(0.46, 0.0);
        requestAnimation();
    }
    emit iconsChanged();
}

void DockBridge::sendAppLaunchingIpc(const QString& appId) {
    if (appId.isEmpty()) return;
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) {
        tryConnectIpcd();
        return;
    }
    tinexus::ipcd::protocol::AppLaunchStartedPayload pld{};
    QByteArray utf8 = appId.toUtf8();
    std::strncpy(pld.app_id, utf8.constData(), sizeof(pld.app_id) - 1);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_LAUNCH_STARTED),
                 &pld, sizeof(pld));
    m_ipcSocket->flush();
}

void DockBridge::requestContextMenu(int index) {
    if (index < 0 || index >= static_cast<int>(m_icons.size())) return;
    const auto& icon = m_icons[static_cast<size_t>(index)];
    if (icon.iconType == QStringLiteral("separator")) return;

    DockItemData itemData;
    if (m_model) {
        itemData = m_model->getItemData(icon.appId);
    }
    if (itemData.appId.isEmpty()) {
        itemData.appId        = icon.appId;
        itemData.displayName  = icon.label;
        itemData.execCmd      = icon.exec;
        itemData.iconType     = icon.iconType;
        itemData.toplevelCount= icon.toplevelCount;
        itemData.badgeCount   = icon.badgeCount;
        if (icon.iconType == QStringLiteral("trash")) {
            itemData.kind = DockItemKind::TrashCan;
        } else {
            itemData.kind = (icon.toplevelCount > 0) ? DockItemKind::PinnedRunning : DockItemKind::PinnedApp;
        }
    }

    bool isPinned = m_model ? m_model->isPinned(icon.appId) : true;

    const double screenCenterX = icon.centerX;
    const double screenH = m_screenHeight > 0.0 ? m_screenHeight : 1080.0;
    const double dockPillTop = screenH - DOCK_BOT_MARGIN - pillHeight();
    const double iconScale = icon.scaleSpring.value + icon.bounceSpring.value;
    const double lift = (BASE_SIZE * iconScale - BASE_SIZE) + (icon.bounceSpring.value * 40.0);
    const double targetTopY = dockPillTop - lift - 8.0;

    tinexus::log::info("[DockBridge] requestContextMenu: index={} app='{}' center=({:.1f}, {:.1f})",
                       index, icon.appId.toStdString(), screenCenterX, targetTopY);

    if (m_menuPopup) {
        m_menuPopup->showMenu(index, screenCenterX, targetTopY, itemData, isPinned);
    }
}

void DockBridge::minimizeApp(const QString& appId) {
    if (m_model) {
        m_model->minimizeApp(appId);
    }
}

void DockBridge::closeApp(const QString& appId) {
    if (m_model) {
        m_model->closeApp(appId);
    }
}

void DockBridge::forceQuitApp(const QString& appId) {
    tinexus::log::info("[DockBridge] Force quitting app '{}'", appId.toStdString());
    closeApp(appId);

    QString binName = appId;
    if (binName.startsWith(tinexus::common::dbus::qapp_id::ShellPrefix())) {
        binName = binName.mid(tinexus::common::dbus::qapp_id::ShellPrefix().length());
    } else if (binName.contains(QLatin1Char('.'))) {
        binName = binName.section(QLatin1Char('.'), -1);
    }

    std::string target = binName.toStdString();
    std::vector<pid_t> killedPids;

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/proc", ec)) {
        if (!entry.is_directory()) continue;
        std::string dirName = entry.path().filename().string();
        if (dirName.empty() || !std::all_of(dirName.begin(), dirName.end(), ::isdigit)) {
            continue;
        }
        pid_t pid = std::stoi(dirName);
        if (pid <= 1 || pid == getpid()) continue;

        std::ifstream commFile(entry.path() / "comm");
        std::string comm;
        if (commFile >> comm) {
            if (comm == target) {
                ::kill(pid, SIGKILL);
                killedPids.push_back(pid);
                continue;
            }
        }

        auto exePath = fs::read_symlink(entry.path() / "exe", ec);
        if (!ec && exePath.filename().string() == target) {
            ::kill(pid, SIGKILL);
            killedPids.push_back(pid);
        }
    }

    if (!killedPids.empty()) {
        tinexus::log::info("[DockBridge] Force quit sent SIGKILL to {} process(es) for app '{}'",
                           killedPids.size(), appId.toStdString());
    } else {
        tinexus::log::info("[DockBridge] No processes found in /proc matching binary '{}' for app '{}'",
                           target, appId.toStdString());
    }
}

void DockBridge::onMenuActionTriggered(const QString& action, const QString& appId, const QVariantMap& params) {
    tinexus::log::info("[DockBridge] onMenuActionTriggered: action='{}' appId='{}'",
                       action.toStdString(), appId.toStdString());

    if (action == QStringLiteral("open")) {
        activateApp(appId);
    } else if (action == QStringLiteral("new_window")) {
        if (auto act = tinexus::common::DesktopEntryResolver::instance().find_new_window_action(appId.toStdString())) {
            if (!act->exec.empty()) {
                spawnApp(QString::fromStdString(act->exec));
            }
        }
    } else if (action == QStringLiteral("activate_window")) {
        if (params.contains(QStringLiteral("handle")) && m_model) {
            quintptr hVal = params.value(QStringLiteral("handle")).value<quintptr>();
            m_model->activateToplevel(reinterpret_cast<struct zwlr_foreign_toplevel_handle_v1*>(hVal));
        }
    } else if (action == QStringLiteral("hide_all")) {
        minimizeApp(appId);
    } else if (action == QStringLiteral("show_all")) {
        if (m_model) {
            auto item = m_model->getItemData(appId);
            for (const auto& t : item.toplevels) {
                if (m_model->tracker()) m_model->tracker()->setMinimized(t.handle, false);
            }
            m_model->activateApp(appId);
        }
    } else if (action == QStringLiteral("toggle_keep_in_dock")) {
        if (m_model) m_model->toggleKeepInDock(appId);
    } else if (action == QStringLiteral("remove_from_dock")) {
        if (m_model) m_model->removeFromDock(appId);
    } else if (action == QStringLiteral("quit")) {
        closeApp(appId);
    } else if (action == QStringLiteral("force_quit")) {
        forceQuitApp(appId);
    } else if (action == QStringLiteral("open_trash")) {
        spawnApp(QStringLiteral("tinexus-files trash://"));
    } else if (action == QStringLiteral("empty_trash")) {
        emptyTrash();
    } else if (action == QStringLiteral("toggle_autohide")) {
        toggleAutoHide();
    }
}

void DockBridge::loadSettingsConfig() {
    fs::path settingsPath = getSettingsConfigPath();
    if (!fs::exists(settingsPath)) return;

    std::ifstream in(settingsPath);
    if (!in.is_open()) return;

    bool sawHoverTitle = false;
    bool sawRunningIndicators = false;
    bool sawLegacyIndicators = false;
    bool legacyIndicators = true;

    std::string line;
    while (std::getline(in, line)) {
        auto hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        auto pos = line.find('=');
        if (pos == std::string::npos) continue;
        std::string key = line.substr(0, pos);
        std::string val = line.substr(pos + 1);

        auto b1 = key.find_first_not_of(" \t\r\n");
        if (b1 == std::string::npos) continue;
        key = key.substr(b1, key.find_last_not_of(" \t\r\n") - b1 + 1);
        auto b2 = val.find_first_not_of(" \t\r\n\"'");
        if (b2 == std::string::npos) val.clear();
        else val = val.substr(b2, val.find_last_not_of(" \t\r\n\"'") - b2 + 1);

        try {
            if (key == "dock_icon_size") {
                setIconSizeInternal(std::stoi(val));
            } else if (key == "dock_magnification") {
                setMagnifyEnabledInternal(val == "true" || val == "1");
            } else if (key == "dock_magnify_scale") {
                setMaxScaleInternal(std::stod(val));
            } else if (key == "dock_auto_hide") {
                m_autoHideEnabled = (val == "true" || val == "1");
                m_hasSettingsAutoHide = true;
            } else if (key == "dock_show_hover_title") {
                setShowHoverTitleInternal(val == "true" || val == "1");
                sawHoverTitle = true;
            } else if (key == "dock_show_running_indicators") {
                setShowIndicatorsInternal(val == "true" || val == "1");
                sawRunningIndicators = true;
            } else if (key == "dock_show_indicators") {
                legacyIndicators = (val == "true" || val == "1");
                sawLegacyIndicators = true;
            }
        } catch (...) {}
    }

    if (!sawHoverTitle) {
        setShowHoverTitleInternal(sawLegacyIndicators ? legacyIndicators : true);
    }
    if (!sawRunningIndicators) {
        setShowIndicatorsInternal(true);
    }
}

void DockBridge::loadConfig() {
    fs::path configPath = getDockConfigPath();
    if (fs::exists(configPath)) {
        std::ifstream in(configPath);
        if (!in.is_open()) {
            tinexus::log::warn("[DockBridge] Could not open config file '{}'", configPath.string());
        } else {
            std::string line;
            while (std::getline(in, line)) {
                auto pos = line.find('=');
                if (pos == std::string::npos) continue;
                std::string key = line.substr(0, pos);
                std::string val = line.substr(pos + 1);

                key.erase(0, key.find_first_not_of(" \t"));
                key.erase(key.find_last_not_of(" \t") + 1);
                val.erase(0, val.find_first_not_of(" \t\"'"));
                val.erase(val.find_last_not_of(" \t\"'") + 1);

                if (key == "auto_hide") {
                    m_autoHideEnabled = (val == "true" || val == "1");
                    tinexus::log::info("[DockBridge] Loaded auto_hide={} from {}", m_autoHideEnabled, configPath.string());
                }
            }
        }
    } else {
        tinexus::log::info("[DockBridge] No dock.toml found at '{}' — using defaults", configPath.string());
    }

    loadSettingsConfig();
}

void DockBridge::emptyTrash() {
    tinexus::log::info("[DockBridge] Emptying trash via native filesystem API");
    const char* home = std::getenv("HOME");
    fs::path base = home ? fs::path(home) : fs::path("/tmp");
    auto trash_dir = base / ".local/share/Trash";
    std::error_code ec;
    fs::remove_all(trash_dir / "files", ec);
    fs::create_directories(trash_dir / "files", ec);
    fs::remove_all(trash_dir / "info", ec);
    fs::create_directories(trash_dir / "info", ec);
    updateTrashBadge();
}

void DockBridge::updateTrashBadge() {
    QString trashPath = QDir::homePath() + QStringLiteral("/.local/share/Trash/files");
    QDir dir(trashPath);
    int count = 0;
    if (dir.exists()) {
        count = static_cast<int>(dir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).count());
    }
    setBadgeCount(QStringLiteral("__trash__"), static_cast<uint32_t>(count));
    if (m_model) {
        m_model->setBadgeCount(QStringLiteral("__trash__"), static_cast<uint32_t>(count));
    }
    tinexus::log::info("[DockBridge] Trash badge count updated to {}", count);
}

void DockBridge::pinApp(const QString& appId) {
    if (m_model) {
        m_model->pinApp(appId);
    }
}

void DockBridge::requestAttention(const QString& appId) {
    tinexus::log::info("[DockBridge] Attention requested for app '{}'", appId.toStdString());
    for (size_t i = 0; i < m_icons.size(); ++i) {
        auto& icon = m_icons[i];
        if (icon.appId == appId || icon.appId.endsWith(appId) || appId.endsWith(icon.appId)) {
            icon.needsAttention = true;
            if (!m_reducedMotion) {
                icon.bounceSpring.reset(0.50, 0.0);
                requestAnimation();
            }
            break;
        }
    }
    if (m_model) {
        m_model->setNeedsAttention(appId, true);
    }
    emit iconsChanged();
}

void DockBridge::saveConfig() {
    if (m_model) {
        m_model->setAutoHideEnabled(m_autoHideEnabled);
    } else {
        fs::path configPath = getDockConfigPath();
        std::error_code ec;
        fs::create_directories(configPath.parent_path(), ec);

        fs::path tmpPath = configPath;
        tmpPath += ".tmp." + std::to_string(getpid());

        {
            std::ofstream out(tmpPath, std::ios::trunc);
            if (!out.is_open()) {
                tinexus::log::error("[DockBridge] Failed to create temp config file '{}'", tmpPath.string());
                return;
            }
            out << "# Tinexus Dock Configuration\n";
            out << "[dock]\n";
            out << "auto_hide = " << (m_autoHideEnabled ? "true" : "false") << "\n";
            out.flush();
        }

        fs::rename(tmpPath, configPath, ec);
        if (ec) {
            tinexus::log::error("[DockBridge] Failed to atomically rename '{}' to '{}': {}",
                                tmpPath.string(), configPath.string(), ec.message());
        } else {
            tinexus::log::info("[DockBridge] Persisted config (auto_hide={}) to '{}'",
                               m_autoHideEnabled, configPath.string());
        }
    }
}

void DockBridge::spawnApp(const QString& execCmd) {
    tinexus::log::info("[DockBridge] Spawning app: '{}'", execCmd.toStdString());
    QStringList parts = QProcess::splitCommand(execCmd);
    if (parts.isEmpty()) return;
    QString prog = parts.takeFirst();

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
    enrichEnvironmentWithRuntime(env);
    QString pathEnv = env.value(QStringLiteral("PATH"));
    if (pathEnv.isEmpty()) {
        env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"));
    }
    proc.setProcessEnvironment(env);
    proc.setProgram(prog);
    proc.setArguments(parts);
    const QString home = QDir::homePath();
    proc.setWorkingDirectory(!home.isEmpty() ? home : QStringLiteral("/"));
    bool started = proc.startDetached();
    tinexus::log::info("[DockBridge] App '{}' startDetached result: {}", prog.toStdString(), started);
}

void DockBridge::updateIconState(const QString& appId, DockIconAppState state) {
    const double elevScale = (m_maxScale > 1.01) ? m_maxScale : MAX_SCALE;
    bool needAnim = false;
    for (size_t i = 0; i < m_icons.size(); ++i) {
        auto& icon = m_icons[i];
        if (icon.appId == appId) {
            icon.appState = state;
            if (state != DockIconAppState::NotRunning) {
                icon.isLaunching = false;
            }
            if (icon.iconType != QStringLiteral("separator")) {
                const bool isHovered = (static_cast<int>(i) == m_hoveredIndex && m_magnifyEnabled);
                const double target = (state == DockIconAppState::RunningFocused || isHovered) ? elevScale : 1.0;
                icon.scaleSpring.target = target;
                if (m_reducedMotion) {
                    icon.scaleSpring.value = target;
                    icon.scaleSpring.velocity = 0.0;
                } else {
                    needAnim = true;
                }
            }
            emit iconsChanged();
            if (m_dockAdaptor) {
                emit m_dockAdaptor->AppStateChanged(appId, static_cast<int>(state));
            }
            break;
        }
    }
    if (needAnim) {
        requestAnimation();
    }
}

void DockBridge::setupDBus() {
    m_dockAdaptor = new DockAdaptor(this);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.registerService(tinexus::common::dbus::qservice::Dock());
        bus.registerService(tinexus::common::dbus::qservice::legacy::Dock());
        bus.registerObject(tinexus::common::dbus::qpath::Dock(), this);
        bus.registerObject(QStringLiteral("/Dock"), this);
        bus.registerObject(tinexus::common::dbus::qpath::legacy::Dock(), this);

        // Subscribe to compositor notifications if compositor emits D-Bus signals
        bus.connect(
            tinexus::common::dbus::qservice::Compositor(),
            tinexus::common::dbus::qpath::Compositor(),
            tinexus::common::dbus::qinterface::Compositor(),
            QStringLiteral("WindowMinimized"),
            this,
            SLOT(onDBusNotifyMinimized(QString, qulonglong))
        );
        bus.connect(
            tinexus::common::dbus::qservice::Compositor(),
            tinexus::common::dbus::qpath::Compositor(),
            tinexus::common::dbus::qinterface::Compositor(),
            QStringLiteral("WindowRestored"),
            this,
            SLOT(onDBusNotifyRestored(QString, qulonglong))
        );
        bus.connect(
            tinexus::common::dbus::qservice::Compositor(),
            tinexus::common::dbus::qpath::Compositor(),
            tinexus::common::dbus::qinterface::Compositor(),
            QStringLiteral("FocusChanged"),
            this,
            SLOT(onDBusNotifyFocusChanged(QString, bool))
        );
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(onSettingsConfigChanged(QString,QDBusVariant)));
        bus.connect(QString(), tinexus::common::dbus::qpath::Settings(), tinexus::common::dbus::qinterface::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ConfigChanged"), this, SLOT(onSettingsConfigChanged(QString,QDBusVariant)));
        bus.connect(QString(), tinexus::common::dbus::qpath::legacy::Settings(), tinexus::common::dbus::qinterface::legacy::Settings(),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        tinexus::log::info("[DockBridge] Registered on session D-Bus as {} at {}",
                           tinexus::common::dbus::service::Dock,
                           tinexus::common::dbus::path::Dock);
    } else {
        tinexus::log::warn("[DockBridge] Session D-Bus not connected — running in standalone mode");
    }
}

void DockBridge::onSettingsConfigChanged(const QString& key, const QDBusVariant& value) {
    const QString lower = key.trimmed().toLower();
    const QVariant val = value.variant();
    if (lower == QStringLiteral("dock_icon_size")) {
        bool ok = false;
        const int sz = val.toInt(&ok);
        if (ok) setIconSizeInternal(sz);
    } else if (lower == QStringLiteral("dock_magnification")) {
        setMagnifyEnabledInternal(val.toBool());
    } else if (lower == QStringLiteral("dock_magnify_scale")) {
        bool ok = false;
        const double sc = val.toDouble(&ok);
        if (ok) setMaxScaleInternal(sc);
    } else if (lower == QStringLiteral("dock_auto_hide")) {
        applyAutoHideFromSettings(val.toBool());
    } else if (lower == QStringLiteral("dock_show_hover_title")) {
        setShowHoverTitleInternal(val.toBool());
    } else if (lower == QStringLiteral("dock_show_running_indicators")) {
        setShowIndicatorsInternal(val.toBool());
    } else if (lower == QStringLiteral("dock_show_indicators")) {
        setShowHoverTitleInternal(val.toBool());
    } else if (lower == QStringLiteral("all")) {
        loadSettingsConfig();
        reloadAppearance();
    } else {
        reloadAppearance();
    }
}

void DockBridge::sendRaiseAndFocus(const QString& appId) {
    if (m_model) {
        m_model->activateApp(appId);
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            tinexus::common::dbus::qservice::Compositor(),
            tinexus::common::dbus::qpath::Compositor(),
            tinexus::common::dbus::qinterface::Compositor(),
            QStringLiteral("RaiseAndFocus")
        );
        msg << appId;
        bus.send(msg);
    }
}

void DockBridge::onDBusNotifyMinimized(const QString& appId, qulonglong surfaceId) {
    Q_UNUSED(surfaceId);
    updateIconState(appId, DockIconAppState::Minimized);
}

void DockBridge::onDBusNotifyRestored(const QString& appId, qulonglong surfaceId) {
    Q_UNUSED(surfaceId);
    updateIconState(appId, DockIconAppState::RunningFocused);
}

void DockBridge::onDBusNotifyFocusChanged(const QString& appId, bool isFocused) {
    if (isFocused) {
        updateIconState(appId, DockIconAppState::RunningFocused);
        for (auto& icon : m_icons) {
            if (icon.appId != appId && icon.appState == DockIconAppState::RunningFocused) {
                updateIconState(icon.appId, DockIconAppState::RunningBg);
            }
        }
        if (m_model) {
            m_model->onFocusChanged(appId);
        }
    } else {
        updateIconState(appId, DockIconAppState::RunningBg);
    }
}

void DockBridge::onDBusNotifyAppStarted(const QString& appId, qulonglong surfaceId) {
    Q_UNUSED(surfaceId);
    updateIconState(appId, DockIconAppState::RunningFocused);
    if (m_model) {
        m_model->onToplevelAdded(appId);
        m_model->onFocusChanged(appId);
    }
}

void DockBridge::onDBusNotifyAppClosed(const QString& appId, qulonglong surfaceId) {
    Q_UNUSED(surfaceId);
    updateIconState(appId, DockIconAppState::NotRunning);
    if (m_model) {
        m_model->onToplevelRemoved(appId);
    }
}

void DockBridge::onDBusQueryIconPosition(const QString& appId) {
    sendIconPosition(appId);
}

void DockBridge::queryIconPosition(const QString& appId, int& x, int& y, int& w, int& h) const {
    x = y = w = h = 0;
    const std::string queryCan = tinexus::common::get_canonical_app_id(appId.toStdString());
    const int n = static_cast<int>(m_minimizedGroups.size());
    if (n <= 0) return;

    const double chipH = restInTrayChipHeight();
    const double slotW = chipH + 4.0;
    constexpr double chipGap = 8.0;
    const double trayH = chipH + 14.0;
    const double rowW = static_cast<double>(n) * slotW + static_cast<double>(n - 1) * chipGap;
    const double rowStartX = (m_windowWidth - rowW) * 0.5;
    const double chipY = m_screenY + m_screenHeight - trayH - DOCK_BOT_MARGIN + 7.0;

    for (int i = 0; i < n; ++i) {
        const QVariantMap gm = m_minimizedGroups.at(i).toMap();
        const QString gAppId = gm.value(QStringLiteral("appId")).toString();
        const std::string gCan = tinexus::common::get_canonical_app_id(gAppId.toStdString());
        if (gAppId == appId || gAppId.compare(appId, Qt::CaseInsensitive) == 0 ||
            (!queryCan.empty() && queryCan == gCan)) {
            x = static_cast<int32_t>(std::lround(m_screenX + rowStartX + static_cast<double>(i) * (slotW + chipGap)));
            y = static_cast<int32_t>(std::lround(chipY));
            w = static_cast<int32_t>(std::lround(slotW));
            h = static_cast<int32_t>(std::lround(chipH));
            return;
        }
    }
}

void DockBridge::setupIpcdClient() {
    if (m_ipcSocket) return;
    m_ipcSocket = new QLocalSocket(this);
    m_ipcSocket->setReadBufferSize(65536);
    connect(m_ipcSocket, &QLocalSocket::connected, this, &DockBridge::onIpcdConnected);
    connect(m_ipcSocket, &QLocalSocket::readyRead, this, &DockBridge::onIpcdReadyRead);
    auto scheduleReconnect = [this]() {
        if (!m_ipcReconnectTimer.isActive()) {
            m_ipcReconnectTimer.start(m_ipcBackoffMs);
            m_ipcBackoffMs = std::min(m_ipcBackoffMs * 2, 30000);
        }
    };
    connect(m_ipcSocket, &QLocalSocket::disconnected, this, [this, scheduleReconnect]() {
        m_ipcReadBuf.clear();
        m_lastSentIconCoords.clear();
        m_lastSentBlurRadius = -1.0;
        scheduleReconnect();
    });
    connect(m_ipcSocket, &QLocalSocket::errorOccurred, this, [scheduleReconnect](QLocalSocket::LocalSocketError) {
        scheduleReconnect();
    });

    m_ipcBackoffMs = 500;
    m_ipcReconnectTimer.setInterval(m_ipcBackoffMs);
    m_ipcReconnectTimer.setSingleShot(true);
    connect(&m_ipcReconnectTimer, &QTimer::timeout, this, &DockBridge::tryConnectIpcd);
    tryConnectIpcd();
}

void DockBridge::tryConnectIpcd() {
    if (!m_ipcSocket) return;
    if (m_ipcSocket->state() == QLocalSocket::ConnectedState ||
        m_ipcSocket->state() == QLocalSocket::ConnectingState) {
        return;
    }
    const QString sockPath = QString::fromStdString(tinexus::common::RuntimePaths::get_ipc_socket_path());
    m_ipcSocket->connectToServer(sockPath);
}

void DockBridge::onIpcdConnected() {
    m_ipcReconnectTimer.stop();
    m_ipcBackoffMs = 500;
    m_ipcReadBuf.clear();
    m_lastSentIconCoords.clear();

    const uint16_t topic = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_QUERY_ICON_POSITION);
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::MessageType::SYS_SUBSCRIBE_TOPIC),
                 &topic, sizeof(topic));

    sendAllIconPositions();
    if (m_lastSentBlurRadius > 0.0) {
        const double r = m_lastSentBlurRadius;
        m_lastSentBlurRadius = -1.0;
        publishBlurRegion(m_lastSentBlurRect.x(), m_lastSentBlurRect.y(),
                          m_lastSentBlurRect.width(), m_lastSentBlurRect.height(),
                          r, m_lastSentBlurVisible);
    }
    tinexus::log::info("[DockBridge] Connected to ipcd socket for icon & blur sync");
}

void DockBridge::onIpcdReadyRead() {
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

        if (hdr.msg_type == static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_QUERY_ICON_POSITION) &&
            hdr.payload_len >= sizeof(tinexus::ipcd::protocol::DockQueryIconPositionPayload)) {
            tinexus::ipcd::protocol::DockQueryIconPositionPayload req{};
            std::memcpy(&req, m_ipcReadBuf.constData() + kHdrSize, sizeof(req));
            char safeId[129]{};
            std::memcpy(safeId, req.app_id, sizeof(req.app_id));
            if (safeId[0] != '\0') {
                sendIconPosition(QString::fromUtf8(safeId));
            }
        }
        m_ipcReadBuf.remove(0, frameSize);
    }
}

void DockBridge::sendIpcFrame(uint16_t msgType, const void* payload, uint32_t payloadLen) {
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) return;
    tinexus::ipcd::protocol::Header hdr{};
    hdr.magic       = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    hdr.version     = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    hdr.msg_type    = msgType;
    hdr.sequence_id = ++m_ipcSeq;
    hdr.payload_len = payloadLen;

    QByteArray frame;
    frame.resize(static_cast<qsizetype>(sizeof(hdr) + payloadLen));
    std::memcpy(frame.data(), &hdr, sizeof(hdr));
    if (payloadLen > 0 && payload != nullptr) {
        std::memcpy(frame.data() + sizeof(hdr), payload, payloadLen);
    }
    m_ipcSocket->write(frame);
}

void DockBridge::sendIconPosition(const QString& appId) {
    int x = 0, y = 0, w = 0, h = 0;
    queryIconPosition(appId, x, y, w, h);
    if (w <= 0 || h <= 0) return;

    tinexus::ipcd::protocol::DockIconPositionPayload pld{};
    const QByteArray idUtf8 = appId.toUtf8();
    const size_t n = std::min(static_cast<size_t>(idUtf8.size()), sizeof(pld.app_id) - 1);
    std::memcpy(pld.app_id, idUtf8.constData(), n);
    pld.app_id[n] = '\0';
    pld.x = x;
    pld.y = y;
    pld.w = w;
    pld.h = h;
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_ICON_POSITION),
                 &pld, sizeof(pld));
}

void DockBridge::sendAllIconPositions() {
    if (!m_ipcSocket || m_ipcSocket->state() != QLocalSocket::ConnectedState) return;

    const int n = static_cast<int>(m_minimizedGroups.size());
    const double chipH = restInTrayChipHeight();
    const double slotW = chipH + 4.0;
    constexpr double chipGap = 8.0;
    const double trayH = chipH + 14.0;
    const double rowW = (n > 0)
        ? (static_cast<double>(n) * slotW + static_cast<double>(n - 1) * chipGap)
        : 0.0;
    const double rowStartX = (m_windowWidth - rowW) * 0.5;
    const double chipY = m_screenY + m_screenHeight - trayH - DOCK_BOT_MARGIN + 7.0;

    std::unordered_map<std::string, QRect> nextSent;
    nextSent.reserve(static_cast<size_t>(std::max(0, n)));

    for (int i = 0; i < n; ++i) {
        const QVariantMap gm = m_minimizedGroups.at(i).toMap();
        const QString appId = gm.value(QStringLiteral("appId")).toString();
        if (appId.isEmpty()) continue;
        const int32_t x = static_cast<int32_t>(std::lround(m_screenX + rowStartX + static_cast<double>(i) * (slotW + chipGap)));
        const int32_t y = static_cast<int32_t>(std::lround(chipY));
        const int32_t w = static_cast<int32_t>(std::lround(slotW));
        const int32_t h = static_cast<int32_t>(std::lround(chipH));
        if (w <= 0 || h <= 0) continue;

        const QRect cur(x, y, w, h);
        const std::string key = appId.toStdString();
        nextSent[key] = cur;

        auto it = m_lastSentIconCoords.find(key);
        if (it != m_lastSentIconCoords.end() && it->second == cur) continue;

        tinexus::ipcd::protocol::DockIconPositionPayload pld{};
        const QByteArray idUtf8 = appId.toUtf8();
        const size_t copyLen = std::min(static_cast<size_t>(idUtf8.size()), sizeof(pld.app_id) - 1);
        std::memcpy(pld.app_id, idUtf8.constData(), copyLen);
        pld.app_id[copyLen] = '\0';
        pld.x = x;
        pld.y = y;
        pld.w = w;
        pld.h = h;
        sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_ICON_POSITION),
                     &pld, sizeof(pld));
    }

    // Clear removed RestInTray chips from compositor cache
    for (const auto& [oldKey, oldRect] : m_lastSentIconCoords) {
        (void)oldRect;
        if (nextSent.find(oldKey) != nextSent.end()) continue;
        tinexus::ipcd::protocol::DockIconPositionPayload pld{};
        const size_t copyLen = std::min(oldKey.size(), sizeof(pld.app_id) - 1);
        std::memcpy(pld.app_id, oldKey.data(), copyLen);
        pld.app_id[copyLen] = '\0';
        pld.x = 0;
        pld.y = 0;
        pld.w = 0;
        pld.h = 0;
        sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_ICON_POSITION),
                     &pld, sizeof(pld));
    }

    m_lastSentIconCoords = std::move(nextSent);
}

void DockBridge::publishBlurRegion(int x, int y, int w, int h, double cornerRadius, bool visible) {
    const QRect rect(x, y, w, h);
    if (m_lastSentBlurRect == rect &&
        std::abs(m_lastSentBlurRadius - cornerRadius) < 0.1 &&
        m_lastSentBlurVisible == visible) {
        return;
    }
    m_lastSentBlurRect = rect;
    m_lastSentBlurRadius = cornerRadius;
    m_lastSentBlurVisible = visible;

    tinexus::ipcd::protocol::DockBlurRegionPayload pld{};
    pld.x = x;
    pld.y = y;
    pld.w = w;
    pld.h = h;
    pld.corner_radius = static_cast<float>(cornerRadius);
    pld.visible = visible ? 1 : 0;
    sendIpcFrame(static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_BLUR_REGION),
                 &pld, sizeof(pld));
}

QStringList DockBridge::runningApps() const {
    QStringList list;
    for (const auto& icon : m_icons) {
        if (icon.appState != DockIconAppState::NotRunning) {
            list.append(icon.appId);
        }
    }
    return list;
}

QString DockBridge::focusedApp() const {
    if (m_model) {
        for (const auto& item : m_model->mergedItems()) {
            if (item.appState == DockAppState::RunningFocused) {
                return item.appId;
            }
        }
    }
    for (const auto& icon : m_icons) {
        if (icon.appState == DockIconAppState::RunningFocused) {
            return icon.appId;
        }
    }
    return {};
}

uint DockBridge::totalBadgeCount() const {
    uint total = 0;
    for (const auto& [_, count] : m_badgeMap) {
        total += count;
    }
    if (total == 0) {
        for (const auto& icon : m_icons) {
            total += icon.badgeCount;
        }
    }
    return total;
}

uint DockBridge::badgeCount(const QString& appId) const {
    auto it = m_badgeMap.find(appId.toStdString());
    if (it != m_badgeMap.end()) return it->second;
    for (const auto& icon : m_icons) {
        if (icon.appId == appId) return icon.badgeCount;
    }
    return 0u;
}

QVariantMap DockBridge::badgeCounts() const {
    QVariantMap map;
    for (const auto& [app, count] : m_badgeMap) {
        if (count > 0) map.insert(QString::fromStdString(app), count);
    }
    for (const auto& icon : m_icons) {
        if (icon.badgeCount > 0 && !map.contains(icon.appId)) {
            map.insert(icon.appId, icon.badgeCount);
        }
    }
    return map;
}

void DockBridge::setBadgeCount(const QString& appId, uint count) {
    m_badgeMap[appId.toStdString()] = count;
    for (auto& icon : m_icons) {
        if (icon.appId == appId) {
            icon.badgeCount = count;
            emit iconsChanged();
            break;
        }
    }
    if (m_model) {
        m_model->setBadgeCount(appId, count);
    }
}

void DockBridge::restoreWindow(const QString& appId) {
    for (auto& icon : m_icons) {
        if (icon.appId == appId) {
            if (m_model) m_model->activateApp(appId);
            updateIconState(appId, DockIconAppState::RunningFocused);
            break;
        }
    }
}

void DockBridge::raiseApp(const QString& appId) {
    sendRaiseAndFocus(appId);
}

} // namespace tinexus::dock

#include "moc_DockBridge.cpp"
