// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AppPackageInspector.hpp"
#include "PackageKitClient.hpp"
#include "UserAppStore.hpp"

#include <QtCore/QFileSystemWatcher>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <atomic>
#include <memory>

namespace tinexus::app_installer {

class InstallerBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString appName READ appName WRITE setAppName NOTIFY packageChanged)
    Q_PROPERTY(QString appVersion READ appVersion NOTIFY packageChanged)
    Q_PROPERTY(bool metadataConfident READ metadataConfident NOTIFY packageChanged)
    Q_PROPERTY(QString metadataSource READ metadataSource NOTIFY packageChanged)
    Q_PROPERTY(QStringList candidateIconPreviews READ candidateIconPreviews NOTIFY packageChanged)
    Q_PROPERTY(int selectedIconIndex READ selectedIconIndex WRITE setSelectedIconIndex NOTIFY packageChanged)
    Q_PROPERTY(QString appDescription READ appDescription NOTIFY packageChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY packageChanged)
    Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY packageChanged)
    Q_PROPERTY(QString destinationLabel READ destinationLabel NOTIFY packageChanged)
    Q_PROPERTY(QString sizeLabel READ sizeLabel NOTIFY packageChanged)
    Q_PROPERTY(QString warningText READ warningText NOTIFY packageChanged)
    Q_PROPERTY(QString failedTitle READ failedTitle NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(QString iconSource READ iconSource NOTIFY packageChanged)
    Q_PROPERTY(QString packageKind READ packageKind NOTIFY packageChanged)
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY packageChanged)
    Q_PROPERTY(bool canExtractOnly READ canExtractOnly NOTIFY packageChanged)
    Q_PROPERTY(bool canOpenInstalled READ canOpenInstalled NOTIFY stateChanged)
    Q_PROPERTY(QStringList candidateExecs READ candidateExecs NOTIFY packageChanged)
    Q_PROPERTY(QString selectedExec READ selectedExec WRITE setSelectedExec NOTIFY packageChanged)
    Q_PROPERTY(QString progressTitle READ progressTitle NOTIFY progressChanged)
    Q_PROPERTY(double progressValue READ progressValue NOTIFY progressChanged)
    Q_PROPERTY(bool progressIndeterminate READ progressIndeterminate NOTIFY progressChanged)
    Q_PROPERTY(bool canCancelOperation READ canCancelOperation NOTIFY progressChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY progressChanged)
    Q_PROPERTY(QVariantList installedApps READ installedApps NOTIFY installedAppsChanged)
    Q_PROPERTY(QVariantList otherApps READ otherApps NOTIFY installedAppsChanged)
    Q_PROPERTY(QString confirmUninstallId READ confirmUninstallId NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString confirmUninstallName READ confirmUninstallName NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString confirmUninstallKind READ confirmUninstallKind NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString confirmUninstallDebPkg READ confirmUninstallDebPkg NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString confirmUninstallReason READ confirmUninstallReason NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QStringList confirmUninstallPackages READ confirmUninstallPackages NOTIFY confirmUninstallChanged)
    Q_PROPERTY(bool confirmUninstallBlocked READ confirmUninstallBlocked NOTIFY confirmUninstallChanged)
    Q_PROPERTY(bool confirmUninstallSimulating READ confirmUninstallSimulating NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString extractedResultPath READ extractedResultPath NOTIFY stateChanged)
    Q_PROPERTY(QString dropNoticeText READ dropNoticeText NOTIFY dropNoticeChanged)
    Q_PROPERTY(bool dropNoticeError READ dropNoticeError NOTIFY dropNoticeChanged)
    Q_PROPERTY(bool debPlanPending READ debPlanPending NOTIFY packageChanged)
    Q_PROPERTY(bool debPlanBlocked READ debPlanBlocked NOTIFY packageChanged)
    Q_PROPERTY(QStringList debPlanInstall READ debPlanInstall NOTIFY packageChanged)
    Q_PROPERTY(QStringList debPlanUpgrade READ debPlanUpgrade NOTIFY packageChanged)
    Q_PROPERTY(QStringList debPlanRemove READ debPlanRemove NOTIFY packageChanged)
    Q_PROPERTY(QStringList debPlanDowngrade READ debPlanDowngrade NOTIFY packageChanged)
    Q_PROPERTY(QString debPlanSummary READ debPlanSummary NOTIFY packageChanged)
    Q_PROPERTY(bool debAlreadyInstalled READ debAlreadyInstalled NOTIFY packageChanged)
    Q_PROPERTY(QString debInstalledVersion READ debInstalledVersion NOTIFY packageChanged)
    Q_PROPERTY(bool canOpenAlreadyInstalled READ canOpenAlreadyInstalled NOTIFY packageChanged)

public:
    explicit InstallerBridge(QObject* parent = nullptr);
    ~InstallerBridge() override;

    bool darkMode() const { return m_darkMode; }
    int accentIndex() const { return m_accentIndex; }
    QString accentColor() const { return m_accentColor; }
    QString accentBtnText() const { return m_accentBtnText; }
    QString state() const { return m_state; }
    QString appName() const { return m_appName; }
    void setAppName(const QString& name);
    QString appVersion() const { return m_appVersion; }
    bool metadataConfident() const { return m_metadataConfident; }
    QString metadataSource() const { return m_metadataSource; }
    QStringList candidateIconPreviews() const { return m_candidateIconPreviews; }
    int selectedIconIndex() const { return m_selectedIconIndex; }
    void setSelectedIconIndex(int idx);
    Q_INVOKABLE void setCustomIconPath(const QString& path);
    QString appDescription() const { return m_appDescription; }
    QString sourceLabel() const { return m_sourceLabel; }
    QString sourcePath() const { return m_sourcePath; }
    QString destinationLabel() const { return m_destinationLabel; }
    QString sizeLabel() const { return m_sizeLabel; }
    QString warningText() const { return m_warningText; }
    QString failedTitle() const { return m_failedTitle; }
    QString errorText() const { return m_errorText; }
    QString iconSource() const { return m_iconSource; }
    QString packageKind() const { return m_packageKind; }
    bool canInstall() const { return m_canInstall; }
    bool canExtractOnly() const { return m_canExtractOnly; }
    bool canOpenInstalled() const { return m_canOpenInstalled; }
    QStringList candidateExecs() const { return m_candidateExecs; }
    QString selectedExec() const { return m_selectedExec; }
    void setSelectedExec(const QString& execRel);
    QString progressTitle() const { return m_progressTitle; }
    double progressValue() const { return m_progressValue; }
    bool progressIndeterminate() const { return m_progressIndeterminate; }
    bool canCancelOperation() const { return m_canCancelOperation; }
    QString statusText() const { return m_statusText; }
    QVariantList installedApps() const { return m_installedApps; }
    QVariantList otherApps() const { return m_otherApps; }
    QString confirmUninstallId() const { return m_confirmUninstallId; }
    QString confirmUninstallName() const { return m_confirmUninstallName; }
    QString confirmUninstallKind() const { return m_confirmUninstallKind; }
    QString confirmUninstallDebPkg() const { return m_confirmUninstallDebPkg; }
    QString confirmUninstallReason() const { return m_confirmUninstallReason; }
    QStringList confirmUninstallPackages() const { return m_confirmUninstallPackages; }
    bool confirmUninstallBlocked() const { return m_confirmUninstallBlocked; }
    bool confirmUninstallSimulating() const { return m_confirmUninstallSimulating; }
    QString extractedResultPath() const { return m_extractedResultPath; }
    QString dropNoticeText() const { return m_dropNoticeText; }
    bool dropNoticeError() const { return m_dropNoticeError; }
    bool debPlanPending() const { return m_debPlanPending; }
    bool debPlanBlocked() const { return m_debPlanBlocked; }
    QStringList debPlanInstall() const { return m_debPlanInstall; }
    QStringList debPlanUpgrade() const { return m_debPlanUpgrade; }
    QStringList debPlanRemove() const { return m_debPlanRemove; }
    QStringList debPlanDowngrade() const { return m_debPlanDowngrade; }
    QString debPlanSummary() const { return m_debPlanSummary; }
    bool debAlreadyInstalled() const { return m_debAlreadyInstalled; }
    QString debInstalledVersion() const { return m_debInstalledVersion; }
    bool canOpenAlreadyInstalled() const { return !m_alreadyInstalledExec.isEmpty(); }

    Q_INVOKABLE static bool isInstallablePackage(const QString& path);
    Q_INVOKABLE bool handleDroppedUrls(const QList<QUrl>& urls);
    Q_INVOKABLE void clearDropNotice();

    Q_INVOKABLE void loadPackage(const QString& filePath);
    Q_INVOKABLE void backToConfirm();
    Q_INVOKABLE void showApplicationsPage();
    Q_INVOKABLE void startInstall();
    Q_INVOKABLE void startExtractOnly(const QString& destParent = QString());
    Q_INVOKABLE void cancelOperation();
    Q_INVOKABLE void openInstalledApp();
    Q_INVOKABLE void openAppById(const QString& appId);
    Q_INVOKABLE void openOtherApp(const QString& desktopId);
    Q_INVOKABLE void openAlreadyInstalledDeb();
    Q_INVOKABLE void openExtractedFolder();
    Q_INVOKABLE void requestUninstall(const QString& appId);
    Q_INVOKABLE void requestOtherDebUninstall(const QString& desktopId);
    Q_INVOKABLE void cancelUninstallConfirm();
    Q_INVOKABLE void confirmUninstall();
    Q_INVOKABLE void refreshInstalledApps();
    Q_INVOKABLE void reloadAppearance();

    // Test/preview helpers for deterministic verification with mocks and temporary HOME.
    void applyPreviewState(const QString& targetState, bool dark);
    void setPackageKitBusConnection(const QDBusConnection& bus) { m_pkClient.setBusConnection(bus); }
    void setDebProtectionChecker(std::function<ProtectionVerdict(const std::string&)> fn) { m_debProtectionChecker = std::move(fn); }
    void setDebInstallProtectionChecker(std::function<ProtectionVerdict(const std::string&)> fn) { m_debInstallProtectionChecker = std::move(fn); }
    void setDebSimulationRunner(std::function<RemovalSimulationResult(const std::string&)> fn) { m_debSimulationRunner = std::move(fn); }
    void setDebAptInstallSimulator(std::function<InstallPlanResult(const std::filesystem::path&, const std::string&)> fn) {
        m_debAptInstallSimulator = std::move(fn);
    }
    void setDebPkInstallSimulator(std::function<void(const QString&, std::function<void(const InstallPlanResult&)>)> fn) {
        m_debPkInstallSimulator = std::move(fn);
    }
    void setDebAlreadyInstalledChecker(std::function<bool(const std::string&, const std::string&, std::string&)> fn) {
        m_debAlreadyInstalledChecker = std::move(fn);
    }
    void setDebDepProtectionChecker(std::function<ProtectionVerdict(const std::string&, bool)> fn) {
        m_debDepProtectionChecker = std::move(fn);
    }
    void setOtherAppsProvider(std::function<std::vector<OtherAppRecord>(const std::vector<InstalledAppRecord>&)> fn) {
        m_otherAppsProvider = std::move(fn);
    }
    void setSyncOtherAppsRefreshForTest(bool sync) { m_syncOtherApps = sync; }

signals:
    void appearanceChanged();
    void stateChanged();
    void packageChanged();
    void progressChanged();
    void installedAppsChanged();
    void confirmUninstallChanged();
    void dropNoticeChanged();

private:
    void setState(const QString& next);
    void populateFromPackageInfo(const PackageInfo& info);
    void beginDebUninstallCheck(const QString& targetId,
                                const QString& displayName,
                                const QString& kind,
                                const QString& debPkg,
                                const QString& iconFile);
    void beginDebInstallPlanCheck();
    void applyDebInstallPlan(const InstallPlanResult& plan);
    void clearPinnedDeb();
    void applyOtherAppsList(std::vector<OtherAppRecord> list);
    static QString formatBytes(uint64_t bytes);

    bool m_darkMode{true};
    int m_accentIndex{0};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QFileSystemWatcher m_settingsWatcher;

    QString m_state{QStringLiteral("apps")};
    QString m_appName;
    QString m_appVersion;
    QString m_appDescription;
    QString m_sourceLabel;
    QString m_sourcePath;
    QString m_destinationLabel;
    QString m_sizeLabel;
    QString m_warningText;
    QString m_failedTitle{QStringLiteral("Installation Failed")};
    QString m_errorText;
    QString m_iconSource;
    QString m_customIconPath;
    QStringList m_candidateIconPreviews;
    int m_selectedIconIndex{0};
    bool m_metadataConfident{true};
    QString m_metadataSource;
    QString m_packageKind;
    bool m_canInstall{false};
    bool m_canExtractOnly{false};
    bool m_canOpenInstalled{false};
    QStringList m_candidateExecs;
    QString m_selectedExec;
    QString m_progressTitle;
    double m_progressValue{0.0};
    bool m_progressIndeterminate{false};
    bool m_canCancelOperation{true};
    bool m_isPackageKitOp{false};
    QString m_statusText;
    QVariantList m_installedApps;
    QVariantList m_otherApps;
    std::vector<OtherAppRecord> m_otherAppRecords;
    QString m_confirmUninstallId;
    QString m_confirmUninstallName;
    QString m_confirmUninstallKind;
    QString m_confirmUninstallDebPkg;
    QString m_confirmUninstallIcon;
    QString m_confirmUninstallReason;
    QStringList m_confirmUninstallPackages;
    bool m_confirmUninstallBlocked{false};
    bool m_confirmUninstallSimulating{false};
    uint64_t m_simGeneration{0};
    uint64_t m_otherAppsGeneration{0};
    bool m_syncOtherApps{false};
    QString m_extractedResultPath;
    QString m_dropNoticeText;
    bool m_dropNoticeError{false};
    bool m_debPlanPending{false};
    bool m_debPlanBlocked{false};
    QStringList m_debPlanInstall;
    QStringList m_debPlanUpgrade;
    QStringList m_debPlanRemove;
    QStringList m_debPlanDowngrade;
    QString m_debPlanSummary;
    bool m_debAlreadyInstalled{false};
    QString m_debInstalledVersion;
    QString m_alreadyInstalledExec;
    uint64_t m_debPlanGeneration{0};
    std::unique_ptr<QTemporaryDir> m_pinnedDebDir;
    QString m_pinnedDebPath;
    QByteArray m_pinnedDebSha256;

    std::function<ProtectionVerdict(const std::string&)> m_debProtectionChecker;
    std::function<ProtectionVerdict(const std::string&)> m_debInstallProtectionChecker;
    std::function<ProtectionVerdict(const std::string&, bool)> m_debDepProtectionChecker;
    std::function<bool(const std::string&, const std::string&, std::string&)> m_debAlreadyInstalledChecker;
    std::function<RemovalSimulationResult(const std::string&)> m_debSimulationRunner;
    std::function<InstallPlanResult(const std::filesystem::path&, const std::string&)> m_debAptInstallSimulator;
    std::function<void(const QString&, std::function<void(const InstallPlanResult&)>)> m_debPkInstallSimulator;
    std::function<std::vector<OtherAppRecord>(const std::vector<InstalledAppRecord>&)> m_otherAppsProvider;

    PackageInfo m_currentInfo;
    InstalledAppRecord m_lastInstalled;
    std::unique_ptr<QTemporaryDir> m_previewDir;
    std::shared_ptr<std::atomic<bool>> m_cancelFlag;
    std::shared_ptr<std::atomic<bool>> m_inspectCancelFlag;
    bool m_isInspecting{false};
    uint64_t m_loadGeneration{0};
    PackageKitClient m_pkClient;
};

} // namespace tinexus::app_installer
