// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AsyncUiDispatch.hpp"
#include <QObject>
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
    std::shared_ptr<AsyncUiDispatch> m_uiDispatch{std::make_shared<AsyncUiDispatch>(this)};
};

} // namespace tinexus::settings_ui
