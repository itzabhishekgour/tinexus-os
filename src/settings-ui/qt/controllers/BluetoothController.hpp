#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtDBus/QDBusAbstractAdaptor>
#include <QtDBus/QDBusObjectPath>
#include <atomic>
#include <memory>

namespace tinexus::settings_ui {

class BluezAgentAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluezAgentAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void Release() {}
    void Cancel() {}
    QString RequestPinCode(const QDBusObjectPath& device) { Q_UNUSED(device); return QStringLiteral("0000"); }
    void DisplayPinCode(const QDBusObjectPath& device, const QString& pincode) { Q_UNUSED(device); Q_UNUSED(pincode); }
    uint RequestPasskey(const QDBusObjectPath& device) { Q_UNUSED(device); return 0; }
    void DisplayPasskey(const QDBusObjectPath& device, uint passkey, ushort entered) {
        Q_UNUSED(device); Q_UNUSED(passkey); Q_UNUSED(entered);
    }
    void RequestConfirmation(const QDBusObjectPath& device, uint passkey) { Q_UNUSED(device); Q_UNUSED(passkey); }
    void RequestAuthorization(const QDBusObjectPath& device) { Q_UNUSED(device); }
    void AuthorizeService(const QDBusObjectPath& device, const QString& uuid) { Q_UNUSED(device); Q_UNUSED(uuid); }
};

class BluetoothController : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled WRITE setBluetoothEnabled NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString adapterName READ adapterName NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString connectingAddress READ connectingAddress NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)

public:
    explicit BluetoothController(QObject* parent = nullptr);
    ~BluetoothController() override;

    bool bluetoothAvailable() const { return m_available; }
    bool bluetoothEnabled() const { return m_enabled; }
    bool isScanning() const { return m_scanning; }
    QString adapterName() const { return m_adapterName; }
    QString connectingAddress() const { return m_connectingAddress; }
    QString errorMessage() const { return m_errorMessage; }
    QVariantList devices() const { return m_devices; }

public slots:
    void refreshDevices();
    void setBluetoothEnabled(bool enabled);
    void startDiscovery();
    void stopDiscovery();
    void pairAndConnect(const QString& address);
    void disconnectDevice(const QString& address);
    void removeDevice(const QString& address);

signals:
    void bluetoothStateChanged();
    void devicesChanged();
    void toastRequested(const QString& message, bool isError);

private:
    void ensureAgentRegistered();

    bool m_available{false};
    bool m_enabled{false};
    bool m_scanning{false};
    QString m_adapterName{"Bluetooth Adapter"};
    QString m_adapterPath;
    QString m_connectingAddress;
    QString m_errorMessage;
    QVariantList m_devices;
    std::unique_ptr<QObject> m_agentHost;
    bool m_agentRegistered{false};
    std::shared_ptr<std::atomic<bool>> m_busy{std::make_shared<std::atomic<bool>>(false)};
};

} // namespace tinexus::settings_ui
