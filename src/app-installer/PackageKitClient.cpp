// SPDX-License-Identifier: GPL-2.0-or-later
#include "PackageKitClient.hpp"

#include <QtCore/QDebug>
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

// PkTransactionFlagEnum values verified against libpackagekit-glib2.so.18.
constexpr quint64 kPkTxFlagNone = 0;
constexpr quint64 kPkTxFlagSimulate = (1ULL << 2); // 4 = read-only simulate, no polkit prompt
// PkFilterEnum: installed = 1 << 2 (4)
constexpr quint64 kPkFilterInstalled = (1ULL << 2);
// PkInfoEnum values verified against libpackagekit-glib2.so.18.
constexpr uint kPkInfoInstalled = 1u;
constexpr uint kPkInfoAvailable = 2u;
constexpr uint kPkInfoBlocked = 9u;
constexpr uint kPkInfoUpdating = 11u;
constexpr uint kPkInfoInstalling = 12u;
constexpr uint kPkInfoRemoving = 13u;
constexpr uint kPkInfoCleanup = 14u;
constexpr uint kPkInfoObsoleting = 15u;
constexpr uint kPkInfoReinstalling = 19u;
constexpr uint kPkInfoDowngrading = 20u;
constexpr uint kPkInfoUntrusted = 23u;
constexpr uint kPkInfoTrusted = 24u;
constexpr uint kPkInfoInstall = 27u;
constexpr uint kPkInfoRemove = 28u;
constexpr uint kPkInfoObsolete = 29u;
constexpr uint kPkInfoDowngrade = 30u;
// PkErrorEnum values from libpackagekit-glib2 (verified against installed library).
constexpr uint kPkErrorTransactionCancelled = 17u;
constexpr uint kPkErrorNotAuthorized = 48u;
constexpr uint kPkErrorCancelledPriority = 65u;
// PkExitEnum values from libpackagekit-glib2.
constexpr uint kPkExitSuccess = 1u;
constexpr uint kPkExitCancelled = 3u;
constexpr uint kPkExitCancelledPriority = 9u;

} // namespace

PackageKitClient::PackageKitClient(QObject* parent)
    : QObject(parent)
    , m_busOverride(QStringLiteral("")) {}

void PackageKitClient::setBusConnection(const QDBusConnection& bus) {
    m_busOverride = bus;
    m_hasBusOverride = true;
}

QDBusConnection PackageKitClient::busConnection() const {
    return m_hasBusOverride ? m_busOverride : QDBusConnection::systemBus();
}

QString PackageKitClient::formatErrorMessage(uint errorCode,
                                             uint exitCode,
                                             const QString& rawDetails,
                                             bool& outCancelled) {
    const QString lower = rawDetails.toLower();
    const bool looksCancelled =
        exitCode == kPkExitCancelled ||
        exitCode == kPkExitCancelledPriority ||
        errorCode == kPkErrorTransactionCancelled ||
        errorCode == kPkErrorCancelledPriority ||
        lower.contains(QLatin1String("cancelled")) ||
        lower.contains(QLatin1String("canceled")) ||
        lower.contains(QLatin1String("dismissed"));
    if (looksCancelled) {
        outCancelled = true;
        return QStringLiteral("Administrator approval was cancelled. No changes were made.");
    }

    outCancelled = false;
    const bool looksAuthFailed =
        errorCode == kPkErrorNotAuthorized ||
        lower.contains(QLatin1String("failed to obtain auth")) ||
        lower.contains(QLatin1String("not authorized")) ||
        lower.contains(QLatin1String("authentication failed")) ||
        lower.contains(QLatin1String("incorrect password")) ||
        lower.contains(QLatin1String("wrong password")) ||
        lower.contains(QLatin1String("bad password")) ||
        lower.contains(QLatin1String("auth_admin"));
    if (looksAuthFailed) {
        return QStringLiteral("Authentication failed — check your password and try again. No changes were made.");
    }

    const bool looksUnreachable =
        lower.contains(QLatin1String("temporary failure resolving")) ||
        lower.contains(QLatin1String("could not resolve")) ||
        lower.contains(QLatin1String("failed to fetch")) ||
        lower.contains(QLatin1String("could not connect")) ||
        lower.contains(QLatin1String("unable to connect")) ||
        lower.contains(QLatin1String("network is unreachable")) ||
        lower.contains(QLatin1String("no route to host")) ||
        lower.contains(QLatin1String("connection timed out")) ||
        lower.contains(QLatin1String("connection refused")) ||
        lower.contains(QLatin1String("no network")) ||
        lower.contains(QLatin1String("cannot download")) ||
        lower.contains(QLatin1String("download failed"));
    if (looksUnreachable) {
        return QStringLiteral("No connection to the server. Check your internet connection and try again.");
    }

    return rawDetails.isEmpty() ? QStringLiteral("PackageKit operation failed.") : rawDetails;
}

bool PackageKitClient::cancel() {
    if (m_activeTxPath.isEmpty() || !m_allowCancel) return false;
    QDBusInterface tx(QLatin1String(kPkService), m_activeTxPath,
                      QLatin1String(kPkTxIface), busConnection());
    if (!tx.isValid()) return false;
    tx.asyncCall(QStringLiteral("Cancel"));
    return true;
}

void PackageKitClient::setAllowCancel(bool allowed) {
    if (m_allowCancel != allowed) {
        m_allowCancel = allowed;
        if (m_onAllowCancel) m_onAllowCancel(allowed);
    }
}

void PackageKitClient::installDebFile(const QString& debPath, ProgressCb onProgress, DoneCb onDone, AllowCancelCb onAllowCancel) {
    beginTransaction(true, debPath, std::move(onProgress), std::move(onDone), std::move(onAllowCancel));
}

void PackageKitClient::simulateInstallDebFile(const QString& debPath, SimulateDoneCb onDone) {
    if (m_busy) {
        InstallPlanResult r;
        r.parse_error = true;
        r.refused = true;
        r.reason = "Another PackageKit operation is already running.";
        if (onDone) onDone(r);
        return;
    }

    const auto gate = check_host_packagekit_cve_gate();
    if (!gate.allowed) {
        InstallPlanResult r;
        r.parse_error = true;
        r.refused = true;
        r.reason = gate.reason;
        if (onDone) onDone(r);
        return;
    }

    auto bus = busConnection();
    if (!bus.isConnected()) {
        InstallPlanResult r;
        r.parse_error = true;
        r.refused = true;
        r.reason = "System D-Bus is unavailable for PackageKit simulation.";
        if (onDone) onDone(r);
        return;
    }

    QDBusInterface pk(QLatin1String(kPkService), QLatin1String(kPkPath),
                      QLatin1String(kPkIface), bus);
    if (!pk.isValid()) {
        InstallPlanResult r;
        r.parse_error = true;
        r.refused = true;
        r.reason = "PackageKit service is unavailable for simulation.";
        if (onDone) onDone(r);
        return;
    }

    QDBusReply<QDBusObjectPath> txReply = pk.call(QStringLiteral("CreateTransaction"));
    if (!txReply.isValid()) {
        InstallPlanResult r;
        r.parse_error = true;
        r.refused = true;
        r.reason = "Failed to create PackageKit simulation transaction: " + txReply.error().message().toStdString();
        if (onDone) onDone(r);
        return;
    }

    m_activeTxPath = txReply.value().path();
    m_lastErrorCode = 0;
    m_lastError.clear();
    m_simPlan = InstallPlanResult{};
    m_isInstallOp = true;
    m_simulatingInstall = true;
    m_resolvingForRemove = false;
    m_onSimulateDone = std::move(onDone);
    m_onProgress = {};
    m_onDone = {};
    m_onAllowCancel = {};
    m_allowCancel = true;
    m_busy = true;

    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("Package"), this,
                SLOT(onTxPackage(uint,QString,QString)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("ErrorCode"), this,
                SLOT(onTxErrorCode(uint,QString)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("Finished"), this,
                SLOT(onTxFinished(uint,uint)));

    QDBusInterface tx(QLatin1String(kPkService), m_activeTxPath,
                      QLatin1String(kPkTxIface), bus);
    // Do NOT set interactive=true during read-only SIMULATE.
    QDBusPendingCall call = tx.asyncCall(QStringLiteral("InstallFiles"), kPkTxFlagSimulate, QStringList{debPath});
    auto* watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (w->isError() && m_busy && m_simulatingInstall) {
            InstallPlanResult r;
            r.parse_error = true;
            r.refused = true;
            r.reason = "PackageKit simulation call failed: " + w->error().message().toStdString();
            const SimulateDoneCb cb = std::move(m_onSimulateDone);
            cleanupTx();
            if (cb) cb(r);
        }
    });
}

void PackageKitClient::removePackage(const QString& packageName, ProgressCb onProgress, DoneCb onDone, AllowCancelCb onAllowCancel) {
    beginTransaction(false, packageName, std::move(onProgress), std::move(onDone), std::move(onAllowCancel));
}

void PackageKitClient::cleanupTx() {
    if (!m_activeTxPath.isEmpty()) {
        auto bus = busConnection();
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("ItemProgress"), this,
                       SLOT(onTxItemProgress(QString,uint,uint)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("Package"), this,
                       SLOT(onTxPackage(uint,QString,QString)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("ErrorCode"), this,
                       SLOT(onTxErrorCode(uint,QString)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                       QStringLiteral("Finished"), this,
                       SLOT(onTxFinished(uint,uint)));
        bus.disconnect(QLatin1String(kPkService), m_activeTxPath,
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"), this,
                       SLOT(onTxPropertiesChanged(QString,QVariantMap,QStringList)));
        m_activeTxPath.clear();
    }
    m_resolvingForRemove = false;
    m_simulatingInstall = false;
    m_busy = false;
}

void PackageKitClient::onTxPropertiesChanged(const QString& iface,
                                             const QVariantMap& changed,
                                             const QStringList& /*invalidated*/) {
    if (iface != QLatin1String(kPkTxIface)) return;
    if (changed.contains(QStringLiteral("AllowCancel"))) {
        setAllowCancel(changed.value(QStringLiteral("AllowCancel")).toBool());
    }
}

void PackageKitClient::onTxPackage(uint info, const QString& packageId, const QString& /*summary*/) {
    if (m_simulatingInstall) {
        const QString pkgName = packageId.section(QLatin1Char(';'), 0, 0).trimmed();
        if (pkgName.isEmpty()) {
            m_simPlan.parse_error = true;
            m_simPlan.reason = "PackageKit simulation returned an invalid package identifier.";
            return;
        }
        const std::string p = pkgName.toStdString();
        auto addUnique = [](std::vector<std::string>& vec, const std::string& name) {
            const std::string base = name.substr(0, name.find(':'));
            for (const auto& e : vec) {
                if (e == base) return;
            }
            vec.push_back(base);
        };
        switch (info) {
            case kPkInfoUpdating:
                addUnique(m_simPlan.to_upgrade, p);
                break;
            case kPkInfoInstalling:
            case kPkInfoInstall:
            case kPkInfoReinstalling:
                addUnique(m_simPlan.to_install, p);
                break;
            case kPkInfoRemoving:
            case kPkInfoRemove:
            case kPkInfoObsoleting:
            case kPkInfoObsolete:
                addUnique(m_simPlan.to_remove, p);
                break;
            case kPkInfoDowngrading:
            case kPkInfoDowngrade:
                addUnique(m_simPlan.to_downgrade, p);
                break;
            case kPkInfoBlocked:
                m_simPlan.refused = true;
                m_simPlan.reason = "PackageKit reported package '" + p + "' as blocked.";
                break;
            case kPkInfoInstalled:
            case kPkInfoAvailable:
            case kPkInfoCleanup:
            case kPkInfoUntrusted:
            case kPkInfoTrusted:
                break;
            default:
                m_simPlan.parse_error = true;
                m_simPlan.reason = "PackageKit simulation returned unrecognized action code " + std::to_string(info) + ".";
                break;
        }
        return;
    }
    if (m_resolvingForRemove && m_resolvedPackageId.isEmpty() && !packageId.isEmpty()) {
        m_resolvedPackageId = packageId;
    }
}

void PackageKitClient::onTxItemProgress(const QString& /*itemId*/, uint /*status*/, uint percentage) {
    if (!m_onProgress) return;
    const int pct = (percentage <= 100u) ? static_cast<int>(percentage) : -1;
    const QString label = m_resolvingForRemove
        ? QStringLiteral("Finding package...")
        : (m_isInstallOp ? QStringLiteral("Installing package...") : QStringLiteral("Removing package..."));
    m_onProgress(pct, label);
}

void PackageKitClient::onTxErrorCode(uint code, const QString& details) {
    m_lastErrorCode = code;
    m_lastError = details;
}

void PackageKitClient::onTxFinished(uint exitCode, uint /*runtimeMs*/) {
    if (m_simulatingInstall) {
        InstallPlanResult plan = std::move(m_simPlan);
        const SimulateDoneCb cb = std::move(m_onSimulateDone);
        const QString err = m_lastError;
        m_lastErrorCode = 0;
        m_lastError.clear();
        m_onSimulateDone = {};
        cleanupTx();

        if (exitCode != kPkExitSuccess) {
            bool simCancelled = false;
            const QString friendly = formatErrorMessage(m_lastErrorCode, exitCode, err, simCancelled);
            plan.parse_error = true;
            plan.refused = true;
            plan.reason = friendly.contains(QLatin1String("No connection to the server"), Qt::CaseInsensitive)
                ? friendly.toStdString()
                : (err.isEmpty() ? "PackageKit install simulation failed." : ("PackageKit simulation failed: " + err.toStdString()));
        } else if (plan.parse_error) {
            plan.refused = true;
        } else if (plan.to_install.empty() && plan.to_upgrade.empty() &&
                   plan.to_remove.empty() && plan.to_downgrade.empty()) {
            plan.parse_error = true;
            plan.refused = true;
            plan.reason = "PackageKit simulation returned an empty install plan.";
        } else if (plan.refused) {
            plan.ok = false;
        } else if (!plan.to_remove.empty() || !plan.to_downgrade.empty()) {
            plan.refused = true;
            plan.ok = false;
        } else {
            plan.ok = true;
        }
        if (cb) cb(plan);
        return;
    }
    if (m_resolvingForRemove) {
        const QString resolved = m_resolvedPackageId;
        m_resolvedPackageId.clear();
        const uint errCode = m_lastErrorCode;
        const QString err = m_lastError;
        m_lastErrorCode = 0;
        m_lastError.clear();
        const ProgressCb prog = m_onProgress;
        const DoneCb done = m_onDone;
        const AllowCancelCb allowCb = m_onAllowCancel;
        cleanupTx();

        if (exitCode != kPkExitSuccess) {
            bool cancelled = false;
            const QString msg = formatErrorMessage(errCode, exitCode, err, cancelled);
            m_onProgress = {};
            m_onDone = {};
            m_onAllowCancel = {};
            if (done) done(false, cancelled, msg);
            return;
        }
        if (resolved.isEmpty()) {
            m_onProgress = {};
            m_onDone = {};
            m_onAllowCancel = {};
            if (done) done(false, false, err.isEmpty() ? QStringLiteral("Installed package could not be resolved via PackageKit.") : err);
            return;
        }
        m_onProgress = prog;
        m_onDone = done;
        m_onAllowCancel = allowCb;
        startRemoveResolved(resolved);
        return;
    }

    const DoneCb done = std::move(m_onDone);
    const uint errCode = m_lastErrorCode;
    const QString err = m_lastError;
    m_lastErrorCode = 0;
    m_lastError.clear();
    m_onProgress = {};
    m_onAllowCancel = {};
    cleanupTx();

    const bool ok = (exitCode == kPkExitSuccess);
    bool cancelled = false;
    const QString msg = ok ? QString() : formatErrorMessage(errCode, exitCode, err, cancelled);
    if (done) {
        done(ok, cancelled, msg);
    }
}

void PackageKitClient::startRemoveResolved(const QString& packageId) {
    beginTransaction(false, packageId, std::move(m_onProgress), std::move(m_onDone), std::move(m_onAllowCancel));
}

void PackageKitClient::beginTransaction(bool isInstall,
                                        const QString& target,
                                        ProgressCb onProgress,
                                        DoneCb onDone,
                                        AllowCancelCb onAllowCancel) {
    if (m_busy) {
        if (onDone) onDone(false, false, QStringLiteral("Another package operation is already running."));
        return;
    }

    const auto gate = check_host_packagekit_cve_gate();
    if (!gate.allowed) {
        if (onDone) onDone(false, false, QString::fromStdString(gate.reason));
        return;
    }

    auto bus = busConnection();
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
    m_lastErrorCode = 0;
    m_lastError.clear();
    m_resolvedPackageId.clear();
    m_isInstallOp = isInstall;
    m_resolvingForRemove = (!isInstall && !target.contains(QLatin1Char(';')));
    m_onProgress = std::move(onProgress);
    m_onDone = std::move(onDone);
    m_onAllowCancel = std::move(onAllowCancel);
    m_allowCancel = true;
    m_busy = true;

    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("ItemProgress"), this,
                SLOT(onTxItemProgress(QString,uint,uint)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("Package"), this,
                SLOT(onTxPackage(uint,QString,QString)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("ErrorCode"), this,
                SLOT(onTxErrorCode(uint,QString)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath, QLatin1String(kPkTxIface),
                QStringLiteral("Finished"), this,
                SLOT(onTxFinished(uint,uint)));
    bus.connect(QLatin1String(kPkService), m_activeTxPath,
                QStringLiteral("org.freedesktop.DBus.Properties"),
                QStringLiteral("PropertiesChanged"), this,
                SLOT(onTxPropertiesChanged(QString,QVariantMap,QStringList)));

    QDBusInterface tx(QLatin1String(kPkService), m_activeTxPath,
                      QLatin1String(kPkTxIface), bus);
    // Sync initial AllowCancel property from PackageKit transaction.
    const QVariant allowVar = tx.property("AllowCancel");
    if (allowVar.isValid()) {
        setAllowCancel(allowVar.toBool());
    } else if (m_onAllowCancel) {
        m_onAllowCancel(m_allowCancel);
    }

    // Enable interactive polkit prompts for InstallFiles / RemovePackages.
    if (isInstall || !m_resolvingForRemove) {
        QDBusReply<void> hintsReply = tx.call(
            QStringLiteral("SetHints"), QStringList{QStringLiteral("interactive=true")});
        if (!hintsReply.isValid()) {
            qWarning() << "[PackageKitClient] SetHints(interactive=true) failed:"
                       << hintsReply.error().message();
        }
    }

    auto handlePendingError = [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (w->isError() && m_busy) {
            const DoneCb done = std::move(m_onDone);
            bool cancelled = false;
            const QString msg = formatErrorMessage(0u, 0u, w->error().message(), cancelled);
            m_onProgress = {};
            cleanupTx();
            if (done) done(false, cancelled, msg);
        }
    };

    if (isInstall) {
        if (m_onProgress) m_onProgress(-1, QStringLiteral("Waiting for administrator approval..."));
        QDBusPendingCall call = tx.asyncCall(QStringLiteral("InstallFiles"), kPkTxFlagNone, QStringList{target});
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, handlePendingError);
    } else if (m_resolvingForRemove) {
        if (m_onProgress) m_onProgress(-1, QStringLiteral("Finding package..."));
        QDBusPendingCall call = tx.asyncCall(QStringLiteral("Resolve"), kPkFilterInstalled, QStringList{target});
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, handlePendingError);
    } else {
        if (m_onProgress) m_onProgress(-1, QStringLiteral("Removing package..."));
        QDBusPendingCall call = tx.asyncCall(QStringLiteral("RemovePackages"), kPkTxFlagNone, QStringList{target}, false, false);
        auto* watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, handlePendingError);
    }
}

} // namespace tinexus::app_installer
