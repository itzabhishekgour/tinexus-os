#pragma once

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>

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
    Q_PROPERTY(int askToJoinMode READ askToJoinMode WRITE setAskToJoinMode NOTIFY askToJoinModeChanged)

public:
    explicit NetworkController(QObject* parent = nullptr);
    ~NetworkController() override = default;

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
    int askToJoinMode() const { return m_askToJoinMode; }

public slots:
    void setWifiEnabled(bool enabled);
    void triggerWifiScan();
    void connectWifi(const QString& ssid, const QString& password);
    void disconnectWifi();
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
    void askToJoinModeChanged();
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private:
    QVariantList m_networkInterfaces;
    QVariantList m_ethernetDevices;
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
};

} // namespace tinexus::settings_ui
