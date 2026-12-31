// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LauncherBridge.hpp — C++20 QObject Bridge for tinexus-launcher
// Ref: 05_UI_UX_GUIDELINES.md §4.2, §5.4, §5.5, §6.1, §6.4, §10.2
// ============================================================================
#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QFileSystemWatcher>
#include <QtGui/QRegion>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

class QQuickWindow;
class QLocalSocket;
class QTimer;

namespace tinexus::common::ui {
class AppIconProvider;
}

namespace tinexus::launcher {

struct LauncherItem {
    QString name;
    QString exec;
    QString description;
    QString icon;
    QString kind; // "App", "System", "Calculator", "Settings", "File", "Web", "Store"
    bool    isTerminal{false};
    QString keywords{};
    QString desktopId{};
    bool    singleMainWindow{false};

    LauncherItem() = default;
    LauncherItem(QString n, QString e, QString d, QString i, QString k, bool t = false, QString kw = {}, QString did = {}, bool smw = false)
        : name(std::move(n)), exec(std::move(e)), description(std::move(d)),
          icon(std::move(i)), kind(std::move(k)), isTerminal(t), keywords(std::move(kw)),
          desktopId(std::move(did)), singleMainWindow(smw) {}
};

class LauncherBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY selectedIndexChanged)
    Q_PROPERTY(QVariantList results READ resultsList NOTIFY resultsChanged)
    Q_PROPERTY(bool hasResults READ hasResults NOTIFY resultsChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool compositorBlurActive READ compositorBlurActive NOTIFY compositorBlurActiveChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(bool confirmOpen READ confirmOpen NOTIFY confirmChanged)
    Q_PROPERTY(QString confirmTitle READ confirmTitle NOTIFY confirmChanged)
    Q_PROPERTY(QString confirmMessage READ confirmMessage NOTIFY confirmChanged)
    Q_PROPERTY(QString confirmButtonLabel READ confirmButtonLabel NOTIFY confirmChanged)
    Q_PROPERTY(bool confirmDanger READ confirmDanger NOTIFY confirmChanged)

public:
    explicit LauncherBridge(QObject* parent = nullptr);
    ~LauncherBridge() override;

    void setLauncherWindow(QQuickWindow* window);
    void setAppIconProvider(tinexus::common::ui::AppIconProvider* provider);

    [[nodiscard]] QString query() const { return m_query; }
    [[nodiscard]] int selectedIndex() const { return m_selectedIndex; }
    [[nodiscard]] QVariantList resultsList() const;
    [[nodiscard]] bool hasResults() const { return !m_results.empty(); }
    [[nodiscard]] bool reducedMotion() const { return m_reducedMotion; }
    [[nodiscard]] bool compositorBlurActive() const { return m_compositorBlurActive; }
    [[nodiscard]] bool darkMode() const { return m_darkMode; }
    [[nodiscard]] QString accentColor() const { return m_accentColor; }
    [[nodiscard]] int accentIndex() const { return m_accentIndex; }
    [[nodiscard]] QString accentBtnText() const { return m_accentBtnText; }
    [[nodiscard]] bool confirmOpen() const { return m_confirmOpen; }
    [[nodiscard]] QString confirmTitle() const { return m_confirmTitle; }
    [[nodiscard]] QString confirmMessage() const { return m_confirmMessage; }
    [[nodiscard]] QString confirmButtonLabel() const { return m_confirmButtonLabel; }
    [[nodiscard]] bool confirmDanger() const { return m_confirmDanger; }

    void setQuery(const QString& q);
    void setSelectedIndex(int idx);
    void setReducedMotion(bool rm);

    // QML Invokables
    Q_INVOKABLE void selectNext();
    Q_INVOKABLE void selectPrev();
    Q_INVOKABLE void launchSelected();
    Q_INVOKABLE void launchIndex(int idx);
    Q_INVOKABLE void tabComplete();
    Q_INVOKABLE void closeLauncher();
    Q_INVOKABLE void notifyVisibilityChanged(bool visible);
    Q_INVOKABLE void pinToDock(int idx);
    Q_INVOKABLE void pinToDockByAppId(const QString& appId);
    Q_INVOKABLE bool canUninstallIndex(int idx) const;
    Q_INVOKABLE void uninstallIndex(int idx);
    Q_INVOKABLE bool canOpenNewWindowIndex(int idx) const;
    Q_INVOKABLE void openNewWindowIndex(int idx);
    Q_INVOKABLE void syncBlurRegion(int x, int y, int width, int height, bool visible = true, double cornerRadius = 28.0);
    Q_INVOKABLE void reloadAppsAndIcons();
    Q_INVOKABLE bool jellyFrameTraceEnabled() const;
    Q_INVOKABLE void confirmPendingAction();
    Q_INVOKABLE void cancelPendingAction();

public slots:
    void reloadAppearance();

    // Test Harness Support
    void setAllApps(const std::vector<LauncherItem>& apps);
    const std::vector<LauncherItem>& rawResults() const { return m_results; }

    static bool tryEvalCalc(const QString& q, double& outVal);

signals:
    void queryChanged();
    void selectedIndexChanged();
    void resultsChanged();
    void reducedMotionChanged();
    void compositorBlurActiveChanged();
    void appearanceChanged();
    void closeRequested();
    void confirmChanged();

private:
    void refreshResults();
    void scanDesktopApps();
    void refreshCompositorBlurState();
    void indexUserFilesAsync();
    void setupAppAndIconWatcher();
    void spawnApp(const QString& execCmd, bool inTerminal, const QString& desktopId = QString(), bool allowRestore = false, bool singleMainWindow = false);
    QString findInstallerAppId(const LauncherItem& item) const;
    void setupIpcdClient();
    void tryConnectIpcd();
    void sendLauncherBlurIpc(int x, int y, int w, int h, double cornerRadius, bool visible);
    void sendAppLaunchingIpc(const QString& appId);

    QString m_query;
    int     m_selectedIndex{0};
    bool    m_reducedMotion{false};
    bool    m_compositorBlurActive{false};
    bool    m_lastBroadcastVisible{false};
    bool    m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int     m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool    m_confirmOpen{false};
    QString m_confirmTitle;
    QString m_confirmMessage;
    QString m_confirmButtonLabel;
    QString m_confirmExec;
    bool    m_confirmDanger{false};

    struct IndexedFileEntry {
        QString name;
        QString lowerName;
        QString fullPath;
        QString lowerRelPath;
        QString description;
        QString icon;
    };

    std::vector<LauncherItem> m_systemActions;
    std::vector<LauncherItem> m_settingsEntries;
    std::vector<LauncherItem> m_allApps;
    std::vector<LauncherItem> m_results;
    std::vector<IndexedFileEntry> m_indexedFiles;
    mutable std::mutex m_filesMutex;
    std::atomic<bool> m_fileIndexRunning{false};
    std::shared_ptr<std::atomic<bool>> m_fileIndexCancel{std::make_shared<std::atomic<bool>>(false)};
    QFileSystemWatcher m_appWatcher;
    QTimer* m_appWatchDebounceTimer{nullptr};
    tinexus::common::ui::AppIconProvider* m_iconProvider{nullptr};
    int     m_iconRevision{0};

    struct BlurProtocolState;
    std::unique_ptr<BlurProtocolState> m_blurState;
    QPointer<QQuickWindow> m_launcherWindow;
    QRegion m_lastBlurRegion;
    double  m_lastBlurRadius{28.0};
    bool    m_lastBlurVisible{false};
    bool    m_hasSentBlurOnce{false};
    QLocalSocket* m_ipcSocket{nullptr};
    QTimer* m_ipcReconnectTimer{nullptr};
    int     m_ipcBackoffMs{500};
};

} // namespace tinexus::launcher
