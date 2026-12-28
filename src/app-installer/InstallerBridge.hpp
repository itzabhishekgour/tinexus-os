// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AppPackageInspector.hpp"
#include "PackageKitClient.hpp"
#include "UserAppStore.hpp"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#include <QtCore/QVariantList>
#include <atomic>
#include <memory>

namespace tinexus::app_installer {

class InstallerBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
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
    Q_PROPERTY(QString confirmUninstallId READ confirmUninstallId NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString confirmUninstallName READ confirmUninstallName NOTIFY confirmUninstallChanged)
    Q_PROPERTY(QString extractedResultPath READ extractedResultPath NOTIFY stateChanged)

public:
    explicit InstallerBridge(QObject* parent = nullptr);
    ~InstallerBridge() override;

    bool darkMode() const { return m_darkMode; }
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
    QString confirmUninstallId() const { return m_confirmUninstallId; }
    QString confirmUninstallName() const { return m_confirmUninstallName; }
    QString extractedResultPath() const { return m_extractedResultPath; }

    Q_INVOKABLE void loadPackage(const QString& filePath);
    Q_INVOKABLE void backToConfirm();
    Q_INVOKABLE void showApplicationsPage();
    Q_INVOKABLE void startInstall();
    Q_INVOKABLE void startExtractOnly(const QString& destParent = QString());
    Q_INVOKABLE void cancelOperation();
    Q_INVOKABLE void openInstalledApp();
    Q_INVOKABLE void openAppById(const QString& appId);
    Q_INVOKABLE void openExtractedFolder();
    Q_INVOKABLE void requestUninstall(const QString& appId);
    Q_INVOKABLE void cancelUninstallConfirm();
    Q_INVOKABLE void confirmUninstall();
    Q_INVOKABLE void refreshInstalledApps();
    Q_INVOKABLE void reloadAppearance();

    // Test/preview helpers for deterministic visual verification.
    void applyPreviewState(const QString& targetState, bool dark);
    void setPackageKitBusConnection(const QDBusConnection& bus) { m_pkClient.setBusConnection(bus); }

signals:
    void appearanceChanged();
    void stateChanged();
    void packageChanged();
    void progressChanged();
    void installedAppsChanged();
    void confirmUninstallChanged();

private:
    void setState(const QString& next);
    void populateFromPackageInfo(const PackageInfo& info);
    static QString formatBytes(uint64_t bytes);

    bool m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    QString m_accentBtnText{QStringLiteral("#111215")};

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
    QString m_confirmUninstallId;
    QString m_confirmUninstallName;
    QString m_extractedResultPath;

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
