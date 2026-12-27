// SPDX-License-Identifier: GPL-2.0-or-later
#include "BluetoothController.hpp"
#include <common/logger.hpp>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusError>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>
#include <QDBusArgument>
#include <algorithm>
#include <filesystem>
#include <thread>

namespace tinexus::settings_ui {

namespace {
constexpr const char* kAgentObjectPath = "/com/tinexus/bluetooth/agent";

QString iconForBluezClass(const QString& icon, const QString& name) {
    const QString lower = icon.toLower() + QLatin1Char(' ') + name.toLower();
    if (lower.contains(QStringLiteral("headset")) ||
        lower.contains(QStringLiteral("headphone")) ||
        lower.contains(QStringLiteral("earbud")) ||
        lower.contains(QStringLiteral("pods")) ||
        lower.contains(QStringLiteral("buds")) ||
        lower.contains(QStringLiteral("audio"))) {
        return QStringLiteral("audio-headphones-symbolic");
    }
    if (lower.contains(QStringLiteral("mouse"))) return QStringLiteral("input-mouse-symbolic");
    if (lower.contains(QStringLiteral("keyboard"))) return QStringLiteral("input-keyboard-symbolic");
    if (lower.contains(QStringLiteral("phone"))) return QStringLiteral("phone-symbolic");
    return QStringLiteral("bluetooth-symbolic");
}

QString runBtctl(const QStringList& args, int timeoutMs = 4000, int* exitCode = nullptr) {
    if (!QDBusConnection::systemBus().isConnected()) {
        if (exitCode) *exitCode = 126;
        return {};
    }
    if (!std::filesystem::exists("/usr/bin/bluetoothctl")) {
        if (exitCode) *exitCode = 127;
        return {};
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("/usr/bin/bluetoothctl"), args);
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(200);
        if (exitCode) *exitCode = 124;
        return QString::fromUtf8(p.readAllStandardOutput());
    }
    if (exitCode) *exitCode = p.exitCode();
    return QString::fromUtf8(p.readAllStandardOutput());
}

QString discoverAdapterPath() {
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.bluez"),
        QStringLiteral("/"),
        QStringLiteral("org.freedesktop.DBus.ObjectManager"),
        QStringLiteral("GetManagedObjects"));
    QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 1200);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QDBusArgument top = reply.arguments().first().value<QDBusArgument>();
        if (top.currentType() == QDBusArgument::MapType) {
            top.beginMap();
            while (!top.atEnd()) {
                top.beginMapEntry();
                QDBusObjectPath objPath;
                top >> objPath;
                if (top.currentType() == QDBusArgument::MapType) {
                    top.beginMap();
                    while (!top.atEnd()) {
                        top.beginMapEntry();
                        QString iface;
                        QVariantMap props;
                        top >> iface >> props;
                        top.endMapEntry();
                        if (iface == QLatin1String("org.bluez.Adapter1") && !objPath.path().isEmpty()) {
                            return objPath.path();
                        }
                    }
                    top.endMap();
                } else {
                    QVariant skip;
                    top >> skip;
                }
                top.endMapEntry();
            }
            top.endMap();
        }
    }
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/bluetooth", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("hci", 0) == 0 && name.find(':') == std::string::npos) {
            return QStringLiteral("/org/bluez/") + QString::fromStdString(name);
        }
    }
    return QStringLiteral("/org/bluez/hci0");
}

QString deviceObjectPath(const QString& adapterPath, const QString& address) {
    QString base = adapterPath.isEmpty() ? discoverAdapterPath() : adapterPath;
    if (!base.endsWith(QLatin1Char('/'))) base.append(QLatin1Char('/'));
    QString devId = address.trimmed().toUpper();
    devId.replace(QLatin1Char(':'), QLatin1Char('_'));
    return base + QStringLiteral("dev_") + devId;
}

QString friendlyBluezError(const QDBusError& err, const QString& phase) {
    const QString name = err.name();
    const QString msg = err.message();
    if (name == QLatin1String("org.bluez.Error.AuthenticationFailed") ||
        name == QLatin1String("org.bluez.Error.AuthenticationRejected")) {
        return QStringLiteral("Pairing declined or passkey mismatch. Remove/Forget old pairing on both devices and try again.");
    }
    if (name == QLatin1String("org.bluez.Error.AuthenticationCanceled")) {
        return QStringLiteral("Pairing was canceled.");
    }
    if (name == QLatin1String("org.bluez.Error.ConnectionAttemptFailed") ||
        (name == QLatin1String("org.bluez.Error.Failed") && msg.contains(QStringLiteral("page-timeout"), Qt::CaseInsensitive))) {
        return QStringLiteral("Device did not respond. Keep it nearby and in pairing mode.");
    }
    if (name == QLatin1String("org.bluez.Error.NotReady")) {
        return QStringLiteral("Bluetooth adapter is not ready.");
    }
    if (name == QLatin1String("org.freedesktop.DBus.Error.NoReply")) {
        return QStringLiteral("%1 timed out waiting for device response.").arg(phase);
    }
    return msg.isEmpty() ? QStringLiteral("%1 failed (%2)").arg(phase, name) : msg;
}
} // namespace

// ── BluezAgentHost (org.bluez.Agent1 over QtDBus) ──────────────────────────────

void BluezAgentHost::Release() {
    if (m_controller) m_controller->handleAgentRelease();
}

void BluezAgentHost::Cancel() {
    if (m_controller) m_controller->handleAgentCancel();
}

QString BluezAgentHost::RequestPinCode(const QDBusObjectPath& device) {
    if (m_controller && calledFromDBus()) {
        setDelayedReply(true);
        m_controller->handleAgentPrompt(device, QStringLiteral("pin"), QString(), true, message());
    }
    return QStringLiteral("0000");
}

void BluezAgentHost::DisplayPinCode(const QDBusObjectPath& device, const QString& pincode) {
    if (m_controller) {
        m_controller->handleAgentPrompt(device, QStringLiteral("display"), pincode, false, QDBusMessage());
    }
}

uint BluezAgentHost::RequestPasskey(const QDBusObjectPath& device) {
    if (m_controller && calledFromDBus()) {
        setDelayedReply(true);
        m_controller->handleAgentPrompt(device, QStringLiteral("passkey"), QString(), true, message());
    }
    return 0;
}

void BluezAgentHost::DisplayPasskey(const QDBusObjectPath& device, uint passkey, ushort entered) {
    Q_UNUSED(entered);
    if (m_controller) {
        const QString formatted = QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
        m_controller->handleAgentPrompt(device, QStringLiteral("display"), formatted, false, QDBusMessage());
    }
}

void BluezAgentHost::RequestConfirmation(const QDBusObjectPath& device, uint passkey) {
    if (m_controller && calledFromDBus()) {
        setDelayedReply(true);
        const QString formatted = QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
        m_controller->handleAgentPrompt(device, QStringLiteral("confirm"), formatted, true, message());
    }
}

void BluezAgentHost::RequestAuthorization(const QDBusObjectPath& device) {
    if (!m_controller || !calledFromDBus()) return;
    if (m_controller->isAddressConnectingOrPaired(device.path())) {
        return; // Auto-authorize device the user explicitly initiated pairing/connect with
    }
    setDelayedReply(true);
    m_controller->handleAgentPrompt(device, QStringLiteral("authorize"), QString(), true, message());
}

void BluezAgentHost::AuthorizeService(const QDBusObjectPath& device, const QString& uuid) {
    Q_UNUSED(uuid);
    if (!m_controller || !calledFromDBus()) return;
    if (m_controller->isAddressConnectingOrPaired(device.path())) {
        return; // Accept standard audio/HID/file services for active/paired devices
    }
    sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Service authorization declined"));
}

// ── BluetoothController ────────────────────────────────────────────────────────

BluetoothController::BluetoothController(QObject* parent)
    : QObject(parent)
{
    QTimer::singleShot(0, this, [this]() {
        ensureAgentRegistered();
        refreshDevices();
    });
}

BluetoothController::~BluetoothController() {
    finishPendingPrompt(true);
    if (m_agentRegistered) {
        QDBusInterface mgr(QStringLiteral("org.bluez"),
                           QStringLiteral("/org/bluez"),
                           QStringLiteral("org.bluez.AgentManager1"),
                           QDBusConnection::systemBus());
        if (mgr.isValid()) {
            mgr.call(QDBus::NoBlock, QStringLiteral("UnregisterAgent"),
                     QVariant::fromValue(QDBusObjectPath(QString::fromLatin1(kAgentObjectPath))));
        }
        QDBusConnection::systemBus().unregisterObject(QString::fromLatin1(kAgentObjectPath));
        m_agentRegistered = false;
    }
}

void BluetoothController::ensureAgentRegistered() {
    if (m_agentRegistered) return;
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) return;

    if (!m_agentHost) {
        m_agentHost = std::make_unique<BluezAgentHost>(this);
    }
    bus.registerObject(QString::fromLatin1(kAgentObjectPath),
                       m_agentHost.get(),
                       QDBusConnection::ExportScriptableSlots);

    QDBusInterface mgr(QStringLiteral("org.bluez"),
                       QStringLiteral("/org/bluez"),
                       QStringLiteral("org.bluez.AgentManager1"),
                       bus);
    if (mgr.isValid()) {
        QDBusMessage regReply = mgr.call(QStringLiteral("RegisterAgent"),
                                         QVariant::fromValue(QDBusObjectPath(QString::fromLatin1(kAgentObjectPath))),
                                         QStringLiteral("KeyboardDisplay"));
        const bool okOrExists = (regReply.type() != QDBusMessage::ErrorMessage) ||
                                (regReply.errorName() == QLatin1String("org.bluez.Error.AlreadyExists"));
        if (okOrExists) {
            mgr.call(QStringLiteral("RequestDefaultAgent"),
                     QVariant::fromValue(QDBusObjectPath(QString::fromLatin1(kAgentObjectPath))));
            m_agentRegistered = true;
            tinexus::log::info("[Bluetooth] Registered KeyboardDisplay org.bluez.Agent1 at {}", kAgentObjectPath);
        } else {
            tinexus::log::warn("[Bluetooth] RegisterAgent failed: {}", regReply.errorMessage().toStdString());
        }
    }
}

QString BluetoothController::friendlyNameForDevicePath(const QString& devPath) const {
    const QString path = devPath;
    for (const auto& v : m_devices) {
        const QVariantMap m = v.toMap();
        const QString addr = m.value(QStringLiteral("address")).toString();
        if (!addr.isEmpty() && deviceObjectPath(m_adapterPath, addr) == path) {
            const QString nm = m.value(QStringLiteral("name")).toString();
            return nm.isEmpty() ? addr : nm;
        }
    }
    const qsizetype devIdx = path.lastIndexOf(QStringLiteral("dev_"));
    if (devIdx >= 0) {
        QString addr = path.mid(devIdx + 4);
        addr.replace(QLatin1Char('_'), QLatin1Char(':'));
        return addr;
    }
    return path;
}

bool BluetoothController::isAddressConnectingOrPaired(const QString& devPath) const {
    if (!m_connectingAddress.isEmpty() &&
        deviceObjectPath(m_adapterPath, m_connectingAddress).compare(devPath, Qt::CaseInsensitive) == 0) {
        return true;
    }
    for (const auto& v : m_devices) {
        const QVariantMap m = v.toMap();
        if (deviceObjectPath(m_adapterPath, m.value(QStringLiteral("address")).toString())
                .compare(devPath, Qt::CaseInsensitive) == 0) {
            return m.value(QStringLiteral("paired")).toBool() || m.value(QStringLiteral("trusted")).toBool();
        }
    }
    return false;
}

void BluetoothController::finishPendingPrompt(bool sendReject) {
    if (m_pairPromptHasPendingMsg) {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (bus.isConnected()) {
            if (sendReject) {
                bus.send(m_pendingAgentMsg.createErrorReply(
                    QStringLiteral("org.bluez.Error.Rejected"),
                    QStringLiteral("Pairing canceled by user")));
            } else {
                bus.send(m_pendingAgentMsg.createReply());
            }
        }
        m_pairPromptHasPendingMsg = false;
        m_pendingAgentMsg = QDBusMessage();
    }
    if (m_pairPromptOpen) {
        m_pairPromptOpen = false;
        m_pairPromptDeviceName.clear();
        m_pairPromptMode.clear();
        m_pairPromptCode.clear();
        emit pairPromptChanged();
    }
}

void BluetoothController::handleAgentRelease() {
    m_agentRegistered = false;
    finishPendingPrompt(false);
}

void BluetoothController::handleAgentCancel() {
    m_pairPromptHasPendingMsg = false;
    m_pendingAgentMsg = QDBusMessage();
    if (m_pairPromptOpen) {
        m_pairPromptOpen = false;
        m_pairPromptDeviceName.clear();
        m_pairPromptMode.clear();
        m_pairPromptCode.clear();
        emit pairPromptChanged();
    }
}

void BluetoothController::handleAgentPrompt(const QDBusObjectPath& device,
                                            const QString& mode,
                                            const QString& code,
                                            bool needsReply,
                                            const QDBusMessage& msg) {
    finishPendingPrompt(true);
    m_pairPromptDeviceName = friendlyNameForDevicePath(device.path());
    m_pairPromptMode = mode;
    m_pairPromptCode = code;
    m_pairPromptHasPendingMsg = needsReply;
    m_pendingAgentMsg = msg;
    m_pairPromptOpen = true;
    emit pairPromptChanged();
}

void BluetoothController::respondToPairing(bool accept, const QString& pinOrPasskey) {
    if (!m_pairPromptOpen) return;
    if (m_pairPromptHasPendingMsg) {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (bus.isConnected()) {
            if (!accept) {
                bus.send(m_pendingAgentMsg.createErrorReply(
                    QStringLiteral("org.bluez.Error.Rejected"),
                    QStringLiteral("User rejected pairing")));
            } else if (m_pairPromptMode == QLatin1String("pin")) {
                QDBusMessage reply = m_pendingAgentMsg.createReply();
                reply << (pinOrPasskey.isEmpty() ? QStringLiteral("0000") : pinOrPasskey);
                bus.send(reply);
            } else if (m_pairPromptMode == QLatin1String("passkey")) {
                bool okNum = false;
                uint pk = pinOrPasskey.trimmed().toUInt(&okNum);
                QDBusMessage reply = m_pendingAgentMsg.createReply();
                reply << (okNum ? pk : 0U);
                bus.send(reply);
            } else {
                bus.send(m_pendingAgentMsg.createReply());
            }
        }
        m_pairPromptHasPendingMsg = false;
        m_pendingAgentMsg = QDBusMessage();
    }
    m_pairPromptOpen = false;
    m_pairPromptDeviceName.clear();
    m_pairPromptMode.clear();
    m_pairPromptCode.clear();
    emit pairPromptChanged();
}

void BluetoothController::refreshDevices() {
    if (m_busy->exchange(true)) return;
    QPointer<BluetoothController> self(this);
    auto busy = m_busy;
    std::thread([self, busy]() {
        bool avail = false;
        bool powered = false;
        bool discoverable = false;
        bool discovering = false;
        QString adapterName = QStringLiteral("Bluetooth Adapter");
        QString adapterPath;
        QVariantList devs;

        struct ParsedDev {
            QString objPath;
            QString address;
            QString name;
            QString icon;
            bool paired{false};
            bool connected{false};
            bool trusted{false};
            int rssi{-127};
            int batteryPct{-1};
        };
        std::vector<ParsedDev> rawDevs;
        std::vector<std::pair<QString, int>> batteryMap;

        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("org.bluez"),
            QStringLiteral("/"),
            QStringLiteral("org.freedesktop.DBus.ObjectManager"),
            QStringLiteral("GetManagedObjects"));
        QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 1500);
        if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
            const QDBusArgument top = reply.arguments().first().value<QDBusArgument>();
            if (top.currentType() == QDBusArgument::MapType) {
                top.beginMap();
                while (!top.atEnd()) {
                    top.beginMapEntry();
                    QDBusObjectPath objPath;
                    top >> objPath;
                    if (top.currentType() == QDBusArgument::MapType) {
                        top.beginMap();
                        while (!top.atEnd()) {
                            top.beginMapEntry();
                            QString iface;
                            QVariantMap props;
                            top >> iface >> props;
                            top.endMapEntry();

                            if (iface == QLatin1String("org.bluez.Adapter1") && adapterPath.isEmpty()) {
                                avail = true;
                                adapterPath = objPath.path();
                                powered = props.value(QStringLiteral("Powered"), false).toBool();
                                discoverable = props.value(QStringLiteral("Discoverable"), false).toBool();
                                discovering = props.value(QStringLiteral("Discovering"), false).toBool();
                                const QString alias = props.value(QStringLiteral("Alias")).toString();
                                const QString nm = props.value(QStringLiteral("Name")).toString();
                                if (!alias.isEmpty()) adapterName = alias;
                                else if (!nm.isEmpty()) adapterName = nm;
                            } else if (iface == QLatin1String("org.bluez.Device1")) {
                                ParsedDev pd;
                                pd.objPath = objPath.path();
                                pd.address = props.value(QStringLiteral("Address")).toString();
                                pd.name = props.value(QStringLiteral("Alias")).toString();
                                if (pd.name.isEmpty()) pd.name = props.value(QStringLiteral("Name")).toString();
                                if (pd.name.isEmpty()) pd.name = pd.address;
                                pd.icon = props.value(QStringLiteral("Icon")).toString();
                                pd.paired = props.value(QStringLiteral("Paired"), false).toBool() ||
                                            props.value(QStringLiteral("Bonded"), false).toBool();
                                pd.connected = props.value(QStringLiteral("Connected"), false).toBool();
                                pd.trusted = props.value(QStringLiteral("Trusted"), false).toBool();
                                pd.rssi = props.value(QStringLiteral("RSSI"), -127).toInt();
                                if (!pd.address.isEmpty()) rawDevs.push_back(std::move(pd));
                            } else if (iface == QLatin1String("org.bluez.Battery1")) {
                                bool okB = false;
                                int pct = props.value(QStringLiteral("Percentage")).toInt(&okB);
                                if (okB) batteryMap.emplace_back(objPath.path(), pct);
                            }
                        }
                        top.endMap();
                    } else {
                        QVariant skip;
                        top >> skip;
                    }
                    top.endMapEntry();
                }
                top.endMap();
            }
        }

        if (!avail) {
            QString ctlShow = runBtctl({QStringLiteral("show")}, 1800);
            if (!ctlShow.isEmpty() && !ctlShow.contains(QStringLiteral("No default controller available"))) {
                avail = true;
                for (const QString& line : ctlShow.split(QLatin1Char('\n'))) {
                    const QString t = line.trimmed();
                    if (t.startsWith(QStringLiteral("Name:"))) adapterName = t.mid(5).trimmed();
                    else if (t.startsWith(QStringLiteral("Powered:"))) powered = t.mid(8).trimmed().compare(QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
                    else if (t.startsWith(QStringLiteral("Discoverable:"))) discoverable = t.mid(13).trimmed().compare(QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
                    else if (t.startsWith(QStringLiteral("Discovering:"))) discovering = t.mid(12).trimmed().compare(QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
                }
            }
        }

        for (auto& pd : rawDevs) {
            if (!adapterPath.isEmpty() && !pd.objPath.startsWith(adapterPath + QLatin1Char('/'))) {
                continue;
            }
            for (const auto& [bpath, pct] : batteryMap) {
                if (bpath == pd.objPath) {
                    pd.batteryPct = pct;
                    break;
                }
            }
        }

        std::sort(rawDevs.begin(), rawDevs.end(), [](const ParsedDev& a, const ParsedDev& b) {
            if (a.connected != b.connected) return a.connected > b.connected;
            if (a.paired != b.paired) return a.paired > b.paired;
            return a.rssi > b.rssi;
        });

        for (const auto& pd : rawDevs) {
            QVariantMap d;
            d[QStringLiteral("address")] = pd.address;
            d[QStringLiteral("name")] = pd.name;
            d[QStringLiteral("paired")] = pd.paired;
            d[QStringLiteral("connected")] = pd.connected;
            d[QStringLiteral("trusted")] = pd.trusted;
            d[QStringLiteral("rssi")] = pd.rssi;
            d[QStringLiteral("battery")] = pd.batteryPct;
            d[QStringLiteral("iconName")] = iconForBluezClass(pd.icon, pd.name);
            devs.append(d);
        }

        busy->store(false);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, avail, powered, discoverable, discovering, adapterName, adapterPath, devs]() {
            if (!self) return;
            self->m_available = avail;
            self->m_enabled = powered;
            self->m_discoverable = discoverable;
            self->m_scanning = discovering;
            self->m_adapterName = adapterName;
            self->m_adapterPath = adapterPath;
            if (self->m_devices != devs) {
                self->m_devices = devs;
                emit self->devicesChanged();
            }
            emit self->bluetoothStateChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

void BluetoothController::setBluetoothEnabled(bool enabled) {
    m_enabled = enabled;
    m_errorMessage.clear();
    emit bluetoothStateChanged();
    QPointer<BluetoothController> self(this);
    const QString targetPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    std::thread([self, enabled, targetPath]() {
        bool ok = false;
        QDBusInterface prop(QStringLiteral("org.bluez"),
                            targetPath,
                            QStringLiteral("org.freedesktop.DBus.Properties"),
                            QDBusConnection::systemBus());
        if (prop.isValid()) {
            QDBusMessage reply = prop.call(QStringLiteral("Set"),
                                           QStringLiteral("org.bluez.Adapter1"),
                                           QStringLiteral("Powered"),
                                           QVariant::fromValue(QDBusVariant(enabled)));
            ok = (reply.type() != QDBusMessage::ErrorMessage);
            if (ok && enabled) {
                prop.call(QStringLiteral("Set"),
                          QStringLiteral("org.bluez.Adapter1"),
                          QStringLiteral("Pairable"),
                          QVariant::fromValue(QDBusVariant(true)));
            }
        }
        if (!ok) {
            runBtctl({QStringLiteral("power"), enabled ? QStringLiteral("on") : QStringLiteral("off")}, 2500);
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, enabled]() {
            if (!self) return;
            if (enabled) self->ensureAgentRegistered();
            emit self->toastRequested(enabled ? QStringLiteral("Bluetooth enabled") : QStringLiteral("Bluetooth disabled"), false);
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
}

void BluetoothController::setBluetoothDiscoverable(bool discoverable) {
    m_discoverable = discoverable;
    emit bluetoothStateChanged();
    QPointer<BluetoothController> self(this);
    const QString targetPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    std::thread([self, discoverable, targetPath]() {
        QDBusInterface prop(QStringLiteral("org.bluez"),
                            targetPath,
                            QStringLiteral("org.freedesktop.DBus.Properties"),
                            QDBusConnection::systemBus());
        if (prop.isValid()) {
            if (discoverable) {
                prop.call(QStringLiteral("Set"),
                          QStringLiteral("org.bluez.Adapter1"),
                          QStringLiteral("DiscoverableTimeout"),
                          QVariant::fromValue(QDBusVariant(static_cast<uint>(180))));
            }
            prop.call(QStringLiteral("Set"),
                      QStringLiteral("org.bluez.Adapter1"),
                      QStringLiteral("Discoverable"),
                      QVariant::fromValue(QDBusVariant(discoverable)));
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, discoverable]() {
            if (!self) return;
            emit self->toastRequested(
                discoverable ? QStringLiteral("Now discoverable to nearby Bluetooth devices")
                             : QStringLiteral("Device visibility hidden"),
                false);
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
}

void BluetoothController::startDiscovery() {
    if (m_scanning) return;
    ensureAgentRegistered();
    m_scanning = true;
    m_errorMessage.clear();
    emit bluetoothStateChanged();
    QPointer<BluetoothController> self(this);
    const QString targetPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    std::thread([self, targetPath]() {
        QDBusInterface adapter(QStringLiteral("org.bluez"),
                               targetPath,
                               QStringLiteral("org.bluez.Adapter1"),
                               QDBusConnection::systemBus());
        if (adapter.isValid()) {
            adapter.call(QStringLiteral("StartDiscovery"));
            for (int tick = 0; tick < 6; ++tick) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                if (self) {
                    QMetaObject::invokeMethod(self, &BluetoothController::refreshDevices, Qt::QueuedConnection);
                }
            }
            adapter.call(QDBus::NoBlock, QStringLiteral("StopDiscovery"));
        } else {
            runBtctl({QStringLiteral("--timeout"), QStringLiteral("6"), QStringLiteral("scan"), QStringLiteral("on")}, 7500);
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self]() {
            if (!self) return;
            self->m_scanning = false;
            emit self->bluetoothStateChanged();
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
}

void BluetoothController::stopDiscovery() {
    const QString targetPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    QDBusInterface adapter(QStringLiteral("org.bluez"),
                           targetPath,
                           QStringLiteral("org.bluez.Adapter1"),
                           QDBusConnection::systemBus());
    if (adapter.isValid()) {
        adapter.call(QDBus::NoBlock, QStringLiteral("StopDiscovery"));
    }
    m_scanning = false;
    emit bluetoothStateChanged();
}

void BluetoothController::connectAfterPaired(const QString& address, const QString& devPath) {
    QDBusConnection bus = QDBusConnection::systemBus();
    QDBusInterface devProps(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus);
    if (devProps.isValid()) {
        devProps.call(QDBus::NoBlock,
                      QStringLiteral("Set"),
                      QStringLiteral("org.bluez.Device1"),
                      QStringLiteral("Trusted"),
                      QVariant::fromValue(QDBusVariant(true)));
    }

    auto* devIface = new QDBusInterface(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.bluez.Device1"), bus, this);
    devIface->setTimeout(35000);
    QDBusPendingCall connCall = devIface->asyncCall(QStringLiteral("Connect"));
    auto* watcher = new QDBusPendingCallWatcher(connCall, this);
    QPointer<BluetoothController> self(this);

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher, devIface, address]() {
        watcher->deleteLater();
        devIface->deleteLater();
        if (!self) return;

        bool ok = !watcher->isError();
        QString errMsg;
        if (!ok) {
            errMsg = friendlyBluezError(watcher->error(), QStringLiteral("Connect"));
        }

        self->m_connectingAddress.clear();
        self->m_errorMessage = ok ? QString() : errMsg;
        emit self->bluetoothStateChanged();
        emit self->toastRequested(
            ok ? QStringLiteral("Connected to %1").arg(address) : self->m_errorMessage,
            !ok);
        self->refreshDevices();
    });
}

void BluetoothController::pairAndConnect(const QString& address) {
    if (address.isEmpty() || !m_connectingAddress.isEmpty()) return;
    ensureAgentRegistered();
    m_connectingAddress = address;
    m_errorMessage.clear();
    emit bluetoothStateChanged();
    emit toastRequested(QStringLiteral("Pairing with %1...").arg(address), false);

    QDBusConnection bus = QDBusConnection::systemBus();
    const QString adapterPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    const QString devPath = deviceObjectPath(adapterPath, address);

    // Pause active discovery so paging succeeds cleanly without RF contention
    QDBusInterface adapter(QStringLiteral("org.bluez"), adapterPath, QStringLiteral("org.bluez.Adapter1"), bus);
    if (adapter.isValid()) {
        adapter.call(QDBus::NoBlock, QStringLiteral("StopDiscovery"));
        m_scanning = false;
    }

    // Ensure controller is Pairable before starting Pair()
    QDBusInterface adapterProps(QStringLiteral("org.bluez"), adapterPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus);
    if (adapterProps.isValid()) {
        adapterProps.call(QDBus::NoBlock,
                          QStringLiteral("Set"),
                          QStringLiteral("org.bluez.Adapter1"),
                          QStringLiteral("Pairable"),
                          QVariant::fromValue(QDBusVariant(true)));
    }

    QDBusInterface devProps(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus);
    if (!devProps.isValid()) {
        m_connectingAddress.clear();
        m_errorMessage = QStringLiteral("Device %1 is no longer in range. Scan again.").arg(address);
        emit bluetoothStateChanged();
        emit toastRequested(m_errorMessage, true);
        return;
    }

    bool alreadyPaired = false;
    QDBusReply<QDBusVariant> pairedR = devProps.call(QStringLiteral("Get"), QStringLiteral("org.bluez.Device1"), QStringLiteral("Paired"));
    if (pairedR.isValid()) {
        alreadyPaired = pairedR.value().variant().toBool();
    }

    if (alreadyPaired) {
        connectAfterPaired(address, devPath);
        return;
    }

    // Async Pair() on Qt main thread so org.bluez.Agent1 callbacks (RequestConfirmation/PIN)
    // run cleanly without deadlocking systemBus(), and NEVER fall through to Connect() on failure.
    auto* devIface = new QDBusInterface(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.bluez.Device1"), bus, this);
    devIface->setTimeout(45000);
    QDBusPendingCall pairCall = devIface->asyncCall(QStringLiteral("Pair"));
    auto* watcher = new QDBusPendingCallWatcher(pairCall, this);
    QPointer<BluetoothController> self(this);

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher, devIface, address, devPath]() {
        watcher->deleteLater();
        devIface->deleteLater();
        if (!self) return;

        self->finishPendingPrompt(false);

        bool pairOk = !watcher->isError();
        QString errMsg;
        if (!pairOk) {
            const QDBusError dberr = watcher->error();
            if (dberr.name() == QLatin1String("org.bluez.Error.AlreadyExists")) {
                pairOk = true;
            } else {
                errMsg = friendlyBluezError(dberr, QStringLiteral("Pairing"));
            }
        }

        // Double-check BlueZ Paired state before attempting Connect() so we NEVER send
        // duplicate unsolicited pairing requests on a failed/canceled bond.
        bool isNowPaired = false;
        if (pairOk) {
            QDBusInterface verifyProps(QStringLiteral("org.bluez"),
                                       devPath,
                                       QStringLiteral("org.freedesktop.DBus.Properties"),
                                       QDBusConnection::systemBus());
            if (verifyProps.isValid()) {
                QDBusReply<QDBusVariant> pChk = verifyProps.call(
                    QStringLiteral("Get"), QStringLiteral("org.bluez.Device1"), QStringLiteral("Paired"));
                if (pChk.isValid()) isNowPaired = pChk.value().variant().toBool();
            }
        }

        if (!pairOk || !isNowPaired) {
            self->m_connectingAddress.clear();
            self->m_errorMessage = errMsg.isEmpty()
                ? QStringLiteral("Pairing did not complete. Verify the code on both devices and retry.")
                : errMsg;
            emit self->bluetoothStateChanged();
            emit self->toastRequested(self->m_errorMessage, true);
            self->refreshDevices();
            return;
        }

        // Allow SDP profile registration to settle cleanly before initiating Connect()
        QTimer::singleShot(250, self, [self, address, devPath]() {
            if (!self) return;
            self->connectAfterPaired(address, devPath);
        });
    });
}

void BluetoothController::disconnectDevice(const QString& address) {
    if (address.isEmpty()) return;
    QPointer<BluetoothController> self(this);
    const QString devPath = deviceObjectPath(m_adapterPath, address);
    std::thread([self, address, devPath]() {
        QDBusInterface dev(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.bluez.Device1"), QDBusConnection::systemBus());
        if (dev.isValid()) {
            dev.call(QStringLiteral("Disconnect"));
        } else {
            runBtctl({QStringLiteral("disconnect"), address}, 4000);
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, address]() {
            if (!self) return;
            emit self->toastRequested(QStringLiteral("Disconnected %1").arg(address), false);
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
}

void BluetoothController::removeDevice(const QString& address) {
    if (address.isEmpty()) return;
    QPointer<BluetoothController> self(this);
    const QString adapterPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    const QString devPath = deviceObjectPath(adapterPath, address);
    std::thread([self, address, adapterPath, devPath]() {
        QDBusInterface adapter(QStringLiteral("org.bluez"), adapterPath, QStringLiteral("org.bluez.Adapter1"), QDBusConnection::systemBus());
        if (adapter.isValid()) {
            adapter.call(QStringLiteral("RemoveDevice"), QVariant::fromValue(QDBusObjectPath(devPath)));
        } else {
            runBtctl({QStringLiteral("remove"), address}, 4000);
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, address]() {
            if (!self) return;
            emit self->toastRequested(QStringLiteral("Removed %1").arg(address), false);
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace tinexus::settings_ui
