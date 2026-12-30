// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AsyncUiDispatch.hpp"
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtDBus/QDBusContext>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <atomic>
#include <memory>

namespace tinexus::settings_ui {

class BluetoothController;

class BluezAgentHost : public QObject, public QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluezAgentHost(BluetoothController* controller, QObject* parent = nullptr)
        : QObject(parent), m_controller(controller) {}

public slots:
    Q_SCRIPTABLE void Release();
    Q_SCRIPTABLE void Cancel();
    Q_SCRIPTABLE QString RequestPinCode(const QDBusObjectPath& device);
    Q_SCRIPTABLE void DisplayPinCode(const QDBusObjectPath& device, const QString& pincode);
    Q_SCRIPTABLE uint RequestPasskey(const QDBusObjectPath& device);
    Q_SCRIPTABLE void DisplayPasskey(const QDBusObjectPath& device, uint passkey, ushort entered);
    Q_SCRIPTABLE void RequestConfirmation(const QDBusObjectPath& device, uint passkey);
    Q_SCRIPTABLE void RequestAuthorization(const QDBusObjectPath& device);
    Q_SCRIPTABLE void AuthorizeService(const QDBusObjectPath& device, const QString& uuid);

private:
    BluetoothController* m_controller{nullptr};
};

class BluetoothController : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled WRITE setBluetoothEnabled NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool bluetoothDiscoverable READ bluetoothDiscoverable WRITE setBluetoothDiscoverable NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString adapterName READ adapterName NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString connectingAddress READ connectingAddress NOTIFY bluetoothStateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY bluetoothStateChanged)
    Q_PROPERTY(bool pairPromptOpen READ pairPromptOpen NOTIFY pairPromptChanged)
    Q_PROPERTY(QString pairPromptDeviceName READ pairPromptDeviceName NOTIFY pairPromptChanged)
    Q_PROPERTY(QString pairPromptMode READ pairPromptMode NOTIFY pairPromptChanged)
    Q_PROPERTY(QString pairPromptCode READ pairPromptCode NOTIFY pairPromptChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)

public:
    explicit BluetoothController(QObject* parent = nullptr);
    ~BluetoothController() override;

    bool bluetoothAvailable() const { return m_available; }
    bool bluetoothEnabled() const { return m_enabled; }
    bool bluetoothDiscoverable() const { return m_discoverable; }
    bool isScanning() const { return m_scanning; }
    QString adapterName() const { return m_adapterName; }
    QString connectingAddress() const { return m_connectingAddress; }
    QString errorMessage() const { return m_errorMessage; }
    bool pairPromptOpen() const { return m_pairPromptOpen; }
    QString pairPromptDeviceName() const { return m_pairPromptDeviceName; }
    QString pairPromptMode() const { return m_pairPromptMode; }
    QString pairPromptCode() const { return m_pairPromptCode; }
    QVariantList devices() const { return m_devices; }

    // Internal callbacks invoked from BluezAgentHost on the Qt main thread
    void handleAgentRelease();
    void handleAgentCancel();
    void handleAgentPrompt(const QDBusObjectPath& device,
                           const QString& mode,
                           const QString& code,
                           bool needsReply,
                           const QDBusMessage& msg);
    bool isAddressConnectingOrPaired(const QString& devPath) const;

public slots:
    void refreshDevices();
    void setBluetoothEnabled(bool enabled);
    void setBluetoothDiscoverable(bool discoverable);
    void startDiscovery();
    void stopDiscovery();
    void pairAndConnect(const QString& address);
    void disconnectDevice(const QString& address);
    void removeDevice(const QString& address);
    void respondToPairing(bool accept, const QString& pinOrPasskey = QString());

signals:
    void bluetoothStateChanged();
    void devicesChanged();
    void pairPromptChanged();
    void toastRequested(const QString& message, bool isError);

private:
    void ensureAgentRegistered();
    void connectAfterPaired(const QString& address, const QString& devPath);
    QString friendlyNameForDevicePath(const QString& devPath) const;
    void finishPendingPrompt(bool sendReject);

    bool m_available{false};
    bool m_enabled{false};
    bool m_discoverable{false};
    bool m_scanning{false};
    QString m_adapterName{"Bluetooth Adapter"};
    QString m_adapterPath;
    QString m_connectingAddress;
    QString m_errorMessage;
    QVariantList m_devices;
    std::unique_ptr<BluezAgentHost> m_agentHost;
    bool m_agentRegistered{false};

    bool m_pairPromptOpen{false};
    QString m_pairPromptDeviceName;
    QString m_pairPromptMode; // "confirm" | "display" | "pin" | "passkey" | "authorize"
    QString m_pairPromptCode;
    bool m_pairPromptHasPendingMsg{false};
    QDBusMessage m_pendingAgentMsg;

    std::shared_ptr<std::atomic<bool>> m_busy{std::make_shared<std::atomic<bool>>(false)};
    std::shared_ptr<AsyncUiDispatch> m_uiDispatch{std::make_shared<AsyncUiDispatch>(this)};
};

} // namespace tinexus::settings_ui
