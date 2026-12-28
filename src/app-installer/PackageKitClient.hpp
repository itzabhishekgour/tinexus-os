// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "DebVersionGate.hpp"
#include "UserAppStore.hpp"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusConnection>
#include <functional>

namespace tinexus::app_installer {

// Asynchronous D-Bus client for org.freedesktop.PackageKit (no root in our process;
// polkit prompts automatically on privileged operations). Always enforces the
// CVE-2026-41651 dpkg version gate (>= 1.3.4-3ubuntu1.1) before calling PackageKit.
class PackageKitClient : public QObject {
    Q_OBJECT
public:
    explicit PackageKitClient(QObject* parent = nullptr);

    // Override D-Bus connection (used by unit tests with a private mock bus).
    void setBusConnection(const QDBusConnection& bus);

    // Formats PackageKit exit/error codes into clear user-facing messages.
    static QString formatErrorMessage(uint errorCode,
                                      uint exitCode,
                                      const QString& rawDetails,
                                      bool& outCancelled);

    using ProgressCb = std::function<void(int percent, const QString& statusText)>;
    using DoneCb = std::function<void(bool ok, bool cancelled, const QString& error)>;
    using AllowCancelCb = std::function<void(bool allowed)>;
    using SimulateDoneCb = std::function<void(const InstallPlanResult& plan)>;

    void simulateInstallDebFile(const QString& debPath, SimulateDoneCb onDone);
    void installDebFile(const QString& debPath, ProgressCb onProgress, DoneCb onDone, AllowCancelCb onAllowCancel = {});
    void removePackage(const QString& packageName, ProgressCb onProgress, DoneCb onDone, AllowCancelCb onAllowCancel = {});
    bool cancel();
    bool allowCancel() const { return m_allowCancel; }

private slots:
    void onTxItemProgress(const QString& itemId, uint status, uint percentage);
    void onTxPackage(uint info, const QString& packageId, const QString& summary);
    void onTxErrorCode(uint code, const QString& details);
    void onTxFinished(uint exitCode, uint runtimeMs);
    void onTxPropertiesChanged(const QString& iface, const QVariantMap& changed, const QStringList& invalidated);

private:
    void beginTransaction(bool isInstall,
                          const QString& target,
                          ProgressCb onProgress,
                          DoneCb onDone,
                          AllowCancelCb onAllowCancel);
    void startRemoveResolved(const QString& packageId);
    void setAllowCancel(bool allowed);
    void cleanupTx();
    QDBusConnection busConnection() const;

    QDBusConnection m_busOverride;
    bool m_hasBusOverride{false};
    QString m_activeTxPath;
    uint m_lastErrorCode{0};
    QString m_lastError;
    QString m_resolvedPackageId;
    bool m_isInstallOp{true};
    bool m_simulatingInstall{false};
    bool m_resolvingForRemove{false};
    bool m_allowCancel{true};
    InstallPlanResult m_simPlan;
    SimulateDoneCb m_onSimulateDone;
    ProgressCb m_onProgress;
    DoneCb m_onDone;
    AllowCancelCb m_onAllowCancel;
    bool m_busy{false};
};

} // namespace tinexus::app_installer
