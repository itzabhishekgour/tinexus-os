// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QMap>
#include <QString>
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

struct ActionDisplay {
    bool isCommandPrompt{false};
    QString headerTitle;
    QString subtitle;
    QString categoryIcon;
    QString categoryTint; // "green" | "neutral" | "amber" | "accent"
    QString allowButtonText;
    QString appStatusText;
    QString commandText;
    QString programText;
    QString targetPackageText;
    bool commandMissing{false};
    QString detailsSummary;
};

// Reads starttime (field 22) from a /proc/<pid>/stat file safely.
// Returns true on success and writes the monotonic clock-tick start time.
bool parseProcStatStartTime(const QByteArray& statContents, quint64& startTimeOut);

// Returns true when canonicalExePath is a known shell/script interpreter or wrapper.
bool isInterpreterOrWrapper(const QString& canonicalExePath);

// Extracts the absolute executable path (first token) from a .desktop Exec= value.
// Returns empty string for relative paths, bare names, or wrapper invocations.
QString extractAbsoluteDesktopExecPath(const QString& execLine);

// Verifies the caller PID strictly. NEVER reads ~/.local/share/applications.
// Production code must use the default options (root-owned, non-writable, /usr/share/applications).
CallerInfo verifyCallerPid(qint64 pid, const CallerVerifyOptions& opts = {});

// Builds honest user-facing dialog presentation strings from polkit inputs + verified caller.
// Never invents a target package name unless polkit details explicitly provide one.
ActionDisplay buildActionDisplay(const QString& actionId,
                                 const QString& polkitMessage,
                                 const QMap<QString, QString>& detailValues,
                                 const CallerInfo& caller);

} // namespace tinexus::polkit
