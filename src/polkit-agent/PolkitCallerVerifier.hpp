// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <sys/types.h>

namespace tinexus::polkit {

enum class CallerKind {
    Unknown,
    VerifiedApp,
    ShellOrScript,
    UnverifiedBinary,
};

struct CallerInfo {
    CallerKind kind{CallerKind::Unknown};
    qint64 pid{0};
    quint64 startTime{0};
    QString exePath;
    QString appName;
    QString appIcon;
    QString desktopFile;
    QString rejectReason;

    bool isVerifiedApp() const { return kind == CallerKind::VerifiedApp; }
};

struct CallerVerifyOptions {
    QString procRoot{QStringLiteral("/proc")};
    QString systemApplicationsDir{QStringLiteral("/usr/share/applications")};
    bool enforceRootOwned{true};
    uid_t requiredOwnerUid{0};
    bool skipRealpathForExe{false};
};

struct PkexecCmdlineInfo {
    bool valid{false};
    QString targetUser;        // "root" by default, or --user <name>
    QString program;           // escaped program path/name
    QStringList escapedArgs;   // each element is one escaped argv token (index 0 = program)
    QString formattedCommand;  // full single-string escaped command with clear boundaries
    QString failReason;
};

struct ActionDisplay {
    bool isCommandPrompt{false};
    QString headerTitle;
    QString subtitle;
    QString categoryIcon;
    QString categoryTint; // "green" | "neutral" | "amber" | "accent"
    QString allowButtonText;
    QString appStatusText;
    QString commandText;
    QStringList commandArgs;
    QString targetUserText;
    QString programText;
    QString targetPackageText;
    bool commandMissing{false};
    QString commandFailReason;
};

// Reads starttime (field 22) from a /proc/<pid>/stat file safely.
bool parseProcStatStartTime(const QByteArray& statContents, quint64& startTimeOut);

// Reads effective UID (column 2 of Uid:) from a /proc/<pid>/status file safely.
bool parseProcStatusEffectiveUid(const QByteArray& statusContents, uid_t& euidOut);

// Escapes control characters, bidi overrides, backslashes, and quotes so nothing can be hidden.
QString escapeCommandToken(const QByteArray& rawBytes);

// Reads and validates /proc/<callerPid>/cmdline for org.freedesktop.policykit.exec ONLY.
// Requires effective UID == requiredOwnerUid (0 in production), comm == "pkexec",
// and unchanged process start time before and after reading.
PkexecCmdlineInfo readPkexecCmdline(qint64 callerPid, const CallerVerifyOptions& opts = {});

// Returns true when canonicalExePath is a known shell/script interpreter or wrapper.
bool isInterpreterOrWrapper(const QString& canonicalExePath);

// Extracts the absolute executable path (first token) from a .desktop Exec= value.
QString extractAbsoluteDesktopExecPath(const QString& execLine);

// Verifies the caller PID strictly. NEVER reads ~/.local/share/applications.
CallerInfo verifyCallerPid(qint64 pid, const CallerVerifyOptions& opts = {});

// Selects the index of the current user's identity from polkit's list (never relying on
// static glibc getpwuid() buffers). Matches unix-user:<name> or unix-user:<uid>; falls back to 0.
qsizetype choosePolkitIdentityIndex(const QStringList& identityStrings,
                                    const QString& currentUserName,
                                    uid_t currentUid);

// Builds honest user-facing dialog presentation strings from polkit inputs + verified caller.
// Never invents a target package name unless polkit details explicitly provide one.
ActionDisplay buildActionDisplay(const QString& actionId,
                                 const QString& polkitMessage,
                                 const QMap<QString, QString>& detailValues,
                                 const CallerInfo& caller,
                                 const PkexecCmdlineInfo* pkexecCmd = nullptr);

} // namespace tinexus::polkit
