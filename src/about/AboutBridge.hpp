// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <ui_helpers/AsyncGpuProbe.hpp>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QObject>
#include <QtCore/QProcess>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <memory>

namespace tinexus::about {

class AboutBridge : public QObject {
    Q_OBJECT

    // Overview / Software / System properties
    Q_PROPERTY(QString osTitle READ osTitle NOTIFY systemInfoChanged)
    Q_PROPERTY(QString baseSystem READ baseSystem NOTIFY systemInfoChanged)
    Q_PROPERTY(QString releaseVersion READ releaseVersion NOTIFY systemInfoChanged)
    Q_PROPERTY(QString releaseCodename READ releaseCodename NOTIFY systemInfoChanged)
    Q_PROPERTY(QString releaseChannel READ releaseChannel NOTIFY systemInfoChanged)
    Q_PROPERTY(QString releaseSummary READ releaseSummary NOTIFY systemInfoChanged)
    Q_PROPERTY(QString deviceHostname READ deviceHostname NOTIFY systemInfoChanged)
    Q_PROPERTY(QString osType READ osType NOTIFY systemInfoChanged)
    Q_PROPERTY(QString osArch READ osArch NOTIFY systemInfoChanged)
    Q_PROPERTY(QString kernelVersion READ kernelVersion NOTIFY systemInfoChanged)
    Q_PROPERTY(QString windowingSystem READ windowingSystem NOTIFY systemInfoChanged)
    Q_PROPERTY(QString compositorInfo READ compositorInfo NOTIFY systemInfoChanged)
    Q_PROPERTY(QString hardwareModel READ hardwareModel NOTIFY systemInfoChanged)
    Q_PROPERTY(QString virtualization READ virtualization NOTIFY systemInfoChanged)
    Q_PROPERTY(QString licenseSummary READ licenseSummary CONSTANT)

    // Processor properties
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuDisplayName READ cpuDisplayName NOTIFY systemInfoChanged)
    Q_PROPERTY(int cpuCores READ cpuCores NOTIFY systemInfoChanged)
    Q_PROPERTY(int cpuPhysicalCores READ cpuPhysicalCores NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuTopologyText READ cpuTopologyText NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuFrequencyText READ cpuFrequencyText NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuCacheText READ cpuCacheText NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuSteppingText READ cpuSteppingText NOTIFY systemInfoChanged)
    Q_PROPERTY(QString cpuMicrocodeText READ cpuMicrocodeText NOTIFY systemInfoChanged)

    // Memory & Graphics
    Q_PROPERTY(QString memInfo READ memInfo NOTIFY systemInfoChanged)
    Q_PROPERTY(QString memUsedText READ memUsedText NOTIFY systemInfoChanged)
    Q_PROPERTY(QString memTotalText READ memTotalText NOTIFY systemInfoChanged)
    Q_PROPERTY(int memUsedPercent READ memUsedPercent NOTIFY systemInfoChanged)
    Q_PROPERTY(QString graphicsInfo READ graphicsInfo NOTIFY systemInfoChanged)
    Q_PROPERTY(QString rootDevice READ rootDevice NOTIFY storageInfoChanged)

    // Display properties
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayInfoChanged)
    Q_PROPERTY(QString displayResolution READ displayResolution NOTIFY displayInfoChanged)
    Q_PROPERTY(QString displayRefreshRate READ displayRefreshRate NOTIFY displayInfoChanged)
    Q_PROPERTY(QString displayScale READ displayScale NOTIFY displayInfoChanged)
    Q_PROPERTY(QString displayRenderer READ displayRenderer NOTIFY displayInfoChanged)
    Q_PROPERTY(QString displaySummary READ displaySummary NOTIFY displayInfoChanged)

    // Storage properties
    Q_PROPERTY(QString storageMount READ storageMount NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageDevice READ storageDevice NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageFsType READ storageFsType NOTIFY storageInfoChanged)
    Q_PROPERTY(bool storageIsLiveOverlay READ storageIsLiveOverlay NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageTotalText READ storageTotalText NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageUsedText READ storageUsedText NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageFreeText READ storageFreeText NOTIFY storageInfoChanged)
    Q_PROPERTY(QString storageSummary READ storageSummary NOTIFY storageInfoChanged)
    Q_PROPERTY(qreal storageUsedPct READ storageUsedPct NOTIFY storageInfoChanged)
    Q_PROPERTY(int storageUsedPercent READ storageUsedPercent NOTIFY storageInfoChanged)

    // Services properties
    Q_PROPERTY(QVariantList services READ services NOTIFY servicesChanged)
    Q_PROPERTY(int activeServicesCount READ activeServicesCount NOTIFY servicesChanged)
    Q_PROPERTY(int totalServicesCount READ totalServicesCount NOTIFY servicesChanged)

    // Probe state
    Q_PROPERTY(bool isLoading READ isLoading NOTIFY loadingChanged)
    Q_PROPERTY(bool isRefreshing READ isRefreshing NOTIFY loadingChanged)

    // Theme & Appearance properties
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY appearanceChanged)

public:
    explicit AboutBridge(QObject* parent = nullptr);
    ~AboutBridge() override;

    QString osTitle() const { return m_osTitle; }
    QString baseSystem() const { return m_baseSystem; }
    QString releaseVersion() const { return m_releaseVersion; }
    QString releaseCodename() const { return m_releaseCodename; }
    QString releaseChannel() const { return m_releaseChannel; }
    QString releaseSummary() const { return m_releaseSummary; }
    QString deviceHostname() const { return m_deviceHostname; }
    QString osType() const { return m_osType; }
    QString osArch() const { return m_osArch; }
    QString kernelVersion() const { return m_kernelVersion; }
    QString windowingSystem() const { return m_windowingSystem; }
    QString compositorInfo() const { return m_compositorInfo; }
    QString hardwareModel() const { return m_hardwareModel; }
    QString virtualization() const { return m_virtualization; }
    QString licenseSummary() const { return QStringLiteral("GPL-2.0-or-later (Core & Apps) • Apache-2.0 (Common & SDK)"); }

    QString cpuModel() const { return m_cpuModel; }
    QString cpuDisplayName() const { return m_cpuDisplayName; }
    int cpuCores() const { return m_cpuCores; }
    int cpuPhysicalCores() const { return m_cpuPhysicalCores; }
    QString cpuTopologyText() const { return m_cpuTopologyText; }
    QString cpuFrequencyText() const { return m_cpuFrequencyText; }
    QString cpuCacheText() const { return m_cpuCacheText; }
    QString cpuSteppingText() const { return m_cpuSteppingText; }
    QString cpuMicrocodeText() const { return m_cpuMicrocodeText; }

    QString memInfo() const { return m_memInfo; }
    QString memUsedText() const { return m_memUsedText; }
    QString memTotalText() const { return m_memTotalText; }
    int memUsedPercent() const { return m_memUsedPercent; }
    QString graphicsInfo() const { return m_graphicsInfo; }
    QString rootDevice() const { return m_storageDevice; }

    QString displayName() const { return m_displayName; }
    QString displayResolution() const { return m_displayResolution; }
    QString displayRefreshRate() const { return m_displayRefreshRate; }
    QString displayScale() const { return m_displayScale; }
    QString displayRenderer() const { return m_displayRenderer; }
    QString displaySummary() const { return m_displaySummary; }

    QString storageMount() const { return m_storageMount; }
    QString storageDevice() const { return m_storageDevice; }
    QString storageFsType() const { return m_storageFsType; }
    bool storageIsLiveOverlay() const { return m_storageIsLiveOverlay; }
    QString storageTotalText() const { return m_storageTotalText; }
    QString storageUsedText() const { return m_storageUsedText; }
    QString storageFreeText() const { return m_storageFreeText; }
    QString storageSummary() const { return m_storageSummary; }
    qreal storageUsedPct() const { return m_storageUsedPct; }
    int storageUsedPercent() const { return m_storageUsedPercent; }

    QVariantList services() const { return m_services; }
    int activeServicesCount() const { return m_activeServicesCount; }
    int totalServicesCount() const { return m_totalServicesCount; }

    bool isLoading() const { return m_isLoading; }
    bool isRefreshing() const { return m_isRefreshing; }

    bool darkMode() const { return m_darkMode; }
    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    bool reducedMotion() const { return m_reducedMotion; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshDynamic();
    Q_INVOKABLE void copyVersionString();
    Q_INVOKABLE void copyProcessorDetails();
    Q_INVOKABLE void copyHardwareDetails();
    Q_INVOKABLE void copyDisplayDetails();
    Q_INVOKABLE void copyStorageDetails();
    Q_INVOKABLE void copySystemReport();
    Q_INVOKABLE void launchSystemReport();
    Q_INVOKABLE void launchSoftwareUpdate();
    Q_INVOKABLE bool openSupportLink(const QString& target);
    Q_INVOKABLE void setThemeOverrideForTest(bool dark);

    Q_INVOKABLE QString buildSystemReportText() const;

public slots:
    void reloadAppearance();

signals:
    void systemInfoChanged();
    void displayInfoChanged();
    void storageInfoChanged();
    void servicesChanged();
    void loadingChanged();
    void appearanceChanged();
    void toastRequested(const QString& message);

private:
    void loadFastFields(bool includeStaticHardware);
    void startSlowProbes(bool forceGpuRefresh);
    void startVirtualizationProbe();
    void copyToClipboard(const QString& text, const QString& label);

    std::unique_ptr<tinexus::common::ui::AsyncGpuProbe> m_gpuProbe;
    std::unique_ptr<QProcess> m_virtProc;
    std::unique_ptr<QTimer> m_virtTimer;
    bool m_isLoading{false};
    bool m_isRefreshing{false};

    QString m_osTitle{QStringLiteral("Unknown")};
    QString m_baseSystem{QStringLiteral("Unknown")};
    QString m_releaseVersion{QStringLiteral("Unknown")};
    QString m_releaseCodename;
    QString m_releaseChannel;
    QString m_releaseSummary{QStringLiteral("Unknown")};
    QString m_deviceHostname{QStringLiteral("Unknown")};
    QString m_osType{QStringLiteral("Unknown")};
    QString m_osArch{QStringLiteral("Unknown")};
    QString m_kernelVersion{QStringLiteral("Unknown")};
    QString m_windowingSystem{QStringLiteral("Unknown")};
    QString m_compositorInfo{QStringLiteral("Unknown")};
    QString m_hardwareModel{QStringLiteral("Unknown")};
    QString m_virtualization{QStringLiteral("Unknown")};

    QString m_cpuModel{QStringLiteral("Unknown")};
    QString m_cpuDisplayName{QStringLiteral("Unknown")};
    int m_cpuCores{0};
    int m_cpuPhysicalCores{0};
    QString m_cpuTopologyText{QStringLiteral("Unknown")};
    QString m_cpuFrequencyText{QStringLiteral("Unknown")};
    QString m_cpuCacheText{QStringLiteral("Unknown")};
    QString m_cpuSteppingText{QStringLiteral("Unknown")};
    QString m_cpuMicrocodeText{QStringLiteral("Unknown")};

    QString m_memInfo{QStringLiteral("Unknown")};
    QString m_memUsedText{QStringLiteral("Unknown")};
    QString m_memTotalText{QStringLiteral("Unknown")};
    int m_memUsedPercent{0};
    QString m_graphicsInfo{QStringLiteral("Unknown")};

    QString m_displayName{QStringLiteral("Unknown")};
    QString m_displayResolution{QStringLiteral("Unknown")};
    QString m_displayRefreshRate{QStringLiteral("Unknown")};
    QString m_displayScale{QStringLiteral("Unknown")};
    QString m_displayRenderer{QStringLiteral("Unknown")};
    QString m_displaySummary{QStringLiteral("Unknown")};

    QString m_storageMount{QStringLiteral("/")};
    QString m_storageDevice{QStringLiteral("Unknown")};
    QString m_storageFsType{QStringLiteral("Unknown")};
    bool m_storageIsLiveOverlay{false};
    QString m_storageTotalText{QStringLiteral("Unknown")};
    QString m_storageUsedText{QStringLiteral("Unknown")};
    QString m_storageFreeText{QStringLiteral("Unknown")};
    QString m_storageSummary{QStringLiteral("Unknown")};
    qreal m_storageUsedPct{0.0};
    int m_storageUsedPercent{0};

    QVariantList m_services;
    int m_activeServicesCount{0};
    int m_totalServicesCount{0};

    bool m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool m_reducedMotion{false};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::about
