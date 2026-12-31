// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AsyncUiDispatch.hpp"
#include <ui_helpers/AsyncGpuProbe.hpp>
#include <QObject>
#include <QString>
#include <memory>

namespace tinexus::settings_ui {

class AboutController : public QObject {
    Q_OBJECT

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
    Q_PROPERTY(QString osReleaseVersion READ osReleaseVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString deviceHostname READ deviceHostname NOTIFY aboutInfoChanged)
    Q_PROPERTY(bool hostnameChanging READ hostnameChanging NOTIFY hostnameChangingChanged)
    Q_PROPERTY(QString compositorInfo READ compositorInfo NOTIFY aboutInfoChanged)

    Q_PROPERTY(QString currentUserName READ currentUserName NOTIFY userInfoChanged)
    Q_PROPERTY(QString currentUserRealName READ currentUserRealName NOTIFY userInfoChanged)
    Q_PROPERTY(QString userInitials READ userInitials NOTIFY userInfoChanged)

    Q_PROPERTY(QString systemReportText READ systemReportText NOTIFY systemReportChanged)
    Q_PROPERTY(bool updateChecking READ updateChecking NOTIFY updateStateChanged)
    Q_PROPERTY(bool updateInstalling READ updateInstalling NOTIFY updateStateChanged)
    Q_PROPERTY(int updatesAvailable READ updatesAvailable NOTIFY updateStateChanged)
    Q_PROPERTY(QString updateStatus READ updateStatus NOTIFY updateStateChanged)

public:
    explicit AboutController(QObject* parent = nullptr);
    ~AboutController() override;

    QString osVersion() const { return m_osVersion; }
    QString osName() const { return m_osName; }
    QString kernelVersion() const { return m_kernelVersion; }
    QString kernelRelease() const { return m_kernelRelease; }
    QString osArch() const { return m_osArch; }
    QString releaseChannel() const { return m_releaseChannel; }
    QString releaseCodename() const { return m_releaseCodename; }
    QString osType() const { return m_osType; }
    QString windowingSystem() const { return m_windowingSystem; }
    QString hardwareModel() const { return m_hardwareModel; }
    QString virtualization() const { return m_virtualization; }
    int cpuCores() const { return m_cpuCores; }
    int cpuPhysicalCores() const { return m_cpuPhysicalCores; }
    QString cpuModel() const { return m_cpuModel; }
    QString cpuDisplayName() const { return m_cpuDisplayName; }
    QString cpuTopologyText() const { return m_cpuTopologyText; }
    QString cpuFrequencyText() const { return m_cpuFrequencyText; }
    QString cpuCacheText() const { return m_cpuCacheText; }
    QString cpuSteppingText() const { return m_cpuSteppingText; }
    QString cpuMicrocodeText() const { return m_cpuMicrocodeText; }
    QString memTotalText() const { return m_memTotalText; }
    QString memUsedText() const { return m_memUsedText; }
    int memUsedPercent() const { return m_memUsedPercent; }
    QString memInfo() const { return m_memInfo; }
    QString diskCapacityText() const { return m_diskCapacityText; }
    QString diskUsedText() const { return m_diskUsedText; }
    QString diskFreeText() const { return m_diskFreeText; }
    int diskUsedPercent() const { return m_diskUsedPercent; }
    QString storageInfo() const { return m_storageInfo; }
    QString displayInfo() const { return m_displayInfo; }
    QString graphicsEngine() const { return m_graphicsEngine; }
    QString platformVersion() const { return m_platformVersion; }
    QString osReleaseVersion() const { return m_osReleaseVersion; }
    QString deviceHostname() const { return m_deviceHostname; }
    bool hostnameChanging() const { return m_hostnameChanging; }
    QString compositorInfo() const { return m_compositorInfo; }

    QString currentUserName() const { return m_currentUserName; }
    QString currentUserRealName() const { return m_currentUserRealName; }
    QString userInitials() const { return m_userInitials; }

    QString systemReportText() const { return m_systemReportText; }
    bool updateChecking() const { return m_updateChecking; }
    bool updateInstalling() const { return m_updateInstalling; }
    int updatesAvailable() const { return m_updatesAvailable; }
    QString updateStatus() const { return m_updateStatus; }

public slots:
    void refreshSystemInfo();
    void refreshUserInfo();
    void refreshSystemReport();
    void copySystemReport();
    void copyVersionString();
    void copySoftwareDetails();
    void copyHardwareDetails();
    void copyProcessorDetails();
    void checkForUpdates();
    void installUpdates();
    void setDeviceHostname(const QString& newName);

signals:
    void aboutInfoChanged();
    void hostnameChangingChanged();
    void userInfoChanged();
    void systemReportChanged();
    void updateStateChanged();
    void toastRequested(const QString& message, bool isError);

private:
    void rebuildSystemReportText();
    std::unique_ptr<tinexus::common::ui::AsyncGpuProbe> m_gpuProbe;
    bool m_gpuProbeAttempted{false};
    QString m_osVersion;
    QString m_osName;
    QString m_kernelVersion;
    QString m_kernelRelease;
    QString m_osArch;
    QString m_releaseChannel;
    QString m_releaseCodename;
    QString m_osType;
    QString m_windowingSystem;
    QString m_hardwareModel;
    QString m_virtualization;
    int m_cpuCores{0};
    int m_cpuPhysicalCores{0};
    QString m_cpuModel;
    QString m_cpuDisplayName;
    QString m_cpuTopologyText;
    QString m_cpuFrequencyText;
    QString m_cpuCacheText;
    QString m_cpuSteppingText;
    QString m_cpuMicrocodeText;
    QString m_memTotalText;
    QString m_memUsedText;
    int m_memUsedPercent{0};
    QString m_memInfo;
    QString m_diskCapacityText;
    QString m_diskUsedText;
    QString m_diskFreeText;
    int m_diskUsedPercent{0};
    QString m_storageInfo;
    QString m_displayInfo;
    QString m_graphicsEngine;
    QString m_platformVersion;
    QString m_osReleaseVersion;
    QString m_deviceHostname{QStringLiteral("tinexus")};
    bool m_hostnameChanging{false};
    QString m_compositorInfo;

    QString m_currentUserName;
    QString m_currentUserRealName;
    QString m_userInitials;

    QString m_systemReportText;
    bool m_updateChecking{false};
    bool m_updateInstalling{false};
    int m_updatesAvailable{0};
    QString m_updateStatus{"System software status: Ready to check"};
    std::shared_ptr<AsyncUiDispatch> m_uiDispatch{std::make_shared<AsyncUiDispatch>(this)};
};

} // namespace tinexus::settings_ui
