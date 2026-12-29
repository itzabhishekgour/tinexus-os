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

constexpr qint64 kMaxCmdlineBytes = 131072; // 128 KiB cap; reject larger so nothing is silently cut

bool readFileBytes(const QString& path, QByteArray& out, qint64 maxBytes = 65536) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = f.read(maxBytes);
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

bool isBidiOrInvisibleFormat(char32_t cp) {
    return (cp >= 0x200B && cp <= 0x200F) || // ZWSP, ZWNJ, ZWJ, LRM, RLM
           (cp >= 0x202A && cp <= 0x202E) || // LRE, RLE, PDF, LRO, RLO
           (cp >= 0x2060 && cp <= 0x2069) || // word joiner, bidi isolates
           cp == 0xFEFF;                     // BOM / ZWNBSP
}

bool needsQuoting(const QString& s) {
    if (s.isEmpty()) return true;
    for (const QChar ch : s) {
        if (ch.isSpace() || ch == QLatin1Char('"') || ch == QLatin1Char('\'') || ch == QLatin1Char('\\')) {
            return true;
        }
    }
    return false;
}

QString quoteIfNeeded(const QString& escapedToken, bool hadEscapedSpecial) {
    if (!hadEscapedSpecial && !needsQuoting(escapedToken)) {
        return escapedToken;
    }
    QString quoted;
    quoted.reserve(escapedToken.size() + 4);
    quoted.append(QLatin1Char('"'));
    for (const QChar ch : escapedToken) {
        if (ch == QLatin1Char('"')) {
            quoted.append(QStringLiteral("\\\""));
        } else {
            quoted.append(ch);
        }
    }
    quoted.append(QLatin1Char('"'));
    return quoted;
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

bool parseProcStatusName(const QByteArray& statusContents, QString& nameOut) {
    const QList<QByteArray> lines = statusContents.split('\n');
    for (const QByteArray& raw : lines) {
        if (raw.startsWith("Name:")) {
            nameOut = QString::fromUtf8(raw.mid(5)).trimmed();
            return !nameOut.isEmpty();
        }
    }
    return false;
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
    const qsizetype closeParen = statContents.lastIndexOf(')');
    if (closeParen < 0 || closeParen + 2 >= statContents.size()) return false;
    const QByteArray rest = statContents.mid(closeParen + 2).trimmed();
    const QList<QByteArray> fields = rest.split(' ');
    if (fields.size() <= 19) return false;
    bool ok = false;
    const quint64 val = fields[19].toULongLong(&ok);
    if (!ok || val == 0) return false;
    startTimeOut = val;
    return true;
}

bool parseProcStatusEffectiveUid(const QByteArray& statusContents, uid_t& euidOut) {
    const QList<QByteArray> lines = statusContents.split('\n');
    for (const QByteArray& raw : lines) {
        if (!raw.startsWith("Uid:")) continue;
        const QStringList parts = QString::fromLatin1(raw.mid(4)).trimmed()
                                      .split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        // Format: Real Effective Saved FS
        if (parts.size() < 2) return false;
        bool ok = false;
        const ulong euid = parts[1].toULong(&ok);
        if (!ok) return false;
        euidOut = static_cast<uid_t>(euid);
        return true;
    }
    return false;
}

QString escapeCommandToken(const QByteArray& rawBytes) {
    QString out;
    out.reserve(rawBytes.size() + 8);

    // Check raw bytes first for invalid UTF-8 and ASCII control bytes.
    const QString decoded = QString::fromUtf8(rawBytes);
    if (decoded.toUtf8() != rawBytes) {
        // Fallback byte-by-byte so invalid UTF-8 can never hide bytes.
        for (char c : rawBytes) {
            const auto b = static_cast<unsigned char>(c);
            if (b == '\\') out.append(QStringLiteral("\\\\"));
            else if (b == '\n') out.append(QStringLiteral("\\n"));
            else if (b == '\r') out.append(QStringLiteral("\\r"));
            else if (b == '\t') out.append(QStringLiteral("\\t"));
            else if (b == '\b') out.append(QStringLiteral("\\b"));
            else if (b == '\f') out.append(QStringLiteral("\\f"));
            else if (b == '\v') out.append(QStringLiteral("\\v"));
            else if (b >= 0x20 && b <= 0x7e) out.append(QLatin1Char(static_cast<char>(b)));
            else out.append(QStringLiteral("\\x%1").arg(b, 2, 16, QLatin1Char('0')));
        }
        return out;
    }

    const auto ucs4 = decoded.toUcs4();
    for (char32_t cp : ucs4) {
        if (cp == U'\\') out.append(QStringLiteral("\\\\"));
        else if (cp == U'\n') out.append(QStringLiteral("\\n"));
        else if (cp == U'\r') out.append(QStringLiteral("\\r"));
        else if (cp == U'\t') out.append(QStringLiteral("\\t"));
        else if (cp == U'\b') out.append(QStringLiteral("\\b"));
        else if (cp == U'\f') out.append(QStringLiteral("\\f"));
        else if (cp == U'\v') out.append(QStringLiteral("\\v"));
        else if (cp < 0x20 || cp == 0x7F) {
            out.append(QStringLiteral("\\x%1").arg(static_cast<unsigned int>(cp), 2, 16, QLatin1Char('0')));
        } else if (isBidiOrInvisibleFormat(cp) || (cp >= 0x80 && cp <= 0x9F)) {
            out.append(QStringLiteral("\\u%1").arg(static_cast<unsigned int>(cp), 4, 16, QLatin1Char('0')));
        } else {
            out.append(QString::fromUcs4(&cp, 1));
        }
    }
    return out;
}

PkexecCmdlineInfo readPkexecCmdline(qint64 callerPid, const CallerVerifyOptions& opts) {
    PkexecCmdlineInfo info;
    if (callerPid <= 1) {
        info.failReason = QStringLiteral("missing or invalid pkexec caller PID");
        return info;
    }

    const QString pidDir = opts.procRoot + QLatin1Char('/') + QString::number(callerPid);

    QByteArray statBefore;
    quint64 startBefore = 0;
    if (!readFileBytes(pidDir + QStringLiteral("/stat"), statBefore) ||
        !parseProcStatStartTime(statBefore, startBefore)) {
        info.failReason = QStringLiteral("pkexec process is no longer available");
        return info;
    }

    QByteArray statusBefore;
    uid_t euidBefore = static_cast<uid_t>(-1);
    QString commName;
    if (!readFileBytes(pidDir + QStringLiteral("/status"), statusBefore) ||
        !parseProcStatusEffectiveUid(statusBefore, euidBefore) ||
        !parseProcStatusName(statusBefore, commName)) {
        info.failReason = QStringLiteral("could not verify pkexec process identity");
        return info;
    }
    if (opts.enforceRootOwned && euidBefore != opts.requiredOwnerUid) {
        info.failReason = QStringLiteral("pkexec caller is not running as root");
        return info;
    }
    if (commName != QStringLiteral("pkexec")) {
        info.failReason = QStringLiteral("caller process is not pkexec");
        return info;
    }

    // Read raw cmdline (read 1 extra byte to detect truncation cleanly).
    QFile cmdFile(pidDir + QStringLiteral("/cmdline"));
    if (!cmdFile.open(QIODevice::ReadOnly)) {
        info.failReason = QStringLiteral("could not read pkexec command line");
        return info;
    }
    const QByteArray rawCmd = cmdFile.read(kMaxCmdlineBytes + 1);
    cmdFile.close();
    if (rawCmd.isEmpty()) {
        info.failReason = QStringLiteral("pkexec command line is empty");
        return info;
    }
    if (rawCmd.size() > kMaxCmdlineBytes) {
        info.failReason = QStringLiteral("pkexec command line exceeds safe display limit");
        return info;
    }

    // Re-check effective UID and process start time after reading (guards against PID reuse).
    QByteArray statAfter;
    quint64 startAfter = 0;
    QByteArray statusAfter;
    uid_t euidAfter = static_cast<uid_t>(-1);
    if (!readFileBytes(pidDir + QStringLiteral("/stat"), statAfter) ||
        !parseProcStatStartTime(statAfter, startAfter) ||
        startAfter != startBefore ||
        !readFileBytes(pidDir + QStringLiteral("/status"), statusAfter) ||
        !parseProcStatusEffectiveUid(statusAfter, euidAfter) ||
        (opts.enforceRootOwned && euidAfter != opts.requiredOwnerUid)) {
        info.failReason = QStringLiteral("pkexec process changed while reading command");
        return info;
    }

    // Split strictly on NUL boundaries; strip only the single trailing NUL terminator.
    QByteArray trimmed = rawCmd;
    if (trimmed.endsWith('\0')) {
        trimmed.chop(1);
    }
    const QList<QByteArray> argvRaw = trimmed.split('\0');
    if (argvRaw.size() < 2) {
        info.failReason = QStringLiteral("pkexec command arguments are missing");
        return info;
    }

    // Parse pkexec options: [--version] [--help] [--disable-internal-agent] [--keep-cwd] [--user name] [--] PROG ARGS...
    QString targetUser = QStringLiteral("root");
    bool sawUser = false;
    qsizetype idx = 1;
    while (idx < argvRaw.size()) {
        const QByteArray& a = argvRaw[idx];
        if (a == "--") {
            ++idx;
            break;
        }
        if (a == "--keep-cwd" || a == "--disable-internal-agent") {
            ++idx;
            continue;
        }
        if (a == "--user") {
            if (sawUser || idx + 1 >= argvRaw.size()) {
                info.failReason = QStringLiteral("malformed pkexec --user option");
                return info;
            }
            targetUser = escapeCommandToken(argvRaw[idx + 1]);
            sawUser = true;
            idx += 2;
            continue;
        }
        if (a.startsWith("--user=")) {
            if (sawUser || a.size() <= 7) {
                info.failReason = QStringLiteral("malformed pkexec --user option");
                return info;
            }
            targetUser = escapeCommandToken(a.mid(7));
            sawUser = true;
            ++idx;
            continue;
        }
        if (a.startsWith("-")) {
            info.failReason = QStringLiteral("unrecognized pkexec option");
            return info;
        }
        break;
    }

    if (idx >= argvRaw.size() || argvRaw[idx].isEmpty()) {
        info.failReason = QStringLiteral("pkexec target program is missing");
        return info;
    }

    info.targetUser = targetUser;
    QStringList formattedParts;
    for (qsizetype i = idx; i < argvRaw.size(); ++i) {
        const QByteArray& rawArg = argvRaw[i];
        const QString escaped = escapeCommandToken(rawArg);
        const bool hadEscapedSpecial = (escaped != QString::fromUtf8(rawArg));
        if (i == idx) {
            info.program = escaped;
        }
        info.escapedArgs.push_back(escaped);
        formattedParts.push_back(quoteIfNeeded(escaped, hadEscapedSpecial));
    }

    info.formattedCommand = formattedParts.join(QLatin1Char(' '));
    info.valid = true;
    return info;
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

qsizetype choosePolkitIdentityIndex(const QStringList& identityStrings,
                                    const QString& currentUserName,
                                    uid_t currentUid) {
    if (identityStrings.isEmpty()) return -1;
    const QString byName = currentUserName.isEmpty()
        ? QString()
        : (QStringLiteral("unix-user:") + currentUserName);
    const QString byUid = QStringLiteral("unix-user:") + QString::number(currentUid);
    for (qsizetype i = 0; i < identityStrings.size(); ++i) {
        const QString& id = identityStrings[i];
        if ((!byName.isEmpty() && id == byName) || id == byUid) {
            return i;
        }
    }
    return 0;
}

ActionDisplay buildActionDisplay(const QString& actionId,
                                 const QString& polkitMessage,
                                 const QMap<QString, QString>& detailValues,
                                 const CallerInfo& caller,
                                 const PkexecCmdlineInfo* pkexecCmd) {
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
        d.categoryIcon = QStringLiteral("dialog-warning");
        d.categoryTint = QStringLiteral("amber");
        d.allowButtonText = QStringLiteral("Run");

        if (pkexecCmd && pkexecCmd->valid) {
            d.commandText = pkexecCmd->formattedCommand;
            d.commandArgs = pkexecCmd->escapedArgs;
            d.programText = (pkexecCmd->escapedArgs.size() > 1) ? pkexecCmd->program : QString();
            d.targetUserText = pkexecCmd->targetUser;
        } else if (pkexecCmd && !pkexecCmd->valid) {
            d.commandFailReason = pkexecCmd->failReason;
        }

        if (!d.targetUserText.isEmpty() && d.targetUserText != QStringLiteral("root")) {
            d.headerTitle = QStringLiteral("Run a command as %1").arg(d.targetUserText);
        } else {
            d.headerTitle = QStringLiteral("Run a command as administrator");
        }
        d.subtitle = (caller.kind == CallerKind::ShellOrScript)
            ? QStringLiteral("Requested from a shell or script.\nAllow only if you started it.")
            : QStringLiteral("Allow only if you started this action.");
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
