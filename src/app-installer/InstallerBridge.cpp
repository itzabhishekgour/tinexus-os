// SPDX-License-Identifier: GPL-2.0-or-later
#include "InstallerBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtDBus/QDBusConnection>
#include <QtGui/QDesktopServices>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace tinexus::app_installer {
namespace {

bool copyDebPinnedWithSha256(const std::string& srcPath,
                             const std::string& dstPath,
                             QByteArray& outSha256,
                             QString& outErr) {
    outSha256.clear();
    const int inFd = ::open(srcPath.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (inFd < 0) {
        outErr = QStringLiteral("Failed to open package file safely: ") + QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat st {};
    if (::fstat(inFd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(inFd);
        outErr = QStringLiteral("Package path must be a regular file (symlinks are not allowed).");
        return false;
    }
    const int outFd = ::open(dstPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (outFd < 0) {
        const int saved = errno;
        ::close(inFd);
        outErr = QStringLiteral("Failed to create private staging copy: ") + QString::fromLocal8Bit(std::strerror(saved));
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buf[65536];
    while (true) {
        const ssize_t n = ::read(inFd, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            const int saved = errno;
            ::close(inFd);
            ::close(outFd);
            ::unlink(dstPath.c_str());
            outErr = QStringLiteral("Failed to read package file: ") + QString::fromLocal8Bit(std::strerror(saved));
            return false;
        }
        hash.addData(QByteArrayView(buf, n));
        const char* p = buf;
        size_t left = static_cast<size_t>(n);
        while (left > 0) {
            const ssize_t w = ::write(outFd, p, left);
            if (w < 0) {
                if (errno == EINTR) continue;
                const int saved = errno;
                ::close(inFd);
                ::close(outFd);
                ::unlink(dstPath.c_str());
                outErr = QStringLiteral("Failed to stage package copy: ") + QString::fromLocal8Bit(std::strerror(saved));
                return false;
            }
            p += w;
            left -= static_cast<size_t>(w);
        }
    }
    ::close(inFd);
    ::fsync(outFd);
    ::fchmod(outFd, 0600);
    ::close(outFd);
    outSha256 = hash.result();
    return true;
}

bool computeSha256NoFollow(const QString& path, QByteArray& outSha256) {
    outSha256.clear();
    const std::string p = path.toStdString();
    const int fd = ::open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(fd);
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buf[65536];
    while (true) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return false;
        }
        hash.addData(QByteArrayView(buf, n));
    }
    ::close(fd);
    outSha256 = hash.result();
    return true;
}

QStringList toQStringList(const std::vector<std::string>& v) {
    QStringList out;
    out.reserve(static_cast<qsizetype>(v.size()));
    for (const auto& s : v) out.append(QString::fromStdString(s));
    return out;
}

} // namespace

InstallerBridge::InstallerBridge(QObject* parent)
    : QObject(parent)
{
    UserAppStore::sweep_orphan_staging_dirs();
    reloadAppearance();
    refreshInstalledApps();

    const QString cfgPath = QString::fromStdString(tinexus::common::settings_toml_path());
    if (QFileInfo::exists(cfgPath)) {
        m_settingsWatcher.addPath(cfgPath);
    }
    const QString cfgDir = QFileInfo(cfgPath).absolutePath();
    if (QFileInfo::exists(cfgDir)) {
        m_settingsWatcher.addPath(cfgDir);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this, cfgPath](const QString&) {
        if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
            m_settingsWatcher.addPath(cfgPath);
        }
        reloadAppearance();
    });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this, cfgPath](const QString&) {
        if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
            m_settingsWatcher.addPath(cfgPath);
        }
        reloadAppearance();
    });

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
    if (m_darkMode != st.dark_mode || m_accentIndex != st.accent_index ||
        m_accentColor != nextAccent || m_accentBtnText != nextBtnText) {
        m_darkMode = st.dark_mode;
        m_accentIndex = st.accent_index;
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
    m_debPlanPending = false;
    m_debPlanBlocked = false;
    m_debAlreadyInstalled = false;
    m_debInstalledVersion.clear();
    m_alreadyInstalledExec.clear();
    m_debPlanInstall.clear();
    m_debPlanUpgrade.clear();
    m_debPlanRemove.clear();
    m_debPlanDowngrade.clear();
    m_debPlanSummary.clear();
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
            // Stay disabled until BOTH protection check AND dual-engine simulation pass.
            m_canInstall = false;
            if (info.ok && !info.deb_allowed) {
                m_debPlanBlocked = true;
                m_debPlanSummary = QString::fromStdString(info.warning);
            }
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
        if (info.kind == PackageKind::DebPackage && info.deb_allowed) {
            beginDebInstallPlanCheck();
        }
    }
}

void InstallerBridge::clearPinnedDeb() {
    ++m_debPlanGeneration;
    m_pinnedDebDir.reset();
    m_pinnedDebPath.clear();
    m_pinnedDebSha256.clear();
    m_debPlanPending = false;
    m_debPlanBlocked = false;
    m_debAlreadyInstalled = false;
    m_debInstalledVersion.clear();
    m_alreadyInstalledExec.clear();
    m_debPlanInstall.clear();
    m_debPlanUpgrade.clear();
    m_debPlanRemove.clear();
    m_debPlanDowngrade.clear();
    m_debPlanSummary.clear();
}

void InstallerBridge::applyDebInstallPlan(const InstallPlanResult& plan) {
    m_debPlanPending = false;
    m_debPlanInstall = toQStringList(plan.to_install);
    m_debPlanUpgrade = toQStringList(plan.to_upgrade);
    m_debPlanRemove = toQStringList(plan.to_remove);
    m_debPlanDowngrade = toQStringList(plan.to_downgrade);
    m_debPlanBlocked = !plan.ok;
    m_debPlanSummary = QString::fromStdString(plan.reason);
    m_canInstall = plan.ok && m_currentInfo.deb_allowed && !m_pinnedDebPath.isEmpty();
    emit packageChanged();
}

void InstallerBridge::beginDebInstallPlanCheck() {
    const uint64_t gen = ++m_debPlanGeneration;
    m_debPlanPending = true;
    m_debPlanBlocked = false;
    m_debPlanInstall.clear();
    m_debPlanUpgrade.clear();
    m_debPlanRemove.clear();
    m_debPlanDowngrade.clear();
    m_debPlanSummary = QStringLiteral("Checking install plan with apt-get and PackageKit…");
    m_canInstall = false;
    emit packageChanged();

    const std::string pkgStd = m_currentInfo.deb_package;
    auto protFn = m_debInstallProtectionChecker;

    // 1. Refuse protected package names/metadata immediately (before already-installed check, simulators, or polkit).
    const ProtectionVerdict pv = protFn ? protFn(pkgStd) : UserAppStore::check_deb_install_protected(pkgStd);
    if (pv.is_protected) {
        InstallPlanResult refused;
        refused.refused = true;
        refused.reason = pv.reason.empty()
            ? ("Cannot install protected package '" + pkgStd + "'.")
            : pv.reason;
        applyDebInstallPlan(refused);
        return;
    }

    // 2. Compare directly against installed package version (never inferred from empty simulation).
    std::string installedVer;
    const bool exactInstalled = m_debAlreadyInstalledChecker
        ? m_debAlreadyInstalledChecker(pkgStd, m_currentInfo.version, installedVer)
        : UserAppStore::check_deb_already_installed(pkgStd, m_currentInfo.version, installedVer);
    if (exactInstalled) {
        m_debPlanPending = false;
        m_debPlanBlocked = false;
        m_debAlreadyInstalled = true;
        m_debInstalledVersion = QString::fromStdString(installedVer);
        m_canInstall = false;
        m_debPlanSummary = QStringLiteral("Version ") + m_debInstalledVersion + QStringLiteral(" is already installed on this computer.");
        m_alreadyInstalledExec.clear();
        if (!m_currentInfo.deb_desktop_id.empty()) {
            const QString deskPath = QStringLiteral("/usr/share/applications/") + QString::fromStdString(m_currentInfo.deb_desktop_id);
            QFile df(deskPath);
            if (df.open(QIODevice::ReadOnly)) {
                const QString body = QString::fromUtf8(df.readAll());
                for (const QString& ln : body.split(QLatin1Char('\n'))) {
                    if (ln.trimmed().startsWith(QLatin1String("Exec="))) {
                        m_alreadyInstalledExec = ln.trimmed().mid(5).trimmed();
                        break;
                    }
                }
            }
        }
        emit packageChanged();
        return;
    }

    if (m_pinnedDebPath.isEmpty() || m_pinnedDebSha256.isEmpty()) {
        InstallPlanResult err;
        err.parse_error = true;
        err.refused = true;
        err.reason = "Pinned package copy is missing.";
        applyDebInstallPlan(err);
        return;
    }

    const std::filesystem::path pinnedFs(m_pinnedDebPath.toStdString());
    const QString pinnedQ = m_pinnedDebPath;
    auto aptFn = m_debAptInstallSimulator;
    auto pkFn = m_debPkInstallSimulator;
    auto depProtFn = m_debDepProtectionChecker;
    QPointer<InstallerBridge> self(this);

    auto runPkThenMerge = [self, gen, pkgStd, pinnedQ, protFn, depProtFn, pkFn](InstallPlanResult aptPlan) {
        if (!self || gen != self->m_debPlanGeneration) return;
        auto finish = [self, gen, pkgStd, aptPlan = std::move(aptPlan), protFn, depProtFn](const InstallPlanResult& pkPlan) {
            if (!self || gen != self->m_debPlanGeneration) return;
            const InstallPlanResult merged =
                UserAppStore::verify_and_merge_install_plans(pkgStd, aptPlan, pkPlan, protFn, depProtFn);
            self->applyDebInstallPlan(merged);
        };
        if (pkFn) {
            pkFn(pinnedQ, std::move(finish));
        } else {
            self->m_pkClient.simulateInstallDebFile(pinnedQ, std::move(finish));
        }
    };

    if (aptFn && m_syncOtherApps) {
        runPkThenMerge(aptFn(pinnedFs, pkgStd));
        return;
    }

    std::thread([self, gen, pinnedFs, pkgStd, aptFn, runPkThenMerge = std::move(runPkThenMerge)]() mutable {
        InstallPlanResult aptPlan = aptFn
            ? aptFn(pinnedFs, pkgStd)
            : UserAppStore::simulate_deb_install_apt(pinnedFs, pkgStd);
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [runPkThenMerge = std::move(runPkThenMerge), aptPlan = std::move(aptPlan)]() mutable {
                runPkThenMerge(std::move(aptPlan));
            }, Qt::QueuedConnection);
        }
    }).detach();
}

bool InstallerBridge::isInstallablePackage(const QString& path) {
    if (path.isEmpty()) return false;
    const QString lower = path.toLower();
    return lower.endsWith(QLatin1String(".tar.gz")) ||
           lower.endsWith(QLatin1String(".tgz")) ||
           lower.endsWith(QLatin1String(".tar.xz")) ||
           lower.endsWith(QLatin1String(".tar.bz2")) ||
           lower.endsWith(QLatin1String(".tar.zst")) ||
           lower.endsWith(QLatin1String(".tar")) ||
           lower.endsWith(QLatin1String(".appimage")) ||
           lower.endsWith(QLatin1String(".deb"));
}

void InstallerBridge::clearDropNotice() {
    if (!m_dropNoticeText.isEmpty() || m_dropNoticeError) {
        m_dropNoticeText.clear();
        m_dropNoticeError = false;
        emit dropNoticeChanged();
    }
}

bool InstallerBridge::handleDroppedUrls(const QList<QUrl>& urls) {
    if (urls.isEmpty()) {
        m_dropNoticeText = QStringLiteral("Drop a .deb, .tar.*, or .AppImage file to install.");
        m_dropNoticeError = true;
        emit dropNoticeChanged();
        return false;
    }
    if (urls.size() > 1) {
        m_dropNoticeText = QStringLiteral("Drop only one package file at a time.");
        m_dropNoticeError = true;
        emit dropNoticeChanged();
        return false;
    }
    const QUrl& u = urls.first();
    const QString local = u.isLocalFile() ? u.toLocalFile() : u.toString();
    const QFileInfo fi(local);
    if (!fi.exists()) {
        m_dropNoticeText = QStringLiteral("The dropped file could not be found.");
        m_dropNoticeError = true;
        emit dropNoticeChanged();
        return false;
    }
    if (fi.isDir()) {
        m_dropNoticeText = QStringLiteral("Folders cannot be installed directly. Drop a .deb, .tar.*, or .AppImage file.");
        m_dropNoticeError = true;
        emit dropNoticeChanged();
        return false;
    }
    if (!isInstallablePackage(local)) {
        m_dropNoticeText = QStringLiteral("Unsupported file type. Drop a .deb, .tar.*, or .AppImage file.");
        m_dropNoticeError = true;
        emit dropNoticeChanged();
        return false;
    }
    clearDropNotice();
    loadPackage(local);
    return true;
}

void InstallerBridge::loadPackage(const QString& filePath) {
    clearDropNotice();
    clearPinnedDeb();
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

    const bool isDeb = cleanPath.endsWith(QLatin1String(".deb"), Qt::CaseInsensitive);
    std::string inspectPathStd = cleanPath.toStdString();
    if (isDeb) {
        m_pinnedDebDir = std::make_unique<QTemporaryDir>();
        if (!m_pinnedDebDir || !m_pinnedDebDir->isValid()) {
            PackageInfo errInfo;
            errInfo.kind = PackageKind::DebPackage;
            errInfo.ok = false;
            errInfo.error = "Failed to create private staging directory for .deb verification.";
            populateFromPackageInfo(errInfo);
            return;
        }
        ::chmod(m_pinnedDebDir->path().toLocal8Bit().constData(), 0700);
        const QString pinnedTarget = m_pinnedDebDir->filePath(QStringLiteral("package.deb"));
        QByteArray sha;
        QString pinErr;
        if (!copyDebPinnedWithSha256(cleanPath.toStdString(), pinnedTarget.toStdString(), sha, pinErr)) {
            m_pinnedDebDir.reset();
            PackageInfo errInfo;
            errInfo.kind = PackageKind::DebPackage;
            errInfo.ok = false;
            errInfo.error = pinErr.toStdString();
            populateFromPackageInfo(errInfo);
            return;
        }
        m_pinnedDebPath = pinnedTarget;
        m_pinnedDebSha256 = sha;
        inspectPathStd = pinnedTarget.toStdString();
    }

    const QString fileName = QFileInfo(cleanPath).fileName();
    m_iconSource.clear();
    m_candidateIconPreviews.clear();
    m_packageKind = isDeb ? QStringLiteral("deb") : QStringLiteral("tar");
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

    QPointer<InstallerBridge> self(this);
    std::thread([self, gen, inspectPathStd, cleanPath, previewRoot, cancel]() {
        PackageInfo info = AppPackageInspector::inspect(inspectPathStd, previewRoot, cancel.get());
        // Keep original source path strictly for display metadata; install ALWAYS uses m_pinnedDebPath.
        info.source_path = cleanPath.toStdString();
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, gen, info = std::move(info)]() mutable {
                if (!self || gen != self->m_loadGeneration) return;
                self->m_inspectCancelFlag.reset();
                self->m_isInspecting = false;
                if (info.cancelled) {
                    self->clearPinnedDeb();
                    self->refreshInstalledApps();
                    self->setState(QStringLiteral("apps"));
                    return;
                }
                self->populateFromPackageInfo(info);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void InstallerBridge::backToConfirm() {
    m_errorText.clear();
    m_failedTitle = QStringLiteral("Installation Failed");
    setState(QStringLiteral("confirm"));
}

void InstallerBridge::showApplicationsPage() {
    clearPinnedDeb();
    refreshInstalledApps();
    setState(QStringLiteral("apps"));
}

void InstallerBridge::startInstall() {
    if (!m_canInstall) return;

    if (m_currentInfo.kind == PackageKind::DebPackage) {
        // Defense in depth in C++: never invoke PackageKit InstallFiles unless pinned, hashed,
        // unprotected, and verified by both apt-get -s and PackageKit SIMULATE.
        if (m_debPlanPending || m_debPlanBlocked || m_pinnedDebPath.isEmpty() || m_pinnedDebSha256.isEmpty()) {
            m_failedTitle = QStringLiteral("Installation Refused");
            m_errorText = m_debPlanSummary.isEmpty()
                ? QStringLiteral("This .deb package did not pass safety verification.")
                : m_debPlanSummary;
            setState(QStringLiteral("failed"));
            return;
        }
        const std::string pkgStd = m_currentInfo.deb_package;
        const ProtectionVerdict pv = m_debInstallProtectionChecker
            ? m_debInstallProtectionChecker(pkgStd)
            : UserAppStore::check_deb_install_protected(pkgStd);
        if (pv.is_protected) {
            m_debPlanBlocked = true;
            m_debPlanSummary = QString::fromStdString(pv.reason);
            m_canInstall = false;
            emit packageChanged();
            m_failedTitle = QStringLiteral("Installation Refused");
            m_errorText = m_debPlanSummary;
            setState(QStringLiteral("failed"));
            return;
        }
        QByteArray currentSha;
        if (!computeSha256NoFollow(m_pinnedDebPath, currentSha) || currentSha != m_pinnedDebSha256) {
            m_debPlanBlocked = true;
            m_debPlanSummary = QStringLiteral("Package file changed after verification. Install aborted.");
            m_canInstall = false;
            emit packageChanged();
            m_failedTitle = QStringLiteral("Installation Refused");
            m_errorText = m_debPlanSummary;
            setState(QStringLiteral("failed"));
            return;
        }
    }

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
        const QString pinnedInstallPath = m_pinnedDebPath;
        m_pkClient.installDebFile(
            pinnedInstallPath,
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
                        : (err.contains(QLatin1String("no connection to the server"), Qt::CaseInsensitive)
                            ? QStringLiteral("No Connection to Server")
                            : QStringLiteral("Installation Failed"));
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

void InstallerBridge::openOtherApp(const QString& desktopId) {
    for (const auto& rec : m_otherAppRecords) {
        if (QString::fromStdString(rec.desktop_id) == desktopId) {
            const auto argv = UserAppStore::parse_desktop_exec_argv(rec.exec_cmd);
            if (argv.empty()) return;
            QStringList args;
            for (size_t i = 1; i < argv.size(); ++i) {
                args.append(QString::fromStdString(argv[i]));
            }
            QProcess::startDetached(QString::fromStdString(argv.front()), args);
            return;
        }
    }
}

void InstallerBridge::openAlreadyInstalledDeb() {
    if (m_alreadyInstalledExec.isEmpty()) return;
    const auto argv = UserAppStore::parse_desktop_exec_argv(m_alreadyInstalledExec.toStdString());
    if (argv.empty()) return;
    QStringList args;
    for (size_t i = 1; i < argv.size(); ++i) {
        args.append(QString::fromStdString(argv[i]));
    }
    QProcess::startDetached(QString::fromStdString(argv.front()), args);
}

void InstallerBridge::openExtractedFolder() {
    if (m_extractedResultPath.isEmpty()) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_extractedResultPath));
}

void InstallerBridge::beginDebUninstallCheck(const QString& targetId,
                                             const QString& displayName,
                                             const QString& kind,
                                             const QString& debPkg,
                                             const QString& iconFile) {
    m_confirmUninstallId = targetId;
    m_confirmUninstallName = displayName;
    m_confirmUninstallKind = kind;
    m_confirmUninstallDebPkg = debPkg;
    m_confirmUninstallIcon = iconFile;
    m_confirmUninstallPackages.clear();
    m_confirmUninstallBlocked = false;
    m_confirmUninstallSimulating = true;
    m_confirmUninstallReason = QStringLiteral("Checking packages that would be removed...");
    emit confirmUninstallChanged();

    const uint64_t gen = ++m_simGeneration;
    const std::string pkgStd = debPkg.toStdString();
    auto protFn = m_debProtectionChecker;
    auto simFn = m_debSimulationRunner;

    auto runCheck = [protFn, simFn, pkgStd]() -> std::tuple<bool, QString, QStringList> {
        const ProtectionVerdict pv = protFn ? protFn(pkgStd) : UserAppStore::check_deb_protected(pkgStd);
        if (pv.is_protected) {
            return {true, QString::fromStdString(pv.reason.empty() ? "Protected system package." : pv.reason), {}};
        }
        const RemovalSimulationResult sim = simFn ? simFn(pkgStd) : UserAppStore::simulate_deb_removal(pkgStd);
        QStringList pkgs;
        for (const auto& p : sim.would_remove) pkgs.append(QString::fromStdString(p));
        for (const auto& p : sim.would_install) pkgs.append(QStringLiteral("+ ") + QString::fromStdString(p));
        if (!sim.ok) {
            return {true, QString::fromStdString(sim.reason.empty() ? "Package removal simulation failed." : sim.reason), pkgs};
        }
        return {false, QStringLiteral("Only this package will be removed."), pkgs};
    };

    if (m_syncOtherApps) {
        auto [blocked, reason, pkgs] = runCheck();
        if (gen != m_simGeneration) return;
        m_confirmUninstallSimulating = false;
        m_confirmUninstallBlocked = blocked;
        m_confirmUninstallReason = reason;
        m_confirmUninstallPackages = pkgs;
        emit confirmUninstallChanged();
        return;
    }

    QPointer<InstallerBridge> self(this);
    std::thread([self, gen, runCheck = std::move(runCheck)]() {
        auto [blocked, reason, pkgs] = runCheck();
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, gen, blocked, reason, pkgs]() {
                if (!self || gen != self->m_simGeneration) return;
                self->m_confirmUninstallSimulating = false;
                self->m_confirmUninstallBlocked = blocked;
                self->m_confirmUninstallReason = reason;
                self->m_confirmUninstallPackages = pkgs;
                emit self->confirmUninstallChanged();
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void InstallerBridge::requestUninstall(const QString& appId) {
    InstalledAppRecord rec;
    if (!UserAppStore::find_by_id_or_desktop(appId.toStdString(), rec)) {
        return;
    }
    if (rec.kind == "deb") {
        beginDebUninstallCheck(
            QString::fromStdString(rec.app_id),
            QString::fromStdString(rec.name),
            QStringLiteral("installer"),
            QString::fromStdString(rec.deb_package),
            QString::fromStdString(rec.icon_file));
        return;
    }
    ++m_simGeneration;
    m_confirmUninstallId = QString::fromStdString(rec.app_id);
    m_confirmUninstallName = QString::fromStdString(rec.name);
    m_confirmUninstallKind = QStringLiteral("installer");
    m_confirmUninstallDebPkg.clear();
    m_confirmUninstallIcon = QString::fromStdString(rec.icon_file);
    m_confirmUninstallPackages.clear();
    m_confirmUninstallBlocked = false;
    m_confirmUninstallSimulating = false;
    m_confirmUninstallReason = QStringLiteral("Only files added by Tinexus App Installer will be removed.");
    emit confirmUninstallChanged();
}

void InstallerBridge::requestOtherDebUninstall(const QString& desktopId) {
    for (const auto& rec : m_otherAppRecords) {
        if (QString::fromStdString(rec.desktop_id) != desktopId) continue;
        if (rec.source_kind != "deb" || rec.deb_package.empty()) return;
        // Enforce protection policy in C++ even if UI invokes this directly.
        if (rec.is_protected) {
            ++m_simGeneration;
            m_confirmUninstallId = QString::fromStdString(rec.desktop_id);
            m_confirmUninstallName = QString::fromStdString(rec.name);
            m_confirmUninstallKind = QStringLiteral("other_deb");
            m_confirmUninstallDebPkg = QString::fromStdString(rec.deb_package);
            m_confirmUninstallIcon = QString::fromStdString(rec.icon_file);
            m_confirmUninstallPackages.clear();
            m_confirmUninstallBlocked = true;
            m_confirmUninstallSimulating = false;
            m_confirmUninstallReason = QString::fromStdString(
                rec.protected_reason.empty() ? "Protected system package." : rec.protected_reason);
            emit confirmUninstallChanged();
            return;
        }
        beginDebUninstallCheck(
            QString::fromStdString(rec.desktop_id),
            QString::fromStdString(rec.name),
            QStringLiteral("other_deb"),
            QString::fromStdString(rec.deb_package),
            QString::fromStdString(rec.icon_file));
        return;
    }
}

void InstallerBridge::cancelUninstallConfirm() {
    ++m_simGeneration;
    m_confirmUninstallId.clear();
    m_confirmUninstallName.clear();
    m_confirmUninstallKind.clear();
    m_confirmUninstallDebPkg.clear();
    m_confirmUninstallIcon.clear();
    m_confirmUninstallReason.clear();
    m_confirmUninstallPackages.clear();
    m_confirmUninstallBlocked = false;
    m_confirmUninstallSimulating = false;
    emit confirmUninstallChanged();
}

void InstallerBridge::confirmUninstall() {
    if (m_confirmUninstallId.isEmpty() || m_confirmUninstallBlocked || m_confirmUninstallSimulating) return;
    const QString targetId = m_confirmUninstallId;
    const QString kind = m_confirmUninstallKind;
    const QString debPkg = m_confirmUninstallDebPkg;
    const QString displayName = m_confirmUninstallName;
    const QString iconFile = m_confirmUninstallIcon;
    const bool isDeb = (kind == QLatin1String("other_deb")) || !debPkg.isEmpty();

    if (isDeb) {
        // Defense in depth: re-verify protection and removal simulation in C++ before PackageKit auth prompt.
        const std::string pkgStd = debPkg.toStdString();
        const ProtectionVerdict pv = m_debProtectionChecker
            ? m_debProtectionChecker(pkgStd)
            : UserAppStore::check_deb_protected(pkgStd);
        if (pv.is_protected) {
            m_confirmUninstallBlocked = true;
            m_confirmUninstallReason = QString::fromStdString(pv.reason.empty() ? "Protected system package." : pv.reason);
            emit confirmUninstallChanged();
            return;
        }
        const RemovalSimulationResult sim = m_debSimulationRunner
            ? m_debSimulationRunner(pkgStd)
            : UserAppStore::simulate_deb_removal(pkgStd);
        if (!sim.ok) {
            QStringList pkgs;
            for (const auto& p : sim.would_remove) pkgs.append(QString::fromStdString(p));
            for (const auto& p : sim.would_install) pkgs.append(QStringLiteral("+ ") + QString::fromStdString(p));
            m_confirmUninstallBlocked = true;
            m_confirmUninstallPackages = pkgs;
            m_confirmUninstallReason = QString::fromStdString(sim.reason.empty() ? "Package removal simulation failed." : sim.reason);
            emit confirmUninstallChanged();
            return;
        }

        cancelUninstallConfirm();
        m_appName = displayName;
        m_packageKind = QStringLiteral("deb");
        m_iconSource = iconFile.isEmpty() ? QString() : QUrl::fromLocalFile(iconFile).toString();
        m_progressTitle = QStringLiteral("Uninstalling ") + m_appName + QStringLiteral("...");
        m_progressIndeterminate = true;
        m_canCancelOperation = true;
        m_isPackageKitOp = true;
        m_statusText = QStringLiteral("Finding package...");
        emit packageChanged();
        emit progressChanged();
        setState(QStringLiteral("progress"));
        const bool removeManifest = (kind != QLatin1String("other_deb"));
        m_pkClient.removePackage(
            debPkg,
            [this](int pct, const QString& status) {
                m_progressIndeterminate = (pct < 0);
                m_progressValue = (pct >= 0) ? (static_cast<double>(pct) / 100.0) : 0.0;
                m_statusText = status;
                emit progressChanged();
            },
            [this, targetId, removeManifest](bool ok, bool cancelled, const QString& err) {
                m_isPackageKitOp = false;
                m_canCancelOperation = true;
                emit progressChanged();
                if (ok) {
                    if (removeManifest) {
                        UserAppStore::remove_manifest_only(targetId.toStdString());
                    }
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

    cancelUninstallConfirm();
    const auto ur = UserAppStore::uninstall_user_app(targetId.toStdString());
    if (!ur.ok) {
        m_errorText = QString::fromStdString(ur.error);
        setState(QStringLiteral("failed"));
        return;
    }
    refreshInstalledApps();
    setState(QStringLiteral("apps"));
}

void InstallerBridge::applyOtherAppsList(std::vector<OtherAppRecord> list) {
    m_otherAppRecords = std::move(list);
    QVariantList out;
    for (const auto& rec : m_otherAppRecords) {
        QVariantMap m;
        m[QStringLiteral("desktopId")] = QString::fromStdString(rec.desktop_id);
        m[QStringLiteral("name")] = QString::fromStdString(rec.name);
        m[QStringLiteral("kind")] = QString::fromStdString(rec.source_kind);
        m[QStringLiteral("debPackage")] = QString::fromStdString(rec.deb_package);
        m[QStringLiteral("isProtected")] = rec.is_protected;
        m[QStringLiteral("protectedReason")] = QString::fromStdString(rec.protected_reason);
        m[QStringLiteral("canOpen")] = rec.can_open;
        m[QStringLiteral("canUninstall")] = rec.can_uninstall;
        m[QStringLiteral("iconSource")] = rec.icon_file.empty()
            ? QString()
            : QUrl::fromLocalFile(QString::fromStdString(rec.icon_file)).toString();
        out.append(m);
    }
    m_otherApps = std::move(out);
    emit installedAppsChanged();
}

void InstallerBridge::refreshInstalledApps() {
    std::vector<InstalledAppRecord> installed = UserAppStore::list_installed();
    QVariantList list;
    for (const auto& rec : installed) {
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

    const uint64_t gen = ++m_otherAppsGeneration;
    auto provider = m_otherAppsProvider;
    if (m_syncOtherApps) {
        auto others = provider ? provider(installed) : UserAppStore::list_other_installed_apps(installed);
        if (gen == m_otherAppsGeneration) applyOtherAppsList(std::move(others));
        return;
    }
    QPointer<InstallerBridge> self(this);
    std::thread([self, gen, installed = std::move(installed), provider]() {
        auto others = provider ? provider(installed) : UserAppStore::list_other_installed_apps(installed);
        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, gen, others = std::move(others)]() mutable {
                if (!self || gen != self->m_otherAppsGeneration) return;
                self->applyOtherAppsList(std::move(others));
            }, Qt::QueuedConnection);
        }
    }).detach();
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
    m_debPlanPending = false;
    m_debPlanBlocked = false;
    m_debAlreadyInstalled = false;
    m_debInstalledVersion.clear();
    m_alreadyInstalledExec.clear();
    m_debPlanInstall.clear();
    m_debPlanUpgrade.clear();
    m_debPlanRemove.clear();
    m_debPlanDowngrade.clear();
    m_debPlanSummary.clear();

    if (targetState == QLatin1String("deb_clean_plan")) {
        m_appName = QStringLiteral("Visual Studio Code");
        m_appVersion = QStringLiteral("1.151.1-1797643246");
        m_sourceLabel = QStringLiteral("Local Debian package (.deb)");
        m_destinationLabel = QStringLiteral("System via PackageKit (admin approval required)");
        m_sizeLabel = QStringLiteral("956.0 MB");
        m_packageKind = QStringLiteral("deb");
        m_warningText = QStringLiteral("Installing a .deb package requires administrator permission (polkit) and runs package maintainer scripts as root.");
        m_debPlanInstall = {QStringLiteral("code")};
        m_debPlanUpgrade = {QStringLiteral("libnss3"), QStringLiteral("xdg-utils")};
        m_debPlanSummary = QStringLiteral("Verified by both apt-get and PackageKit: no packages will be removed or downgraded.");
        m_canInstall = true;
        m_canExtractOnly = false;
        emit packageChanged();
        setState(QStringLiteral("confirm"));
        return;
    }
    if (targetState == QLatin1String("deb_already_installed")) {
        m_appName = QStringLiteral("Google Chrome");
        m_appVersion = QStringLiteral("159.0.8154.112-1");
        m_sourceLabel = QStringLiteral("Local Debian package (.deb)");
        m_destinationLabel = QStringLiteral("System via PackageKit");
        m_sizeLabel = QStringLiteral("381.4 MB");
        m_packageKind = QStringLiteral("deb");
        m_debAlreadyInstalled = true;
        m_debInstalledVersion = QStringLiteral("159.0.8154.112-1");
        m_alreadyInstalledExec = QStringLiteral("/bin/true");
        m_debPlanSummary = QStringLiteral("Version 159.0.8154.112-1 is already installed on this computer.");
        m_canInstall = false;
        m_canExtractOnly = false;
        emit packageChanged();
        setState(QStringLiteral("confirm"));
        return;
    }
    if (targetState == QLatin1String("deb_refused_long")) {
        m_appName = QStringLiteral("Incompatible Suite");
        m_appVersion = QStringLiteral("9.0.0");
        m_sourceLabel = QStringLiteral("Local Debian package (.deb)");
        m_destinationLabel = QStringLiteral("System via PackageKit");
        m_sizeLabel = QStringLiteral("120.0 MB");
        m_packageKind = QStringLiteral("deb");
        m_debPlanBlocked = true;
        m_debPlanRemove.clear();
        for (int i = 1; i <= 28; ++i) {
            m_debPlanRemove.append(QStringLiteral("desktop-component-%1").arg(i));
        }
        m_debPlanDowngrade = {QStringLiteral("firefox"), QStringLiteral("libexample-core")};
        m_debPlanSummary = QStringLiteral("Refused: installing this package would remove or downgrade existing packages. No override is available.");
        m_canInstall = false;
        m_canExtractOnly = false;
        emit packageChanged();
        setState(QStringLiteral("confirm"));
        return;
    }
    if (targetState == QLatin1String("empty_file")) {
        m_packageKind = QStringLiteral("deb");
        m_canInstall = false;
        m_canExtractOnly = false;
        m_candidateExecs.clear();
        m_errorText = QStringLiteral("This .deb file is empty or incomplete. Please check that the download finished completely.");
        emit packageChanged();
        setState(QStringLiteral("not_app"));
        return;
    }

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
        QVariantMap otherDeb;
        otherDeb[QStringLiteral("desktopId")] = QStringLiteral("sample-browser.desktop");
        otherDeb[QStringLiteral("name")] = QStringLiteral("Sample Browser");
        otherDeb[QStringLiteral("kind")] = QStringLiteral("deb");
        otherDeb[QStringLiteral("debPackage")] = QStringLiteral("sample-browser");
        otherDeb[QStringLiteral("isProtected")] = false;
        otherDeb[QStringLiteral("protectedReason")] = QString();
        otherDeb[QStringLiteral("canOpen")] = true;
        otherDeb[QStringLiteral("canUninstall")] = true;
        otherDeb[QStringLiteral("iconSource")] = QString();
        m_otherApps = {otherDeb};
        emit installedAppsChanged();
    }
    setState(targetState);
}

} // namespace tinexus::app_installer
