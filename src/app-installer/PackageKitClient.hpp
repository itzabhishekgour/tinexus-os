// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "DebVersionGate.hpp"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <functional>

namespace tinexus::app_installer {

// Asynchronous D-Bus client for org.freedesktop.PackageKit (no root in our process;
// polkit prompts automatically on privileged operations). Always enforces the
// CVE-2026-41651 dpkg version gate (>= 1.3.4-3ubuntu1.1) before calling PackageKit.
class PackageKitClient : public QObject {
    Q_OBJECT
public:
    explicit PackageKitClient(QObject* parent = nullptr);

    using ProgressCb = std::function<void(int percent, const QString& statusText)>;
    using DoneCb = std::function<void(bool ok, bool cancelled, const QString& error)>;

    void installDebFile(const QString& debPath, ProgressCb onProgress, DoneCb onDone);
    void removePackage(const QString& packageName, ProgressCb onProgress, DoneCb onDone);
    void cancel();

private slots:
    void onTxItemProgress(const QString& itemId, uint status, uint percentage);
    void onTxPackage(uint info, const QString& packageId, const QString& summary);
    void onTxErrorCode(uint code, const QString& details);
    void onTxFinished(uint exitCode, uint runtimeMs);

private:
    void beginTransaction(bool isInstall,
                          const QString& target,
                          ProgressCb onProgress,
                          DoneCb onDone);
    void startRemoveResolved(const QString& packageId);
    void cleanupTx();

    QString m_activeTxPath;
    QString m_lastError;
    QString m_resolvedPackageId;
    bool m_resolvingForRemove{false};
    ProgressCb m_onProgress;
    DoneCb m_onDone;
    bool m_busy{false};
};

} // namespace tinexus::app_installer
