// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QDBusVariant>
#include <memory>

#include "controllers/DisplayController.hpp"
#include "controllers/AudioController.hpp"
#include "controllers/NetworkController.hpp"
#include "controllers/PersonalizationController.hpp"
#include "controllers/SystemController.hpp"
#include "controllers/AboutController.hpp"
#include "controllers/PrivacyController.hpp"
#include "controllers/SearchController.hpp"
#include "controllers/BluetoothController.hpp"
#include "controllers/UsersController.hpp"
#include "controllers/ShortcutsController.hpp"
#include "controllers/DockController.hpp"
#include "controllers/DateTimeController.hpp"

namespace tinexus::settings_ui {

class SettingsBridge : public QObject {
    Q_OBJECT

    // ── Navigation ────────────────────────────────────────────────────────
    Q_PROPERTY(int currentPage READ currentPage WRITE selectPage NOTIFY currentPageChanged)

    // ── Display ───────────────────────────────────────────────────────────
    Q_PROPERTY(int displayScaleIndex READ displayScaleIndex WRITE setDisplayScaleIndex NOTIFY displayScaleIndexChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(bool nightLight READ nightLight WRITE setNightLight NOTIFY nightLightChanged)
    Q_PROPERTY(int nightLightTemp READ nightLightTemp WRITE setNightLightTemp NOTIFY nightLightTempChanged)
    Q_PROPERTY(bool vrrEnabled READ vrrEnabled WRITE setVrrEnabled NOTIFY vrrEnabledChanged)
    Q_PROPERTY(bool vrrSupported READ vrrSupported NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString compositorInfo READ compositorInfo NOTIFY compositorInfoChanged)
    Q_PROPERTY(QString displayTitle READ displayTitle NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString displayResolution READ displayResolution NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString displayRefreshRate READ displayRefreshRate NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString displayConnector READ displayConnector NOTIFY displayHardwareChanged)
    Q_PROPERTY(QString displaySubtitle READ displaySubtitle NOTIFY displayHardwareChanged)
    Q_PROPERTY(QVariantList displays READ displays NOTIFY displayHardwareChanged)
    Q_PROPERTY(int selectedDisplayIndex READ selectedDisplayIndex WRITE selectDisplay NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool isExternalSelected READ isExternalSelected NOTIFY displayHardwareChanged)
    Q_PROPERTY(int projectionMode READ projectionMode WRITE setProjectionMode NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayEnabled READ currentDisplayEnabled NOTIFY displayHardwareChanged)
    Q_PROPERTY(int enabledDisplayCount READ enabledDisplayCount NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayPrimary READ currentDisplayPrimary NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentDisplayTransform READ currentDisplayTransform NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool currentDisplayHasBrightness READ currentDisplayHasBrightness NOTIFY displayHardwareChanged)
    Q_PROPERTY(bool pendingDisplayConfirm READ pendingDisplayConfirm NOTIFY displayConfirmStateChanged)
    Q_PROPERTY(int displayRevertSeconds READ displayRevertSeconds NOTIFY displayConfirmStateChanged)
    Q_PROPERTY(QStringList availableResolutions READ availableResolutions NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentResolutionIndex READ currentResolutionIndex WRITE setDisplayResolutionIndex NOTIFY displayHardwareChanged)
    Q_PROPERTY(QStringList availableRefreshRates READ availableRefreshRates NOTIFY displayHardwareChanged)
    Q_PROPERTY(int currentRefreshIndex READ currentRefreshIndex WRITE setDisplayRefreshIndex NOTIFY displayHardwareChanged)

    // ── Sound ─────────────────────────────────────────────────────────────
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(QStringList outputDevices READ outputDevices NOTIFY outputDevicesChanged)
    Q_PROPERTY(bool hasOutputDevices READ hasOutputDevices NOTIFY outputDevicesChanged)
    Q_PROPERTY(int currentOutputIndex READ currentOutputIndex WRITE setOutputDevice NOTIFY outputDeviceChanged)
    Q_PROPERTY(int inputVolume READ inputVolume WRITE setInputVolume NOTIFY inputVolumeChanged)
    Q_PROPERTY(bool inputMuted READ inputMuted WRITE setInputMuted NOTIFY inputMutedChanged)
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY inputDevicesChanged)
    Q_PROPERTY(bool hasInputDevices READ hasInputDevices NOTIFY inputDevicesChanged)
    Q_PROPERTY(int currentInputIndex READ currentInputIndex WRITE setInputDevice NOTIFY inputDeviceChanged)

    // ── Personalization ───────────────────────────────────────────────────
    Q_PROPERTY(int accentIndex READ accentIndex WRITE setAccentIndex NOTIFY accentIndexChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY accentColorChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY accentColorChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeModeChanged)
    Q_PROPERTY(int fontSizeIndex READ fontSizeIndex WRITE setFontSizeIndex NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontSizeIndexChanged)
    Q_PROPERTY(QString alttabStyle READ alttabStyle WRITE setAlttabStyle NOTIFY alttabStyleChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(QString wallpaperMode READ wallpaperMode WRITE setWallpaperMode NOTIFY wallpaperModeChanged)
    Q_PROPERTY(QString numLockStartup READ numLockStartup WRITE setNumLockStartup NOTIFY numLockStartupChanged)
    Q_PROPERTY(bool disableWhileTyping READ disableWhileTyping WRITE setDisableWhileTyping NOTIFY disableWhileTypingChanged)
    Q_PROPERTY(int selectedWallpaperIndex READ selectedWallpaperIndex WRITE setSelectedWallpaperIndex NOTIFY selectedWallpaperIndexChanged)
    Q_PROPERTY(int wallpaperIndex READ selectedWallpaperIndex WRITE setSelectedWallpaperIndex NOTIFY selectedWallpaperIndexChanged)
    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(bool wallpaperPickerOpen READ wallpaperPickerOpen NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QString pickerCurrentDir READ pickerCurrentDir NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QString pickerDirName READ pickerDirName NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(bool pickerCanGoUp READ pickerCanGoUp NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QVariantList pickerPlaces READ pickerPlaces NOTIFY wallpaperPickerChanged)
    Q_PROPERTY(QVariantList pickerEntries READ pickerEntries NOTIFY wallpaperPickerChanged)

    // ── Network & Wi-Fi ───────────────────────────────────────────────────
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled WRITE setWifiEnabled NOTIFY wifiEnabledChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY isScanningChanged)
    Q_PROPERTY(bool isConnecting READ isConnecting NOTIFY isConnectingChanged)
    Q_PROPERTY(QString connectedSsid READ connectedSsid NOTIFY connectedSsidChanged)
    Q_PROPERTY(QString connectingSsid READ connectingSsid NOTIFY connectingSsidChanged)
    Q_PROPERTY(QString ipAddress READ ipAddress NOTIFY ipAddressChanged)
    Q_PROPERTY(QString activeInterface READ activeInterface NOTIFY activeInterfaceChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(int connectedSignalBars READ connectedSignalBars NOTIFY connectedSignalBarsChanged)
    Q_PROPERTY(QVariantList networkInterfaces READ networkInterfaces NOTIFY networkInterfacesChanged)
    Q_PROPERTY(QVariantList ethernetDevices READ ethernetDevices NOTIFY ethernetDevicesChanged)
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY wifiNetworksChanged)
    Q_PROPERTY(QVariantList savedWifiNetworks READ savedWifiNetworks NOTIFY savedWifiNetworksChanged)
    Q_PROPERTY(QString wifiGateway READ wifiGateway NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QString wifiDns READ wifiDns NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QString wifiMac READ wifiMac NOTIFY wifiDetailsChanged)
    Q_PROPERTY(QVariantMap wifiDetails READ wifiDetails NOTIFY wifiDetailsChanged)
    Q_PROPERTY(int askToJoinMode READ askToJoinMode WRITE setAskToJoinMode NOTIFY askToJoinModeChanged)
    Q_PROPERTY(QString proxyMode READ proxyMode NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyHttpHost READ proxyHttpHost NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyHttpPort READ proxyHttpPort NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyHttpsHost READ proxyHttpsHost NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyHttpsPort READ proxyHttpsPort NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyBypass READ proxyBypass NOTIFY proxyStateChanged)
    Q_PROPERTY(QString proxyTestHost READ proxyTestHost NOTIFY proxyTestHostChanged)
    Q_PROPERTY(bool proxyTesting READ proxyTesting NOTIFY proxyTestChanged)
    Q_PROPERTY(QString proxyTestResult READ proxyTestResult NOTIFY proxyTestChanged)
    Q_PROPERTY(bool proxyTestOk READ proxyTestOk NOTIFY proxyTestChanged)
    Q_PROPERTY(bool proxyApplying READ proxyApplying NOTIFY proxyApplyChanged)
    Q_PROPERTY(QString proxyStatusMessage READ proxyStatusMessage NOTIFY proxyApplyChanged)
    Q_PROPERTY(QString proxyValidationError READ proxyValidationError NOTIFY proxyApplyChanged)

    // ── Bluetooth ─────────────────────────────────────────────────────────
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled WRITE setBluetoothEnabled NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothDiscoverable READ bluetoothDiscoverable WRITE setBluetoothDiscoverable NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothScanning READ bluetoothScanning NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString bluetoothAdapterName READ bluetoothAdapterName NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString bluetoothConnectingAddress READ bluetoothConnectingAddress NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString bluetoothErrorMessage READ bluetoothErrorMessage NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothPairPromptOpen READ bluetoothPairPromptOpen NOTIFY bluetoothPairPromptChanged)
    Q_PROPERTY(QString bluetoothPairDeviceName READ bluetoothPairDeviceName NOTIFY bluetoothPairPromptChanged)
    Q_PROPERTY(QString bluetoothPairMode READ bluetoothPairMode NOTIFY bluetoothPairPromptChanged)
    Q_PROPERTY(QString bluetoothPairCode READ bluetoothPairCode NOTIFY bluetoothPairPromptChanged)
    Q_PROPERTY(QVariantList bluetoothDevices READ bluetoothDevices NOTIFY bluetoothDevicesChanged)

    // ── System & Power ────────────────────────────────────────────────────
    Q_PROPERTY(int screenTimeoutMin READ screenTimeoutMin WRITE setScreenTimeoutMin NOTIFY screenTimeoutMinChanged)
    Q_PROPERTY(int sleepAfterMin READ sleepAfterMin WRITE setSleepAfterMin NOTIFY sleepAfterMinChanged)
    Q_PROPERTY(int powerProfileIndex READ powerProfileIndex WRITE setPowerProfileIndex NOTIFY powerProfileIndexChanged)
    Q_PROPERTY(int batteryPctMode READ batteryPctMode WRITE setBatteryPctMode NOTIFY batteryPctModeChanged)
    Q_PROPERTY(bool lockOnSleep READ lockOnSleep WRITE setLockOnSleep NOTIFY lockOnSleepChanged)
    Q_PROPERTY(bool pamAuth READ pamAuth WRITE setPamAuth NOTIFY pamAuthChanged)
    Q_PROPERTY(int clipboardHistorySize READ clipboardHistorySize WRITE setClipboardHistorySize NOTIFY clipboardHistorySizeChanged)
    Q_PROPERTY(int clipboardHistoryCount READ clipboardHistoryCount NOTIFY clipboardHistoryCountChanged)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY batteryStatusChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryStatusChanged)
    Q_PROPERTY(QString batteryState READ batteryState NOTIFY batteryStatusChanged)
    Q_PROPERTY(bool onBattery READ onBattery NOTIFY batteryStatusChanged)

    // ── Keyboard Shortcuts ────────────────────────────────────────────────
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QString recordingShortcutAction READ recordingShortcutAction NOTIFY shortcutRecordingChanged)

    // ── Privacy & Security ────────────────────────────────────────────────
    Q_PROPERTY(QVariantList unverifiedApps READ unverifiedApps NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int unverifiedAppsCount READ unverifiedAppsCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int auditedAppsCount READ auditedAppsCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(int trustedOverridesCount READ trustedOverridesCount NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(bool rootKeyPresent READ rootKeyPresent NOTIFY unverifiedAppsChanged)
    Q_PROPERTY(bool guardEnabled READ guardEnabled WRITE setGuardEnabled NOTIFY securityPolicyChanged)
    Q_PROPERTY(bool sandboxEnabled READ sandboxEnabled WRITE setSandboxEnabled NOTIFY securityPolicyChanged)

    // ── Users & Accounts ──────────────────────────────────────────────────
    Q_PROPERTY(QVariantList systemUsers READ systemUsers NOTIFY systemUsersChanged)

    // ── About & System Specs ──────────────────────────────────────────────
    Q_PROPERTY(QString osVersion READ osVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString osName READ osName NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString kernelVersion READ kernelVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString kernelRelease READ kernelRelease NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString osArch READ osArch NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString releaseChannel READ releaseChannel NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString releaseCodename READ releaseCodename NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString osType READ osType NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString windowingSystem READ windowingSystem NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString hardwareModel READ hardwareModel NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString virtualization READ virtualization NOTIFY aboutInfoChanged)
    Q_PROPERTY(int cpuCores READ cpuCores NOTIFY aboutInfoChanged)
    Q_PROPERTY(int cpuPhysicalCores READ cpuPhysicalCores NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuDisplayName READ cpuDisplayName NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuTopologyText READ cpuTopologyText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuFrequencyText READ cpuFrequencyText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuCacheText READ cpuCacheText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuSteppingText READ cpuSteppingText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuMicrocodeText READ cpuMicrocodeText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString memTotalText READ memTotalText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString memUsedText READ memUsedText NOTIFY aboutInfoChanged)
    Q_PROPERTY(int memUsedPercent READ memUsedPercent NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString memInfo READ memInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString diskCapacityText READ diskCapacityText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString diskUsedText READ diskUsedText NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString diskFreeText READ diskFreeText NOTIFY aboutInfoChanged)
    Q_PROPERTY(int diskUsedPercent READ diskUsedPercent NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString storageInfo READ storageInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString displayInfo READ displayInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString graphicsEngine READ graphicsEngine NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString platformVersion READ platformVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString osReleaseVersion READ osReleaseVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString deviceHostname READ deviceHostname NOTIFY aboutInfoChanged)
    Q_PROPERTY(bool hostnameChanging READ hostnameChanging NOTIFY hostnameChangingChanged)
    Q_PROPERTY(QString systemReportText READ systemReportText NOTIFY systemReportChanged)
    Q_PROPERTY(bool updateChecking READ updateChecking NOTIFY updateStateChanged)
    Q_PROPERTY(bool updateInstalling READ updateInstalling NOTIFY updateStateChanged)
    Q_PROPERTY(int updatesAvailable READ updatesAvailable NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateStatus READ updateStatus NOTIFY updateStateChanged)

    // ── Real User Information ─────────────────────────────────────────────
    Q_PROPERTY(QString currentUserName READ currentUserName NOTIFY userInfoChanged)
    Q_PROPERTY(QString currentUserRealName READ currentUserRealName NOTIFY userInfoChanged)
    Q_PROPERTY(QString userInitials READ userInitials NOTIFY userInfoChanged)

    // ── Search Engine ─────────────────────────────────────────────────────
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(bool isSearching READ isSearching NOTIFY searchQueryChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchResultsChanged)

    // ── Dock ──────────────────────────────────────────────────────────────
    Q_PROPERTY(int dockIconSize READ dockIconSize WRITE setDockIconSize NOTIFY dockIconSizeChanged)
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY dockMagnificationChanged)
    Q_PROPERTY(double dockMagnifyScale READ dockMagnifyScale WRITE setDockMagnifyScale NOTIFY dockMagnifyScaleChanged)
    Q_PROPERTY(bool dockAutoHide READ dockAutoHide WRITE setDockAutoHide NOTIFY dockAutoHideChanged)
    Q_PROPERTY(bool dockShowHoverTitle READ dockShowHoverTitle WRITE setDockShowHoverTitle NOTIFY dockShowHoverTitleChanged)
    Q_PROPERTY(bool dockShowRunningIndicators READ dockShowRunningIndicators WRITE setDockShowRunningIndicators NOTIFY dockShowRunningIndicatorsChanged)
    Q_PROPERTY(bool dockShowIndicators READ dockShowIndicators WRITE setDockShowIndicators NOTIFY dockShowIndicatorsChanged)

    // ── Date & Time ───────────────────────────────────────────────────────
    Q_PROPERTY(QString currentTime READ currentTime NOTIFY dateTimeClockTicked)
    Q_PROPERTY(QString currentDate READ currentDate NOTIFY dateTimeClockTicked)
    Q_PROPERTY(QString timezone READ timezone NOTIFY dateTimeStateChanged)
    Q_PROPERTY(QString timezoneOffset READ timezoneOffset NOTIFY dateTimeClockTicked)
    Q_PROPERTY(bool canNtp READ canNtp NOTIFY dateTimeStateChanged)
    Q_PROPERTY(bool automaticTime READ automaticTime WRITE setAutomaticTime NOTIFY dateTimeStateChanged)
    Q_PROPERTY(bool ntpSynchronized READ ntpSynchronized NOTIFY dateTimeStateChanged)
    Q_PROPERTY(bool localRtc READ localRtc WRITE setLocalRtc NOTIFY dateTimeStateChanged)
    Q_PROPERTY(bool clock24h READ clock24h WRITE setClock24h NOTIFY clock24hChanged)
    Q_PROPERTY(bool syncInProgress READ syncInProgress NOTIFY dateTimeSyncStateChanged)
    Q_PROPERTY(QString lastSyncText READ lastSyncText NOTIFY dateTimeSyncStateChanged)
    Q_PROPERTY(QString syncServerName READ syncServerName NOTIFY dateTimeSyncStateChanged)
    Q_PROPERTY(QString syncError READ syncError NOTIFY dateTimeSyncStateChanged)
    Q_PROPERTY(QString timezoneSearch READ timezoneSearch WRITE setTimezoneSearch NOTIFY timezoneFilterChanged)
    Q_PROPERTY(QVariantList filteredTimezones READ filteredTimezones NOTIFY timezoneFilterChanged)
    Q_PROPERTY(QString timeFormatPreview READ timeFormatPreview NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualYear READ manualYear NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualMonth READ manualMonth NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualDay READ manualDay NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualHour READ manualHour NOTIFY dateTimeClockTicked)
    Q_PROPERTY(int manualMinute READ manualMinute NOTIFY dateTimeClockTicked)

public:
    explicit SettingsBridge(QObject* parent = nullptr);
    ~SettingsBridge() override;

    int currentPage() const { return m_currentPage; }

    // Display
    int displayScaleIndex() const { return m_display->displayScaleIndex(); }
    int brightness() const { return m_display->brightness(); }
    bool nightLight() const { return m_display->nightLight(); }
    int nightLightTemp() const { return m_display->nightLightTemp(); }
    bool vrrEnabled() const { return m_display->vrrEnabled(); }
    bool vrrSupported() const { return m_display->vrrSupported(); }
    QString compositorInfo() const { return m_display->compositorInfo(); }
    QString displayTitle() const { return m_display->displayTitle(); }
    QString displayResolution() const { return m_display->resolution(); }
    QString displayRefreshRate() const { return m_display->refreshRate(); }
    QString displayConnector() const { return m_display->connectorName(); }
    QString displaySubtitle() const { return m_display->displaySubtitle(); }
    QVariantList displays() const { return m_display->displays(); }
    int selectedDisplayIndex() const { return m_display->selectedDisplayIndex(); }
    bool isExternalSelected() const { return m_display->isExternalSelected(); }
    int projectionMode() const { return m_display->projectionMode(); }
    bool currentDisplayEnabled() const { return m_display->currentDisplayEnabled(); }
    int enabledDisplayCount() const { return m_display->enabledDisplayCount(); }
    bool currentDisplayPrimary() const { return m_display->currentDisplayPrimary(); }
    int currentDisplayTransform() const { return m_display->currentDisplayTransform(); }
    bool currentDisplayHasBrightness() const { return m_display->currentDisplayHasBrightness(); }
    bool pendingDisplayConfirm() const { return m_display->pendingConfirm(); }
    int displayRevertSeconds() const { return m_display->revertSecondsRemaining(); }
    QStringList availableResolutions() const { return m_display->availableResolutions(); }
    int currentResolutionIndex() const { return m_display->currentResolutionIndex(); }
    QStringList availableRefreshRates() const { return m_display->availableRefreshRates(); }
    int currentRefreshIndex() const { return m_display->currentRefreshIndex(); }

    // Sound
    int volume() const { return m_audio->volume(); }
    bool muted() const { return m_audio->muted(); }
    QStringList outputDevices() const { return m_audio->outputDevices(); }
    bool hasOutputDevices() const { return m_audio->hasOutputDevices(); }
    int currentOutputIndex() const { return m_audio->currentOutputIndex(); }
    int inputVolume() const { return m_audio->inputVolume(); }
    bool inputMuted() const { return m_audio->inputMuted(); }
    QStringList inputDevices() const { return m_audio->inputDevices(); }
    bool hasInputDevices() const { return m_audio->hasInputDevices(); }
    int currentInputIndex() const { return m_audio->currentInputIndex(); }

    // Personalization
    int accentIndex() const { return m_personalization->accentIndex(); }
    QString accentColor() const { return m_personalization->accentColor(); }
    QString accentBtnText() const { return m_personalization->accentBtnText(); }
    QString themeMode() const { return m_personalization->themeMode(); }
    bool darkMode() const { return m_personalization->darkMode(); }
    int fontSizeIndex() const { return m_personalization->fontSizeIndex(); }
    double fontScale() const { return m_personalization->fontScale(); }
    QString alttabStyle() const { return m_personalization->alttabStyle(); }
    bool reducedMotion() const { return m_personalization->reducedMotion(); }
    QString wallpaperMode() const { return m_personalization->wallpaperMode(); }
    int selectedWallpaperIndex() const { return m_personalization->selectedWallpaperIndex(); }
    QVariantList wallpapers() const { return m_personalization->wallpapers(); }
    bool wallpaperPickerOpen() const { return m_personalization->wallpaperPickerOpen(); }
    QString pickerCurrentDir() const { return m_personalization->pickerCurrentDir(); }
    QString pickerDirName() const { return m_personalization->pickerDirName(); }
    bool pickerCanGoUp() const { return m_personalization->pickerCanGoUp(); }
    QVariantList pickerPlaces() const { return m_personalization->pickerPlaces(); }
    QVariantList pickerEntries() const { return m_personalization->pickerEntries(); }

    // Network
    bool wifiEnabled() const { return m_network->wifiEnabled(); }
    bool isScanning() const { return m_network->isScanning(); }
    bool isConnecting() const { return m_network->isConnecting(); }
    QString connectedSsid() const { return m_network->connectedSsid(); }
    QString connectingSsid() const { return m_network->connectingSsid(); }
    QString ipAddress() const { return m_network->ipAddress(); }
    QString activeInterface() const { return m_network->activeInterface(); }
    QString statusMessage() const { return m_network->statusMessage(); }
    int connectedSignalBars() const { return m_network->connectedSignalBars(); }
    QVariantList networkInterfaces() const { return m_network->networkInterfaces(); }
    QVariantList ethernetDevices() const { return m_network->ethernetDevices(); }
    QVariantList wifiNetworks() const { return m_network->wifiNetworks(); }
    QVariantList savedWifiNetworks() const { return m_network->savedWifiNetworks(); }
    QString wifiGateway() const { return m_network->wifiGateway(); }
    QString wifiDns() const { return m_network->wifiDns(); }
    QString wifiMac() const { return m_network->wifiMac(); }
    QVariantMap wifiDetails() const { return m_network->wifiDetails(); }
    int askToJoinMode() const { return m_network->askToJoinMode(); }
    QString proxyMode() const { return m_network->proxyMode(); }
    QString proxyHttpHost() const { return m_network->proxyHttpHost(); }
    QString proxyHttpPort() const { return m_network->proxyHttpPort(); }
    QString proxyHttpsHost() const { return m_network->proxyHttpsHost(); }
    QString proxyHttpsPort() const { return m_network->proxyHttpsPort(); }
    QString proxyBypass() const { return m_network->proxyBypass(); }
    QString proxyTestHost() const { return m_network->proxyTestHost(); }
    bool proxyTesting() const { return m_network->proxyTesting(); }
    QString proxyTestResult() const { return m_network->proxyTestResult(); }
    bool proxyTestOk() const { return m_network->proxyTestOk(); }
    bool proxyApplying() const { return m_network->proxyApplying(); }
    QString proxyStatusMessage() const { return m_network->proxyStatusMessage(); }
    QString proxyValidationError() const { return m_network->proxyValidationError(); }

    // Bluetooth
    bool bluetoothAvailable() const { return m_bluetooth->bluetoothAvailable(); }
    bool bluetoothEnabled() const { return m_bluetooth->bluetoothEnabled(); }
    bool bluetoothDiscoverable() const { return m_bluetooth->bluetoothDiscoverable(); }
    bool bluetoothScanning() const { return m_bluetooth->isScanning(); }
    QString bluetoothAdapterName() const { return m_bluetooth->adapterName(); }
    QString bluetoothConnectingAddress() const { return m_bluetooth->connectingAddress(); }
    QString bluetoothErrorMessage() const { return m_bluetooth->errorMessage(); }
    bool bluetoothPairPromptOpen() const { return m_bluetooth->pairPromptOpen(); }
    QString bluetoothPairDeviceName() const { return m_bluetooth->pairPromptDeviceName(); }
    QString bluetoothPairMode() const { return m_bluetooth->pairPromptMode(); }
    QString bluetoothPairCode() const { return m_bluetooth->pairPromptCode(); }
    QVariantList bluetoothDevices() const { return m_bluetooth->devices(); }

    // System
    int screenTimeoutMin() const { return m_system->screenTimeoutMin(); }
    int sleepAfterMin() const { return m_system->sleepAfterMin(); }
    int powerProfileIndex() const { return m_system->powerProfileIndex(); }
    int batteryPctMode() const { return m_system->batteryPctMode(); }
    bool lockOnSleep() const { return m_system->lockOnSleep(); }
    bool pamAuth() const { return m_system->pamAuth(); }
    int clipboardHistorySize() const { return m_system->clipboardHistorySize(); }
    int clipboardHistoryCount() const { return m_system->clipboardHistoryCount(); }
    bool hasBattery() const { return m_system->hasBattery(); }
    int batteryPercent() const { return m_system->batteryPercent(); }
    QString batteryState() const { return m_system->batteryState(); }
    bool onBattery() const { return m_system->onBattery(); }

    // Shortcuts
    QVariantList shortcuts() const { return m_shortcuts->shortcuts(); }
    QString recordingShortcutAction() const { return m_shortcuts->recordingAction(); }
    QString numLockStartup() const { return m_shortcuts->numLockStartup(); }
    bool disableWhileTyping() const { return m_shortcuts->disableWhileTyping(); }

    // Privacy
    QVariantList unverifiedApps() const { return m_privacy->unverifiedApps(); }
    int unverifiedAppsCount() const { return m_privacy->unverifiedAppsCount(); }
    int auditedAppsCount() const { return m_privacy->auditedAppsCount(); }
    int trustedOverridesCount() const { return m_privacy->trustedOverridesCount(); }
    bool rootKeyPresent() const { return m_privacy->rootKeyPresent(); }
    bool guardEnabled() const { return m_privacy->guardEnabled(); }
    bool sandboxEnabled() const { return m_privacy->sandboxEnabled(); }

    // Users
    QVariantList systemUsers() const { return m_users->users(); }

    // About
    QString osVersion() const { return m_about->osVersion(); }
    QString osName() const { return m_about->osName(); }
    QString kernelVersion() const { return m_about->kernelVersion(); }
    QString kernelRelease() const { return m_about->kernelRelease(); }
    QString osArch() const { return m_about->osArch(); }
    QString releaseChannel() const { return m_about->releaseChannel(); }
    QString releaseCodename() const { return m_about->releaseCodename(); }
    QString osType() const { return m_about->osType(); }
    QString windowingSystem() const { return m_about->windowingSystem(); }
    QString hardwareModel() const { return m_about->hardwareModel(); }
    QString virtualization() const { return m_about->virtualization(); }
    int cpuCores() const { return m_about->cpuCores(); }
    int cpuPhysicalCores() const { return m_about->cpuPhysicalCores(); }
    QString cpuModel() const { return m_about->cpuModel(); }
    QString cpuDisplayName() const { return m_about->cpuDisplayName(); }
    QString cpuTopologyText() const { return m_about->cpuTopologyText(); }
    QString cpuFrequencyText() const { return m_about->cpuFrequencyText(); }
    QString cpuCacheText() const { return m_about->cpuCacheText(); }
    QString cpuSteppingText() const { return m_about->cpuSteppingText(); }
    QString cpuMicrocodeText() const { return m_about->cpuMicrocodeText(); }
    QString memTotalText() const { return m_about->memTotalText(); }
    QString memUsedText() const { return m_about->memUsedText(); }
    int memUsedPercent() const { return m_about->memUsedPercent(); }
    QString memInfo() const { return m_about->memInfo(); }
    QString diskCapacityText() const { return m_about->diskCapacityText(); }
    QString diskUsedText() const { return m_about->diskUsedText(); }
    QString diskFreeText() const { return m_about->diskFreeText(); }
    int diskUsedPercent() const { return m_about->diskUsedPercent(); }
    QString storageInfo() const { return m_about->storageInfo(); }
    QString displayInfo() const { return m_about->displayInfo(); }
    QString graphicsEngine() const { return m_about->graphicsEngine(); }
    QString platformVersion() const { return m_about->platformVersion(); }
    QString appVersion() const { return m_about->platformVersion(); }
    QString osReleaseVersion() const { return m_about->osReleaseVersion(); }
    QString deviceHostname() const { return m_about->deviceHostname(); }
    bool hostnameChanging() const { return m_about->hostnameChanging(); }
    QString systemReportText() const { return m_about->systemReportText(); }
    bool updateChecking() const { return m_about->updateChecking(); }
    bool updateInstalling() const { return m_about->updateInstalling(); }
    int updatesAvailable() const { return m_about->updatesAvailable(); }
    QString updateStatus() const { return m_about->updateStatus(); }

    // User Profile
    QString currentUserName() const { return m_about->currentUserName(); }
    QString currentUserRealName() const { return m_about->currentUserRealName(); }
    QString userInitials() const { return m_about->userInitials(); }

    // Search
    QString searchQuery() const { return m_search->searchQuery(); }
    bool isSearching() const { return m_search->isSearching(); }
    QVariantList searchResults() const { return m_search->searchResults(); }
    Q_INVOKABLE bool isPageMatching(int pageIndex) const { return m_search->isPageMatching(pageIndex); }

    // Dock
    int dockIconSize() const { return m_dock->dockIconSize(); }
    bool dockMagnification() const { return m_dock->dockMagnification(); }
    double dockMagnifyScale() const { return m_dock->dockMagnifyScale(); }
    bool dockAutoHide() const { return m_dock->dockAutoHide(); }
    bool dockShowHoverTitle() const { return m_dock->dockShowHoverTitle(); }
    bool dockShowRunningIndicators() const { return m_dock->dockShowRunningIndicators(); }
    bool dockShowIndicators() const { return m_dock->dockShowIndicators(); }

    // Date & Time
    QString currentTime() const { return m_dateTime->currentTime(); }
    QString currentDate() const { return m_dateTime->currentDate(); }
    QString timezone() const { return m_dateTime->timezone(); }
    QString timezoneOffset() const { return m_dateTime->timezoneOffset(); }
    bool canNtp() const { return m_dateTime->canNtp(); }
    bool automaticTime() const { return m_dateTime->automaticTime(); }
    bool ntpSynchronized() const { return m_dateTime->ntpSynchronized(); }
    bool localRtc() const { return m_dateTime->localRtc(); }
    bool clock24h() const { return m_dateTime->clock24h(); }
    bool syncInProgress() const { return m_dateTime->syncInProgress(); }
    QString lastSyncText() const { return m_dateTime->lastSyncText(); }
    QString syncServerName() const { return m_dateTime->syncServerName(); }
    QString syncError() const { return m_dateTime->syncError(); }
    QString timezoneSearch() const { return m_dateTime->timezoneSearch(); }
    QVariantList filteredTimezones() const { return m_dateTime->filteredTimezones(); }
    QString timeFormatPreview() const { return m_dateTime->timeFormatPreview(); }
    int manualYear() const { return m_dateTime->manualYear(); }
    int manualMonth() const { return m_dateTime->manualMonth(); }
    int manualDay() const { return m_dateTime->manualDay(); }
    int manualHour() const { return m_dateTime->manualHour(); }
    int manualMinute() const { return m_dateTime->manualMinute(); }
    DateTimeController* dateTimeController() const { return m_dateTime.get(); }

public slots:
    void selectPage(int page);

    // Display
    void selectDisplay(int index) { m_display->selectDisplay(index); }
    void setProjectionMode(int mode) { m_display->setProjectionMode(mode); }
    void setSingleDisplayOnly(int index) { m_display->setSingleDisplayOnly(index); }
    void setOutputEnabled(int index, bool enabled) { m_display->setOutputEnabled(index, enabled); }
    void setOutputPrimary(int index) { m_display->setOutputPrimary(index); }
    void setOutputTransform(int index, int transform) { m_display->setOutputTransform(index, transform); }
    void setOutputPosition(int index, int x, int y) { m_display->setOutputPosition(index, x, y); }
    void keepDisplayChanges() { m_display->keepDisplayChanges(); }
    void revertDisplayChanges() { m_display->revertDisplayChanges(); }
    void identifyDisplays() { m_display->identifyDisplays(); }
    void setDisplayScaleIndex(int index) { m_display->setDisplayScaleIndex(index); }
    void setDisplayResolutionIndex(int index) { m_display->setResolutionIndex(index); }
    void setDisplayRefreshIndex(int index) { m_display->setRefreshIndex(index); }
    void setBrightness(int percent) { m_display->setBrightness(percent); }
    void setNightLight(bool enabled) { m_display->setNightLight(enabled); }
    void setNightLightDragging(bool dragging) { m_display->setNightLightDragging(dragging); }
    void previewNightLightTemp(int kelvin) { m_display->previewNightLightTemp(kelvin); }
    void setNightLightTemp(int kelvin) { m_display->setNightLightTemp(kelvin); }
    void setVrrEnabled(bool enabled) { m_display->setVrrEnabled(enabled); }
    void refreshDisplayHardware() { m_display->refreshHardware(); }

    // Sound
    void setVolume(int vol) { m_audio->setVolume(vol); }
    void setMuted(bool muted) { m_audio->setMuted(muted); }
    void setOutputDevice(int index) { m_audio->setOutputDevice(index); }
    void setInputVolume(int vol) { m_audio->setInputVolume(vol); }
    void setInputMuted(bool muted) { m_audio->setInputMuted(muted); }
    void setInputDevice(int index) { m_audio->setInputDevice(index); }
    void refreshAudioDevices() { m_audio->refreshAudioDevices(); }
    void syncAudioState() { m_audio->syncAudioState(); }
    void playTestSound() { m_audio->playTestSound(); }
    void playSoundPreview(int index) { m_audio->playSoundPreview(index); }

    // Personalization
    void setAccentIndex(int index) { m_personalization->setAccentIndex(index); }
    void setThemeMode(const QString& mode) { m_personalization->setThemeMode(mode); }
    void setFontSizeIndex(int index) { m_personalization->setFontSizeIndex(index); }
    void setAlttabStyle(const QString& style) { m_personalization->setAlttabStyle(style); }
    void setReducedMotion(bool enabled) { m_personalization->setReducedMotion(enabled); }
    void setWallpaperMode(const QString& mode) { m_personalization->setWallpaperMode(mode); }
    void setNumLockStartup(const QString& mode) { m_shortcuts->setNumLockStartup(mode); }
    void setDisableWhileTyping(bool enabled) { m_shortcuts->setDisableWhileTyping(enabled); }
    void setSelectedWallpaperIndex(int index) { m_personalization->setSelectedWallpaperIndex(index); }
    void importWallpaper(const QUrl& fileUrl) { m_personalization->importAndSelectWallpaper(fileUrl); }
    void pickWallpaperFile() { m_personalization->pickWallpaperFile(); }
    void closeWallpaperPicker() { m_personalization->closeWallpaperPicker(); }
    void openPickerDir(const QString& path) { m_personalization->openPickerDir(path); }
    void goPickerUp() { m_personalization->goPickerUp(); }
    void selectPickerFile(const QString& path) { m_personalization->selectPickerFile(path); }
    void scanWallpapers() { m_personalization->scanWallpapers(); }

    // Network
    void setWifiEnabled(bool enabled) { m_network->setWifiEnabled(enabled); }
    void triggerWifiScan() { m_network->triggerWifiScan(); }
    void connectWifi(const QString& ssid, const QString& password) { m_network->connectWifi(ssid, password); }
    void disconnectWifi() { m_network->disconnectWifi(); }
    void forgetWifi(const QString& ssid) { m_network->forgetWifi(ssid); }
    void setAskToJoinMode(int mode) { m_network->setAskToJoinMode(mode); }
    void connectEthernet(const QString& device) { m_network->connectEthernet(device); }
    void disconnectEthernet(const QString& device) { m_network->disconnectEthernet(device); }
    void refreshNetworkInterfaces() { m_network->refreshNetworkInterfaces(); }
    void pollWifiStatus() { m_network->pollWifiStatus(); }
    void reloadProxyConfig() { m_network->reloadProxyConfig(); }
    void clearProxyTestResult() { m_network->clearProxyTestResult(); }
    void testProxyConnection(const QString& mode,
                             const QString& httpHost,
                             const QString& httpPort,
                             const QString& httpsHost,
                             const QString& httpsPort,
                             const QString& bypass) {
        m_network->testProxyConnection(mode, httpHost, httpPort, httpsHost, httpsPort, bypass);
    }
    void applyProxyConfig(const QString& mode,
                          const QString& httpHost,
                          const QString& httpPort,
                          const QString& httpsHost,
                          const QString& httpsPort,
                          const QString& bypass) {
        m_network->applyProxyConfig(mode, httpHost, httpPort, httpsHost, httpsPort, bypass);
    }

    // Bluetooth
    void setBluetoothEnabled(bool enabled) { m_bluetooth->setBluetoothEnabled(enabled); }
    void setBluetoothDiscoverable(bool discoverable) { m_bluetooth->setBluetoothDiscoverable(discoverable); }
    void startBluetoothDiscovery() { m_bluetooth->startDiscovery(); }
    void stopBluetoothDiscovery() { m_bluetooth->stopDiscovery(); }
    void refreshBluetoothDevices() { m_bluetooth->refreshDevices(); }
    void pairBluetoothDevice(const QString& address) { m_bluetooth->pairAndConnect(address); }
    void disconnectBluetoothDevice(const QString& address) { m_bluetooth->disconnectDevice(address); }
    void removeBluetoothDevice(const QString& address) { m_bluetooth->removeDevice(address); }
    void respondBluetoothPairing(bool accept, const QString& code = QString()) { m_bluetooth->respondToPairing(accept, code); }

    // System
    void setScreenTimeoutMin(int min) { m_system->setScreenTimeoutMin(min); }
    void setSleepAfterMin(int min) { m_system->setSleepAfterMin(min); }
    void setPowerProfileIndex(int index) { m_system->setPowerProfileIndex(index); }
    void setBatteryPctMode(int mode) { m_system->setBatteryPctMode(mode); }
    void setLockOnSleep(bool enabled) { m_system->setLockOnSleep(enabled); }
    void setPamAuth(bool enabled) { m_system->setPamAuth(enabled); }
    void setClipboardHistorySize(int size) { m_system->setClipboardHistorySize(size); }
    void clearClipboardHistory() { m_system->clearClipboardHistory(); }
    void refreshPowerStatus() { m_system->refreshPowerStatus(); }
    void sessionLock() { m_system->sessionLock(); }
    void sessionSuspend() { m_system->sessionSuspend(); }
    void sessionReboot() { m_system->sessionReboot(); }
    void sessionShutdown() { m_system->sessionShutdown(); }

    // Keyboard Shortcuts
    void beginShortcutRecording(const QString& action) { m_shortcuts->beginRecording(action); }
    void cancelShortcutRecording() { m_shortcuts->cancelRecording(); }
    bool applyCapturedShortcut(const QString& action, int qtKey, int qtModifiers) {
        return m_shortcuts->applyShortcut(action, qtKey, qtModifiers);
    }
    void resetShortcuts() { m_shortcuts->resetDefaults(); }

    // Privacy
    void rescanApps() { m_privacy->rescanApps(); }
    void refreshUnverifiedApps() { m_privacy->rescanApps(); }
    void trustApp(const QString& hash) { m_privacy->trustApp(hash); }
    void clearTrustedOverrides() { m_privacy->clearTrustedOverrides(); }
    void setGuardEnabled(bool enabled) { m_privacy->setGuardEnabled(enabled); }
    void setSandboxEnabled(bool enabled) { m_privacy->setSandboxEnabled(enabled); }

    // Users
    void refreshUsers() { m_users->refreshUsers(); }
    void createUser(const QString& username, const QString& fullName, const QString& password, bool isAdmin) {
        m_users->createUser(username, fullName, password, isAdmin);
    }
    void changeUserPassword(const QString& username, const QString& currentPassword, const QString& newPassword) {
        m_users->changePassword(username, currentPassword, newPassword);
    }
    void setUserAdmin(const QString& username, bool isAdmin) {
        m_users->setUserAdmin(username, isAdmin);
    }
    void setUserFullName(const QString& username, const QString& fullName) {
        m_users->setUserFullName(username, fullName);
    }
    void deleteUser(const QString& username) { m_users->deleteUser(username); }

    // About
    void refreshSystemReport() { m_about->refreshSystemReport(); }
    void refreshAbout() { m_about->refreshSystemInfo(); m_about->refreshSystemReport(); }
    void copySystemReport() { m_about->copySystemReport(); }
    void copyVersionString() { m_about->copyVersionString(); }
    void copySoftwareDetails() { m_about->copySoftwareDetails(); }
    void copyHardwareDetails() { m_about->copyHardwareDetails(); }
    void copyProcessorDetails() { m_about->copyProcessorDetails(); }
    void checkForUpdates() { m_about->checkForUpdates(); }
    void installUpdates() { m_about->installUpdates(); }
    void setDeviceHostname(const QString& newName) { m_about->setDeviceHostname(newName); }

    // Search
    void setSearchQuery(const QString& query) { m_search->setSearchQuery(query); }
    void clearSearch() { m_search->clearSearch(); }

    // Dock
    void setDockIconSizeDragging(bool dragging) { m_dock->setDockIconSizeDragging(dragging); }
    void previewDockIconSize(int size) { m_dock->previewDockIconSize(size); }
    void setDockIconSize(int size) { m_dock->setDockIconSize(size); }
    void setDockMagnification(bool enabled) { m_dock->setDockMagnification(enabled); }
    void setDockMagnifyScaleDragging(bool dragging) { m_dock->setDockMagnifyScaleDragging(dragging); }
    void previewDockMagnifyScale(double scale) { m_dock->previewDockMagnifyScale(scale); }
    void setDockMagnifyScale(double scale) { m_dock->setDockMagnifyScale(scale); }
    void setDockAutoHide(bool enabled) { m_dock->setDockAutoHide(enabled); }
    void setDockShowHoverTitle(bool enabled) { m_dock->setDockShowHoverTitle(enabled); }
    void setDockShowRunningIndicators(bool enabled) { m_dock->setDockShowRunningIndicators(enabled); }
    void setDockShowIndicators(bool enabled) { m_dock->setDockShowIndicators(enabled); }
    void resetDockDefaults() { m_dock->resetDefaults(); }

    // Date & Time
    void refreshDateTime() { m_dateTime->refresh(); }
    void setAutomaticTime(bool enabled) { m_dateTime->setAutomaticTime(enabled); }
    void setManualDateTime(int year, int month, int day, int hour, int minute, int second = 0) {
        m_dateTime->setManualDateTime(year, month, day, hour, minute, second);
    }
    void setTimezone(const QString& tz) { m_dateTime->setTimezone(tz); }
    void setTimezoneSearch(const QString& query) { m_dateTime->setTimezoneSearch(query); }
    void setClock24h(bool enabled) { m_dateTime->setClock24h(enabled); }
    void setLocalRtc(bool localRtc) { m_dateTime->setLocalRtc(localRtc); }
    void syncNow() { m_dateTime->syncNow(); }

    // Wi-Fi Modal triggers
    void openWifiModal(const QString& ssid) { emit requestWifiModal(ssid); }
    void closeWifiModal() { emit dismissWifiModal(); }

    void loadConfig();
    void saveConfig();
    void onDaemonConfigChanged(const QString& key, const QDBusVariant& value);
    void onDaemonThemeChanged(const QString& themeName);

signals:
    void requestWifiModal(const QString& ssid);
    void dismissWifiModal();

    void currentPageChanged();
    void displayScaleIndexChanged();
    void brightnessChanged();
    void nightLightChanged();
    void nightLightTempChanged();
    void vrrEnabledChanged();
    void compositorInfoChanged();
    void displayHardwareChanged();
    void displayConfirmStateChanged();

    void volumeChanged();
    void mutedChanged();
    void outputDevicesChanged();
    void outputDeviceChanged();
    void inputVolumeChanged();
    void inputMutedChanged();
    void inputDevicesChanged();
    void inputDeviceChanged();

    void accentIndexChanged();
    void accentColorChanged();
    void themeModeChanged();
    void fontSizeIndexChanged();
    void alttabStyleChanged();
    void reducedMotionChanged();
    void wallpaperModeChanged();
    void numLockStartupChanged();
    void disableWhileTypingChanged();
    void selectedWallpaperIndexChanged();
    void wallpapersChanged();
    void wallpaperPickerChanged();

    void wifiEnabledChanged();
    void isScanningChanged();
    void isConnectingChanged();
    void connectedSsidChanged();
    void connectingSsidChanged();
    void ipAddressChanged();
    void activeInterfaceChanged();
    void statusMessageChanged();
    void connectedSignalBarsChanged();
    void networkInterfacesChanged();
    void ethernetDevicesChanged();
    void wifiNetworksChanged();
    void savedWifiNetworksChanged();
    void wifiDetailsChanged();
    void askToJoinModeChanged();
    void proxyStateChanged();
    void proxyTestHostChanged();
    void proxyTestChanged();
    void proxyApplyChanged();

    void bluetoothStateChanged();
    void bluetoothDevicesChanged();
    void bluetoothPairPromptChanged();

    void screenTimeoutMinChanged();
    void sleepAfterMinChanged();
    void powerProfileIndexChanged();
    void batteryPctModeChanged();
    void lockOnSleepChanged();
    void pamAuthChanged();
    void clipboardHistorySizeChanged();
    void clipboardHistoryCountChanged();
    void batteryStatusChanged();

    void unverifiedAppsChanged();
    void securityPolicyChanged();
    void systemUsersChanged();

    void aboutInfoChanged();
    void hostnameChangingChanged();
    void systemReportChanged();
    void updateStateChanged();
    void userInfoChanged();
    void searchQueryChanged();
    void searchResultsChanged();
    void shortcutsChanged();
    void shortcutRecordingChanged();

    void dockIconSizeChanged();
    void dockMagnificationChanged();
    void dockMagnifyScaleChanged();
    void dockAutoHideChanged();
    void dockShowHoverTitleChanged();
    void dockShowRunningIndicatorsChanged();
    void dockShowIndicatorsChanged();

    void dateTimeClockTicked();
    void dateTimeStateChanged();
    void clock24hChanged();
    void dateTimeSyncStateChanged();
    void timezoneFilterChanged();

    void toastNotification(const QString& message, bool isError);

private:
    void initControllers();
    void initDbusClient();
    void syncSettingToDaemon(const QString& key, const QVariant& value);

    int m_currentPage{0};
    bool m_loadingConfig{false};

    std::unique_ptr<DisplayController> m_display;
    std::unique_ptr<AudioController> m_audio;
    std::unique_ptr<NetworkController> m_network;
    std::unique_ptr<PersonalizationController> m_personalization;
    std::unique_ptr<SystemController> m_system;
    std::unique_ptr<AboutController> m_about;
    std::unique_ptr<PrivacyController> m_privacy;
    std::unique_ptr<SearchController> m_search;
    std::unique_ptr<BluetoothController> m_bluetooth;
    std::unique_ptr<UsersController> m_users;
    std::unique_ptr<ShortcutsController> m_shortcuts;
    std::unique_ptr<DockController> m_dock;
    std::unique_ptr<DateTimeController> m_dateTime;
};

} // namespace tinexus::settings_ui
