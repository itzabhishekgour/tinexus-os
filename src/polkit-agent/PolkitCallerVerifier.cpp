// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitCallerVerifier.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::polkit {

namespace {

bool readFileBytes(const QString& path, QByteArray& out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = f.read(65536);
    return !out.isEmpty();
}

QString readSymlinkTarget(const QString& path) {
    char buf[PATH_MAX]{};
    const QByteArray encoded = QFile::encodeName(path);
    const ssize_t n = ::readlink(encoded.constData(), buf, sizeof(buf) - 1);
    if (n <= 0) return {};
    buf[n] = '\0';
    return QFile::decodeName(buf);
}

QString resolveCanonicalPath(const QString& path) {
    char resolved[PATH_MAX]{};
    const QByteArray encoded = QFile::encodeName(path);
    if (!::realpath(encoded.constData(), resolved)) return {};
    return QFile::decodeName(resolved);
}

struct DesktopCandidate {
    QString filePath;
    QString name;
    QString icon;
    QString execPath;
};

bool parseDesktopEntryFile(const QString& filePath, DesktopCandidate& out) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    bool inDesktopEntry = false;
    QString typeVal;
    QString nameVal;
    QString iconVal;
    QString execVal;

    QTextStream ts(&f);
    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inDesktopEntry = (line == QStringLiteral("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) continue;
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QStringLiteral("Type")) {
            typeVal = val;
        } else if (key == QStringLiteral("Name") && nameVal.isEmpty()) {
            nameVal = val;
        } else if (key == QStringLiteral("Icon") && iconVal.isEmpty()) {
            iconVal = val;
        } else if (key == QStringLiteral("Exec") && execVal.isEmpty()) {
            execVal = val;
        }
    }

    if (typeVal != QStringLiteral("Application") || nameVal.isEmpty() || execVal.isEmpty()) {
        return false;
    }

    const QString execPath = extractAbsoluteDesktopExecPath(execVal);
    if (execPath.isEmpty()) return false;

    out.filePath = filePath;
    out.name = nameVal;
    out.icon = iconVal;
    out.execPath = execPath;
    return true;
}

QString stripDeletedSuffix(const QString& path) {
    return path.endsWith(QStringLiteral(" (deleted)")) ? QString() : path;
}

struct ActionPhrase {
    const char* actionId;
    const char* phrase;
    const char* icon;
    const char* tint;
};

constexpr ActionPhrase kKnownActions[] = {
    {"org.freedesktop.packagekit.package-install",           "install software",                "system-software-install",    "green"},
    {"org.freedesktop.packagekit.package-install-untrusted", "install untrusted software",      "system-software-install",    "green"},
    {"org.freedesktop.packagekit.package-remove",            "remove software",                 "system-software-install",    "green"},
    {"org.freedesktop.packagekit.package-reinstall",         "reinstall software",              "system-software-install",    "green"},
    {"org.freedesktop.packagekit.package-downgrade",         "downgrade software",              "system-software-install",    "amber"},
    {"org.freedesktop.packagekit.system-update",             "update software",                 "system-software-update",     "green"},
    {"org.freedesktop.packagekit.upgrade-system",            "upgrade the operating system",    "system-software-update",     "green"},
    {"org.freedesktop.packagekit.system-sources-refresh",    "refresh software sources",        "system-software-update",     "green"},
    {"org.freedesktop.packagekit.system-sources-configure",  "change software repositories",    "system-software-update",     "neutral"},
    {"io.tinexus.updates.refresh",                           "check for system updates",        "system-software-update",     "green"},
    {"io.tinexus.updates.upgrade",                           "install system updates",          "system-software-update",     "green"},
    {"io.tinexus.users.manage",                              "manage local user accounts",      "system-users",               "neutral"},
    {"org.freedesktop.timedate1.set-time",                   "change date and time",            "clock",                      "neutral"},
    {"org.freedesktop.timedate1.set-timezone",               "change the timezone",             "clock",                      "neutral"},
    {"org.freedesktop.timedate1.set-ntp",                    "change automatic time sync",      "clock",                      "neutral"},
    {"org.freedesktop.hostname1.set-hostname",               "change the device name",          "preferences-system",         "neutral"},
    {"org.freedesktop.locale1.set-locale",                   "change system language",          "preferences-system",         "neutral"},
    {"org.freedesktop.NetworkManager.settings.modify.system","modify system network settings",  "preferences-system-network", "neutral"},
    {"org.freedesktop.systemd1.manage-units",                "manage system services",          "preferences-system",         "neutral"},
    {"org.freedesktop.udisks2.filesystem-mount-system",      "mount a filesystem",              "polkit-shield-lock",         "accent"},
    {"org.freedesktop.udisks2.filesystem-mount",             "mount a filesystem",              "polkit-shield-lock",         "accent"},
    {"org.freedesktop.udisks2.modify-device",                "modify a storage device",         "polkit-shield-lock",         "amber"},
    {"com.github.calamares.calamares.pkexec.run",            "install the operating system",    "polkit-shield-lock",         "accent"},
};

const ActionPhrase* findKnownAction(const QString& actionId) {
    for (const auto& entry : kKnownActions) {
        if (actionId == QLatin1String(entry.actionId)) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

bool parseProcStatStartTime(const QByteArray& statContents, quint64& startTimeOut) {
    // Field 2 is comm in parentheses and may contain spaces or nested parens.
    const qsizetype closeParen = statContents.lastIndexOf(')');
    if (closeParen < 0 || closeParen + 2 >= statContents.size()) return false;
    const QByteArray rest = statContents.mid(closeParen + 2).trimmed();
    const QList<QByteArray> fields = rest.split(' ');
    // Field 3 (state) is fields[0], so field 22 (starttime) is fields[19].
    if (fields.size() <= 19) return false;
    bool ok = false;
    const quint64 val = fields[19].toULongLong(&ok);
    if (!ok || val == 0) return false;
    startTimeOut = val;
    return true;
}

bool isInterpreterOrWrapper(const QString& canonicalExePath) {
    if (canonicalExePath.isEmpty()) return true;
    const QString base = QFileInfo(canonicalExePath).fileName().toLower();

    static const QStringList kExact = {
        QStringLiteral("sh"), QStringLiteral("bash"), QStringLiteral("dash"),
        QStringLiteral("ash"), QStringLiteral("zsh"), QStringLiteral("csh"),
        QStringLiteral("tcsh"), QStringLiteral("ksh"), QStringLiteral("fish"),
        QStringLiteral("env"), QStringLiteral("pkexec"), QStringLiteral("sudo"),
        QStringLiteral("su"), QStringLiteral("doas"), QStringLiteral("xargs"),
        QStringLiteral("strace"), QStringLiteral("gdb"), QStringLiteral("awk"),
        QStringLiteral("gawk"), QStringLiteral("mawk"), QStringLiteral("sed"),
        QStringLiteral("tclsh"), QStringLiteral("wish"),
    };
    if (kExact.contains(base)) return true;

    static const QRegularExpression kVersioned(
        QStringLiteral("^(python|perl|ruby|node|nodejs|php|lua|deno|bun|pwsh|powershell)([0-9]+(\\.[0-9]+)*)?$"));
    return kVersioned.match(base).hasMatch();
}

QString extractAbsoluteDesktopExecPath(const QString& execLine) {
    const QString s = execLine.trimmed();
    if (s.isEmpty()) return {};

    QString token;
    if (s.startsWith(QLatin1Char('"'))) {
        bool escaped = false;
        for (qsizetype i = 1; i < s.size(); ++i) {
            const QChar ch = s[i];
            if (escaped) {
                token.append(ch);
                escaped = false;
            } else if (ch == QLatin1Char('\\')) {
                escaped = true;
            } else if (ch == QLatin1Char('"')) {
                break;
            } else {
                token.append(ch);
            }
        }
    } else {
        const qsizetype sp = s.indexOf(QRegularExpression(QStringLiteral("\\s")));
        token = (sp >= 0) ? s.left(sp) : s;
    }

    if (token.isEmpty() || !token.startsWith(QLatin1Char('/'))) return {};
    if (token.contains(QStringLiteral(".."))) return {};
    return token;
}

CallerInfo verifyCallerPid(qint64 pid, const CallerVerifyOptions& opts) {
    CallerInfo info;
    info.pid = pid;

    if (pid <= 1) {
        info.rejectReason = QStringLiteral("missing or invalid subject PID");
        return info;
    }

    const QString pidDir = opts.procRoot + QLatin1Char('/') + QString::number(pid);
    QByteArray statBefore;
    if (!readFileBytes(pidDir + QStringLiteral("/stat"), statBefore)) {
        info.rejectReason = QStringLiteral("process exited");
        return info;
    }

    quint64 startBefore = 0;
    if (!parseProcStatStartTime(statBefore, startBefore)) {
        info.rejectReason = QStringLiteral("unreadable process start time");
        return info;
    }
    info.startTime = startBefore;

    const QString rawExe = stripDeletedSuffix(readSymlinkTarget(pidDir + QStringLiteral("/exe")));
    if (rawExe.isEmpty() || !rawExe.startsWith(QLatin1Char('/'))) {
        info.rejectReason = QStringLiteral("unreadable executable path");
        return info;
    }

    const QString canonicalExe = opts.skipRealpathForExe ? rawExe : resolveCanonicalPath(rawExe);
    if (canonicalExe.isEmpty()) {
        info.rejectReason = QStringLiteral("executable cannot be resolved");
        return info;
    }
    info.exePath = canonicalExe;

    if (isInterpreterOrWrapper(canonicalExe)) {
        info.kind = CallerKind::ShellOrScript;
        info.rejectReason = QStringLiteral("caller is a shell, script interpreter, or wrapper");
        return info;
    }

    struct stat st{};
    const QByteArray exeEnc = QFile::encodeName(canonicalExe);
    if (::stat(exeEnc.constData(), &st) != 0) {
        info.rejectReason = QStringLiteral("executable stat failed");
        return info;
    }
    if (!S_ISREG(st.st_mode)) {
        info.rejectReason = QStringLiteral("executable is not a regular file");
        return info;
    }
    if (opts.enforceRootOwned && st.st_uid != opts.requiredOwnerUid) {
        info.kind = CallerKind::UnverifiedBinary;
        info.rejectReason = QStringLiteral("executable is not root-owned");
        return info;
    }
    if ((st.st_mode & S_IWOTH) != 0 || (st.st_mode & S_IWGRP) != 0) {
        info.kind = CallerKind::UnverifiedBinary;
        info.rejectReason = QStringLiteral("executable is group- or world-writable");
        return info;
    }

    // Re-check process start time before trusting the lookup (guards against PID reuse).
    QByteArray statAfter;
    quint64 startAfter = 0;
    if (!readFileBytes(pidDir + QStringLiteral("/stat"), statAfter) ||
        !parseProcStatStartTime(statAfter, startAfter) ||
        startAfter != startBefore) {
        info.rejectReason = QStringLiteral("process changed during verification");
        return info;
    }

    // Scan ONLY system /usr/share/applications — never ~/.local/share/applications.
    QDir sysApps(opts.systemApplicationsDir);
    if (!sysApps.exists()) {
        info.kind = CallerKind::UnverifiedBinary;
        info.rejectReason = QStringLiteral("system applications directory unavailable");
        return info;
    }

    const QStringList entries = sysApps.entryList(QStringList{QStringLiteral("*.desktop")},
                                                  QDir::Files | QDir::Readable);
    QList<DesktopCandidate> matches;
    for (const QString& fname : entries) {
        const QString fullPath = sysApps.filePath(fname);
        QFileInfo fi(fullPath);
        if (!fi.isFile() || fi.isHidden()) continue;
        DesktopCandidate cand;
        if (!parseDesktopEntryFile(fullPath, cand)) continue;
        const QString candCanon = opts.skipRealpathForExe ? cand.execPath : resolveCanonicalPath(cand.execPath);
        if (candCanon == canonicalExe) {
            matches.push_back(cand);
        }
    }

    if (matches.size() != 1) {
        info.kind = CallerKind::UnverifiedBinary;
        info.rejectReason = matches.isEmpty()
            ? QStringLiteral("no matching system desktop entry")
            : QStringLiteral("multiple ambiguous system desktop entries");
        return info;
    }

    // Final start-time check after directory scan.
    QByteArray statFinal;
    quint64 startFinal = 0;
    if (!readFileBytes(pidDir + QStringLiteral("/stat"), statFinal) ||
        !parseProcStatStartTime(statFinal, startFinal) ||
        startFinal != startBefore) {
        info.rejectReason = QStringLiteral("process exited or changed during verification");
        return info;
    }

    info.kind = CallerKind::VerifiedApp;
    info.appName = matches.first().name;
    info.appIcon = matches.first().icon;
    info.desktopFile = matches.first().filePath;
    return info;
}

ActionDisplay buildActionDisplay(const QString& actionId,
                                 const QString& polkitMessage,
                                 const QMap<QString, QString>& detailValues,
                                 const CallerInfo& caller) {
    ActionDisplay d;
    const QString fallbackMsg = polkitMessage.trimmed().isEmpty()
        ? QStringLiteral("Authentication is required to perform this action.")
        : polkitMessage.trimmed();

    d.commandText = detailValues.value(QStringLiteral("command_line")).trimmed();
    const QString rawProg = detailValues.value(QStringLiteral("program")).trimmed();
    if (!rawProg.isEmpty() && rawProg != d.commandText) {
        d.programText = rawProg;
    }
    if (d.commandText.isEmpty() && !rawProg.isEmpty()) {
        d.commandText = rawProg;
        d.programText.clear();
    }

    // Never infer or invent a package name from command_line; only show if polkit explicitly supplies one.
    const QString pkg = detailValues.value(QStringLiteral("package")).trimmed();
    const QString pkgName = detailValues.value(QStringLiteral("package_name")).trimmed();
    if (!pkg.isEmpty()) {
        d.targetPackageText = pkg;
    } else if (!pkgName.isEmpty()) {
        d.targetPackageText = pkgName;
    }

    if (caller.isVerifiedApp()) {
        d.appStatusText = QStringLiteral("%1 (%2)").arg(caller.appName, caller.exePath);
    } else if (caller.kind == CallerKind::ShellOrScript) {
        d.appStatusText = QStringLiteral("shell or script");
    } else {
        d.appStatusText = QStringLiteral("not identified");
    }

    if (actionId == QStringLiteral("org.freedesktop.policykit.exec")) {
        d.isCommandPrompt = true;
        d.headerTitle = QStringLiteral("Run a command as administrator");
        d.subtitle = (caller.kind == CallerKind::ShellOrScript)
            ? QStringLiteral("Requested from a shell or script.\nAllow only if you started it.")
            : QStringLiteral("Allow only if you started this action.");
        d.categoryIcon = QStringLiteral("dialog-warning");
        d.categoryTint = QStringLiteral("amber");
        d.allowButtonText = QStringLiteral("Run");
        d.commandMissing = d.commandText.isEmpty();
        return d;
    }

    const ActionPhrase* known = findKnownAction(actionId);
    d.allowButtonText = QStringLiteral("Allow");

    if (caller.isVerifiedApp()) {
        if (known) {
            d.headerTitle = QStringLiteral("%1 wants to %2").arg(caller.appName, QLatin1String(known->phrase));
            d.subtitle = QStringLiteral("Enter your password to allow this.");
            d.categoryIcon = QString::fromLatin1(known->icon);
            d.categoryTint = QString::fromLatin1(known->tint);
        } else {
            d.headerTitle = QStringLiteral("%1 is asking for permission").arg(caller.appName);
            d.subtitle = fallbackMsg;
            d.categoryIcon = QStringLiteral("polkit-shield-lock");
            d.categoryTint = QStringLiteral("neutral");
        }
    } else {
        d.headerTitle = QStringLiteral("Authentication required");
        d.subtitle = fallbackMsg;
        d.categoryIcon = known ? QString::fromLatin1(known->icon) : QStringLiteral("polkit-shield-lock");
        d.categoryTint = QStringLiteral("accent");
    }

    return d;
}

} // namespace tinexus::polkit
