// SPDX-License-Identifier: GPL-2.0-or-later
#include "AboutController.hpp"
#include <common/AudioUtils.hpp>
#include <common/DisplayUtils.hpp>
#include <common/PlatformServices.hpp>
#include <common/version.hpp>
#include <common/logger.hpp>

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <sys/utsname.h>
#include "common/MemoryInfo.hpp"
#include <cmath>
#include <sys/statvfs.h>
#include <unistd.h>
#include <pwd.h>
#include <fstream>
#include <sstream>
#include <thread>

namespace tinexus::settings_ui {

AboutController::AboutController(QObject* parent)
    : QObject(parent)
{
    m_platformVersion = QString::fromUtf8(tinexus::VERSION_STRING.data(), tinexus::VERSION_STRING.size());
    refreshSystemInfo();
    refreshUserInfo();
    refreshSystemReport();
}

void AboutController::refreshUserInfo() {
    uid_t uid = ::getuid();
    struct passwd* pw = ::getpwuid(uid);

    if (pw) {
        m_currentUserName = QString::fromLatin1(pw->pw_name);
        QString gecos = QString::fromLocal8Bit(pw->pw_gecos);
        auto comma = gecos.indexOf(',');
        if (comma != -1) {
            gecos = gecos.left(comma);
        }
        gecos = gecos.trimmed();
        m_currentUserRealName = !gecos.isEmpty() ? gecos : m_currentUserName;
    } else {
        const char* u = std::getenv("USER");
        m_currentUserName = u ? QString::fromLatin1(u) : QStringLiteral("tinexus");
        m_currentUserRealName = m_currentUserName;
    }

    QStringList parts = m_currentUserRealName.split(' ', Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        m_userInitials = QString(parts[0].at(0).toUpper()) + QString(parts[1].at(0).toUpper());
    } else if (!parts.isEmpty() && !parts[0].isEmpty()) {
        m_userInitials = parts[0].left(2).toUpper();
    } else {
        m_userInitials = QStringLiteral("TX");
    }

    emit userInfoChanged();
}

void AboutController::refreshSystemInfo() {
    const QString pretty_os = QString::fromStdString(hardware::DisplayUtils::get_os_pretty_name());
    struct utsname uts;
    if (uname(&uts) == 0) {
        m_osVersion = QStringLiteral("%1 • Linux %2 (%3)").arg(pretty_os, QString::fromLatin1(uts.release), QString::fromLatin1(uts.machine));
        m_deviceHostname = QString::fromLatin1(uts.nodename);
    } else {
        m_osVersion = pretty_os + QStringLiteral(" (x86_64)");
        m_deviceHostname = QStringLiteral("tinexus");
    }

    QString relVer = QStringLiteral("1.0");
    QString relCode = QStringLiteral("Aura");
    QString relChan = QStringLiteral("Stable");
    QFile relFile(QStringLiteral("/etc/tinexus/release"));
    if (relFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString relTxt = QString::fromUtf8(relFile.readAll());
        for (const QString& l : relTxt.split(QLatin1Char('\n'))) {
            if (l.startsWith(QStringLiteral("VERSION="))) relVer = l.mid(8).trimmed().remove(QLatin1Char('"'));
            else if (l.startsWith(QStringLiteral("CODENAME="))) relCode = l.mid(9).trimmed().remove(QLatin1Char('"'));
            else if (l.startsWith(QStringLiteral("CHANNEL="))) {
                QString ch = l.mid(8).trimmed().remove(QLatin1Char('"'));
                if (!ch.isEmpty()) { ch[0] = ch[0].toUpper(); relChan = ch; }
            }
        }
    }
    m_osReleaseVersion = QStringLiteral("%1 (%2) • %3").arg(relVer, relCode, relChan);

    const auto mem = tinexus::common::read_memory_info();
    if (mem.valid) {
        int pct = static_cast<int>(std::llround(mem.used_percent()));
        m_memInfo = QStringLiteral("%1 GB / %2 GB (%3% used)").arg(QString::number(mem.used_gib(), 'f', 1), QString::number(mem.total_gib(), 'f', 1), QString::number(pct));
    } else {
        m_memInfo = QStringLiteral("Unknown RAM");
    }

    std::ifstream cpuinfo("/proc/cpuinfo");
    if (cpuinfo.is_open()) {
        std::string line;
        while (std::getline(cpuinfo, line)) {
            if (line.starts_with("model name") || line.starts_with("Hardware")) {
                auto colon = line.find(':');
                if (colon != std::string::npos) {
                    m_cpuModel = QString::fromStdString(line.substr(colon + 2)).trimmed();
                    break;
                }
            }
        }
    }
    if (m_cpuModel.isEmpty()) m_cpuModel = QStringLiteral("Generic x86_64 Processor");

    bool rootIsOverlay = false;
    std::ifstream mounts("/proc/mounts");
    std::string mline;
    while (std::getline(mounts, mline)) {
        std::istringstream mss(mline);
        std::string src, dst, fstype;
        if (mss >> src >> dst >> fstype && dst == "/") {
            if (fstype == "overlay" || fstype == "tmpfs") rootIsOverlay = true;
            break;
        }
    }

    struct statvfs vfs;
    if (statvfs("/", &vfs) == 0) {
        double total_bytes = static_cast<double>(vfs.f_blocks) * static_cast<double>(vfs.f_frsize);
        double free_bytes = static_cast<double>(vfs.f_bavail) * static_cast<double>(vfs.f_frsize);
        double used_bytes = total_bytes - free_bytes;
        double total_gb = total_bytes / (1024.0 * 1024.0 * 1024.0);
        double used_gb = used_bytes / (1024.0 * 1024.0 * 1024.0);
        if (rootIsOverlay) {
            const double usedMb = used_bytes / (1024.0 * 1024.0);
            m_storageInfo = QStringLiteral("Live Session RAM (%1 MB / %2 GB)").arg(QString::number(static_cast<int>(std::llround(usedMb))), QString::number(total_gb, 'f', 1));
        } else {
            int pct = total_gb > 0.0 ? static_cast<int>((used_gb / total_gb) * 100.0) : 0;
            m_storageInfo = QStringLiteral("%1 GB / %2 GB (%3% used)").arg(QString::number(used_gb, 'f', 1), QString::number(total_gb, 'f', 1), QString::number(pct));
        }
    } else {
        m_storageInfo = QStringLiteral("Unknown Storage");
    }

    auto disp = hardware::DisplayUtils::get_primary_display();
    if (disp.connected && !disp.formatted_line.empty()) {
        m_displayInfo = QString::fromStdString(disp.formatted_line);
    } else if (!disp.resolution.empty() && disp.resolution != "unknown") {
        m_displayInfo = QStringLiteral("%1 @ %2Hz").arg(QString::fromStdString(disp.resolution), QString::fromStdString(disp.refresh_rate));
    } else {
        m_displayInfo = QStringLiteral("Primary Display (Native Output)");
    }

    m_graphicsEngine = QString::fromStdString(hardware::DisplayUtils::get_gpu_hardware_string());
    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());

    emit aboutInfoChanged();
}

void AboutController::refreshSystemReport() {
    refreshSystemInfo();
    std::ostringstream rep;
    rep << "Tinexus OS 1.0 (Aura) System Report (Build " << m_platformVersion.toStdString() << ")\n"
        << "==================================================\n"
        << "OS & Kernel : " << m_osVersion.toStdString() << "\n"
        << "Processor   : " << m_cpuModel.toStdString() << "\n"
        << "Memory      : " << m_memInfo.toStdString() << "\n"
        << "Root Storage: " << m_storageInfo.toStdString() << "\n"
        << "Display     : " << m_displayInfo.toStdString() << "\n"
        << "Graphics    : " << m_graphicsEngine.toStdString() << "\n"
        << "Renderer    : " << hardware::DisplayUtils::get_renderer_backend_string() << "\n"
        << "Compositor  : " << m_compositorInfo.toStdString() << "\n\n"
        << "Audio Outputs:\n";
    for (const auto& sink : hardware::AudioUtils::get_output_devices()) {
        rep << "  - " << sink << "\n";
    }
    rep << "\nPlatform Daemons:\n";
    for (const auto& svc : tinexus::platform::PlatformServices::query_supervised_services()) {
        rep << "  - " << svc.name << ": " << svc.status_str << "\n";
    }
    m_systemReportText = QString::fromStdString(rep.str());
    emit systemReportChanged();
}

void AboutController::copySystemReport() {
    refreshSystemReport();
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(m_systemReportText);
    }
    emit toastRequested(QStringLiteral("System diagnostic report copied to clipboard"), false);
}

void AboutController::checkForUpdates() {
    if (m_updateChecking || m_updateInstalling) return;
    m_updateChecking = true;
    m_updatesAvailable = 0;
    m_updateStatus = QStringLiteral("Refreshing APT package indexes...");
    emit updateStateChanged();

    QPointer<AboutController> self(this);
    std::thread([self]() {
        const bool hasPkexec = QFileInfo::exists(QStringLiteral("/usr/bin/pkexec"));
        const bool hasHelper = QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-apt-refresh"));
        if (!hasPkexec || !hasHelper) {
            const QString errMsg = !hasPkexec
                ? QStringLiteral("Cannot check for updates: /usr/bin/pkexec is missing")
                : QStringLiteral("Cannot check for updates: /usr/bin/tinexus-apt-refresh is missing");
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, errMsg]() {
                if (!self) return;
                self->m_updateChecking = false;
                self->m_updatesAvailable = 0;
                self->m_updateStatus = errMsg;
                emit self->updateStateChanged();
                emit self->toastRequested(errMsg, true);
            }, Qt::QueuedConnection);
            return;
        }
        {
            QProcess upd;
            upd.start(QStringLiteral("/usr/bin/pkexec"),
                      {QStringLiteral("/usr/bin/tinexus-apt-refresh")});
            if (!upd.waitForFinished(30000)) {
                upd.kill();
                upd.waitForFinished(1000);
                if (!self) return;
                const QString errMsg = QStringLiteral("No connection to the update server (request timed out). Check your internet connection and try again.");
                QMetaObject::invokeMethod(self, [self, errMsg]() {
                    if (!self) return;
                    self->m_updateChecking = false;
                    self->m_updatesAvailable = 0;
                    self->m_updateStatus = errMsg;
                    emit self->updateStateChanged();
                    emit self->toastRequested(errMsg, true);
                }, Qt::QueuedConnection);
                return;
            }
            const QString updOut = QString::fromUtf8(upd.readAllStandardOutput()) + QLatin1Char('\n') +
                                   QString::fromUtf8(upd.readAllStandardError());
            const QString updLow = updOut.toLower();
            const bool looksOffline =
                updLow.contains(QLatin1String("temporary failure resolving")) ||
                updLow.contains(QLatin1String("could not resolve")) ||
                updLow.contains(QLatin1String("failed to fetch")) ||
                updLow.contains(QLatin1String("could not connect")) ||
                updLow.contains(QLatin1String("unable to connect")) ||
                updLow.contains(QLatin1String("network is unreachable")) ||
                updLow.contains(QLatin1String("no route to host")) ||
                updLow.contains(QLatin1String("connection timed out")) ||
                updLow.contains(QLatin1String("connection refused"));
            if (upd.exitStatus() != QProcess::NormalExit || upd.exitCode() != 0) {
                const int rc = upd.exitCode();
                const bool cancelled = (rc == 126 || rc == 127);
                const QString errMsg = cancelled
                    ? QStringLiteral("Update check cancelled")
                    : (looksOffline
                        ? QStringLiteral("No connection to the update server. Check your internet connection and try again.")
                        : QStringLiteral("Failed to refresh package lists (exit %1)").arg(rc));
                if (!self) return;
                QMetaObject::invokeMethod(self, [self, errMsg, cancelled]() {
                    if (!self) return;
                    self->m_updateChecking = false;
                    self->m_updatesAvailable = 0;
                    self->m_updateStatus = errMsg;
                    emit self->updateStateChanged();
                    emit self->toastRequested(errMsg, !cancelled);
                }, Qt::QueuedConnection);
                return;
            }
            if (looksOffline) {
                const QString errMsg = QStringLiteral("No connection to the update server. Check your internet connection and try again.");
                if (!self) return;
                QMetaObject::invokeMethod(self, [self, errMsg]() {
                    if (!self) return;
                    self->m_updateChecking = false;
                    self->m_updatesAvailable = 0;
                    self->m_updateStatus = errMsg;
                    emit self->updateStateChanged();
                    emit self->toastRequested(errMsg, true);
                }, Qt::QueuedConnection);
                return;
            }
        }

        QProcess apt;
        apt.start(QStringLiteral("/usr/bin/apt-get"),
                  {QStringLiteral("-s"), QStringLiteral("-q"), QStringLiteral("upgrade")});
        QString msg;
        bool isErr = false;
        int avail = 0;
        if (!apt.waitForFinished(8000)) {
            apt.kill();
            msg = QStringLiteral("Package manager timed out");
            isErr = true;
        } else {
            const QString out = QString::fromUtf8(apt.readAllStandardOutput());
            int tinexusPkgs = 0;
            for (const QString& line : out.split(QLatin1Char('\n'))) {
                if (line.startsWith(QStringLiteral("Inst "))) {
                    ++avail;
                    if (line.contains(QStringLiteral("tinexus-"))) {
                        ++tinexusPkgs;
                    }
                }
            }
            if (avail > 0) {
                if (tinexusPkgs > 0) {
                    msg = QStringLiteral("%1 updates available (%2 Tinexus OS + %3 system)")
                              .arg(avail).arg(tinexusPkgs).arg(avail - tinexusPkgs);
                } else {
                    msg = QStringLiteral("%1 system package update(s) available").arg(avail);
                }
            } else {
                QString coreVer;
                QFile rel(QStringLiteral("/etc/tinexus/release"));
                if (rel.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    const QString txt = QString::fromUtf8(rel.readAll());
                    for (const QString& line : txt.split(QLatin1Char('\n'))) {
                        if (line.startsWith(QStringLiteral("VERSION="))) {
                            coreVer = line.mid(8).trimmed().remove(QLatin1Char('"'));
                            break;
                        }
                    }
                }
                if (coreVer.isEmpty()) {
                    QProcess dpkg;
                    dpkg.start(QStringLiteral("/usr/bin/dpkg-query"),
                               {QStringLiteral("-f"), QStringLiteral("${Version}\n"), QStringLiteral("-W"), QStringLiteral("tinexus-core")});
                    if (dpkg.waitForFinished(2000) && dpkg.exitCode() == 0) {
                        coreVer = QString::fromUtf8(dpkg.readAllStandardOutput()).trimmed();
                    }
                }
                if (coreVer.isEmpty()) coreVer = QStringLiteral("1.0 (Aura)");
                msg = QStringLiteral("Tinexus OS is up to date (v%1)").arg(coreVer);
            }
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, msg, isErr, avail]() {
            if (!self) return;
            self->m_updateChecking = false;
            self->m_updatesAvailable = avail;
            self->m_updateStatus = msg;
            emit self->updateStateChanged();
            emit self->toastRequested(msg, isErr);
        }, Qt::QueuedConnection);
    }).detach();
}

void AboutController::installUpdates() {
    if (m_updateChecking || m_updateInstalling) return;
    m_updateInstalling = true;
    m_updateStatus = QStringLiteral("Installing updates via APT...");
    emit updateStateChanged();

    QPointer<AboutController> self(this);
    std::thread([self]() {
        const bool hasPkexec = QFileInfo::exists(QStringLiteral("/usr/bin/pkexec"));
        const bool hasHelper = QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-apt-upgrade"));
        if (!hasPkexec || !hasHelper) {
            const QString errMsg = !hasPkexec
                ? QStringLiteral("Cannot install updates: /usr/bin/pkexec is missing")
                : QStringLiteral("Cannot install updates: /usr/bin/tinexus-apt-upgrade is missing");
            if (!self) return;
            QMetaObject::invokeMethod(self, [self, errMsg]() {
                if (!self) return;
                self->m_updateInstalling = false;
                self->m_updateStatus = errMsg;
                emit self->updateStateChanged();
                emit self->toastRequested(errMsg, true);
            }, Qt::QueuedConnection);
            return;
        }
        QProcess upg;
        upg.start(QStringLiteral("/usr/bin/pkexec"),
                  {QStringLiteral("/usr/bin/tinexus-apt-upgrade")});
        QString msg;
        bool isErr = false;
        int remaining = self ? self->m_updatesAvailable : 0;
        if (!upg.waitForFinished(300000)) {
            upg.kill();
            msg = QStringLiteral("Update installation timed out");
            isErr = true;
        } else if (upg.exitCode() == 0) {
            msg = QStringLiteral("Updates installed successfully — restart recommended");
            remaining = 0;
        } else if (upg.exitCode() == 126 || upg.exitCode() == 127) {
            msg = QStringLiteral("Authentication cancelled");
            isErr = true;
        } else {
            msg = QStringLiteral("Update failed (exit %1)").arg(upg.exitCode());
            isErr = true;
        }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, msg, isErr, remaining]() {
            if (!self) return;
            self->m_updateInstalling = false;
            self->m_updatesAvailable = remaining;
            self->m_updateStatus = msg;
            emit self->updateStateChanged();
            emit self->toastRequested(msg, isErr);
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace tinexus::settings_ui
