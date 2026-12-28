// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtDBus/QDBusConnection>
#include <QtGui/QDesktopServices>
#include <thread>

namespace tinexus::app_installer {

InstallerBridge::InstallerBridge(QObject* parent)
    : QObject(parent)
{
    UserAppStore::sweep_orphan_staging_dirs();
    reloadAppearance();
    refreshInstalledApps();

    if (auto bus = QDBusConnection::sessionBus(); bus.isConnected()) {
        bus.connect(QString(), QStringLiteral("/io/tinexus/shell/Settings"),
                    QStringLiteral("io.tinexus.shell.Settings"),
                    QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        bus.connect(QString(), QStringLiteral("/io/tinexus/shell/Settings"),
                    QStringLiteral("io.tinexus.shell.Settings"),
                    QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
    }
}

InstallerBridge::~InstallerBridge() {
    if (m_cancelFlag) {
        m_cancelFlag->store(true, std::memory_order_relaxed);
    }
    if (m_inspectCancelFlag) {
        m_inspectCancelFlag->store(true, std::memory_order_relaxed);
    }
}

QString InstallerBridge::formatBytes(uint64_t bytes) {
    if (bytes == 0) return QStringLiteral("Unknown");
    const double kb = static_cast<double>(bytes) / 1024.0;
    if (kb < 1024.0) return QString::number(kb, 'f', 1) + QStringLiteral(" KB");
    const double mb = kb / 1024.0;
    if (mb < 1024.0) return QString::number(mb, 'f', 1) + QStringLiteral(" MB");
    return QString::number(mb / 1024.0, 'f', 2) + QStringLiteral(" GB");
}

void InstallerBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    if (m_darkMode != st.dark_mode || m_accentColor != nextAccent || m_accentBtnText != nextBtnText) {
        m_darkMode = st.dark_mode;
        m_accentColor = nextAccent;
        m_accentBtnText = nextBtnText;
        emit appearanceChanged();
    }
}

void InstallerBridge::setState(const QString& next) {
    if (m_state != next) {
        m_state = next;
        emit stateChanged();
    }
}

void InstallerBridge::setAppName(const QString& name) {
    QString cleaned = name;
    cleaned.replace(QLatin1Char('\n'), QLatin1Char(' '));
    cleaned.replace(QLatin1Char('\r'), QLatin1Char(' '));
    if (m_appName != cleaned) {
        m_appName = cleaned;
        emit packageChanged();
    }
}

void InstallerBridge::setSelectedIconIndex(int idx) {
    if (idx < 0 || idx >= m_candidateIconPreviews.size()) return;
    m_selectedIconIndex = idx;
    m_customIconPath.clear();
    m_iconSource = m_candidateIconPreviews.at(idx);
    emit packageChanged();
}

void InstallerBridge::setCustomIconPath(const QString& path) {
    QString local = path;
    if (local.startsWith(QLatin1String("file://"))) {
        local = QUrl(local).toLocalFile();
    }
    QFileInfo fi(local);
    if (!fi.exists() || !fi.isFile()) return;
    m_customIconPath = fi.absoluteFilePath();
    m_selectedIconIndex = -1;
    m_iconSource = QUrl::fromLocalFile(m_customIconPath).toString();
    emit packageChanged();
}

void InstallerBridge::setSelectedExec(const QString& execRel) {
    if (m_selectedExec != execRel) {
        m_selectedExec = execRel;
        m_canInstall = !execRel.isEmpty() || m_currentInfo.kind == PackageKind::AppImage;
        emit packageChanged();
    }
}

void InstallerBridge::populateFromPackageInfo(const PackageInfo& info) {
    m_currentInfo = info;
    m_appName = QString::fromStdString(info.display_name);
    m_appVersion = QString::fromStdString(info.version);
    m_appDescription = QString::fromStdString(info.description);
    m_sourceLabel = QString::fromStdString(info.source_label);
    m_sourcePath = QString::fromStdString(info.source_path.string());
    m_sizeLabel = formatBytes(info.extracted_size_bytes > 0 ? info.extracted_size_bytes : info.archive_size_bytes);
    m_warningText = QString::fromStdString(info.warning);
    m_errorText = QString::fromStdString(info.error);
    m_selectedExec = QString::fromStdString(info.selected_rel_exec);
    m_candidateExecs.clear();
    for (const auto& c : info.candidate_execs) {
        m_candidateExecs.append(QString::fromStdString(c));
    }

    m_metadataConfident = (info.kind == PackageKind::DebPackage) ? true : info.metadata_confident;
    m_metadataSource = QString::fromStdString(info.metadata_source);
    m_customIconPath.clear();
    m_candidateIconPreviews.clear();
    for (const auto& pv : info.candidate_icon_previews) {
        m_candidateIconPreviews.append(QUrl::fromLocalFile(QString::fromStdString(pv)).toString());
    }
    if (!m_candidateIconPreviews.isEmpty()) {
        m_selectedIconIndex = 0;
        m_iconSource = m_candidateIconPreviews.first();
    } else if (!info.extracted_icon_preview_path.empty()) {
        m_selectedIconIndex = -1;
        m_iconSource = QUrl::fromLocalFile(QString::fromStdString(info.extracted_icon_preview_path.string())).toString();
    } else {
        m_selectedIconIndex = -1;
        m_iconSource.clear();
    }

    m_canExtractOnly = (info.kind == PackageKind::TarArchive);
    switch (info.kind) {
        case PackageKind::TarArchive:
            m_packageKind = QStringLiteral("tar");
            m_destinationLabel = QStringLiteral("Personal Applications (no root required)");
            m_canInstall = info.ok && !info.needs_exec_picker;
            break;
        case PackageKind::AppImage:
            m_packageKind = QStringLiteral("appimage");
            m_destinationLabel = QStringLiteral("Personal Applications (no root required)");
            m_canInstall = info.ok;
            break;
        case PackageKind::DebPackage:
            m_packageKind = QStringLiteral("deb");
            m_destinationLabel = QStringLiteral("System via PackageKit (admin approval required)");
            m_canInstall = info.ok && info.deb_allowed;
            break;
        default:
            m_packageKind = QStringLiteral("other");
            m_destinationLabel.clear();
            m_canInstall = false;
            break;
    }

    m_canOpenInstalled = false;
    m_extractedResultPath.clear();
    emit packageChanged();

    if (!info.ok || info.kind == PackageKind::NotAnApp) {
        setState(QStringLiteral("not_app"));
    } else if (info.needs_exec_picker && info.kind == PackageKind::TarArchive) {
        setState(QStringLiteral("not_app"));
    } else {
        setState(QStringLiteral("confirm"));
    }
}

void InstallerBridge::loadPackage(const QString& filePath) {
    if (m_inspectCancelFlag) {
        m_inspectCancelFlag->store(true, std::memory_order_relaxed);
    }
    QString cleanPath = filePath;
    if (cleanPath.startsWith(QLatin1String("file://"))) {
        cleanPath = QUrl(cleanPath).toLocalFile();
    }

    m_previewDir = std::make_unique<QTemporaryDir>();
    const std::filesystem::path previewRoot =
        (m_previewDir && m_previewDir->isValid()) ? std::filesystem::path(m_previewDir->path().toStdString()) : std::filesystem::path{};

    const QString fileName = QFileInfo(cleanPath).fileName();
    m_iconSource.clear();
    m_candidateIconPreviews.clear();
    m_packageKind = cleanPath.endsWith(QLatin1String(".deb"), Qt::CaseInsensitive) ? QStringLiteral("deb") : QStringLiteral("tar");
    m_progressTitle = QStringLiteral("Reading ") + (fileName.isEmpty() ? QStringLiteral("package") : fileName) + QStringLiteral("...");
    m_progressValue = 0.0;
    m_progressIndeterminate = true;
    m_canCancelOperation = true;
    m_isInspecting = true;
    m_isPackageKitOp = false;
    m_statusText = QStringLiteral("Inspecting package metadata...");
    m_errorText.clear();
    emit packageChanged();
    emit progressChanged();
    setState(QStringLiteral("progress"));

    const uint64_t gen = ++m_loadGeneration;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_inspectCancelFlag = cancel;
    const std::string pathStd = cleanPath.toStdString();

    std::thread([this, gen, pathStd, previewRoot, cancel]() {
        PackageInfo info = AppPackageInspector::inspect(pathStd, previewRoot, cancel.get());
        QMetaObject::invokeMethod(this, [this, gen, info = std::move(info)]() mutable {
            if (gen != m_loadGeneration) return;
            m_inspectCancelFlag.reset();
            m_isInspecting = false;
            if (info.cancelled) {
                refreshInstalledApps();
                setState(QStringLiteral("apps"));
                return;
            }
            populateFromPackageInfo(info);
        }, Qt::QueuedConnection);
    }).detach();
}

void InstallerBridge::backToConfirm() {
    m_errorText.clear();
    m_failedTitle = QStringLiteral("Installation Failed");
    setState(QStringLiteral("confirm"));
}

void InstallerBridge::showApplicationsPage() {
    refreshInstalledApps();
    setState(QStringLiteral("apps"));
}

void InstallerBridge::startInstall() {
    if (!m_canInstall) return;

    m_progressTitle = QStringLiteral("Installing ") + m_appName + QStringLiteral("...");
    m_progressValue = 0.0;
    m_progressIndeterminate = (m_currentInfo.kind == PackageKind::DebPackage);
    m_canCancelOperation = true;
    m_isPackageKitOp = (m_currentInfo.kind == PackageKind::DebPackage);
    m_statusText = QStringLiteral("Preparing installation...");
    m_failedTitle = QStringLiteral("Installation Failed");
    m_errorText.clear();
    emit progressChanged();
    setState(QStringLiteral("progress"));

    if (m_currentInfo.kind == PackageKind::DebPackage) {
        const PackageInfo infoCopy = m_currentInfo;
        m_pkClient.installDebFile(
            QString::fromStdString(infoCopy.source_path.string()),
            [this](int pct, const QString& status) {
                m_progressIndeterminate = (pct < 0);
                m_progressValue = (pct >= 0) ? (static_cast<double>(pct) / 100.0) : 0.0;
                m_statusText = status;
                emit progressChanged();
            },
            [this, infoCopy](bool ok, bool cancelled, const QString& err) {
                m_isPackageKitOp = false;
                m_canCancelOperation = true;
                emit progressChanged();
                if (ok) {
                    std::string recErr;
                    UserAppStore::record_deb_install(infoCopy, recErr);
                    m_canOpenInstalled = false;
                    refreshInstalledApps();
                    setState(QStringLiteral("installed"));
                } else if (cancelled) {
                    m_failedTitle = QStringLiteral("Installation Cancelled");
                    m_errorText = err.isEmpty()
                        ? QStringLiteral("Administrator approval was cancelled. No changes were made.")
                        : err;
                    setState(QStringLiteral("failed"));
                } else {
                    m_failedTitle = err.contains(QLatin1String("password"), Qt::CaseInsensitive) ||
                                    err.contains(QLatin1String("authentication"), Qt::CaseInsensitive)
                        ? QStringLiteral("Authentication Failed")
                        : QStringLiteral("Installation Failed");
                    m_errorText = err;
                    setState(QStringLiteral("failed"));
                }
            },
            [this](bool allowed) {
                if (m_canCancelOperation != allowed) {
                    m_canCancelOperation = allowed;
                    emit progressChanged();
                }
            });
        return;
    }

    m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
    auto cancel = m_cancelFlag;
    PackageInfo infoCopy = m_currentInfo;
    const QString editedName = m_appName.trimmed();
    if (!editedName.isEmpty()) {
        infoCopy.display_name = editedName.toStdString();
        infoCopy.suggested_app_id = AppPackageInspector::sanitize_app_id(infoCopy.display_name);
    }
    if (!m_customIconPath.isEmpty()) {
        infoCopy.icon_rel_path.clear();
        infoCopy.extracted_icon_preview_path = m_customIconPath.toStdString();
    } else if (m_selectedIconIndex >= 0 &&
               static_cast<size_t>(m_selectedIconIndex) < infoCopy.candidate_icons.size()) {
        infoCopy.icon_rel_path = infoCopy.candidate_icons[static_cast<size_t>(m_selectedIconIndex)];
    }
    const std::string chosen = m_selectedExec.toStdString();

    std::thread([this, infoCopy, chosen, cancel]() {
        auto res = UserAppStore::install_user_package(
            infoCopy, chosen, cancel.get(),
            [this](uint64_t done, uint64_t total, const std::string& cur) {
                const double frac = (total > 0) ? std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0) : 0.0;
                const QString curQ = QString::fromStdString(cur);
                QMetaObject::invokeMethod(this, [this, frac, curQ]() {
                    m_progressIndeterminate = false;
                    m_progressValue = frac;
                    m_statusText = curQ;
                    emit progressChanged();
                }, Qt::QueuedConnection);
            });
        QMetaObject::invokeMethod(this, [this, res = std::move(res)]() mutable {
            m_cancelFlag.reset();
            if (res.ok) {
                m_lastInstalled = res.record;
                m_canOpenInstalled = !m_lastInstalled.exec_path.empty();
                refreshInstalledApps();
                setState(QStringLiteral("installed"));
            } else if (res.cancelled) {
                setState(QStringLiteral("confirm"));
            } else if (res.needs_exec_picker) {
                m_errorText = QString::fromStdString(res.error);
                setState(QStringLiteral("not_app"));
            } else {
                m_errorText = QString::fromStdString(res.error);
                setState(QStringLiteral("failed"));
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void InstallerBridge::startExtractOnly(const QString& destParent) {
    if (m_currentInfo.kind != PackageKind::TarArchive) return;
    QString target = destParent;
    if (target.isEmpty()) {
        target = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        if (target.isEmpty()) target = QDir::homePath();
    }

    m_progressTitle = QStringLiteral("Extracting ") + m_appName + QStringLiteral("...");
    m_progressValue = 0.0;
    m_progressIndeterminate = false;
    m_canCancelOperation = true;
    m_isPackageKitOp = false;
    m_statusText = QStringLiteral("Extracting files...");
    m_errorText.clear();
    emit progressChanged();
    setState(QStringLiteral("progress"));

    m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
    auto cancel = m_cancelFlag;
    const std::filesystem::path src = m_currentInfo.source_path;
    const std::filesystem::path dst = target.toStdString();

    std::thread([this, src, dst, cancel]() {
        auto res = UserAppStore::extract_only(
            src, dst, cancel.get(),
            [this](uint64_t done, uint64_t total, const std::string& cur) {
                const double frac = (total > 0) ? std::clamp(static_cast<double>(done) / static_cast<double>(total), 0.0, 1.0) : 0.0;
                const QString curQ = QString::fromStdString(cur);
                QMetaObject::invokeMethod(this, [this, frac, curQ]() {
                    m_progressValue = frac;
                    m_statusText = curQ;
                    emit progressChanged();
                }, Qt::QueuedConnection);
            });
        QMetaObject::invokeMethod(this, [this, res = std::move(res)]() mutable {
            m_cancelFlag.reset();
            if (res.ok) {
                m_extractedResultPath = QString::fromStdString(res.extracted_dir.string());
                m_canOpenInstalled = false;
                setState(QStringLiteral("installed"));
            } else if (res.cancelled) {
                setState(QStringLiteral("not_app"));
            } else {
                m_errorText = QString::fromStdString(res.error);
                setState(QStringLiteral("failed"));
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void InstallerBridge::cancelOperation() {
    if (m_isInspecting) {
        if (m_inspectCancelFlag) {
            m_inspectCancelFlag->store(true, std::memory_order_relaxed);
        }
        ++m_loadGeneration;
        m_isInspecting = false;
        refreshInstalledApps();
        setState(QStringLiteral("apps"));
        return;
    }
    if (m_isPackageKitOp) {
        if (m_canCancelOperation) {
            m_pkClient.cancel();
        }
        return;
    }
    if (m_cancelFlag) {
        m_cancelFlag->store(true, std::memory_order_relaxed);
    }
}

void InstallerBridge::openInstalledApp() {
    if (m_lastInstalled.exec_path.empty()) return;
    QProcess::startDetached(QString::fromStdString(m_lastInstalled.exec_path), {});
}

void InstallerBridge::openAppById(const QString& appId) {
    InstalledAppRecord rec;
    if (!UserAppStore::find_by_id_or_desktop(appId.toStdString(), rec)) return;
    if (!rec.exec_path.empty()) {
        QProcess::startDetached(QString::fromStdString(rec.exec_path), {});
    }
}

void InstallerBridge::openExtractedFolder() {
    if (m_extractedResultPath.isEmpty()) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_extractedResultPath));
}

void InstallerBridge::requestUninstall(const QString& appId) {
    InstalledAppRecord rec;
    if (!UserAppStore::find_by_id_or_desktop(appId.toStdString(), rec)) {
        return;
    }
    m_confirmUninstallId = QString::fromStdString(rec.app_id);
    m_confirmUninstallName = QString::fromStdString(rec.name);
    emit confirmUninstallChanged();
}

void InstallerBridge::cancelUninstallConfirm() {
    m_confirmUninstallId.clear();
    m_confirmUninstallName.clear();
    emit confirmUninstallChanged();
}

void InstallerBridge::confirmUninstall() {
    if (m_confirmUninstallId.isEmpty()) return;
    const QString targetId = m_confirmUninstallId;
    InstalledAppRecord rec;
    if (!UserAppStore::find_by_id_or_desktop(targetId.toStdString(), rec)) {
        cancelUninstallConfirm();
        return;
    }
    cancelUninstallConfirm();

    if (rec.kind == "deb") {
        m_appName = QString::fromStdString(rec.name);
        m_packageKind = QStringLiteral("deb");
        m_iconSource = rec.icon_file.empty()
            ? QString()
            : QUrl::fromLocalFile(QString::fromStdString(rec.icon_file)).toString();
        m_progressTitle = QStringLiteral("Uninstalling ") + m_appName + QStringLiteral("...");
        m_progressIndeterminate = true;
        m_canCancelOperation = true;
        m_isPackageKitOp = true;
        m_statusText = QStringLiteral("Finding package...");
        emit packageChanged();
        emit progressChanged();
        setState(QStringLiteral("progress"));
        m_pkClient.removePackage(
            QString::fromStdString(rec.deb_package),
            [this](int pct, const QString& status) {
                m_progressIndeterminate = (pct < 0);
                m_progressValue = (pct >= 0) ? (static_cast<double>(pct) / 100.0) : 0.0;
                m_statusText = status;
                emit progressChanged();
            },
            [this, targetId](bool ok, bool cancelled, const QString& err) {
                m_isPackageKitOp = false;
                m_canCancelOperation = true;
                emit progressChanged();
                if (ok) {
                    UserAppStore::remove_manifest_only(targetId.toStdString());
                    refreshInstalledApps();
                    setState(QStringLiteral("apps"));
                } else {
                    m_failedTitle = cancelled
                        ? QStringLiteral("Uninstall Cancelled")
                        : (err.contains(QLatin1String("password"), Qt::CaseInsensitive) ||
                           err.contains(QLatin1String("authentication"), Qt::CaseInsensitive)
                               ? QStringLiteral("Authentication Failed")
                               : QStringLiteral("Uninstall Failed"));
                    m_errorText = err;
                    setState(QStringLiteral("failed"));
                }
            },
            [this](bool allowed) {
                if (m_canCancelOperation != allowed) {
                    m_canCancelOperation = allowed;
                    emit progressChanged();
                }
            });
        return;
    }

    const auto ur = UserAppStore::uninstall_user_app(targetId.toStdString());
    if (!ur.ok) {
        m_errorText = QString::fromStdString(ur.error);
        setState(QStringLiteral("failed"));
        return;
    }
    refreshInstalledApps();
    setState(QStringLiteral("apps"));
}

void InstallerBridge::refreshInstalledApps() {
    QVariantList list;
    for (const auto& rec : UserAppStore::list_installed()) {
        QVariantMap m;
        m[QStringLiteral("appId")] = QString::fromStdString(rec.app_id);
        m[QStringLiteral("name")] = QString::fromStdString(rec.name);
        m[QStringLiteral("kind")] = QString::fromStdString(rec.kind);
        m[QStringLiteral("version")] = QString::fromStdString(rec.version);
        m[QStringLiteral("sizeLabel")] = formatBytes(rec.size_bytes);
        m[QStringLiteral("canOpen")] = !rec.exec_path.empty();
        m[QStringLiteral("iconSource")] = rec.icon_file.empty()
            ? QString()
            : QUrl::fromLocalFile(QString::fromStdString(rec.icon_file)).toString();
        list.append(m);
    }
    m_installedApps = std::move(list);
    emit installedAppsChanged();
}

void InstallerBridge::applyPreviewState(const QString& targetState, bool dark) {
    m_darkMode = dark;
    emit appearanceChanged();
    m_appName = QStringLiteral("Sample Studio");
    m_appVersion = QStringLiteral("2.4.1");
    m_sourceLabel = QStringLiteral("Local compressed archive (.tar.gz)");
    m_sourcePath = QStringLiteral("Downloads/sample-studio-2.4.1.tar.gz");
    m_destinationLabel = QStringLiteral("Personal Applications (no root required)");
    m_sizeLabel = QStringLiteral("84.2 MB");
    m_warningText = QStringLiteral("This archive is from an unverified local file. Nothing inside it will be run during install.");
    m_packageKind = QStringLiteral("tar");
    m_canInstall = true;
    m_canExtractOnly = true;
    m_canOpenInstalled = (targetState == QLatin1String("installed"));
    m_candidateExecs = {QStringLiteral("bin/sample-studio"), QStringLiteral("bin/sample-cli")};
    m_selectedExec = m_candidateExecs.first();
    m_progressTitle = QStringLiteral("Installing ") + m_appName + QStringLiteral("...");
    m_progressValue = 0.62;
    m_progressIndeterminate = false;
    m_canCancelOperation = true;
    m_statusText = QStringLiteral("lib/sample-studio/assets/resources.pak");
    m_errorText = (targetState == QLatin1String("not_app"))
        ? QStringLiteral("No single app entry was found. Choose a program below, or extract the archive only.")
        : QStringLiteral("Not enough free disk space to install this app safely.");
    emit packageChanged();
    emit progressChanged();
    if (targetState == QLatin1String("apps")) {
        QVariantMap sample;
        sample[QStringLiteral("appId")] = QStringLiteral("sample-studio");
        sample[QStringLiteral("name")] = QStringLiteral("Sample Studio");
        sample[QStringLiteral("kind")] = QStringLiteral("appimage");
        sample[QStringLiteral("version")] = QStringLiteral("2.4.1");
        sample[QStringLiteral("sizeLabel")] = QStringLiteral("84.2 MB");
        sample[QStringLiteral("canOpen")] = true;
        sample[QStringLiteral("iconSource")] = QString();
        m_installedApps = {sample};
        emit installedAppsChanged();
    }
    setState(targetState);
}

} // namespace tinexus::app_installer
