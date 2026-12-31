// SPDX-License-Identifier: GPL-2.0-or-later
#include "NetworkController.hpp"
#include "settings-ui/ProxyConfig.hpp"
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
    reloadProxyConfig();

    connect(&m_proxyProcess,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                const QString out = QString::fromUtf8(m_proxyProcess.readAllStandardOutput()).trimmed();
                const QString err = QString::fromUtf8(m_proxyProcess.readAllStandardError()).trimmed();
                m_proxyApplying = false;

                if (exitStatus == QProcess::NormalExit && exitCode == 0) {
                    m_proxyValidationError.clear();
                    if (out.contains(QStringLiteral("PACKAGEKIT_DEFERRED=1"))) {
                        m_proxyStatusMessage = QStringLiteral(
                            "Proxy settings saved. PackageKit restart was deferred because a transaction is active.");
                        emit toastRequested(m_proxyStatusMessage, false);
                    } else if (m_pendingOffApply) {
                        m_proxyStatusMessage = QStringLiteral(
                            "Proxy turned off. Running apps keep previous variables until restarted or you log out and back in.");
                        emit toastRequested(QStringLiteral("Proxy turned off"), false);
                    } else {
                        m_proxyStatusMessage = QStringLiteral(
                            "Proxy settings applied. Restart running apps or log out and back in so they pick up the new proxy.");
                        emit toastRequested(QStringLiteral("Proxy settings applied"), false);
                    }
                    emit proxyApplyChanged();
                    reloadProxyConfig();
                    return;
                }

                if (exitCode == 126 || exitCode == 127) {
                    m_proxyStatusMessage = QStringLiteral("Authentication was cancelled or denied.");
                } else if (!err.isEmpty()) {
                    m_proxyStatusMessage = err;
                } else {
                    m_proxyStatusMessage = QStringLiteral("Failed to apply proxy settings (exit %1).").arg(exitCode);
                }
                emit toastRequested(m_proxyStatusMessage, true);
                emit proxyApplyChanged();
            });

    connect(&m_proxyProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError procErr) {
        if (procErr == QProcess::FailedToStart && m_proxyApplying) {
            m_proxyApplying = false;
            m_proxyStatusMessage = QStringLiteral("Could not launch authentication helper (pkexec / tinexus-proxy-admin).");
            emit toastRequested(m_proxyStatusMessage, true);
            emit proxyApplyChanged();
        }
    });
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
    auto dispatch = m_uiDispatch;
    const std::string target = ssid.toStdString();
    std::thread([dispatch, target, ssid]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_forget_wifi(target, err);
        dispatch->post<NetworkController>([ssid, ok, err](NetworkController* s) {
            emit s->toastRequested(
                ok ? QStringLiteral("Forgot Wi-Fi network \"%1\"").arg(ssid)
                   : QString::fromStdString(err.empty() ? "Could not remove saved network" : err),
                !ok);
            s->refreshNetworkInterfaces();
            emit s->wifiNetworksChanged();
        });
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
    auto dispatch = m_uiDispatch;
    const std::string dev = device.toStdString();
    std::thread([dispatch, dev, device]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_set_device_connected(dev, true, err);
        dispatch->post<NetworkController>([device, ok, err](NetworkController* s) {
            emit s->toastRequested(
                ok ? QStringLiteral("Ethernet %1 connected").arg(device)
                   : QString::fromStdString(err.empty() ? "Ethernet activation failed" : err),
                !ok);
            s->refreshNetworkInterfaces();
        });
    }).detach();
}

void NetworkController::disconnectEthernet(const QString& device) {
    if (device.isEmpty()) return;
    auto dispatch = m_uiDispatch;
    const std::string dev = device.toStdString();
    std::thread([dispatch, dev, device]() {
        std::string err;
        const bool ok = tinexus::net::nmcli_set_device_connected(dev, false, err);
        dispatch->post<NetworkController>([device, ok, err](NetworkController* s) {
            emit s->toastRequested(
                ok ? QStringLiteral("Ethernet %1 disconnected").arg(device)
                   : QString::fromStdString(err.empty() ? "Ethernet disconnect failed" : err),
                !ok);
            s->refreshNetworkInterfaces();
        });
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

    auto dispatch = m_uiDispatch;
    const std::string wifiIface = activeInterface().toStdString();
    const std::string curSsid = connectedSsid().toStdString();
    std::thread([dispatch, wifiIface, curSsid]() {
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

        dispatch->post<NetworkController>([ethList, savedList, gw, dns, mac, wifiDetMap](NetworkController* s) {
            if (s->m_ethernetDevices != ethList) {
                s->m_ethernetDevices = ethList;
                emit s->ethernetDevicesChanged();
            }
            if (s->m_savedWifiNetworks != savedList) {
                s->m_savedWifiNetworks = savedList;
                emit s->savedWifiNetworksChanged();
                emit s->wifiNetworksChanged();
            }
            if (s->m_wifiGateway != gw || s->m_wifiDns != dns || s->m_wifiMac != mac || s->m_wifiDetails != wifiDetMap) {
                s->m_wifiGateway = gw;
                s->m_wifiDns = dns;
                s->m_wifiMac = mac;
                s->m_wifiDetails = wifiDetMap;
                emit s->wifiDetailsChanged();
            }
        });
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

void NetworkController::reloadProxyConfig() {
    const auto cfg = tinexus::proxy::load_state_conf();
    const QString testHost = QString::fromStdString(tinexus::proxy::read_update_server_host());
    m_proxyMode = cfg.manual ? QStringLiteral("manual") : QStringLiteral("off");
    m_proxyHttpHost = QString::fromStdString(cfg.http_host);
    m_proxyHttpPort = cfg.http_port > 0 ? QString::number(cfg.http_port) : QString();
    m_proxyHttpsHost = QString::fromStdString(cfg.https_host);
    m_proxyHttpsPort = cfg.https_port > 0 ? QString::number(cfg.https_port) : QString();
    m_proxyBypass = QString::fromStdString(cfg.bypass_csv());
    const bool hostChanged = (m_proxyTestHost != testHost);
    m_proxyTestHost = testHost;
    emit proxyStateChanged();
    if (hostChanged) emit proxyTestHostChanged();
}

void NetworkController::clearProxyTestResult() {
    ++m_proxyTestGeneration;
    const bool testChanged = m_proxyTesting || m_proxyTestOk || !m_proxyTestResult.isEmpty();
    const bool applyChanged = !m_proxyValidationError.isEmpty();
    m_proxyTesting = false;
    m_proxyTestOk = false;
    m_proxyTestResult.clear();
    m_proxyValidationError.clear();
    if (testChanged) emit proxyTestChanged();
    if (applyChanged) emit proxyApplyChanged();
}

void NetworkController::testProxyConnection(const QString& mode,
                                            const QString& httpHost,
                                            const QString& httpPort,
                                            const QString& httpsHost,
                                            const QString& httpsPort,
                                            const QString& bypass) {
    if (m_proxyTesting) return;

    if (mode != QStringLiteral("manual")) {
        clearProxyTestResult();
        return;
    }

    const auto v = tinexus::proxy::validate_manual_inputs(
        httpHost.toStdString(),
        httpPort.toStdString(),
        httpsHost.toStdString(),
        httpsPort.toStdString(),
        bypass.toStdString());
    if (!v.ok) {
        ++m_proxyTestGeneration;
        m_proxyValidationError = QString::fromStdString(v.error);
        m_proxyTestOk = false;
        m_proxyTestResult = QString::fromStdString(v.error);
        emit proxyApplyChanged();
        emit proxyTestChanged();
        return;
    }

    const uint64_t gen = ++m_proxyTestGeneration;
    m_proxyValidationError.clear();
    m_proxyTesting = true;
    m_proxyTestOk = false;
    const std::string targetHost = tinexus::proxy::read_update_server_host();
    const QString newTestHost = QString::fromStdString(targetHost);
    const bool hostChanged = (m_proxyTestHost != newTestHost);
    m_proxyTestHost = newTestHost;
    m_proxyTestResult = QStringLiteral("Testing HTTP and HTTPS proxy against %1…").arg(m_proxyTestHost);
    emit proxyApplyChanged();
    if (hostChanged) emit proxyTestHostChanged();
    emit proxyTestChanged();

    auto dispatch = m_uiDispatch;
    const auto cfg = v.config;
    std::thread([dispatch, cfg, targetHost, gen]() {
        bool allOk = true;
        QStringList parts;

        if (cfg.has_http()) {
            const auto r = tinexus::proxy::probe_http_proxy(cfg.http_host, cfg.http_port, targetHost, 80, 5000);
            if (!r.ok) allOk = false;
            parts.append(QStringLiteral("HTTP: %1").arg(QString::fromStdString(r.message)));
        } else {
            parts.append(QStringLiteral("HTTP: not configured"));
        }

        if (cfg.has_https()) {
            const auto r = tinexus::proxy::probe_https_proxy(cfg.https_host, cfg.https_port, targetHost, 443, 5000);
            if (!r.ok) allOk = false;
            parts.append(QStringLiteral("HTTPS (CONNECT): %1").arg(QString::fromStdString(r.message)));
        } else {
            parts.append(QStringLiteral("HTTPS (CONNECT): not configured"));
        }

        const QString summary = QStringLiteral("%1 — tested host: %2")
            .arg(parts.join(QStringLiteral("  •  ")))
            .arg(QString::fromStdString(targetHost));

        dispatch->post<NetworkController>([allOk, summary, gen](NetworkController* s) {
            if (s->m_proxyTestGeneration != gen) return;
            s->m_proxyTesting = false;
            s->m_proxyTestOk = allOk;
            s->m_proxyTestResult = summary;
            emit s->proxyTestChanged();
        });
    }).detach();
}

void NetworkController::applyProxyConfig(const QString& mode,
                                         const QString& httpHost,
                                         const QString& httpPort,
                                         const QString& httpsHost,
                                         const QString& httpsPort,
                                         const QString& bypass) {
    if (m_proxyApplying) return;

    QStringList args;
    args << QStringLiteral("/usr/bin/tinexus-proxy-admin");

    if (mode == QStringLiteral("manual")) {
        const auto v = tinexus::proxy::validate_manual_inputs(
            httpHost.toStdString(),
            httpPort.toStdString(),
            httpsHost.toStdString(),
            httpsPort.toStdString(),
            bypass.toStdString());
        if (!v.ok) {
            m_proxyValidationError = QString::fromStdString(v.error);
            m_proxyStatusMessage.clear();
            emit proxyApplyChanged();
            return;
        }
        args << QStringLiteral("manual");
        if (v.config.has_http()) {
            args << QStringLiteral("--http-host") << QString::fromStdString(v.config.http_host);
            args << QStringLiteral("--http-port") << QString::number(v.config.http_port);
        }
        if (v.config.has_https()) {
            args << QStringLiteral("--https-host") << QString::fromStdString(v.config.https_host);
            args << QStringLiteral("--https-port") << QString::number(v.config.https_port);
        }
        if (!v.config.bypass.empty()) {
            args << QStringLiteral("--bypass") << QString::fromStdString(v.config.bypass_csv());
        }
        m_pendingOffApply = false;
    } else {
        args << QStringLiteral("off");
        m_pendingOffApply = true;
    }

    m_proxyValidationError.clear();
    m_proxyStatusMessage = QStringLiteral("Waiting for administrator authentication…");
    m_proxyApplying = true;
    emit proxyApplyChanged();

    m_proxyProcess.start(QStringLiteral("/usr/bin/pkexec"), args);
}

} // namespace tinexus::settings_ui
