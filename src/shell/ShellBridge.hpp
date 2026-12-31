// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ShellBridge.hpp — C++20 QObject Bridge for tinexus-shell
// Ref: 05_UI_UX_GUIDELINES.md §6.4, 06_COMPONENT_DESIGN.md §8
// ============================================================================
#pragma once

#include <QtCore/QObject>
#include <QtDBus/QDBusAbstractAdaptor>
#include <QtCore/QString>
#include <common/WindowPreviewShm.hpp>
#include <QtCore/QMutex>
#include <QtQuick/QQuickItem>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QTimer>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtGui/QRegion>
#include <atomic>
#include <cstdint>
#include <QtCore/QVector>
#include <atomic>
#include <memory>
#include <mutex>

class QQuickWindow;
class QLocalSocket;
class QProcess;

namespace tinexus::common::ui {
class AppIconProvider;
}

namespace tinexus::shell {

class TinexusIconProvider;
class WindowThumbnailProvider;

class ShellBridge : public QObject {
    Q_OBJECT

    // Dynamic System Properties
    Q_PROPERTY(QString currentTime READ currentTime NOTIFY timeChanged)
    Q_PROPERTY(QString currentDate READ currentDate NOTIFY timeChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY batteryChanged)
    Q_PROPERTY(bool batteryCharging READ batteryCharging NOTIFY batteryChanged)
    Q_PROPERTY(int batteryPctMode READ batteryPctMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool networkConnected READ networkConnected NOTIFY networkChanged)
    Q_PROPERTY(bool wifiConnected READ wifiConnected NOTIFY networkChanged)
    Q_PROPERTY(bool ethernetConnected READ ethernetConnected NOTIFY networkChanged)
    Q_PROPERTY(QString activeNetworkType READ activeNetworkType NOTIFY networkChanged)
    Q_PROPERTY(QString ethernetSummary READ ethernetSummary NOTIFY networkChanged)
    Q_PROPERTY(int networkBars READ networkBars NOTIFY networkChanged)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY wifiChanged)
    Q_PROPERTY(bool wifiScanning READ wifiScanning NOTIFY wifiChanged)
    Q_PROPERTY(bool wifiConnecting READ wifiConnecting NOTIFY wifiChanged)
    Q_PROPERTY(QString connectedSsid READ connectedSsid NOTIFY wifiChanged)
    Q_PROPERTY(QString connectingSsid READ connectingSsid NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiIpAddress READ wifiIpAddress NOTIFY wifiChanged)
    Q_PROPERTY(int wifiSignalPercent READ wifiSignalPercent NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiBand READ wifiBand NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiLinkSpeed READ wifiLinkSpeed NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiStatusMessage READ wifiStatusMessage NOTIFY wifiChanged)
    Q_PROPERTY(QString wifiErrorMessage READ wifiErrorMessage NOTIFY wifiChanged)
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY wifiNetworksChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool soundMuted READ soundMuted WRITE setSoundMuted NOTIFY volumeChanged)
    Q_PROPERTY(QString outputDeviceName READ outputDeviceName NOTIFY volumeChanged)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(QString activeAppName READ activeAppName WRITE setActiveAppName NOTIFY activeAppChanged)
    Q_PROPERTY(QString activeWindowTitle READ activeWindowTitle NOTIFY activeAppChanged)
    Q_PROPERTY(QString logoUrl READ logoUrl CONSTANT)
    Q_PROPERTY(int activeWorkspaceId READ activeWorkspaceId NOTIFY workspaceStateChanged)
    Q_PROPERTY(int activeWorkspaceSlot READ activeWorkspaceSlot NOTIFY workspaceStateChanged)
    Q_PROPERTY(int activeSpacesCount READ activeSpacesCount NOTIFY workspaceStateChanged)
    Q_PROPERTY(bool activeSpaceFullscreen READ activeSpaceFullscreen NOTIFY workspaceStateChanged)
    Q_PROPERTY(bool fullscreenBarPeeking READ fullscreenBarPeeking WRITE setFullscreenBarPeeking NOTIFY fullscreenBarPeekingChanged)
    Q_PROPERTY(QString activeSpaceLabel READ activeSpaceLabel NOTIFY workspaceStateChanged)
    Q_PROPERTY(QVariantList workspaceCardsModel READ workspaceCardsModel NOTIFY workspaceCardsChanged)
    Q_PROPERTY(QVariantMap thumbRevs READ thumbRevs NOTIFY thumbRevsChanged)
    Q_PROPERTY(int thumbEpoch READ thumbEpoch NOTIFY thumbRevsChanged)
    Q_PROPERTY(QString wallpaperPath READ wallpaperPath NOTIFY appearanceChanged)
    Q_PROPERTY(bool compositorBlurActive READ compositorBlurActive NOTIFY compositorBlurActiveChanged)

    // Flyout & Dialog Visibility States
    Q_PROPERTY(bool logoMenuOpen READ logoMenuOpen WRITE setLogoMenuOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool appMenuOpen READ appMenuOpen WRITE setAppMenuOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool appGridOpen READ appGridOpen WRITE setAppGridOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool calendarOpen READ calendarOpen WRITE setCalendarOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool notificationsOpen READ notificationsOpen WRITE setNotificationsOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool volumeFlyoutOpen READ volumeFlyoutOpen WRITE setVolumeFlyoutOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool brightnessFlyoutOpen READ brightnessFlyoutOpen WRITE setBrightnessFlyoutOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool wifiFlyoutOpen READ wifiFlyoutOpen WRITE setWifiFlyoutOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool auraHubOpen READ auraHubOpen WRITE setAuraHubOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool clipboardHistoryOpen READ clipboardHistoryOpen WRITE setClipboardHistoryOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(QVariantList clipboardHistory READ clipboardHistory NOTIFY clipboardHistoryChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled NOTIFY bluetoothChanged)
    Q_PROPERTY(bool energySaverEnabled READ energySaverEnabled NOTIFY energySaverChanged)
    Q_PROPERTY(bool rebootConfirmationOpen READ rebootConfirmationOpen WRITE setRebootConfirmationOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool shutdownConfirmationOpen READ shutdownConfirmationOpen WRITE setShutdownConfirmationOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool powerConfirmationOpen READ powerConfirmationOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(QString pendingPowerAction READ pendingPowerAction NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool powerMenuOpen READ powerMenuOpen WRITE setPowerMenuOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(QString shutdownPhase READ shutdownPhase NOTIFY shutdownStateChanged)
    Q_PROPERTY(QString shutdownAction READ shutdownAction NOTIFY shutdownStateChanged)
    Q_PROPERTY(QVariantList shutdownBlockers READ shutdownBlockers NOTIFY shutdownStateChanged)
    Q_PROPERTY(bool aptUpdateOpen READ aptUpdateOpen NOTIFY flyoutStateChanged)
    Q_PROPERTY(bool aptUpdateRunning READ aptUpdateRunning NOTIFY aptUpdateChanged)
    Q_PROPERTY(bool aptUpdateOnline READ aptUpdateOnline NOTIFY aptUpdateChanged)
    Q_PROPERTY(bool aptUpdateSuccess READ aptUpdateSuccess NOTIFY aptUpdateChanged)
    Q_PROPERTY(QString aptUpdateStatus READ aptUpdateStatus NOTIFY aptUpdateChanged)
    Q_PROPERTY(QString aptUpdateLog READ aptUpdateLog NOTIFY aptUpdateChanged)

    Q_PROPERTY(bool notchExpanded READ notchExpanded WRITE setNotchExpanded NOTIFY notchExpandedChanged)
    Q_PROPERTY(bool mediaPlaying READ mediaPlaying NOTIFY mediaStateChanged)
    Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY mediaStateChanged)
    Q_PROPERTY(QString mediaArtist READ mediaArtist NOTIFY mediaStateChanged)
    Q_PROPERTY(qreal mediaProgress READ mediaProgress NOTIFY mediaStateChanged)
    Q_PROPERTY(QString mediaTimeStr READ mediaTimeStr NOTIFY mediaStateChanged)

    Q_PROPERTY(QVariantList notifications READ notifications NOTIFY notificationsChanged)
    Q_PROPERTY(QVariantList applicationsList READ applicationsList NOTIFY applicationsListChanged)
    Q_PROPERTY(QVariantList appGridModel READ appGridModel NOTIFY applicationsListChanged)

    // Dynamic Toast Notification Properties
    Q_PROPERTY(bool toastVisible READ toastVisible WRITE setToastVisible NOTIFY toastVisibleChanged)
    Q_PROPERTY(QString toastTitle READ toastTitle NOTIFY toastContentChanged)
    Q_PROPERTY(QString toastMessage READ toastMessage NOTIFY toastContentChanged)
    Q_PROPERTY(QString toastIcon READ toastIcon NOTIFY toastContentChanged)
    // Dynamic Screenshot Preview Properties (mini Fluid Diffusion -> bottom-right card)
    Q_PROPERTY(bool screenshotPreviewVisible READ screenshotPreviewVisible NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(QString screenshotPreviewPath READ screenshotPreviewPath NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(QString screenshotPreviewUrl READ screenshotPreviewUrl NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(int screenshotCaptureX READ screenshotCaptureX NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(int screenshotCaptureY READ screenshotCaptureY NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(int screenshotCaptureW READ screenshotCaptureW NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(int screenshotCaptureH READ screenshotCaptureH NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(bool screenshotIsArea READ screenshotIsArea NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(bool screenshotCopied READ screenshotCopied NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(int screenshotPreviewSeq READ screenshotPreviewSeq NOTIFY screenshotPreviewChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(QString themeMode READ themeMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool alttabVisible READ alttabVisible NOTIFY alttabChanged)
    Q_PROPERTY(int alttabIndex READ alttabIndex NOTIFY alttabChanged)
    Q_PROPERTY(QVariantList alttabEntries READ alttabEntries NOTIFY alttabChanged)
    Q_PROPERTY(int alttabTotalCount READ alttabTotalCount NOTIFY alttabChanged)
    Q_PROPERTY(QString alttabStyle READ alttabStyle NOTIFY appearanceChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY appearanceChanged)
    Q_PROPERTY(bool livePreviewGpuActive READ livePreviewGpuActive NOTIFY livePreviewGpuActiveChanged)
    Q_PROPERTY(bool identifyVisible READ identifyVisible NOTIFY identifyStateChanged)
    Q_PROPERTY(QVariantList identifyEntries READ identifyEntries NOTIFY identifyStateChanged)
    Q_PROPERTY(bool storeAvailable READ storeAvailable CONSTANT)

public:
    explicit ShellBridge(QObject* parent = nullptr);
    ~ShellBridge() override;

    void setShellWindow(QQuickWindow* window);
    void setAltTabWindow(QQuickWindow* window);
    void setIconProviders(TinexusIconProvider* shellIcons, tinexus::common::ui::AppIconProvider* appIcons);
    void setWindowThumbnailProvider(WindowThumbnailProvider* provider);
    struct SurfaceBlurRect {
        int32_t x{0};
        int32_t y{0};
        int32_t w{0};
        int32_t h{0};
        float cornerRadius{28.0f};
        float opacity{1.0f};
        bool operator==(const SurfaceBlurRect& o) const {
            return x == o.x && y == o.y && w == o.w && h == o.h &&
                   cornerRadius == o.cornerRadius && opacity == o.opacity;
        }
    };
    void syncBlurRegion(const QRegion& region);
    void syncShellBlurRects(bool visible, const QVector<SurfaceBlurRect>& rects);
    void syncShellBlurRectsDirect(bool visible, const QVector<SurfaceBlurRect>& rects);
    void syncSurfaceBlurRects(const char* wlNamespace, bool visible, const QVector<SurfaceBlurRect>& rects);
    static QString readPrimaryOutputConnector();
    bool identifyVisible() const { return m_identifyVisible; }
    QVariantList identifyEntries() const { return m_identifyEntries; }

    // Getters
    QString currentTime() const { return m_currentTime; }
    QString currentDate() const { return m_currentDate; }
    int batteryPercent() const { return m_batteryPercent; }
    bool batteryCharging() const { return m_batteryCharging; }
    int batteryPctMode() const { return m_batteryPctMode; }
    bool networkConnected() const { return m_networkConnected; }
    bool wifiConnected() const { return m_wifiConnected; }
    bool ethernetConnected() const { return m_ethernetConnected; }
    QString activeNetworkType() const { return m_activeNetworkType; }
    QString ethernetSummary() const { return m_ethernetSummary; }
    int networkBars() const { return m_networkBars; }
    bool wifiEnabled() const { return m_wifiEnabled; }
    bool wifiScanning() const { return m_wifiScanning; }
    bool wifiConnecting() const { return m_wifiConnecting; }
    QString connectedSsid() const { return m_connectedSsid; }
    QString connectingSsid() const { return m_connectingSsid; }
    QString wifiIpAddress() const { return m_wifiIpAddress; }
    int wifiSignalPercent() const { return m_wifiSignalPercent; }
    QString wifiBand() const { return m_wifiBand; }
    QString wifiLinkSpeed() const { return m_wifiLinkSpeed; }
    QString wifiStatusMessage() const { return m_wifiStatusMessage; }
    QString wifiErrorMessage() const { return m_wifiErrorMessage; }
    QVariantList wifiNetworks() const { return m_wifiNetworks; }
    int volume() const { return m_volume; }
    bool soundMuted() const { return m_soundMuted; }
    QString outputDeviceName() const { return m_outputDeviceName; }
    int brightness() const { return m_brightness; }
    QString activeAppName() const { return m_activeAppName; }
    QString activeWindowTitle() const { return m_activeWindowTitle; }
    QString logoUrl() const { return m_logoUrl; }
    int activeWorkspaceId() const { return m_activeWorkspaceId; }
    int activeWorkspaceSlot() const { return m_activeWorkspaceSlot; }
    int activeSpacesCount() const { return m_activeSpacesCount; }
    bool activeSpaceFullscreen() const { return m_activeSpaceFullscreen; }
    bool fullscreenBarPeeking() const { return m_fullscreenBarPeeking; }
    Q_INVOKABLE void setFullscreenBarPeeking(bool peeking);
    QString activeSpaceLabel() const { return m_activeSpaceLabel; }
    QVariantList workspaceCardsModel() const { return m_workspaceCardsModel; }
    QVariantMap thumbRevs() const { return m_thumbRevs; }
    int thumbEpoch() const { return m_thumbEpoch; }
    QString wallpaperPath() const { return m_wallpaperPath; }

    bool logoMenuOpen() const { return m_logoMenuOpen; }
    bool appMenuOpen() const { return m_appMenuOpen; }
    bool appGridOpen() const { return m_appGridOpen; }
    bool calendarOpen() const { return m_calendarOpen; }
    bool notificationsOpen() const { return m_notificationsOpen; }
    bool volumeFlyoutOpen() const { return m_volumeFlyoutOpen; }
    bool brightnessFlyoutOpen() const { return m_brightnessFlyoutOpen; }
    bool wifiFlyoutOpen() const { return m_wifiFlyoutOpen; }
    bool auraHubOpen() const { return m_auraHubOpen; }
    bool clipboardHistoryOpen() const { return m_clipboardHistoryOpen; }
    QVariantList clipboardHistory() const { return m_clipboardHistory; }
    bool bluetoothAvailable() const { return m_bluetoothAvailable; }
    bool bluetoothEnabled() const { return m_bluetoothEnabled; }
    bool energySaverEnabled() const { return m_energySaverEnabled; }
    bool rebootConfirmationOpen() const { return m_rebootConfirmationOpen; }
    bool shutdownConfirmationOpen() const { return m_shutdownConfirmationOpen; }
    bool powerConfirmationOpen() const { return m_rebootConfirmationOpen || m_shutdownConfirmationOpen || !m_pendingPowerAction.isEmpty(); }
    QString pendingPowerAction() const { return m_pendingPowerAction; }
    bool powerMenuOpen() const { return m_powerMenuOpen; }
    QString shutdownPhase() const { return m_shutdownPhase; }
    QString shutdownAction() const { return m_shutdownAction; }
    QVariantList shutdownBlockers() const { return m_shutdownBlockers; }
    bool aptUpdateOpen() const { return m_aptUpdateOpen; }
    bool aptUpdateRunning() const { return m_aptUpdateRunning; }
    bool aptUpdateOnline() const { return m_aptUpdateOnline; }
    bool aptUpdateSuccess() const { return m_aptUpdateSuccess; }
    QString aptUpdateStatus() const { return m_aptUpdateStatus; }
    QString aptUpdateLog() const { return m_aptUpdateLog; }

    bool notchExpanded() const { return m_notchExpanded; }
    bool mediaPlaying() const { return m_mediaPlaying; }
    QString mediaTitle() const { return m_mediaTitle; }
    QString mediaArtist() const { return m_mediaArtist; }
    qreal mediaProgress() const { return m_mediaProgress; }
    QString mediaTimeStr() const { return m_mediaTimeStr; }

    QVariantList notifications() const { return m_notifications; }
    QVariantList applicationsList() const { return m_applicationsList; }
    QVariantList appGridModel() const { return m_appGridModel; }
    [[nodiscard]] bool storeAvailable() const;

    bool toastVisible() const { return m_toastVisible; }
    QString toastTitle() const { return m_toastTitle; }
    QString toastMessage() const { return m_toastMessage; }
    QString toastIcon() const { return m_toastIcon; }

    // Setters
    void setVolume(int vol);
    void setSoundMuted(bool muted);
    void setBrightness(int bri);
    void setActiveAppName(const QString& name);
    void syncAudioState();

    void setToastVisible(bool visible);
    void setNotchExpanded(bool exp);
    void setLogoMenuOpen(bool open);
    void setAppMenuOpen(bool open);
    void setAppGridOpen(bool open);
    Q_INVOKABLE void setAppGridVisualOpen(bool visible);
    void setCalendarOpen(bool open);
    void setNotificationsOpen(bool open);
    void setVolumeFlyoutOpen(bool open);
    void setBrightnessFlyoutOpen(bool open);
    void setWifiFlyoutOpen(bool open);
    void setAuraHubOpen(bool open);
    void setClipboardHistoryOpen(bool open);
    void setRebootConfirmationOpen(bool open);
    void setShutdownConfirmationOpen(bool open);
    void setPowerMenuOpen(bool open);

    // Power & System Actions
    Q_INVOKABLE void requestReboot();
    Q_INVOKABLE void requestShutdown();
    Q_INVOKABLE void requestLogout();
    Q_INVOKABLE void requestSleep();
    Q_INVOKABLE void powerReboot();
    Q_INVOKABLE void powerShutdown();
    Q_INVOKABLE void powerSleep();
    Q_INVOKABLE void powerLogout();
    Q_INVOKABLE void powerLock();
    Q_INVOKABLE void focusBlockerWindow(const QString& windowIdStr);
    Q_INVOKABLE void cancelPowerAction();
    Q_INVOKABLE void forcePowerAction();
    Q_INVOKABLE void requestAptUpdate();
    Q_INVOKABLE void closeAptUpdate();

    // QML Invokables
    Q_INVOKABLE void closeAllFlyouts();
    Q_INVOKABLE void toggleLogoMenu();
    Q_INVOKABLE void toggleAppMenu();
    Q_INVOKABLE void toggleAppGrid();
    Q_INVOKABLE void toggleCalendar();
    Q_INVOKABLE void toggleNotifications();
    Q_INVOKABLE void toggleVolume();
    Q_INVOKABLE void toggleBrightness();
    Q_INVOKABLE void toggleWifiFlyout();
    Q_INVOKABLE void toggleAuraHub();
    Q_INVOKABLE void toggleClipboardHistory();
    Q_INVOKABLE void refreshClipboardHistory();
    Q_INVOKABLE bool selectClipboardEntry(int index);
    Q_INVOKABLE void clearClipboardHistory();
    Q_INVOKABLE void toggleBluetooth();
    Q_INVOKABLE void openBluetoothSettings();
    Q_INVOKABLE void toggleEnergySaver();
    Q_INVOKABLE void setWifiEnabled(bool enabled);
    Q_INVOKABLE void scanWifiNetworks();
    Q_INVOKABLE void connectWifi(const QString& ssid, const QString& password = QString());
    Q_INVOKABLE void disconnectWifi();
    Q_INVOKABLE void forgetWifi(const QString& ssid);
    Q_INVOKABLE void setWifiInputActive(bool active);
    Q_INVOKABLE void beginVolumeDrag();
    Q_INVOKABLE void endVolumeDrag();
    Q_INVOKABLE void beginBrightnessDrag();
    Q_INVOKABLE void endBrightnessDrag();
    Q_INVOKABLE void clearNotifications();
    Q_INVOKABLE void dismissNotification(int index);
    Q_INVOKABLE void dismissToast();
    Q_INVOKABLE void toggleMediaPlayback();
    Q_INVOKABLE void nextMediaTrack();
    Q_INVOKABLE void prevMediaTrack();
    Q_INVOKABLE void launchApp(const QString& execCmd);
    Q_INVOKABLE void launchAppWithId(const QString& execCmd, const QString& appId);
    Q_INVOKABLE bool hasNewWindowAction(const QString& desktopId) const;
    Q_INVOKABLE void launchNewWindow(const QString& desktopId);
    Q_INVOKABLE void openWifiSettings();
    Q_INVOKABLE void onNotchCenterClicked();
    Q_INVOKABLE void toggleLauncher();
    Q_INVOKABLE void requestBlur(bool enable = true, int radius = 28);
    Q_INVOKABLE [[nodiscard]] bool jellyFrameTraceEnabled() const;
    Q_INVOKABLE void syncOverlayGeometry();
    Q_INVOKABLE void syncAltTabBlur(bool visible, int x, int y, int width, int height, double opacity = 1.0);
    Q_INVOKABLE void switchWorkspace(int workspaceId);
    Q_INVOKABLE void moveWindowToWorkspace(const QString& windowIdStr, int workspaceId);
    Q_INVOKABLE void closeWindow(const QString& windowIdStr);
    Q_INVOKABLE void focusWindow(const QString& windowIdStr);
    Q_INVOKABLE void launchAppInWorkspace(const QString& execCmd, int workspaceId);
    Q_INVOKABLE void launchAppInWorkspaceWithId(const QString& execCmd, const QString& appId, int workspaceId);
    Q_INVOKABLE bool createFolderFromApps(const QString& sourceDesktopId, const QString& targetDesktopId);
    Q_INVOKABLE bool moveAppIntoFolder(const QString& sourceDesktopId, const QString& targetFolderTitle);
    Q_INVOKABLE bool removeAppFromFolder(const QString& desktopId);
    Q_INVOKABLE bool renameAppGridFolder(const QString& oldTitle, const QString& newTitle);
    Q_INVOKABLE bool reorderAppGridItem(const QString& sourceKey, const QString& targetKey, bool insertAfter);
    Q_INVOKABLE bool reorderFolderApp(const QString& folderTitle,
                                      const QString& sourceDesktopId,
                                      const QString& targetDesktopId,
                                      bool insertAfter);
    Q_INVOKABLE void requestWorkspaceSnapshot();
    Q_INVOKABLE void setOverviewCardMetrics(double cardWidth, double cardHeight);
    Q_INVOKABLE void syncAppGridBlurOpacity(double opacity, bool active);
    Q_INVOKABLE void selectAltTabIndex(int index, bool commit = false);
    Q_INVOKABLE void evaluateBatteryWarnings(int pct, bool charging);
    Q_INVOKABLE void toggleDarkMode();

public slots:
    void onNotificationAdded(uint id, const QString& appName, const QString& appIcon,
                            const QString& summary, const QString& body, int expireTimeout);
    void onNotificationClosed(uint id, uint reason);
    void reloadAppearance();
    void refreshCompositorBlurState();
    void onClipboardHistoryChanged(int count);
    void syncBluetoothState();
    void syncEnergySaverState();
    void syncBrightnessState();
    void syncMediaState();

    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    QString themeMode() const { return m_themeMode; }
    bool darkMode() const { return m_darkMode; }
    bool compositorBlurActive() const { return m_compositorBlurActive; }
    bool alttabVisible() const { return m_alttabVisible; }
    int alttabIndex() const { return m_alttabIndex; }
    QVariantList alttabEntries() const { return m_alttabEntries; }
    int alttabTotalCount() const { return m_alttabTotalCount; }
    QString alttabStyle() const { return m_alttabStyle; }
    bool reducedMotion() const { return m_reducedMotion; }
    bool livePreviewGpuActive() const { return m_livePreviewGpuActive; }
    Q_INVOKABLE bool showScreenshotPreview(const QString& filePath,
                                           int x,
                                           int y,
                                           int w,
                                           int h,
                                           bool isArea,
                                           bool copied);
    Q_INVOKABLE void dismissScreenshotPreview();
    Q_INVOKABLE void setScreenshotPreviewHovered(bool hovered);
    Q_INVOKABLE void openScreenshot();
    Q_INVOKABLE void showScreenshotInFiles();
    Q_INVOKABLE void copyScreenshot();
    Q_INVOKABLE void deleteScreenshot();
    Q_INVOKABLE void startScreenshotDrag();

    bool screenshotPreviewVisible() const { return m_screenshotPreviewVisible; }
    QString screenshotPreviewPath() const { return m_screenshotPreviewPath; }
    QString screenshotPreviewUrl() const { return m_screenshotPreviewUrl; }
    int screenshotCaptureX() const { return m_screenshotCaptureX; }
    int screenshotCaptureY() const { return m_screenshotCaptureY; }
    int screenshotCaptureW() const { return m_screenshotCaptureW; }
    int screenshotCaptureH() const { return m_screenshotCaptureH; }
    bool screenshotIsArea() const { return m_screenshotIsArea; }
    bool screenshotCopied() const { return m_screenshotCopied; }
    int screenshotPreviewSeq() const { return m_screenshotPreviewSeq; }

    Q_INVOKABLE void registerPreviewItem(QQuickItem* item,
                                           const QString& windowId,
                                           double cornerRadius,
                                           bool aspectCrop,
                                           bool highRate,
                                           int zOrder,
                                           const QString& kind,
                                           QQuickItem* clipItem = nullptr,
                                           double clipLeft = 0.0,
                                           double clipRight = 0.0);
    Q_INVOKABLE void unregisterPreviewItem(QQuickItem* item);

signals:
    void appearanceChanged();
    void compositorBlurActiveChanged();
    void alttabChanged();
    void livePreviewGpuActiveChanged();
    void identifyStateChanged();
    void timeChanged();
    void batteryChanged();
    void networkChanged();
    void wifiChanged();
    void wifiNetworksChanged();
    void volumeChanged();
    void brightnessChanged();
    void activeAppChanged();
    void workspaceStateChanged();
    void fullscreenBarPeekingChanged();
    void workspaceCardsChanged();
    void thumbRevsChanged();
    void appGridGestureStep(int delta);
    void flyoutStateChanged();
    void shutdownStateChanged();
    void clipboardHistoryChanged();
    void bluetoothChanged();
    void energySaverChanged();
    void aptUpdateChanged();
    void notificationsChanged();
    void applicationsListChanged();
    void notchExpandedChanged();
    void mediaStateChanged();
    void toastVisibleChanged();
    void toastContentChanged();
    void screenshotPreviewChanged();
    void overlayGeometrySyncRequested();

private slots:
    void updateClock();
    void pollBattery();
    void onNetworkManagerSignal();
    void onAppOrIconDirChanged();

private:
    void setupAppAndIconWatcher();
    void dispatchBatteryWarning(const QString& title,
                                const QString& body,
                                const QString& icon,
                                uint8_t urgency,
                                int toastDurationMs);
    void scanApplications();
    void syncWifiState(bool activeRescan = false);
    void syncActiveNotifications();
    void resolveLogoUrl();
    void setupIpcdClient();
    void tryConnectIpcd();
    void onIpcdConnected();
    void onIpcdReadyRead();
    void launchAppInternal(const QString& execCmd, const QString& appId, bool allowRestore);
    void sendIpcFrame(uint16_t msgType, const void* payload, uint32_t payloadLen);
    void beginGracefulPowerAction(const QString& action);
    void sendCloseWindowRaw(quint64 winId);
    void updateShutdownBlockersAndCheck();
    void enterExecutingPowerPhase();
    void executePowerActionNow(const QString& action);

    QString m_currentTime{"12:00 PM"};
    QString m_currentDate{"Wed, Sep 10"};
    int     m_batteryPercent{-1};
    bool    m_batteryCharging{false};
    int     m_batteryPctMode{2};
    bool    m_clock24h{false};
    bool    m_networkConnected{false};
    bool    m_wifiConnected{false};
    bool    m_ethernetConnected{false};
    QString m_activeNetworkType{QStringLiteral("none")};
    QString m_ethernetSummary;
    int     m_networkBars{0};
    bool    m_wifiEnabled{true};
    bool    m_wifiScanning{false};
    bool    m_wifiConnecting{false};
    bool    m_wifiInputActive{false};
    QString m_connectedSsid;
    QString m_connectingSsid;
    QString m_wifiIpAddress;
    int     m_wifiSignalPercent{0};
    QString m_wifiBand;
    QString m_wifiLinkSpeed;
    QString m_wifiStatusMessage{"Checking Wi-Fi..."};
    QString m_wifiErrorMessage;
    QVariantList m_wifiNetworks;
    bool    m_wifiResyncPending{false};
    QTimer  m_nmDebounceTimer;
    int     m_volume{75};
    bool    m_soundMuted{false};
    QString m_outputDeviceName{"Audio Output"};
    int     m_brightness{45};
    QString m_activeAppName{QStringLiteral("")};
    QString m_activeWindowTitle{QStringLiteral("")};
    QString m_logoUrl;
    void rebuildWorkspaceCards();
    int     m_activeWorkspaceId{1};
    int     m_activeWorkspaceSlot{1};
    int     m_activeSpacesCount{1};
    int     m_desktopCount{4};
    bool    m_activeSpaceFullscreen{false};
    bool    m_fullscreenBarPeeking{false};
    QString m_activeSpaceLabel{QStringLiteral("Desktop 1")};
    QVariantList m_orderedSpaces;
    QVariantList m_workspaceWindowsRaw;
    QVariantList m_workspaceCardsModel;
    QVariantMap  m_thumbRevs;
    int          m_thumbEpoch{0};
    int     m_wsOutputW{1920};
    int     m_wsOutputH{1080};

    QLocalSocket* m_ipcSocket{nullptr};
    std::mutex    m_ipcFdMutex;
    qintptr       m_ipcRawFd{-1};
    QTimer        m_ipcReconnectTimer;
    QByteArray    m_ipcReadBuf;
    std::atomic<uint32_t> m_ipcSeq{0};
    int           m_ipcBackoffMs{500};

    bool    m_notchExpanded{false};
    bool    m_mediaPlaying{false};
    QString m_mediaTitle{QStringLiteral("No Media Playing")};
    QString m_mediaArtist{QStringLiteral("No active media player")};
    qreal   m_mediaProgress{0.0};
    QString m_mediaTimeStr{QStringLiteral("--:--")};
    QString m_activeMprisService;

    bool    m_logoMenuOpen{false};
    bool    m_appMenuOpen{false};
    bool    m_appGridOpen{false};
    bool    m_appGridVisualOpen{false};
    bool    m_calendarOpen{false};
    bool    m_notificationsOpen{false};
    bool    m_volumeFlyoutOpen{false};
    bool    m_brightnessFlyoutOpen{false};
    bool    m_wifiFlyoutOpen{false};
    bool    m_auraHubOpen{false};
    bool    m_clipboardHistoryOpen{false};
    QVariantList m_clipboardHistory;
    bool    m_bluetoothAvailable{false};
    bool    m_bluetoothEnabled{false};
    bool    m_energySaverEnabled{false};
    int     m_preEnergySaverBrightness{-1};
    bool    m_rebootConfirmationOpen{false};
    bool    m_shutdownConfirmationOpen{false};
    QString m_pendingPowerAction;
    bool    m_powerMenuOpen{false};
    QString m_shutdownPhase{QStringLiteral("idle")};
    QString m_shutdownAction;
    QVariantList m_shutdownBlockers;
    QSet<quint64> m_shutdownCloseSentIds;
    QTimer  m_shutdownPollTimer;
    QElapsedTimer m_shutdownElapsed;
    bool    m_shutdownGotSnapshot{false};
    quint64 m_shutdownEpoch{0};
    bool    m_aptUpdateOpen{false};
    bool    m_aptUpdateRunning{false};
    bool    m_aptUpdateOnline{false};
    bool    m_aptUpdateSuccess{false};
    QString m_aptUpdateStatus;
    QString m_aptUpdateLog;
    QProcess* m_aptProcess{nullptr};

    bool    m_toastVisible{false};
    QString m_toastTitle;
    QString m_toastMessage;
    QString m_toastIcon;
    QTimer  m_toastTimer;

    bool    m_screenshotPreviewVisible{false};
    QString m_screenshotPreviewPath;
    QString m_screenshotPreviewUrl;
    int     m_screenshotCaptureX{0};
    int     m_screenshotCaptureY{0};
    int     m_screenshotCaptureW{0};
    int     m_screenshotCaptureH{0};
    bool    m_screenshotIsArea{false};
    bool    m_screenshotCopied{false};
    bool    m_screenshotHovered{false};
    int     m_screenshotPreviewSeq{0};
    bool    m_screenshotDragActive{false};
    QTimer  m_screenshotTimer;

    QVariantList m_notifications;
    QVariantList m_applicationsList;
    QVariantList m_appGridModel;
    QTimer       m_clockTimer;
    QTimer       m_batteryTimer;
    QTimer       m_audioTimer;
    QTimer       m_wifiTimer;
    QTimer       m_volumeApplyTimer;
    QTimer       m_brightnessApplyTimer;
    bool         m_aptUpdateCancelled{false};
    int          m_pendingVolume{-1};
    bool         m_pendingPersist{false};
    int          m_pendingBrightness{-1};
    bool         m_draggingVolume{false};
    bool         m_draggingBrightness{false};
    qint64       m_lastVolumeWriteMs{0};
    std::shared_ptr<std::atomic<uint64_t>> m_volumeEpoch{std::make_shared<std::atomic<uint64_t>>(0)};
    std::shared_ptr<std::atomic<bool>> m_audioPolling{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> m_audioWriting{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> m_brightnessWriting{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> m_wifiPolling{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> m_wifiConnectingFlag{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<std::atomic<bool>> m_appsScanning{std::make_shared<std::atomic<bool>>(false)};

    struct BlurProtocolState;
    std::unique_ptr<BlurProtocolState> m_blurState;
    std::unique_ptr<BlurProtocolState> m_altTabBlurState;
    QPointer<QQuickWindow> m_shellWindow;
    QPointer<QQuickWindow> m_altTabWindow;
    QRegion m_lastBlurRegion;
    bool    m_lastShellBlurVisible{false};
    QVector<SurfaceBlurRect> m_lastShellBlurRects;
    bool    m_lastAltTabBlurVisible{false};
    QVector<SurfaceBlurRect> m_lastAltTabBlurRects;
    bool    m_blurEnabled{true};
    int     m_blurRadius{28};
    bool    m_lastAppGridBlurActive{false};
    float   m_lastAppGridBlurOpacity{-1.0f};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QString m_themeMode{QStringLiteral("Dark")};
    bool    m_darkMode{true};
    bool    m_compositorBlurActive{false};
    QString m_wallpaperPath;
    bool    m_alttabVisible{false};
    int     m_alttabIndex{0};
    int     m_alttabTotalCount{0};
    QString m_alttabStyle{QStringLiteral("grid")};
    bool    m_reducedMotion{false};
    QVariantList m_alttabEntries;
    int     m_idleWifiTicks{0};
    bool    m_warnedLow20{false};
    bool    m_warnedCritical10{false};
    bool    m_batteryInitialized{false};
    qint64  m_lastNotifChimeMs{0};
    int     m_iconRevision{0};
    QFileSystemWatcher m_appWatcher;
    QFileSystemWatcher m_blurStateWatcher;
    QTimer  m_appWatchDebounceTimer;
    TinexusIconProvider* m_shellIconProvider{nullptr};
    tinexus::common::ui::AppIconProvider* m_appIconProvider{nullptr};
    WindowThumbnailProvider* m_windowThumbProvider{nullptr};
    struct RegisteredPreview {
        QPointer<QQuickItem> item;
        QPointer<QQuickItem> clipItem;
        QPointer<QQuickWindow> ownerWindow;
        uint64_t windowId{0};
        float cornerRadius{0.0f};
        float clipLeft{0.0f};
        float clipRight{0.0f};
        bool aspectCrop{true};
        bool highRate{false};
        int32_t zOrder{0};
        bool isAltTab{false};
    };
    mutable QMutex m_previewMutex;
    std::vector<RegisteredPreview> m_previewItems;
    tinexus::common::shm::WindowPreviewShmWriter m_previewShmWriter;
    double m_ovCardW{1040.0};
    double m_ovCardH{650.0};
    bool   m_appGridOrderSeeded{false};
    void persistAppGridOrderAndRebuild();
    QStringList m_appGridRootOrder;
    QHash<QString, QStringList> m_appGridFolderOrders;
    bool m_livePreviewGpuActive{false};
    bool m_identifyVisible{false};
    QVariantList m_identifyEntries;
    void hookPreviewWindowSync(QQuickWindow* window);
    void publishLivePreviewSlotsFromSync();
    void sendPreviewShmInfo();
};

class ShellDBusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.tinexus.shell")

public:
    explicit ShellDBusAdaptor(ShellBridge* bridge);

public slots:
    bool ShowScreenshotPreview(const QString& filePath,
                               int x,
                               int y,
                               int w,
                               int h,
                               bool isArea,
                               bool copied);

private:
    QPointer<ShellBridge> m_bridge;
};

} // namespace tinexus::shell
