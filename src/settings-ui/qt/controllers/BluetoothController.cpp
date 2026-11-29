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
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>
#include <QDBusArgument>
#include <filesystem>
#include <thread>

namespace tinexus::settings_ui {

namespace {
constexpr const char* kAgentObjectPath = "/com/tinexus/bluetooth/agent";

QString iconForBluezClass(const QString& icon, const QString& name) {
    const QString lower = icon.toLower() + QLatin1Char(' ') + name.toLower();
    if (lower.contains(QStringLiteral("headset")) || lower.contains(QStringLiteral("headphone")) || lower.contains(QStringLiteral("audio"))) {
        return QStringLiteral("audio-headphones");
    }
    if (lower.contains(QStringLiteral("mouse"))) return QStringLiteral("input-mouse");
    if (lower.contains(QStringLiteral("keyboard"))) return QStringLiteral("input-keyboard");
    if (lower.contains(QStringLiteral("phone"))) return QStringLiteral("phone");
    return QStringLiteral("bluetooth");
}

QString runBtctl(const QStringList& args, int timeoutMs = 4000, int* exitCode = nullptr) {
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
} // namespace

BluetoothController::BluetoothController(QObject* parent)
    : QObject(parent)
{
    QTimer::singleShot(0, this, [this]() {
        ensureAgentRegistered();
        refreshDevices();
    });
}

BluetoothController::~BluetoothController() {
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
        m_agentHost = std::make_unique<QObject>();
        new BluezAgentAdaptor(m_agentHost.get());
    }
    bus.registerObject(QString::fromLatin1(kAgentObjectPath), m_agentHost.get());

    QDBusInterface mgr(QStringLiteral("org.bluez"),
                       QStringLiteral("/org/bluez"),
                       QStringLiteral("org.bluez.AgentManager1"),
                       bus);
    if (mgr.isValid()) {
        QDBusMessage regReply = mgr.call(QStringLiteral("RegisterAgent"),
                                         QVariant::fromValue(QDBusObjectPath(QString::fromLatin1(kAgentObjectPath))),
                                         QStringLiteral("NoInputNoOutput"));
        const bool okOrExists = (regReply.type() != QDBusMessage::ErrorMessage) ||
                                (regReply.errorName() == QLatin1String("org.bluez.Error.AlreadyExists"));
        if (okOrExists) {
            mgr.call(QStringLiteral("RequestDefaultAgent"),
                     QVariant::fromValue(QDBusObjectPath(QString::fromLatin1(kAgentObjectPath))));
            m_agentRegistered = true;
            tinexus::log::info("[Bluetooth] Registered NoInputNoOutput org.bluez.Agent1 at {}", kAgentObjectPath);
        } else {
            tinexus::log::warn("[Bluetooth] RegisterAgent failed: {}", regReply.errorMessage().toStdString());
        }
    }
}

void BluetoothController::refreshDevices() {
    if (m_busy->exchange(true)) return;
    QPointer<BluetoothController> self(this);
    auto busy = m_busy;
    std::thread([self, busy]() {
        bool avail = false;
        bool powered = false;
        bool discovering = false;
        QString adapterName = QStringLiteral("Bluetooth Adapter");
        QString adapterPath;
        QVariantList devs;

        const QString discoveredPath = discoverAdapterPath();
        QDBusInterface adapterProp(QStringLiteral("org.bluez"),
                                   discoveredPath,
                                   QStringLiteral("org.freedesktop.DBus.Properties"),
                                   QDBusConnection::systemBus());
        if (adapterProp.isValid()) {
            avail = true;
            adapterPath = discoveredPath;
            QDBusReply<QDBusVariant> pwr = adapterProp.call(QStringLiteral("Get"), QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Powered"));
            if (pwr.isValid()) powered = pwr.value().variant().toBool();
            QDBusReply<QDBusVariant> disc = adapterProp.call(QStringLiteral("Get"), QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Discovering"));
            if (disc.isValid()) discovering = disc.value().variant().toBool();
            QDBusReply<QDBusVariant> alias = adapterProp.call(QStringLiteral("Get"), QStringLiteral("org.bluez.Adapter1"), QStringLiteral("Alias"));
            if (alias.isValid() && !alias.value().variant().toString().isEmpty()) {
                adapterName = alias.value().variant().toString();
            }
        }

        if (!avail) {
            QString ctlShow = runBtctl({QStringLiteral("show")}, 2000);
            if (!ctlShow.isEmpty() && !ctlShow.contains(QStringLiteral("No default controller available"))) {
                avail = true;
                for (const QString& line : ctlShow.split(QLatin1Char('\n'))) {
                    const QString t = line.trimmed();
                    if (t.startsWith(QStringLiteral("Name:"))) adapterName = t.mid(5).trimmed();
                    else if (t.startsWith(QStringLiteral("Powered:"))) powered = t.mid(8).trimmed().compare(QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
                    else if (t.startsWith(QStringLiteral("Discovering:"))) discovering = t.mid(12).trimmed().compare(QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
                }
            }
        }

        if (avail) {
            QString devLines = runBtctl({QStringLiteral("devices")}, 2000);
            for (const QString& line : devLines.split(QLatin1Char('\n'))) {
                const QString t = line.trimmed();
                if (!t.startsWith(QStringLiteral("Device "))) continue;
                const QString rest = t.mid(7);
                const int sp = rest.indexOf(QLatin1Char(' '));
                if (sp <= 0) continue;
                const QString addr = rest.left(sp).trimmed();
                QString name = rest.mid(sp + 1).trimmed();
                if (name.isEmpty()) name = addr;

                bool paired = false;
                bool connected = false;
                bool trusted = false;
                QString iconHint;
                QString info = runBtctl({QStringLiteral("info"), addr}, 1500);
                for (const QString& il : info.split(QLatin1Char('\n'))) {
                    const QString it = il.trimmed();
                    if (it.startsWith(QStringLiteral("Paired:"))) paired = it.endsWith(QStringLiteral("yes"));
                    else if (it.startsWith(QStringLiteral("Connected:"))) connected = it.endsWith(QStringLiteral("yes"));
                    else if (it.startsWith(QStringLiteral("Trusted:"))) trusted = it.endsWith(QStringLiteral("yes"));
                    else if (it.startsWith(QStringLiteral("Icon:"))) iconHint = it.mid(5).trimmed();
                    else if (it.startsWith(QStringLiteral("Alias:"))) {
                        const QString al = it.mid(6).trimmed();
                        if (!al.isEmpty()) name = al;
                    }
                }

                QVariantMap d;
                d[QStringLiteral("address")] = addr;
                d[QStringLiteral("name")] = name;
                d[QStringLiteral("paired")] = paired;
                d[QStringLiteral("connected")] = connected;
                d[QStringLiteral("trusted")] = trusted;
                d[QStringLiteral("iconName")] = iconForBluezClass(iconHint, name);
                devs.append(d);
            }
        }

        busy->store(false);
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, avail, powered, discovering, adapterName, adapterPath, devs]() {
            if (!self) return;
            self->m_available = avail;
            self->m_enabled = powered;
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
            std::this_thread::sleep_for(std::chrono::seconds(6));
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

void BluetoothController::pairAndConnect(const QString& address) {
    if (address.isEmpty() || !m_connectingAddress.isEmpty()) return;
    ensureAgentRegistered();
    m_connectingAddress = address;
    m_errorMessage.clear();
    emit bluetoothStateChanged();
    emit toastRequested(QStringLiteral("Pairing & connecting %1...").arg(address), false);

    QPointer<BluetoothController> self(this);
    const QString adapterPath = m_adapterPath.isEmpty() ? discoverAdapterPath() : m_adapterPath;
    const QString devPath = deviceObjectPath(adapterPath, address);

    std::thread([self, address, adapterPath, devPath]() {
        bool ok = false;
        QString errMsg;
        QDBusConnection bus = QDBusConnection::systemBus();

        // Pause active discovery so paging succeeds cleanly
        QDBusInterface adapter(QStringLiteral("org.bluez"), adapterPath, QStringLiteral("org.bluez.Adapter1"), bus);
        if (adapter.isValid()) {
            adapter.call(QDBus::NoBlock, QStringLiteral("StopDiscovery"));
        }

        QDBusInterface devProps(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.freedesktop.DBus.Properties"), bus);
        QDBusInterface devIface(QStringLiteral("org.bluez"), devPath, QStringLiteral("org.bluez.Device1"), bus);

        if (devIface.isValid() && devProps.isValid()) {
            devIface.setTimeout(15000);
            bool alreadyPaired = false;
            QDBusReply<QDBusVariant> pairedR = devProps.call(QStringLiteral("Get"), QStringLiteral("org.bluez.Device1"), QStringLiteral("Paired"));
            if (pairedR.isValid()) {
                alreadyPaired = pairedR.value().variant().toBool();
            }

            bool pairOk = alreadyPaired;
            if (!alreadyPaired) {
                QDBusMessage pairReply = devIface.call(QStringLiteral("Pair"));
                if (pairReply.type() != QDBusMessage::ErrorMessage ||
                    pairReply.errorName() == QLatin1String("org.bluez.Error.AlreadyExists")) {
                    pairOk = true;
                } else {
                    errMsg = QStringLiteral("Pairing failed: ") + pairReply.errorMessage();
                }
            }

            if (pairOk) {
                devProps.call(QStringLiteral("Set"),
                              QStringLiteral("org.bluez.Device1"),
                              QStringLiteral("Trusted"),
                              QVariant::fromValue(QDBusVariant(true)));
                QDBusMessage connReply = devIface.call(QStringLiteral("Connect"));
                if (connReply.type() != QDBusMessage::ErrorMessage) {
                    ok = true;
                } else {
                    errMsg = QStringLiteral("Connect failed: ") + connReply.errorMessage();
                }
            }
        } else {
            // Fallback via bluetoothctl with agent on
            int prc = 1;
            QString pout = runBtctl({QStringLiteral("pair"), address}, 12000, &prc);
            (void)runBtctl({QStringLiteral("trust"), address}, 2500);
            int crc = 1;
            QString cout = runBtctl({QStringLiteral("connect"), address}, 12000, &crc);
            ok = (crc == 0 && cout.contains(QStringLiteral("Connection successful"), Qt::CaseInsensitive));
            if (!ok) {
                errMsg = cout.trimmed().isEmpty() ? pout.trimmed() : cout.trimmed();
            }
        }

        if (!self) return;
        QMetaObject::invokeMethod(self, [self, address, ok, errMsg]() {
            if (!self) return;
            self->m_connectingAddress.clear();
            self->m_errorMessage = ok ? QString() : (errMsg.isEmpty() ? QStringLiteral("Could not connect to %1").arg(address) : errMsg);
            emit self->bluetoothStateChanged();
            emit self->toastRequested(
                ok ? QStringLiteral("Connected to %1").arg(address) : self->m_errorMessage,
                !ok);
            self->refreshDevices();
        }, Qt::QueuedConnection);
    }).detach();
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
