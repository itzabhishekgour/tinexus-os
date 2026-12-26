// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DockBridge.hpp — C++20 QObject Bridge for tinexus-dock
// Ref: 05_UI_UX_GUIDELINES.md §5, 06_COMPONENT_DESIGN.md §8
// Reuses: SpringStatePortable.hpp (portable spring math), IpcBridge pattern (IPC bridge)
// Slice 3: Click, Activate, Context Menu Overlay Routing
// Slice 4: Single-Icon Elevation & Auto-Hide State Controller
// Slice 6: Wayland File Drag-and-Drop Drop Target Integration
// Slice 7: Stacks Popover & D-Bus Badges Integration
// Search & D-Bus: Standardized on Qt6 D-Bus (io.tinexus.shell.Dock)
// ============================================================================
#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QByteArray>
#include <QtCore/QUrl>
#include <QtCore/QRect>
#include <QtCore/QFileSystemWatcher>
#include <QtDBus/QDBusVariant>
#include <common/SpringStatePortable.hpp>
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>

QT_BEGIN_NAMESPACE
class QDBusInterface;
class QLocalSocket;
QT_END_NAMESPACE

namespace tinexus::dock {

class DockAdaptor;

enum class DockIconAppState : int {
    NotRunning     = 0,
    RunningFocused = 1,
    RunningBg      = 2,
    Minimized      = 3
};

struct DockIconItem {
    QString appId;
    QString label;
    QString exec;
    QString iconType; // "terminal", "folder", "gear", "barchart", "package", "separator", "trash", "stack"
    QUrl    iconUrl;
    DockIconAppState appState{DockIconAppState::NotRunning};
    int     toplevelCount{0};
    uint32_t badgeCount{0};
    bool    needsAttention{false};
    bool    isLaunching{false};
    qint64  launchStartMs{0};
    qint64  lastBounceHopMs{0};

    tinexus::animation::SpringState scaleSpring{};
    tinexus::animation::SpringState bounceSpring{};

    double centerX{0.0};

    DockIconItem(QString id, QString lbl, QString ex, QString icn, DockIconAppState st, int topCount = 0, uint32_t badge = 0, bool attention = false, QUrl url = {})
        : appId(std::move(id)), label(std::move(lbl)), exec(std::move(ex)), iconType(std::move(icn)),
          iconUrl(std::move(url)), appState(st), toplevelCount(topCount), badgeCount(badge), needsAttention(attention) {}
};

class DockModel;
class DockMenuPopup;
class DockWindow;
class StacksPopup;
class RestInTrayPopup;

class DockBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList icons READ iconsList NOTIFY iconsChanged)
    Q_PROPERTY(int iconCount READ iconCount NOTIFY iconStructureChanged)
    Q_PROPERTY(int minimizedCount READ minimizedCount NOTIFY minimizedWindowsChanged)
    Q_PROPERTY(int minimizedGroupCount READ minimizedGroupCount NOTIFY minimizedWindowsChanged)
    Q_PROPERTY(QVariantList minimizedWindows READ minimizedWindows NOTIFY minimizedWindowsChanged)
    Q_PROPERTY(QVariantList minimizedGroups READ minimizedGroups NOTIFY minimizedWindowsChanged)
    Q_PROPERTY(bool trayVisible READ trayVisible NOTIFY minimizedWindowsChanged)
    Q_PROPERTY(double restInTrayWidth READ restInTrayWidth NOTIFY layoutChanged)
    Q_PROPERTY(double restInTrayHeight READ restInTrayHeight NOTIFY layoutChanged)
    Q_PROPERTY(double restInTrayChipHeight READ restInTrayChipHeight NOTIFY layoutChanged)
    Q_PROPERTY(int hoveredIndex READ hoveredIndex NOTIFY hoverChanged)
    Q_PROPERTY(double pillWidth READ pillWidth NOTIFY layoutChanged)
    Q_PROPERTY(double pillHeight READ pillHeight NOTIFY layoutChanged)
    Q_PROPERTY(double baseSize READ baseSize NOTIFY layoutChanged)
    Q_PROPERTY(double gap READ gap CONSTANT)
    Q_PROPERTY(double dockPad READ dockPad CONSTANT)
    Q_PROPERTY(double dockBotMargin READ dockBotMargin CONSTANT)
    Q_PROPERTY(double exclusiveZone READ exclusiveZone NOTIFY layoutChanged)
    Q_PROPERTY(bool magnifyEnabled READ magnifyEnabled NOTIFY dockPreferencesChanged)
    Q_PROPERTY(double maxScale READ maxScale NOTIFY dockPreferencesChanged)
    Q_PROPERTY(bool showHoverTitle READ showHoverTitle NOTIFY dockPreferencesChanged)
    Q_PROPERTY(bool showIndicators READ showIndicators NOTIFY dockPreferencesChanged)
    Q_PROPERTY(bool effectiveAutoHide READ effectiveAutoHide NOTIFY effectiveAutoHideChanged)
    Q_PROPERTY(bool hasMaximizedWindows READ hasMaximizedWindows NOTIFY effectiveAutoHideChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool compositorBlurActive READ compositorBlurActive NOTIFY compositorBlurActiveChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)

    // Slice 4: Auto-Hide properties
    Q_PROPERTY(bool autoHideEnabled READ autoHideEnabled WRITE setAutoHideEnabled NOTIFY autoHideEnabledChanged)
    Q_PROPERTY(int autoHideState READ autoHideState WRITE setAutoHideState NOTIFY autoHideStateChanged)

    // Slice 6: Wayland File Drag-and-Drop
    Q_PROPERTY(int dropTargetIndex READ dropTargetIndex NOTIFY dropTargetChanged)

public:
    static constexpr double BASE_SIZE       = 48.0;
    static constexpr double GAP             = 14.0;
    static constexpr double DOCK_PAD        = 16.0;
    static constexpr double DOCK_BOT_MARGIN = 14.0;
    static constexpr double PILL_HEIGHT     = 68.0;
    static constexpr double MAX_SCALE       = 1.16;

    explicit DockBridge(QObject* parent = nullptr);
    ~DockBridge() override;

    [[nodiscard]] QVariantList iconsList() const;
    [[nodiscard]] int iconCount() const { return static_cast<int>(m_icons.size()); }
    [[nodiscard]] int minimizedCount() const { return static_cast<int>(m_minimizedList.size()); }
    [[nodiscard]] int minimizedGroupCount() const { return static_cast<int>(m_minimizedGroups.size()); }
    [[nodiscard]] QVariantList minimizedWindows() const { return m_minimizedList; }
    [[nodiscard]] QVariantList minimizedGroups() const { return m_minimizedGroups; }
    [[nodiscard]] bool trayVisible() const { return !m_minimizedList.isEmpty(); }
    [[nodiscard]] double restInTrayWidth() const { return m_restInTrayWidth; }
    [[nodiscard]] double restInTrayHeight() const { return m_restInTrayHeight; }
    [[nodiscard]] double restInTrayChipHeight() const { return std::clamp(m_baseSize * 0.78, 34.0, 50.0); }
    [[nodiscard]] int hoveredIndex() const { return m_hoveredIndex; }
    [[nodiscard]] double pillWidth() const { return m_pillWidth; }
    [[nodiscard]] double pillHeight() const { return m_baseSize + 20.0; }
    [[nodiscard]] double baseSize() const { return m_baseSize; }
    [[nodiscard]] double gap() const { return GAP; }
    [[nodiscard]] double dockPad() const { return DOCK_PAD; }
    [[nodiscard]] double dockBotMargin() const { return DOCK_BOT_MARGIN; }
    [[nodiscard]] double exclusiveZone() const { return DOCK_BOT_MARGIN + pillHeight() + 8.0; }
    [[nodiscard]] bool magnifyEnabled() const { return m_magnifyEnabled; }
    [[nodiscard]] double maxScale() const { return m_maxScale; }
    [[nodiscard]] bool showHoverTitle() const { return m_showHoverTitle; }
    [[nodiscard]] bool showIndicators() const { return m_showIndicators; }
    [[nodiscard]] bool reducedMotion() const { return m_reducedMotion; }
    void setReducedMotion(bool val);
    [[nodiscard]] bool compositorBlurActive() const { return m_compositorBlurActive; }
    Q_INVOKABLE [[nodiscard]] bool jellyFrameTraceEnabled() const;

    [[nodiscard]] bool autoHideEnabled() const { return m_autoHideEnabled; }
    Q_INVOKABLE void setAutoHideEnabled(bool val);
    [[nodiscard]] bool hasMaximizedWindows() const { return m_hasMaximizedWindows; }
    [[nodiscard]] bool effectiveAutoHide() const { return m_autoHideEnabled || m_hasMaximizedWindows; }
    [[nodiscard]] int autoHideState() const { return m_autoHideState; }
    Q_INVOKABLE void setAutoHideState(int val);

    [[nodiscard]] int dropTargetIndex() const { return m_dropTargetIndex; }
    Q_INVOKABLE void setDropTargetIndex(int idx);

    // QML Invokables
    Q_INVOKABLE void handleHover(double mouseX);
    Q_INVOKABLE void resetHover();
    Q_INVOKABLE void onIconClicked(int index);
    Q_INVOKABLE void activateApp(const QString& appId);
    Q_INVOKABLE void restoreMinimizedWindow(int index);
    Q_INVOKABLE void closeMinimizedWindow(int index);
    Q_INVOKABLE void restoreMinimizedByHandle(qulonglong handleId);
    Q_INVOKABLE void closeMinimizedByHandle(qulonglong handleId);
    Q_INVOKABLE void onTrayGroupClicked(int groupIndex, double screenCenterX = 0.0, double screenTopY = 0.0);
    Q_INVOKABLE void onTrayGroupHovered(int groupIndex, double screenCenterX, double screenTopY);
    Q_INVOKABLE void onTrayHoverExited();
    Q_INVOKABLE void setTrayContainerHovered(bool hovered);
    Q_INVOKABLE void requestContextMenu(int index);
    Q_INVOKABLE void updateLayout(double totalWindowWidth);
    Q_INVOKABLE void updateScreenGeometry(double totalWindowWidth, double totalWindowHeight,
                                          double screenX = 0.0, double screenY = 0.0);
    Q_INVOKABLE void minimizeApp(const QString& appId);
    Q_INVOKABLE void closeApp(const QString& appId);
    Q_INVOKABLE void forceQuitApp(const QString& appId);
    Q_INVOKABLE void spawnApp(const QString& execCmd);

    // Slice 4: Auto-Hide invokables
    Q_INVOKABLE void requestHide();
    Q_INVOKABLE void requestReveal();
    Q_INVOKABLE void toggleAutoHide();

    // Slice 5: Drag Rearrange & Poof invokables
    Q_INVOKABLE void moveItem(int fromIndex, int toIndex);
    Q_INVOKABLE void unpinApp(const QString& appId);
    Q_INVOKABLE void commitMove();

    // Slice 6: Wayland File Drag-and-Drop invokable
    Q_INVOKABLE void launchWithUris(const QString& appId, const QStringList& uris);

    // C++ API for external states & test harness
    void attachModel(DockModel* model);
    void attachMenuPopup(DockMenuPopup* popup);
    void attachDockWindow(DockWindow* dockWindow);
    void attachStacksPopup(StacksPopup* stacksPopup);
    void attachTrayPopup(RestInTrayPopup* trayPopup);
    [[nodiscard]] DockMenuPopup* menuPopup() const { return m_menuPopup; }
    [[nodiscard]] DockWindow* dockWindow() const { return m_dockWindow; }
    [[nodiscard]] StacksPopup* stacksPopup() const { return m_stacksPopup; }
    [[nodiscard]] RestInTrayPopup* trayPopup() const { return m_trayPopup; }
    void updateIconState(const QString& appId, DockIconAppState state);
    void tickAnimations(double dt);
    const std::vector<DockIconItem>& rawIcons() const { return m_icons; }

    // Pin & Attention management
    void pinApp(const QString& appId);
    void requestAttention(const QString& appId);
    void updateTrashBadge();
    void emptyTrash();

    // D-Bus query & notification helpers
    [[nodiscard]] QStringList runningApps() const;
    [[nodiscard]] QString focusedApp() const;
    [[nodiscard]] uint totalBadgeCount() const;
    [[nodiscard]] uint badgeCount(const QString& appId) const;
    [[nodiscard]] QVariantMap badgeCounts() const;
    void setBadgeCount(const QString& appId, uint count);
    void queryIconPosition(const QString& appId, int& x, int& y, int& w, int& h) const;
    void restoreWindow(const QString& appId);
    void raiseApp(const QString& appId);

signals:
    void iconsChanged();
    void iconStructureChanged();
    void minimizedWindowsChanged();
    void hoverChanged();
    void layoutChanged();
    void reducedMotionChanged();
    void compositorBlurActiveChanged();
    void autoHideEnabledChanged(bool enabled);
    void effectiveAutoHideChanged();
    void autoHideStateChanged(int state);
    void revealRequested();
    void hideRequested();
    void dropTargetChanged(int index);
    void dockPreferencesChanged();

public slots:
    void syncFromModel();
    void syncMinimizedWindows();
    void onMaximizedWindowsChanged(bool hasMaximized);
    void onMenuActionTriggered(const QString& action, const QString& appId, const QVariantMap& params);

    // D-Bus slots: window state change handlers
public slots:
    void reloadAppearance();
    void refreshCompositorBlurState();
    void onSettingsConfigChanged(const QString& key, const QDBusVariant& value);
    void applyDockPreferences(int iconSize, bool magnification, double magnifyScale, bool autoHide, bool showIndicators);
    void applyDockDisplayOptions(bool showHoverTitle, bool showRunningIndicators);

    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    bool darkMode() const { return m_darkMode; }

    void onDBusNotifyMinimized(const QString& appId, qulonglong surfaceId);
    void onDBusNotifyRestored(const QString& appId, qulonglong surfaceId);
    void onDBusNotifyFocusChanged(const QString& appId, bool isFocused);
    void onDBusNotifyAppStarted(const QString& appId, qulonglong surfaceId);
    void onDBusNotifyAppClosed(const QString& appId, qulonglong surfaceId);
    void onDBusQueryIconPosition(const QString& appId);

private slots:
    void onAnimationTimer();
    void onIpcdConnected();
    void onIpcdReadyRead();
    void tryConnectIpcd();

private:
    void setupDBus();
    void setupIpcdClient();
    void sendIpcFrame(uint16_t msgType, const void* payload, uint32_t payloadLen);
    void sendIconPosition(const QString& appId);
    void sendAllIconPositions();
    void publishBlurRegion(int x, int y, int w, int h, double cornerRadius, bool visible);
    void sendRaiseAndFocus(const QString& appId);
    void launchWithFiles(const QString& execLine, const QStringList& uris);
    void recomputeLayout(bool syncIpc = true);
    void requestAnimation();
    void loadConfig();
    void loadSettingsConfig();
    void saveConfig();
    void applyAutoHideFromSettings(bool val);
    void setIconSizeInternal(int size);
    void setMagnifyEnabledInternal(bool enabled);
    void setMaxScaleInternal(double scale);
    void setShowHoverTitleInternal(bool enabled);
    void setShowIndicatorsInternal(bool enabled);
    void setupAppAndIconWatcher();
    void sendAppLaunchingIpc(const QString& appId);

    std::vector<DockIconItem> m_icons;
    QVariantList m_minimizedList;
    QVariantList m_minimizedGroups;
    double m_restInTrayWidth{0.0};
    double m_restInTrayHeight{54.0};
    DockModel* m_model{nullptr};
    DockMenuPopup* m_menuPopup{nullptr};
    DockWindow* m_dockWindow{nullptr};
    StacksPopup* m_stacksPopup{nullptr};
    RestInTrayPopup* m_trayPopup{nullptr};
    QTimer m_idleHideTimer;
    bool m_trayHovered{false};
    double m_lastPopupAnchorX{0.0};
    double m_lastPopupAnchorY{0.0};

    int    m_hoveredIndex{-1};
    int    m_dropTargetIndex{-1};
    double m_mouseX{-1.0};
    double m_windowWidth{800.0};
    double m_screenHeight{1080.0};
    double m_screenX{0.0};
    double m_screenY{0.0};
    double m_pillWidth{0.0};
    double m_baseSize{BASE_SIZE};
    bool   m_magnifyEnabled{true};
    double m_maxScale{MAX_SCALE};
    bool   m_showHoverTitle{true};
    bool   m_showIndicators{true};
    bool   m_applyingFromSettings{false};
    bool   m_hasSettingsAutoHide{false};
    bool   m_reducedMotion{false};
    bool   m_compositorBlurActive{false};
    bool   m_autoHideEnabled{false};
    bool   m_hasMaximizedWindows{false};
    int    m_autoHideState{0}; // 0=Visible, 1=Peaking, 2=Hidden

    QTimer m_animTimer;
    QTimer m_hoverTimer;
    QTimer m_appWatchDebounceTimer;
    QElapsedTimer m_animClock;
    QFileSystemWatcher m_trashWatcher;
    QFileSystemWatcher m_appWatcher;
    QDBusInterface* m_compIface{nullptr};
    DockAdaptor* m_dockAdaptor{nullptr};
    QLocalSocket* m_ipcSocket{nullptr};
    QTimer m_ipcReconnectTimer;
    int m_ipcBackoffMs{500};
    QByteArray m_ipcReadBuf;
    uint32_t m_ipcSeq{0};
    std::unordered_map<std::string, QRect> m_lastSentIconCoords;
    QRect m_lastSentBlurRect{};
    double m_lastSentBlurRadius{-1.0};
    bool m_lastSentBlurVisible{false};
    std::unordered_map<std::string, uint32_t> m_badgeMap;
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool    m_darkMode{true};

signals:
    void appearanceChanged();
};

} // namespace tinexus::dock
