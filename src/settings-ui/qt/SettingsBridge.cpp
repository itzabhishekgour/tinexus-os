// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsBridge.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/AtomicFile.hpp>
#include <common/logger.hpp>
#include <common/DBusNames.hpp>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusVariant>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>

namespace tinexus::settings_ui {

SettingsBridge::SettingsBridge(QObject* parent)
    : QObject(parent)
{
    initControllers();
    loadConfig();
    initDbusClient();
}

SettingsBridge::~SettingsBridge() = default;

void SettingsBridge::initControllers() {
    m_display = std::make_unique<DisplayController>(this);
    m_audio = std::make_unique<AudioController>(this);
    m_network = std::make_unique<NetworkController>(this);
    m_personalization = std::make_unique<PersonalizationController>(this);
    m_system = std::make_unique<SystemController>(this);
    m_about = std::make_unique<AboutController>(this);
    m_privacy = std::make_unique<PrivacyController>(this);
    m_search = std::make_unique<SearchController>(this);
    m_bluetooth = std::make_unique<BluetoothController>(this);
    m_users = std::make_unique<UsersController>(this);
    m_shortcuts = std::make_unique<ShortcutsController>(this);
    m_dock = std::make_unique<DockController>(this);
    m_dateTime = std::make_unique<DateTimeController>(this);

    // Display
    connect(m_display.get(), &DisplayController::displayScaleIndexChanged, this, &SettingsBridge::displayScaleIndexChanged);
    connect(m_display.get(), &DisplayController::brightnessChanged, this, &SettingsBridge::brightnessChanged);
    connect(m_display.get(), &DisplayController::nightLightChanged, this, &SettingsBridge::nightLightChanged);
    connect(m_display.get(), &DisplayController::nightLightTempChanged, this, &SettingsBridge::nightLightTempChanged);
    connect(m_display.get(), &DisplayController::vrrEnabledChanged, this, &SettingsBridge::vrrEnabledChanged);
    connect(m_display.get(), &DisplayController::compositorInfoChanged, this, &SettingsBridge::compositorInfoChanged);
    connect(m_display.get(), &DisplayController::displayHardwareChanged, this, &SettingsBridge::displayHardwareChanged);
    connect(m_display.get(), &DisplayController::confirmStateChanged, this, &SettingsBridge::displayConfirmStateChanged);
    connect(m_display.get(), &DisplayController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_display.get(), &DisplayController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Audio
    connect(m_audio.get(), &AudioController::volumeChanged, this, &SettingsBridge::volumeChanged);
    connect(m_audio.get(), &AudioController::mutedChanged, this, &SettingsBridge::mutedChanged);
    connect(m_audio.get(), &AudioController::outputDevicesChanged, this, &SettingsBridge::outputDevicesChanged);
    connect(m_audio.get(), &AudioController::outputDeviceChanged, this, &SettingsBridge::outputDeviceChanged);
    connect(m_audio.get(), &AudioController::inputVolumeChanged, this, &SettingsBridge::inputVolumeChanged);
    connect(m_audio.get(), &AudioController::inputMutedChanged, this, &SettingsBridge::inputMutedChanged);
    connect(m_audio.get(), &AudioController::inputDevicesChanged, this, &SettingsBridge::inputDevicesChanged);
    connect(m_audio.get(), &AudioController::inputDeviceChanged, this, &SettingsBridge::inputDeviceChanged);
    connect(m_audio.get(), &AudioController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_audio.get(), &AudioController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Personalization
    connect(m_personalization.get(), &PersonalizationController::accentIndexChanged, this, &SettingsBridge::accentIndexChanged);
    connect(m_personalization.get(), &PersonalizationController::accentColorChanged, this, &SettingsBridge::accentColorChanged);
    connect(m_personalization.get(), &PersonalizationController::themeModeChanged, this, &SettingsBridge::themeModeChanged);
    connect(m_personalization.get(), &PersonalizationController::fontSizeIndexChanged, this, &SettingsBridge::fontSizeIndexChanged);
    connect(m_personalization.get(), &PersonalizationController::alttabStyleChanged, this, &SettingsBridge::alttabStyleChanged);
    connect(m_personalization.get(), &PersonalizationController::reducedMotionChanged, this, &SettingsBridge::reducedMotionChanged);
    connect(m_personalization.get(), &PersonalizationController::wallpaperModeChanged, this, &SettingsBridge::wallpaperModeChanged);
    connect(m_personalization.get(), &PersonalizationController::selectedWallpaperIndexChanged, this, &SettingsBridge::selectedWallpaperIndexChanged);
    connect(m_personalization.get(), &PersonalizationController::wallpapersChanged, this, &SettingsBridge::wallpapersChanged);
    connect(m_personalization.get(), &PersonalizationController::wallpaperPickerChanged, this, &SettingsBridge::wallpaperPickerChanged);
    connect(m_personalization.get(), &PersonalizationController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_personalization.get(), &PersonalizationController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Network
    connect(m_network.get(), &NetworkController::wifiEnabledChanged, this, &SettingsBridge::wifiEnabledChanged);
    connect(m_network.get(), &NetworkController::isScanningChanged, this, &SettingsBridge::isScanningChanged);
    connect(m_network.get(), &NetworkController::isConnectingChanged, this, &SettingsBridge::isConnectingChanged);
    connect(m_network.get(), &NetworkController::connectedSsidChanged, this, &SettingsBridge::connectedSsidChanged);
    connect(m_network.get(), &NetworkController::connectingSsidChanged, this, &SettingsBridge::connectingSsidChanged);
    connect(m_network.get(), &NetworkController::ipAddressChanged, this, &SettingsBridge::ipAddressChanged);
    connect(m_network.get(), &NetworkController::activeInterfaceChanged, this, &SettingsBridge::activeInterfaceChanged);
    connect(m_network.get(), &NetworkController::statusMessageChanged, this, &SettingsBridge::statusMessageChanged);
    connect(m_network.get(), &NetworkController::connectedSignalBarsChanged, this, &SettingsBridge::connectedSignalBarsChanged);
    connect(m_network.get(), &NetworkController::networkInterfacesChanged, this, &SettingsBridge::networkInterfacesChanged);
    connect(m_network.get(), &NetworkController::ethernetDevicesChanged, this, &SettingsBridge::ethernetDevicesChanged);
    connect(m_network.get(), &NetworkController::wifiNetworksChanged, this, &SettingsBridge::wifiNetworksChanged);
    connect(m_network.get(), &NetworkController::savedWifiNetworksChanged, this, &SettingsBridge::savedWifiNetworksChanged);
    connect(m_network.get(), &NetworkController::wifiDetailsChanged, this, &SettingsBridge::wifiDetailsChanged);
    connect(m_network.get(), &NetworkController::askToJoinModeChanged, this, &SettingsBridge::askToJoinModeChanged);
    connect(m_network.get(), &NetworkController::proxyStateChanged, this, &SettingsBridge::proxyStateChanged);
    connect(m_network.get(), &NetworkController::proxyTestHostChanged, this, &SettingsBridge::proxyTestHostChanged);
    connect(m_network.get(), &NetworkController::proxyTestChanged, this, &SettingsBridge::proxyTestChanged);
    connect(m_network.get(), &NetworkController::proxyApplyChanged, this, &SettingsBridge::proxyApplyChanged);
    connect(m_network.get(), &NetworkController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_network.get(), &NetworkController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Bluetooth
    connect(m_bluetooth.get(), &BluetoothController::bluetoothStateChanged, this, &SettingsBridge::bluetoothStateChanged);
    connect(m_bluetooth.get(), &BluetoothController::devicesChanged, this, &SettingsBridge::bluetoothDevicesChanged);
    connect(m_bluetooth.get(), &BluetoothController::pairPromptChanged, this, &SettingsBridge::bluetoothPairPromptChanged);
    connect(m_bluetooth.get(), &BluetoothController::toastRequested, this, &SettingsBridge::toastNotification);

    // System & Power
    connect(m_system.get(), &SystemController::screenTimeoutMinChanged, this, &SettingsBridge::screenTimeoutMinChanged);
    connect(m_system.get(), &SystemController::sleepAfterMinChanged, this, &SettingsBridge::sleepAfterMinChanged);
    connect(m_system.get(), &SystemController::powerProfileIndexChanged, this, &SettingsBridge::powerProfileIndexChanged);
    connect(m_system.get(), &SystemController::batteryPctModeChanged, this, &SettingsBridge::batteryPctModeChanged);
    connect(m_system.get(), &SystemController::lockOnSleepChanged, this, &SettingsBridge::lockOnSleepChanged);
    connect(m_system.get(), &SystemController::pamAuthChanged, this, &SettingsBridge::pamAuthChanged);
    connect(m_system.get(), &SystemController::clipboardHistorySizeChanged, this, &SettingsBridge::clipboardHistorySizeChanged);
    connect(m_system.get(), &SystemController::clipboardHistoryCountChanged, this, &SettingsBridge::clipboardHistoryCountChanged);
    connect(m_system.get(), &SystemController::batteryStatusChanged, this, &SettingsBridge::batteryStatusChanged);
    connect(m_system.get(), &SystemController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_system.get(), &SystemController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Shortcuts
    connect(m_shortcuts.get(), &ShortcutsController::shortcutsChanged, this, &SettingsBridge::shortcutsChanged);
    connect(m_shortcuts.get(), &ShortcutsController::recordingChanged, this, &SettingsBridge::shortcutRecordingChanged);
    connect(m_shortcuts.get(), &ShortcutsController::numLockStartupChanged, this, &SettingsBridge::numLockStartupChanged);
    connect(m_shortcuts.get(), &ShortcutsController::disableWhileTypingChanged, this, &SettingsBridge::disableWhileTypingChanged);
    connect(m_shortcuts.get(), &ShortcutsController::settingModified, this, &SettingsBridge::syncSettingToDaemon);
    connect(m_shortcuts.get(), &ShortcutsController::toastRequested, this, &SettingsBridge::toastNotification);

    // Privacy
    connect(m_privacy.get(), &PrivacyController::unverifiedAppsChanged, this, &SettingsBridge::unverifiedAppsChanged);
    connect(m_privacy.get(), &PrivacyController::securityPolicyChanged, this, &SettingsBridge::securityPolicyChanged);
    connect(m_privacy.get(), &PrivacyController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_privacy.get(), &PrivacyController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Users
    connect(m_users.get(), &UsersController::usersChanged, this, &SettingsBridge::systemUsersChanged);
    connect(m_users.get(), &UsersController::userProfileUpdated, m_about.get(), &AboutController::refreshUserInfo);
    connect(m_users.get(), &UsersController::toastRequested, this, &SettingsBridge::toastNotification);

    // About & User
    connect(m_about.get(), &AboutController::aboutInfoChanged, this, &SettingsBridge::aboutInfoChanged);
    connect(m_about.get(), &AboutController::systemReportChanged, this, &SettingsBridge::systemReportChanged);
    connect(m_about.get(), &AboutController::updateStateChanged, this, &SettingsBridge::updateStateChanged);
    connect(m_about.get(), &AboutController::userInfoChanged, this, &SettingsBridge::userInfoChanged);
    connect(m_about.get(), &AboutController::toastRequested, this, &SettingsBridge::toastNotification);

    // Search
    connect(m_search.get(), &SearchController::searchQueryChanged, this, &SettingsBridge::searchQueryChanged);
    connect(m_search.get(), &SearchController::searchResultsChanged, this, &SettingsBridge::searchResultsChanged);

    // Dock
    connect(m_dock.get(), &DockController::dockIconSizeChanged, this, &SettingsBridge::dockIconSizeChanged);
    connect(m_dock.get(), &DockController::dockMagnificationChanged, this, &SettingsBridge::dockMagnificationChanged);
    connect(m_dock.get(), &DockController::dockMagnifyScaleChanged, this, &SettingsBridge::dockMagnifyScaleChanged);
    connect(m_dock.get(), &DockController::dockAutoHideChanged, this, &SettingsBridge::dockAutoHideChanged);
    connect(m_dock.get(), &DockController::dockShowHoverTitleChanged, this, &SettingsBridge::dockShowHoverTitleChanged);
    connect(m_dock.get(), &DockController::dockShowRunningIndicatorsChanged, this, &SettingsBridge::dockShowRunningIndicatorsChanged);
    connect(m_dock.get(), &DockController::dockShowIndicatorsChanged, this, &SettingsBridge::dockShowIndicatorsChanged);
    connect(m_dock.get(), &DockController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_dock.get(), &DockController::settingModified, this, &SettingsBridge::syncSettingToDaemon);

    // Date & Time
    connect(m_dateTime.get(), &DateTimeController::clockTicked, this, &SettingsBridge::dateTimeClockTicked);
    connect(m_dateTime.get(), &DateTimeController::stateChanged, this, &SettingsBridge::dateTimeStateChanged);
    connect(m_dateTime.get(), &DateTimeController::clock24hChanged, this, &SettingsBridge::clock24hChanged);
    connect(m_dateTime.get(), &DateTimeController::syncStateChanged, this, &SettingsBridge::dateTimeSyncStateChanged);
    connect(m_dateTime.get(), &DateTimeController::timezoneFilterChanged, this, &SettingsBridge::timezoneFilterChanged);
    connect(m_dateTime.get(), &DateTimeController::toastRequested, this, &SettingsBridge::toastNotification);
    connect(m_dateTime.get(), &DateTimeController::settingModified, this, &SettingsBridge::syncSettingToDaemon);
}

void SettingsBridge::initDbusClient() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.connect(
            QString(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("ConfigChanged"),
            this,
            SLOT(onDaemonConfigChanged(QString,QDBusVariant))
        );
        bus.connect(
            QString(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("ThemeChanged"),
            this,
            SLOT(onDaemonThemeChanged(QString))
        );
        bus.connect(
            QString(),
            tinexus::common::dbus::qpath::legacy::Settings(),
            tinexus::common::dbus::qinterface::legacy::Settings(),
            QStringLiteral("ConfigChanged"),
            this,
            SLOT(onDaemonConfigChanged(QString,QDBusVariant))
        );
        bus.connect(
            QString(),
            tinexus::common::dbus::qpath::legacy::Settings(),
            tinexus::common::dbus::qinterface::legacy::Settings(),
            QStringLiteral("ThemeChanged"),
            this,
            SLOT(onDaemonThemeChanged(QString))
        );
    }
}

void SettingsBridge::onDaemonThemeChanged(const QString& themeName) {
    QString normalized = themeName.trimmed();
    if (normalized.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) normalized = QStringLiteral("Dark");
    else if (normalized.compare(QStringLiteral("light"), Qt::CaseInsensitive) == 0) normalized = QStringLiteral("Light");
    else if (normalized.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0) normalized = QStringLiteral("Auto");
    if (!normalized.isEmpty()) {
        m_personalization->setThemeModeSilent(normalized);
    }
}

void SettingsBridge::selectPage(int page) {
    page = std::clamp(page, 0, 11);
    if (page == 7) {
        m_about->refreshSystemInfo();
    } else if (page == 11) {
        m_dateTime->refresh();
    }
    if (m_currentPage != page) {
        m_currentPage = page;
        emit currentPageChanged();
    }
}

void SettingsBridge::syncSettingToDaemon(const QString& key, const QVariant& value) {
    if (m_loadingConfig) return;
    saveConfig();

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            tinexus::common::dbus::qservice::Settings(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("SetValue")
        );
        msg << key << QVariant::fromValue(QDBusVariant(value));
        bus.send(msg);
    }
}

void SettingsBridge::onDaemonConfigChanged(const QString& key, const QDBusVariant& value) {
    QVariant val = value.variant();
    QString lower = key.toLower();
    if (lower == QStringLiteral("theme") || lower == QStringLiteral("theme_mode") || lower == QStringLiteral("currenttheme")) {
        if (!val.toString().isEmpty() && val.toString() != key) {
            onDaemonThemeChanged(val.toString());
        }
    } else if (lower == QStringLiteral("dark_mode") && val.typeId() == QMetaType::Bool) {
        onDaemonThemeChanged(val.toBool() ? QStringLiteral("Dark") : QStringLiteral("Light"));
    } else if (lower == QStringLiteral("wallpaper") || lower == QStringLiteral("wallpaper_path") ||
               lower == QStringLiteral("wallpaper_light_path") || lower == QStringLiteral("wallpaper_dark_path")) {
        const QString p = val.toString();
        if (!p.isEmpty()) {
            m_personalization->refreshActiveThemeWallpapers();
        }
    } else if (lower == QStringLiteral("accent_index")) {
        bool ok = false;
        int idx = val.toInt(&ok);
        if (ok && idx != m_personalization->accentIndex()) {
            m_personalization->setAccentIndexSilent(idx);
        }
    } else if (lower == QStringLiteral("font_size_idx")) {
        bool ok = false;
        int idx = val.toInt(&ok);
        if (ok && idx != m_personalization->fontSizeIndex()) {
            m_personalization->setFontSizeIndexSilent(idx);
        }
    } else if (lower == QStringLiteral("display_scale_idx")) {
        // displays.toml (via compositor outputs telemetry) is the single source of truth for scale.
        // Ignore stale daemon broadcasts so settings.toml can never override or trigger layout applies.
        (void)val;
    } else if (lower == QStringLiteral("battery_pct_mode")) {
        bool ok = false;
        int mode = val.toInt(&ok);
        if (ok) m_system->setBatteryPctModeSilent(mode);
    } else if (lower == QStringLiteral("night_light_temp")) {
        bool ok = false;
        int temp = val.toInt(&ok);
        if (ok && temp != m_display->nightLightTemp()) m_display->setNightLightTempSilent(temp);
    } else if (lower == QStringLiteral("night_light") && val.typeId() == QMetaType::Bool) {
        if (val.toBool() != m_display->nightLight()) m_display->setNightLight(val.toBool());
    } else if (lower == QStringLiteral("vrr_enabled") && val.typeId() == QMetaType::Bool) {
        if (m_display->vrrSupported()) m_display->setVrrEnabled(val.toBool());
    } else if (lower == QStringLiteral("dock_icon_size")) {
        bool ok = false;
        int sz = val.toInt(&ok);
        if (ok) m_dock->setDockIconSizeSilent(sz);
    } else if (lower == QStringLiteral("dock_magnification") && val.typeId() == QMetaType::Bool) {
        m_dock->setDockMagnificationSilent(val.toBool());
    } else if (lower == QStringLiteral("dock_magnify_scale")) {
        bool ok = false;
        double sc = val.toDouble(&ok);
        if (ok) m_dock->setDockMagnifyScaleSilent(sc);
    } else if (lower == QStringLiteral("dock_auto_hide") && val.typeId() == QMetaType::Bool) {
        m_dock->setDockAutoHideSilent(val.toBool());
    } else if (lower == QStringLiteral("dock_show_hover_title") && val.typeId() == QMetaType::Bool) {
        m_dock->setDockShowHoverTitleSilent(val.toBool());
    } else if (lower == QStringLiteral("dock_show_running_indicators") && val.typeId() == QMetaType::Bool) {
        m_dock->setDockShowRunningIndicatorsSilent(val.toBool());
    } else if (lower == QStringLiteral("dock_show_indicators") && val.typeId() == QMetaType::Bool) {
        m_dock->setDockShowHoverTitleSilent(val.toBool());
    } else if (lower == QStringLiteral("clock_24h") && val.typeId() == QMetaType::Bool) {
        m_dateTime->setClock24hSilent(val.toBool());
    } else if (lower == QStringLiteral("alttab_style")) {
        m_personalization->setAlttabStyleSilent(val.toString());
    } else if (lower == QStringLiteral("reduced_motion") && val.typeId() == QMetaType::Bool) {
        m_personalization->setReducedMotionSilent(val.toBool());
    } else if (lower == QStringLiteral("wallpaper_mode") || lower == QStringLiteral("mode")) {
        m_personalization->setWallpaperModeSilent(val.toString());
    } else if (lower == QStringLiteral("num_lock_startup")) {
        m_shortcuts->setNumLockStartupSilent(val.toString());
    } else if (lower == QStringLiteral("disable_while_typing") && val.typeId() == QMetaType::Bool) {
        m_shortcuts->setDisableWhileTypingSilent(val.toBool());
    }
}

void SettingsBridge::loadConfig() {
    const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
    std::string config_dir = xdg_config ? xdg_config : (std::string(std::getenv("HOME") ? std::getenv("HOME") : "/root") + "/.config");
    std::string config_path = config_dir + "/tinexus/settings.toml";

    std::ifstream in(config_path);
    if (!in.is_open()) return;

    struct LoadingGuard {
        bool& flag;
        explicit LoadingGuard(bool& f) : flag(f) { flag = true; }
        ~LoadingGuard() { flag = false; }
    } guard(m_loadingConfig);

    int loadedAccentIdx = 0;
    int loadedWallIdx = 0;
    QString loadedTheme = QStringLiteral("Dark");
    QString loadedWallPath;
    QString loadedWallLightPath;
    QString loadedWallDarkPath;
    QString loadedResolution;
    int loadedRefreshMhz = 0;
    bool sawDockHoverTitle = false;
    bool sawDockRunningIndicators = false;
    bool sawLegacyDockIndicators = false;
    bool legacyDockIndicators = true;

    std::string section = "root";
    std::string line;
    while (std::getline(in, line)) {
        const auto firstNonWs = line.find_first_not_of(" \t\r");
        if (firstNonWs == std::string::npos) continue;
        std::string trimmed = line.substr(firstNonWs);
        const auto lastNonWs = trimmed.find_last_not_of(" \t\r");
        if (lastNonWs != std::string::npos) trimmed.resize(lastNonWs + 1);
        if (trimmed.empty() || trimmed[0] == '#') continue;
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            section = trimmed.substr(1, trimmed.size() - 2);
            continue;
        }
        auto pos = trimmed.find('=');
        if (pos == std::string::npos) continue;
        std::string key = trimmed.substr(0, pos);
        const auto kEnd = key.find_last_not_of(" \t");
        key = (kEnd == std::string::npos) ? "" : key.substr(0, kEnd + 1);
        std::string rawVal = trimmed.substr(pos + 1);

        auto stripQuotes = [](const std::string& raw) -> QString {
            return QString::fromStdString(tinexus::common::detail::unquote_toml(raw));
        };

        // Accept root keys from both [root] (fixed format) and legacy broken [wallpaper]
        // so existing user settings.toml files never lose any value on upgrade.
        const bool isRootOrLegacyWallpaper = (section == "root" || section == "wallpaper");
        if (section == "wallpaper" && key == "path") {
            if (loadedWallPath.isEmpty()) loadedWallPath = stripQuotes(rawVal);
        } else if (section == "wallpaper" && key == "mode") {
            m_personalization->setWallpaperModeSilent(stripQuotes(rawVal));
        } else if (key == "accent_index" && section == "root") {
            try { loadedAccentIdx = std::stoi(rawVal); } catch (...) {}
        } else if (key == "font_size_idx" && section == "root") {
            try { m_personalization->setFontSizeIndexSilent(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "selected_wallpaper_idx" && (section == "root" || section == "personalization")) {
            try { loadedWallIdx = std::stoi(rawVal); } catch (...) {}
        } else if (key == "wallpaper_light_path" && (section == "root" || section == "personalization")) {
            loadedWallLightPath = stripQuotes(rawVal);
        } else if (key == "wallpaper_dark_path" && (section == "root" || section == "personalization")) {
            loadedWallDarkPath = stripQuotes(rawVal);
        } else if (key == "wallpaper_mode" && (section == "root" || section == "personalization")) {
            m_personalization->setWallpaperModeSilent(stripQuotes(rawVal));
        } else if (key == "wallpaper_path" && (section == "root" || section == "personalization")) {
            loadedWallPath = stripQuotes(rawVal);
        } else if (key == "theme_mode" && isRootOrLegacyWallpaper) {
            QString tm = stripQuotes(rawVal);
            if (!tm.isEmpty()) loadedTheme = tm;
        } else if (key == "display_scale_idx" && isRootOrLegacyWallpaper) {
            // Live compositor telemetry (backed by displays.toml) wins over legacy settings.toml.
            if (!m_display->hasOutputsTelemetry()) {
                try { m_display->applyLoadedScaleIndex(std::stoi(rawVal)); } catch (...) {}
            }
        } else if (key == "resolution" && isRootOrLegacyWallpaper) {
            QString r = stripQuotes(rawVal);
            if (!r.isEmpty()) loadedResolution = r;
        } else if (key == "refresh_mhz" && isRootOrLegacyWallpaper) {
            try { loadedRefreshMhz = std::stoi(rawVal); } catch (...) {}
        } else if (key == "night_light_temp" && isRootOrLegacyWallpaper) {
            try { m_display->setNightLightTempSilent(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "night_light" && isRootOrLegacyWallpaper) {
            m_display->setNightLightSilent(rawVal.find("true") != std::string::npos);
        } else if (key == "vrr_enabled" && isRootOrLegacyWallpaper) {
            if (m_display->vrrSupported()) {
                m_display->setVrrEnabledSilent(rawVal.find("true") != std::string::npos);
            }
        } else if (key == "ask_to_join" && isRootOrLegacyWallpaper) {
            try { m_network->setAskToJoinModeSilent(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "screen_timeout_min" && isRootOrLegacyWallpaper) {
            try { m_system->setScreenTimeoutMin(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "sleep_after_min" && isRootOrLegacyWallpaper) {
            try { m_system->setSleepAfterMin(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "power_profile_idx" && isRootOrLegacyWallpaper) {
            try { m_system->applyLoadedPowerProfile(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "battery_pct_mode" && isRootOrLegacyWallpaper) {
            try { m_system->setBatteryPctModeSilent(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "lock_on_sleep" && isRootOrLegacyWallpaper) {
            m_system->setLockOnSleep(rawVal.find("true") != std::string::npos);
        } else if (key == "pam_auth" && isRootOrLegacyWallpaper) {
            m_system->setPamAuth(rawVal.find("true") != std::string::npos);
        } else if (key == "clipboard_history_size" && isRootOrLegacyWallpaper) {
            try { m_system->setClipboardHistorySize(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "guard_enabled" && isRootOrLegacyWallpaper) {
            m_privacy->setGuardEnabled(rawVal.find("true") != std::string::npos);
        } else if (key == "sandbox_enabled" && isRootOrLegacyWallpaper) {
            m_privacy->setSandboxEnabled(rawVal.find("true") != std::string::npos);
        } else if (key == "dock_icon_size" && (section == "dock" || section == "root")) {
            try { m_dock->setDockIconSizeSilent(std::stoi(rawVal)); } catch (...) {}
        } else if (key == "dock_magnification" && (section == "dock" || section == "root")) {
            m_dock->setDockMagnificationSilent(rawVal.find("true") != std::string::npos);
        } else if (key == "dock_magnify_scale" && (section == "dock" || section == "root")) {
            try { m_dock->setDockMagnifyScaleSilent(std::stod(rawVal)); } catch (...) {}
        } else if (key == "dock_auto_hide" && (section == "dock" || section == "root")) {
            m_dock->setDockAutoHideSilent(rawVal.find("true") != std::string::npos);
        } else if (key == "dock_show_hover_title" && (section == "dock" || section == "root")) {
            m_dock->setDockShowHoverTitleSilent(rawVal.find("true") != std::string::npos);
            sawDockHoverTitle = true;
        } else if (key == "dock_show_running_indicators" && (section == "dock" || section == "root")) {
            m_dock->setDockShowRunningIndicatorsSilent(rawVal.find("true") != std::string::npos);
            sawDockRunningIndicators = true;
        } else if (key == "dock_show_indicators" && (section == "dock" || section == "root")) {
            legacyDockIndicators = (rawVal.find("true") != std::string::npos);
            sawLegacyDockIndicators = true;
        } else if (key == "clock_24h" && isRootOrLegacyWallpaper) {
            m_dateTime->setClock24hSilent(rawVal.find("true") != std::string::npos);
        } else if (key == "alttab_style" && isRootOrLegacyWallpaper) {
            const bool isStage = (rawVal.find("stage") != std::string::npos);
            m_personalization->setAlttabStyleSilent(isStage ? QStringLiteral("stage") : QStringLiteral("grid"));
        } else if (key == "reduced_motion" && isRootOrLegacyWallpaper) {
            const bool rm = (rawVal.find("true") != std::string::npos || rawVal.find("1") != std::string::npos);
            m_personalization->setReducedMotionSilent(rm);
        } else if (key == "num_lock_startup" && isRootOrLegacyWallpaper) {
            if (rawVal.find("on") != std::string::npos) {
                m_shortcuts->setNumLockStartupSilent(QStringLiteral("on"));
            } else if (rawVal.find("off") != std::string::npos) {
                m_shortcuts->setNumLockStartupSilent(QStringLiteral("off"));
            } else {
                m_shortcuts->setNumLockStartupSilent(QStringLiteral("last"));
            }
        } else if (key == "disable_while_typing" && isRootOrLegacyWallpaper) {
            const bool dwt = !(rawVal.find("false") != std::string::npos || rawVal.find("0") != std::string::npos);
            m_shortcuts->setDisableWhileTypingSilent(dwt);
        }
    }

    if (!sawDockHoverTitle) {
        m_dock->setDockShowHoverTitleSilent(sawLegacyDockIndicators ? legacyDockIndicators : true);
    }
    if (!sawDockRunningIndicators) {
        m_dock->setDockShowRunningIndicatorsSilent(true);
    }

    m_personalization->applyLoadedConfig(loadedAccentIdx, loadedTheme, loadedWallPath,
                                         loadedWallLightPath, loadedWallDarkPath, loadedWallIdx);
    if (!loadedResolution.isEmpty() || loadedRefreshMhz > 0) {
        m_display->applyLoadedMode(loadedResolution, loadedRefreshMhz);
    }
}

void SettingsBridge::saveConfig() {
    try {
        const char* xdg_config = std::getenv("XDG_CONFIG_HOME");
        std::string config_dir = xdg_config ? xdg_config : (std::string(std::getenv("HOME") ? std::getenv("HOME") : "/root") + "/.config");
        std::error_code ec;
        std::filesystem::create_directories(config_dir + "/tinexus", ec);
        std::string config_path = config_dir + "/tinexus/settings.toml";

        std::ostringstream out;

        QString resStr = m_display->resolution();
        const qsizetype parenIdx = resStr.indexOf(QLatin1Char('('));
        if (parenIdx > 0) resStr = resStr.left(parenIdx);
        resStr.replace(QStringLiteral(" × "), QStringLiteral("x"));
        resStr.remove(QLatin1Char(' '));
        QString rateStr = m_display->refreshRate();
        rateStr.remove(QStringLiteral("Hz"));
        int rateMhz = static_cast<int>(std::lround(rateStr.trimmed().toDouble() * 1000.0));

        out << "# Tinexus Desktop Settings Configuration (Qt6/QML)\n";
        out << "accent_index = " << m_personalization->accentIndex() << "\n";
        out << "accent_color = \"" << m_personalization->accentColor().toStdString() << "\"\n";
        out << "font_size_idx = " << m_personalization->fontSizeIndex() << "\n";
        out << "selected_wallpaper_idx = " << m_personalization->selectedWallpaperIndex() << "\n";
        auto walls = m_personalization->wallpapers();
        int wallIdx = m_personalization->selectedWallpaperIndex();
        std::string wall_light = m_personalization->wallpaperLightPath().toStdString();
        std::string wall_dark = m_personalization->wallpaperDarkPath().toStdString();
        std::string wall_path;
        if (wallIdx >= 0 && wallIdx < walls.size()) {
            const QVariantMap wm = walls[wallIdx].toMap();
            if (wall_light.empty()) wall_light = wm.value(QStringLiteral("lightPath")).toString().toStdString();
            if (wall_dark.empty()) wall_dark = wm.value(QStringLiteral("darkPath")).toString().toStdString();
            wall_path = m_personalization->darkMode()
                ? (!wall_dark.empty() ? wall_dark : wm.value(QStringLiteral("path")).toString().toStdString())
                : (!wall_light.empty() ? wall_light : wm.value(QStringLiteral("path")).toString().toStdString());
        } else {
            wall_path = m_personalization->darkMode() ? wall_dark : wall_light;
        }
        if (wall_light.empty()) wall_light = wall_path;
        if (wall_dark.empty()) wall_dark = wall_path;
        std::string esc_wall, esc_light, esc_dark, esc_mode;
        if (!wall_path.empty()) {
            const std::string wall_mode = tinexus::common::normalize_wallpaper_mode(
                m_personalization->wallpaperMode().toStdString());
            esc_wall = tinexus::common::toml_escape(wall_path);
            esc_light = tinexus::common::toml_escape(wall_light);
            esc_dark = tinexus::common::toml_escape(wall_dark);
            esc_mode = tinexus::common::toml_escape(wall_mode);
            out << "wallpaper_path = \"" << esc_wall << "\"\n";
            out << "wallpaper_light_path = \"" << esc_light << "\"\n";
            out << "wallpaper_dark_path = \"" << esc_dark << "\"\n";
            out << "wallpaper_mode = \"" << esc_mode << "\"\n";
        }
        // Emit all root-level settings BEFORE any [section] table header (valid TOML scoping).
        out << "theme_mode = \"" << tinexus::common::toml_escape(m_personalization->themeMode().toStdString()) << "\"\n";
        out << "theme = \"" << tinexus::common::toml_escape(m_personalization->themeMode().toLower().toStdString()) << "\"\n";
        out << "display_scale_idx = " << m_display->committedScaleIndex() << "\n";
        out << "resolution = \"" << tinexus::common::toml_escape(resStr.toStdString()) << "\"\n";
        if (rateMhz > 0) out << "refresh_mhz = " << rateMhz << "\n";
        out << "night_light = " << (m_display->nightLight() ? "true" : "false") << "\n";
        out << "night_light_temp = " << m_display->nightLightTemp() << "\n";
        out << "vrr_enabled = " << (m_display->vrrEnabled() ? "true" : "false") << "\n";
        out << "ask_to_join = " << m_network->askToJoinMode() << "\n";
        out << "screen_timeout_min = " << m_system->screenTimeoutMin() << "\n";
        out << "sleep_after_min = " << m_system->sleepAfterMin() << "\n";
        out << "power_profile_idx = " << m_system->powerProfileIndex() << "\n";
        out << "battery_pct_mode = " << m_system->batteryPctMode() << "\n";
        out << "clock_24h = " << (m_dateTime->clock24h() ? "true" : "false") << "\n";
        out << "alttab_style = \"" << m_personalization->alttabStyle().toStdString() << "\"\n";
        out << "reduced_motion = " << (m_personalization->reducedMotion() ? "true" : "false") << "\n";
        out << "num_lock_startup = \"" << m_shortcuts->numLockStartup().toStdString() << "\"\n";
        out << "disable_while_typing = " << (m_shortcuts->disableWhileTyping() ? "true" : "false") << "\n";
        out << "lock_on_sleep = " << (m_system->lockOnSleep() ? "true" : "false") << "\n";
        out << "pam_auth = " << (m_system->pamAuth() ? "true" : "false") << "\n";
        out << "clipboard_history_size = " << m_system->clipboardHistorySize() << "\n";
        out << "guard_enabled = " << (m_privacy->guardEnabled() ? "true" : "false") << "\n";
        out << "sandbox_enabled = " << (m_privacy->sandboxEnabled() ? "true" : "false") << "\n";
        if (!wall_path.empty()) {
            out << "\n[personalization]\n";
            out << "wallpaper_path = \"" << esc_wall << "\"\n";
            out << "wallpaper_light_path = \"" << esc_light << "\"\n";
            out << "wallpaper_dark_path = \"" << esc_dark << "\"\n";
            out << "wallpaper_mode = \"" << esc_mode << "\"\n";
            out << "selected_wallpaper_idx = " << wallIdx << "\n";
            out << "\n[wallpaper]\n";
            out << "path = \"" << esc_wall << "\"\n";
            out << "mode = \"" << esc_mode << "\"\n";
        }
        out << "\n[dock]\n";
        out << "dock_icon_size = " << m_dock->dockIconSize() << "\n";
        out << "dock_magnification = " << (m_dock->dockMagnification() ? "true" : "false") << "\n";
        out << "dock_magnify_scale = " << m_dock->dockMagnifyScale() << "\n";
        out << "dock_auto_hide = " << (m_dock->dockAutoHide() ? "true" : "false") << "\n";
        out << "dock_show_hover_title = " << (m_dock->dockShowHoverTitle() ? "true" : "false") << "\n";
        out << "dock_show_running_indicators = " << (m_dock->dockShowRunningIndicators() ? "true" : "false") << "\n";
        out << "dock_show_indicators = " << (m_dock->dockShowHoverTitle() ? "true" : "false") << "\n";

        std::string write_err;
        if (!tinexus::common::write_file_atomic_locked(config_path, out.str(), &write_err, 0644)) {
            tinexus::log::error("[settings-ui] Atomic write of settings.toml failed: {}", write_err);
        }
    } catch (...) {}
}

} // namespace tinexus::settings_ui
