// SPDX-License-Identifier: GPL-2.0-or-later
#include "PackageKitClient.hpp"

#include <QtCore/QStringList>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusReply>

namespace tinexus::app_installer {
namespace {

constexpr const char* kPkService = "org.freedesktop.PackageKit";
constexpr const char* kPkPath = "/org/freedesktop/PackageKit";
constexpr const char* kPkIface = "org.freedesktop.PackageKit";
constexpr const char* kPkTxIface = "org.freedesktop.PackageKit.Transaction";

// PkTransactionFlagEnum: 0 = none (local .deb requires polkit auth via InstallFiles).
constexpr quint64 kPkTxFlagNone = 0;

} // namespace

PackageKitClient::PackageKitClient(QObject* parent)
    : QObject(parent) {}

void PackageKitClient::cancel() {
    if (m_activeTxPath.isEmpty()) return;
    QDBusInterface tx(QLatin1String(kPkService), m_activeTxPath,
                      QLatin1String(kPkTxIface), QDBusConnection::systemBus());
    if (tx.isValid()) {
        tx.asyncCall(QStringLiteral("Cancel"));
    }
}

void PackageKitClient::installDebFile(const QString& debPath, ProgressCb onProgress, DoneCb onDone) {
    beginTransaction(true, debPath, std::move(onProgress), std::move(onDone));
}

void PackageKitClient::removePackage(const QString& packageName, ProgressCb onProgress, DoneCb onDone) {
    beginTransaction(false, packageName, std::move(onProgress), std::move(onDone));
}

void PackageKitClient::cleanupTx() {
    if (!m_activeTxPath.isEmpty()) {
        auto bus = QDBusConnection::systemBus();
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("ItemProgress"), this,
                       SLOT(onTxItemProgress(QString,uint,uint)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("ErrorCode"), this,
                       SLOT(onTxErrorCode(uint,QString)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("Finished"), this,
                       SLOT(onTxFinished(uint,uint)));
        m_activeTxPath.clear();
    }
    m_busy = false;
}

void PackageKitClient::onTxItemProgress(const QString& /*itemId*/, uint /*status*/, uint percentage) {
    if (!m_onProgress) return;
    const int pct = (percentage <= 100u) ? static_cast<int>(percentage) : -1;
    m_onProgress(pct, QStringLiteral("Installing package..."));
}

void PackageKitClient::onTxErrorCode(uint /*code*/, const QString& details) {
    m_lastError = details;
}

void PackageKitClient::onTxFinished(uint exitCode, uint /*runtimeMs*/) {
    const DoneCb done = std::move(m_onDone);
    const QString err = m_lastError;
    m_lastError.clear();
    m_onProgress = {};
    cleanupTx();

    // PkExitEnum: 1=success, 3=cancelled
    const bool ok = (exitCode == 1u);
    const bool cancelled = (exitCode == 3u);
    if (done) {
        done(ok, cancelled,
             ok ? QString() : (err.isEmpty() ? QStringLiteral("PackageKit operation failed.") : err));
    }
}

void PackageKitClient::beginTransaction(bool isInstall,
                                        const QString& target,
                                        ProgressCb onProgress,
                                        DoneCb onDone) {
    if (m_busy) {
        if (onDone) onDone(false, false, QStringLiteral("Another package operation is already running."));
        return;
    }

    const auto gate = check_host_packagekit_cve_gate();
    if (!gate.allowed) {
        if (onDone) onDone(false, false, QString::fromStdString(gate.reason));
        return;
    }

    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        if (onDone) onDone(false, false, QStringLiteral("System D-Bus is unavailable."));
        return;
    }

    QDBusInterface pk(QLatin1String(kPkService), QLatin1String(kPkPath),
                      QLatin1String(kPkIface), bus);
    if (!pk.isValid()) {
        if (onDone) onDone(false, false, QStringLiteral("PackageKit service is unavailable."));
        return;
    }

    QDBusReply<QDBusObjectPath> txReply = pk.call(QStringLiteral("CreateTransaction"));
    if (!txReply.isValid()) {
        if (onDone) {
            onDone(false, false,
                   QStringLiteral("Failed to create PackageKit transaction: ") + txReply.error().message());
        }
        return;
    }

    m_activeTxPath = txReply.value().path();
    m_lastError.clear();
    m_onProgress = std::move(onProgress);
    m_onDone = std::move(onDone);
    m_busy = true;

    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("ItemProgress"), this,
                SLOT(onTxItemProgress(QString,uint,uint)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("ErrorCode"), this,
                SLOT(onTxErrorCode(uint,QString)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("Finished"), this,
                SLOT(onTxFinished(uint,uint)));

    QDBusInterface tx(QLatin1String(kPkService), m_activeTxPath,
                      QLatin1String(kPkTxIface), bus);
    if (isInstall) {
        if (m_onProgress) m_onProgress(-1, QStringLiteral("Waiting for administrator approval..."));
        QDBusPendingCall call = tx.asyncCall(QStringLiteral("InstallFiles"), kPkTxFlagNone, QStringList{target});
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
            w->deleteLater();
            if (w->isError() && m_busy) {
                const DoneCb done = std::move(m_onDone);
                const QString msg = w->error().message();
                m_onProgress = {};
                cleanupTx();
                if (done) done(false, false, msg);
            }
        });
    } else {
        if (m_onProgress) m_onProgress(-1, QStringLiteral("Removing package..."));
        QDBusPendingCall call = tx.asyncCall(QStringLiteral("RemovePackages"), kPkTxFlagNone, QStringList{target}, false, false);
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
            w->deleteLater();
            if (w->isError() && m_busy) {
                const DoneCb done = std::move(m_onDone);
                const QString msg = w->error().message();
                m_onProgress = {};
                cleanupTx();
                if (done) done(false, false, msg);
            }
        });
    }
}

} // namespace tinexus::app_installer
