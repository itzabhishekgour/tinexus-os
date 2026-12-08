// SPDX-License-Identifier: GPL-2.0-or-later
#include "NetworkController.hpp"
#include "settings/WifiManager.hpp"
#include <common/NetUtils.hpp>
#include <common/logger.hpp>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <algorithm>
#include <thread>

namespace tinexus::settings_ui {

NetworkController::NetworkController(QObject* parent)
    : QObject(parent)
{
    refreshNetworkInterfaces();
}

bool NetworkController::wifiEnabled() const {
    return WifiManager::instance().is_wifi_enabled();
}

bool NetworkController::isScanning() const {
    return WifiManager::instance().is_scanning();
}

bool NetworkController::isConnecting() const {
    return WifiManager::instance().is_connecting();
}

QString NetworkController::connectedSsid() const {
    return QString::fromStdString(WifiManager::instance().get_connected_ssid());
}

QString NetworkController::connectingSsid() const {
    return QString::fromStdString(WifiManager::instance().get_connecting_ssid());
}

QString NetworkController::ipAddress() const {
    return QString::fromStdString(WifiManager::instance().get_ip_address());
}

QString NetworkController::activeInterface() const {
    return QString::fromStdString(WifiManager::instance().get_active_interface());
}

QString NetworkController::statusMessage() const {
    return QString::fromStdString(WifiManager::instance().get_status_message());
}

int NetworkController::connectedSignalBars() const {
    return WifiManager::instance().get_connected_signal_bars();
}

QVariantList NetworkController::wifiNetworks() const {
    QVariantList list;
    auto nets = WifiManager::instance().get_networks();
    for (const auto& n : nets) {
        bool isSaved = n.is_connected;
        if (!isSaved) {
            for (const auto& sp : m_savedWifiNetworks) {
                if (sp.toMap().value(QStringLiteral("name")).toString().toStdString() == n.ssid) {
                    isSaved = true;
                    break;
                }
            }
        }
        QVariantMap map;
        map["ssid"] = QString::fromStdString(n.ssid);
        map["bssid"] = QString::fromStdString(n.bssid);
        map["signalDbm"] = n.signal_dbm;
        map["bars"] = n.signal_bars;
        map["secured"] = n.is_secured;
        map["securityType"] = QString::fromStdString(n.security_str);
        map["connected"] = n.is_connected;
        map["saved"] = isSaved;
        list.append(map);
    }
    return list;
}

void NetworkController::setWifiEnabled(bool enabled) {
    WifiManager::instance().set_wifi_enabled(enabled);
    emit wifiEnabledChanged();
    emit wifiNetworksChanged();
    emit toastRequested(enabled ? QStringLiteral("Wi-Fi subsystem enabled") : QStringLiteral("Wi-Fi subsystem disabled"), false);
    emit settingModified(QStringLiteral("wifi_enabled"), enabled);
    if (enabled) {
        QPointer<NetworkController> self(this);
        QTimer::singleShot(1500, self, [self]() {
            if (!self || !WifiManager::instance().is_wifi_enabled()) return;
            WifiManager::instance().trigger_scan();
            emit self->isScanningChanged();
        });
        QTimer::singleShot(3200, self, [self]() {
            if (!self || !WifiManager::instance().is_wifi_enabled()) return;
            if (WifiManager::instance().get_networks().empty()) {
                WifiManager::instance().trigger_scan();
                emit self->isScanningChanged();
            }
            emit self->wifiNetworksChanged();
        });
    }
}

void NetworkController::triggerWifiScan() {
    WifiManager::instance().trigger_scan();
    emit isScanningChanged();
    emit toastRequested(QStringLiteral("Scanning for available Wi-Fi networks..."), false);
}

void NetworkController::connectWifi(const QString& ssid, const QString& password) {
    WifiManager::instance().connect(ssid.toStdString(), password.toStdString());
    emit isConnectingChanged();
    emit connectingSsidChanged();
    emit toastRequested(QStringLiteral("Connecting to \"%1\"...").arg(ssid), false);
}

void NetworkController::disconnectWifi() {
    WifiManager::instance().disconnect();
    emit connectedSsidChanged();
    emit ipAddressChanged();
    emit activeInterfaceChanged();
    emit toastRequested(QStringLiteral("Disconnected from Wi-Fi"), false);
}

void NetworkController::forgetWifi(const QString& ssid) {
    if (ssid.trimmed().isEmpty()) return;
    QPointer<NetworkController> self(this);
    const std::string target = ssid.toStdString();
    std::thread([self, target, ssid]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_forget_wifi(target, err);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, ssid, ok, err]() {
            if (!self) return;
            emit self->toastRequested(
                ok ? QStringLiteral("Forgot Wi-Fi network \"%1\"").arg(ssid)
                   : QString::fromStdString(err.empty() ? "Could not remove saved network" : err),
                !ok);
            self->refreshNetworkInterfaces();
            emit self->wifiNetworksChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

void NetworkController::setAskToJoinMode(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (m_askToJoinMode != mode) {
        m_askToJoinMode = mode;
        emit askToJoinModeChanged();
        emit settingModified(QStringLiteral("ask_to_join"), mode);
        const char* labels[] = {"Notify", "Ask", "Off"};
        emit toastRequested(QStringLiteral("Ask to join networks: %1").arg(QString::fromLatin1(labels[mode])), false);
    }
}

void NetworkController::setAskToJoinModeSilent(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (m_askToJoinMode != mode) {
        m_askToJoinMode = mode;
        emit askToJoinModeChanged();
    }
}

void NetworkController::connectEthernet(const QString& device) {
    if (device.isEmpty()) return;
    emit toastRequested(QStringLiteral("Connecting Ethernet (%1)...").arg(device), false);
    QPointer<NetworkController> self(this);
    const std::string dev = device.toStdString();
    std::thread([self, dev, device]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_set_device_connected(dev, true, err);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, device, ok, err]() {
            if (!self) return;
            emit self->toastRequested(
                ok ? QStringLiteral("Ethernet %1 connected").arg(device)
                   : QString::fromStdString(err.empty() ? "Ethernet activation failed" : err),
                !ok);
            self->refreshNetworkInterfaces();
        }, Qt::QueuedConnection);
    }).detach();
}

void NetworkController::disconnectEthernet(const QString& device) {
    if (device.isEmpty()) return;
    QPointer<NetworkController> self(this);
    const std::string dev = device.toStdString();
    std::thread([self, dev, device]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_set_device_connected(dev, false, err);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, device, ok, err]() {
            if (!self) return;
            emit self->toastRequested(
                ok ? QStringLiteral("Ethernet %1 disconnected").arg(device)
                   : QString::fromStdString(err.empty() ? "Ethernet disconnect failed" : err),
                !ok);
            self->refreshNetworkInterfaces();
        }, Qt::QueuedConnection);
    }).detach();
}

void NetworkController::refreshNetworkInterfaces() {
    m_networkInterfaces.clear();
    auto phys = tinexus::net::get_physical_interfaces("/sys/class/net");
    for (const auto& p : phys) {
        QVariantMap iface;
        iface[QStringLiteral("name")] = QString::fromStdString(p.name);
        iface[QStringLiteral("ip4")] = QString::fromStdString(p.ip4_addr);
        iface[QStringLiteral("mac")] = QString::fromStdString(p.mac_addr);
        iface[QStringLiteral("isWireless")] = p.is_wireless;
        iface[QStringLiteral("state")] = QString::fromStdString(p.operstate);
        iface[QStringLiteral("rx")] = static_cast<qulonglong>(p.rx_mb);
        iface[QStringLiteral("tx")] = static_cast<qulonglong>(p.tx_mb);
        m_networkInterfaces.append(iface);
    }
    emit networkInterfacesChanged();

    QPointer<NetworkController> self(this);
    const std::string wifiIface = activeInterface().toStdString();
    const std::string curSsid = connectedSsid().toStdString();
    std::thread([self, wifiIface, curSsid]() {
        auto eths = tinexus::net::get_ethernet_devices();
        QVariantList ethList;
        for (const auto& e : eths) {
            QVariantMap m;
            m[QStringLiteral("device")] = QString::fromStdString(e.device);
            m[QStringLiteral("state")] = QString::fromStdString(e.state);
            m[QStringLiteral("connection")] = QString::fromStdString(e.connection);
            m[QStringLiteral("ip4")] = QString::fromStdString(e.ip4_addr);
            m[QStringLiteral("gateway")] = QString::fromStdString(e.gateway);
            m[QStringLiteral("dns")] = QString::fromStdString(e.dns);
            m[QStringLiteral("ipv6")] = QString::fromStdString(e.ipv6_addr);
            m[QStringLiteral("ipv6LinkLocal")] = QString::fromStdString(e.ipv6_link_local);
            m[QStringLiteral("ipv6Gateway")] = QString::fromStdString(e.ipv6_gateway);
            m[QStringLiteral("ipv6Dns")] = QString::fromStdString(e.ipv6_dns);
            m[QStringLiteral("mac")] = QString::fromStdString(e.mac_addr);
            m[QStringLiteral("manufacturer")] = QString::fromStdString(e.manufacturer);
            m[QStringLiteral("description")] = QString::fromStdString(e.description);
            m[QStringLiteral("driverVersion")] = QString::fromStdString(e.driver_version);
            m[QStringLiteral("speedMbps")] = e.speed_mbps;
            m[QStringLiteral("rxMb")] = static_cast<qulonglong>(e.rx_mb);
            m[QStringLiteral("txMb")] = static_cast<qulonglong>(e.tx_mb);
            m[QStringLiteral("carrier")] = e.carrier;
            m[QStringLiteral("isUsb")] = e.is_usb;
            m[QStringLiteral("managed")] = e.managed;
            m[QStringLiteral("connected")] = (e.state == "connected" || e.state.rfind("connected (", 0) == 0);
            ethList.append(m);
        }

        auto savedProfs = tinexus::net::get_saved_wifi_profiles();
        QVariantList savedList;
        for (const auto& sp : savedProfs) {
            QVariantMap sm;
            sm[QStringLiteral("name")] = QString::fromStdString(sp.name);
            sm[QStringLiteral("autoconnect")] = sp.autoconnect;
            sm[QStringLiteral("connected")] = (!curSsid.empty() && sp.name == curSsid);
            savedList.append(sm);
        }

        std::string curSecurity;
        if (!curSsid.empty()) {
            for (const auto& wn : WifiManager::instance().get_networks()) {
                if (wn.is_connected || wn.ssid == curSsid) {
                    curSecurity = wn.security_str;
                    break;
                }
            }
        }

        tinexus::net::IfaceIpDetails wifiDetails;
        if (!wifiIface.empty()) {
            wifiDetails = tinexus::net::get_iface_ip_details(wifiIface, true);
        }
        const QString gw = QString::fromStdString(wifiDetails.gateway);
        const QString dns = QString::fromStdString(wifiDetails.dns);
        const QString mac = QString::fromStdString(wifiDetails.mac_addr);
        QVariantMap wifiDetMap;
        wifiDetMap[QStringLiteral("ssid")] = QString::fromStdString(curSsid);
        wifiDetMap[QStringLiteral("interface")] = QString::fromStdString(wifiIface);
        wifiDetMap[QStringLiteral("protocol")] = wifiDetails.protocol.empty()
            ? QStringLiteral("-")
            : QString::fromStdString(wifiDetails.protocol);
        wifiDetMap[QStringLiteral("security")] = QString::fromStdString(curSecurity);
        wifiDetMap[QStringLiteral("manufacturer")] = QString::fromStdString(wifiDetails.manufacturer);
        wifiDetMap[QStringLiteral("description")] = QString::fromStdString(wifiDetails.description);
        wifiDetMap[QStringLiteral("driverVersion")] = QString::fromStdString(wifiDetails.driver_version);
        wifiDetMap[QStringLiteral("bandChannel")] = QString::fromStdString(wifiDetails.band_channel);
        wifiDetMap[QStringLiteral("linkSpeed")] = QString::fromStdString(wifiDetails.link_speed);
        wifiDetMap[QStringLiteral("ipv6")] = QString::fromStdString(wifiDetails.ipv6_addr);
        wifiDetMap[QStringLiteral("ipv6LinkLocal")] = QString::fromStdString(wifiDetails.ipv6_link_local);
        wifiDetMap[QStringLiteral("ipv6Gateway")] = QString::fromStdString(wifiDetails.ipv6_gateway);
        wifiDetMap[QStringLiteral("ipv6Dns")] = QString::fromStdString(wifiDetails.ipv6_dns);
        wifiDetMap[QStringLiteral("ip4")] = QString::fromStdString(wifiDetails.ip4_addr);
        wifiDetMap[QStringLiteral("gateway")] = gw;
        wifiDetMap[QStringLiteral("dns")] = dns;
        wifiDetMap[QStringLiteral("mac")] = mac;

        if (!self) return;
        QMetaObject::invokeMethod(self, [self, ethList, savedList, gw, dns, mac, wifiDetMap]() {
            if (!self) return;
            if (self->m_ethernetDevices != ethList) {
                self->m_ethernetDevices = ethList;
                emit self->ethernetDevicesChanged();
            }
            if (self->m_savedWifiNetworks != savedList) {
                self->m_savedWifiNetworks = savedList;
                emit self->savedWifiNetworksChanged();
                emit self->wifiNetworksChanged();
            }
            if (self->m_wifiGateway != gw || self->m_wifiDns != dns || self->m_wifiMac != mac || self->m_wifiDetails != wifiDetMap) {
                self->m_wifiGateway = gw;
                self->m_wifiDns = dns;
                self->m_wifiMac = mac;
                self->m_wifiDetails = wifiDetMap;
                emit self->wifiDetailsChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void NetworkController::pollWifiStatus() {
    const bool en = wifiEnabled();
    const bool sc = isScanning();
    const bool co = isConnecting();
    const QString ssid = connectedSsid();
    const QString cssid = connectingSsid();
    const QString ip = ipAddress();
    const QString iface = activeInterface();
    const QString smsg = statusMessage();
    const int bars = connectedSignalBars();
    const QVariantList nets = wifiNetworks();

    if (en != m_lastWifiEnabled) { m_lastWifiEnabled = en; emit wifiEnabledChanged(); }
    if (sc != m_lastScanning)    { m_lastScanning = sc; emit isScanningChanged(); }
    if (co != m_lastConnecting)  { m_lastConnecting = co; emit isConnectingChanged(); }
    if (ssid != m_lastConnectedSsid) {
        m_lastConnectedSsid = ssid;
        emit connectedSsidChanged();
        refreshNetworkInterfaces();
    }
    if (cssid != m_lastConnectingSsid) { m_lastConnectingSsid = cssid; emit connectingSsidChanged(); }
    if (ip != m_lastIp)          { m_lastIp = ip; emit ipAddressChanged(); }
    if (iface != m_lastIface)    { m_lastIface = iface; emit activeInterfaceChanged(); }
    if (smsg != m_lastStatusMsg) { m_lastStatusMsg = smsg; emit statusMessageChanged(); }
    if (bars != m_lastBars)      { m_lastBars = bars; emit connectedSignalBarsChanged(); }
    if (nets != m_lastWifiNets)  { m_lastWifiNets = nets; emit wifiNetworksChanged(); }

    if ((++m_pollTick % 3) == 0) {
        refreshNetworkInterfaces();
    }
}

} // namespace tinexus::settings_ui
