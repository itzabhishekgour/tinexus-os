// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AsyncUiDispatch.hpp"
#include <QObject>
#include <QProcess>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

namespace tinexus::settings_ui {

class NetworkController : public QObject {
    Q_OBJECT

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

public:
    explicit NetworkController(QObject* parent = nullptr);
    ~NetworkController() override { m_uiDispatch->invalidate(); }

    bool wifiEnabled() const;
    bool isScanning() const;
    bool isConnecting() const;
    QString connectedSsid() const;
    QString connectingSsid() const;
    QString ipAddress() const;
    QString activeInterface() const;
    QString statusMessage() const;
    int connectedSignalBars() const;
    QVariantList networkInterfaces() const { return m_networkInterfaces; }
    QVariantList ethernetDevices() const { return m_ethernetDevices; }
    QVariantList wifiNetworks() const;
    QVariantList savedWifiNetworks() const { return m_savedWifiNetworks; }
    QString wifiGateway() const { return m_wifiGateway; }
    QString wifiDns() const { return m_wifiDns; }
    QString wifiMac() const { return m_wifiMac; }
    QVariantMap wifiDetails() const { return m_wifiDetails; }
    int askToJoinMode() const { return m_askToJoinMode; }
    QString proxyMode() const { return m_proxyMode; }
    QString proxyHttpHost() const { return m_proxyHttpHost; }
    QString proxyHttpPort() const { return m_proxyHttpPort; }
    QString proxyHttpsHost() const { return m_proxyHttpsHost; }
    QString proxyHttpsPort() const { return m_proxyHttpsPort; }
    QString proxyBypass() const { return m_proxyBypass; }
    QString proxyTestHost() const { return m_proxyTestHost; }
    bool proxyTesting() const { return m_proxyTesting; }
    QString proxyTestResult() const { return m_proxyTestResult; }
    bool proxyTestOk() const { return m_proxyTestOk; }
    bool proxyApplying() const { return m_proxyApplying; }
    QString proxyStatusMessage() const { return m_proxyStatusMessage; }
    QString proxyValidationError() const { return m_proxyValidationError; }

public slots:
    void setWifiEnabled(bool enabled);
    void triggerWifiScan();
    void connectWifi(const QString& ssid, const QString& password);
    void disconnectWifi();
    void forgetWifi(const QString& ssid);
    void setAskToJoinMode(int mode);
    void setAskToJoinModeSilent(int mode);
    void connectEthernet(const QString& device);
    void disconnectEthernet(const QString& device);
    void refreshNetworkInterfaces();
    void pollWifiStatus();
    void reloadProxyConfig();
    void clearProxyTestResult();
    void testProxyConnection(const QString& mode,
                             const QString& httpHost,
                             const QString& httpPort,
                             const QString& httpsHost,
                             const QString& httpsPort,
                             const QString& bypass);
    void applyProxyConfig(const QString& mode,
                          const QString& httpHost,
                          const QString& httpPort,
                          const QString& httpsHost,
                          const QString& httpsPort,
                          const QString& bypass);

signals:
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
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private:
    QVariantList m_networkInterfaces;
    QVariantList m_ethernetDevices;
    QVariantList m_savedWifiNetworks;
    QString m_wifiGateway;
    QString m_wifiDns;
    QString m_wifiMac;
    QVariantMap m_wifiDetails;
    int m_askToJoinMode{0};
    bool m_lastWifiEnabled{false};
    bool m_lastScanning{false};
    bool m_lastConnecting{false};
    QString m_lastConnectedSsid;
    QString m_lastConnectingSsid;
    QString m_lastIp;
    QString m_lastIface;
    QString m_lastStatusMsg;
    int m_lastBars{0};
    QVariantList m_lastWifiNets;
    int m_pollTick{0};
    QString m_proxyMode{QStringLiteral("off")};
    QString m_proxyHttpHost;
    QString m_proxyHttpPort;
    QString m_proxyHttpsHost;
    QString m_proxyHttpsPort;
    QString m_proxyBypass;
    QString m_proxyTestHost{QStringLiteral("apt.tinexus.in")};
    bool m_proxyTesting{false};
    uint64_t m_proxyTestGeneration{0};
    QString m_proxyTestResult;
    bool m_proxyTestOk{false};
    bool m_proxyApplying{false};
    bool m_pendingOffApply{false};
    QString m_proxyStatusMessage;
    QString m_proxyValidationError;
    QProcess m_proxyProcess;
    std::shared_ptr<AsyncUiDispatch> m_uiDispatch{std::make_shared<AsyncUiDispatch>(this)};
};

} // namespace tinexus::settings_ui
