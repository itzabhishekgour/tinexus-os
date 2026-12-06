// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QString>

namespace tinexus::settings_ui {

class AboutController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString osVersion READ osVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString memInfo READ memInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString storageInfo READ storageInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString displayInfo READ displayInfo NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString graphicsEngine READ graphicsEngine NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString platformVersion READ platformVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString osReleaseVersion READ osReleaseVersion NOTIFY aboutInfoChanged)
    Q_PROPERTY(QString deviceHostname READ deviceHostname NOTIFY aboutInfoChanged)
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
    ~AboutController() override = default;

    QString osVersion() const { return m_osVersion; }
    QString cpuModel() const { return m_cpuModel; }
    QString memInfo() const { return m_memInfo; }
    QString storageInfo() const { return m_storageInfo; }
    QString displayInfo() const { return m_displayInfo; }
    QString graphicsEngine() const { return m_graphicsEngine; }
    QString platformVersion() const { return m_platformVersion; }
    QString osReleaseVersion() const { return m_osReleaseVersion; }
    QString deviceHostname() const { return m_deviceHostname; }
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
    void checkForUpdates();
    void installUpdates();

signals:
    void aboutInfoChanged();
    void userInfoChanged();
    void systemReportChanged();
    void updateStateChanged();
    void toastRequested(const QString& message, bool isError);

private:
    QString m_osVersion;
    QString m_cpuModel;
    QString m_memInfo;
    QString m_storageInfo;
    QString m_displayInfo;
    QString m_graphicsEngine;
    QString m_platformVersion;
    QString m_osReleaseVersion{QStringLiteral("1.0 (Aura)")};
    QString m_deviceHostname{QStringLiteral("tinexus")};
    QString m_compositorInfo;

    QString m_currentUserName;
    QString m_currentUserRealName;
    QString m_userInitials;

    QString m_systemReportText;
    bool m_updateChecking{false};
    bool m_updateInstalling{false};
    int m_updatesAvailable{0};
    QString m_updateStatus{"System software status: Ready to check"};
};

} // namespace tinexus::settings_ui
