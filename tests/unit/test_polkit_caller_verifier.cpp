// SPDX-License-Identifier: GPL-2.0-or-later
#include "PolkitCallerVerifier.hpp"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace tinexus::polkit;

namespace {

void writeFile(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p);
    assert(out.is_open());
    out << content;
}

void makeFakeProc(const fs::path& procRoot, int pid, const std::string& comm,
                  quint64 startTime, const fs::path& exeTarget) {
    const fs::path dir = procRoot / std::to_string(pid);
    fs::create_directories(dir);
    // Format: pid (comm) state ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime cutime cstime priority nice num_threads itrealvalue starttime ...
    std::string stat = std::to_string(pid) + " (" + comm + ") S";
    for (int i = 4; i <= 21; ++i) stat += " 0";
    stat += " " + std::to_string(startTime) + " 0 0\n";
    writeFile(dir / "stat", stat);
    const fs::path exeLink = dir / "exe";
    std::error_code ec;
    fs::remove(exeLink, ec);
    fs::create_symlink(exeTarget, exeLink, ec);
    assert(!ec);
}

void test_stat_parser_handles_spaces_and_parens() {
    quint64 st = 0;
    const QByteArray sample = "12345 (my (weird) app) S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 987654 0 0\n";
    assert(parseProcStatStartTime(sample, st));
    assert(st == 987654);

    assert(!parseProcStatStartTime("bad stat line", st));
    assert(!parseProcStatStartTime("1 (x) S 0 0\n", st));
}

void test_desktop_exec_parser() {
    assert(extractAbsoluteDesktopExecPath("/usr/bin/tinexus-settings-ui") == "/usr/bin/tinexus-settings-ui");
    assert(extractAbsoluteDesktopExecPath("/usr/bin/tinexus-app-installer --install %f") == "/usr/bin/tinexus-app-installer");
    assert(extractAbsoluteDesktopExecPath("\"/usr/bin/my app\" --flag") == "/usr/bin/my app");
    assert(extractAbsoluteDesktopExecPath("tinexus-settings-ui").isEmpty());
    assert(extractAbsoluteDesktopExecPath("./relative-bin").isEmpty());
    assert(extractAbsoluteDesktopExecPath("/usr/bin/../bin/foo").isEmpty());
}

void test_user_local_desktop_spoof_rejected(const fs::path& tmpHome, const fs::path& procRoot, const fs::path& sysApps) {
    // Plant a convincing fake .desktop in ~/.local/share/applications matching our test binary.
    const fs::path bin = tmpHome / "fake-app";
    writeFile(bin, "#!/bin/sh\n");
    ::chmod(bin.c_str(), 0755);

    const fs::path userApps = tmpHome / ".local" / "share" / "applications";
    writeFile(userApps / "settings-spoof.desktop",
              "[Desktop Entry]\nType=Application\nName=Settings\nIcon=tinexus-settings\nExec=" + bin.string() + "\n");

    // Ensure HOME points at our temp folder (never real user home).
    ::setenv("HOME", tmpHome.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (tmpHome / ".local" / "share").c_str(), 1);

    makeFakeProc(procRoot, 4001, "fake-app", 11111, bin);

    CallerVerifyOptions opts;
    opts.procRoot = QString::fromStdString(procRoot.string());
    opts.systemApplicationsDir = QString::fromStdString(sysApps.string());
    opts.enforceRootOwned = false; // Isolate specifically the .desktop directory rule
    opts.skipRealpathForExe = false;

    const CallerInfo res = verifyCallerPid(4001, opts);
    assert(!res.isVerifiedApp());
    assert(res.appName.isEmpty());
    assert(res.appIcon.isEmpty());
}

void test_non_root_and_writable_rejected(const fs::path& tmpRoot, const fs::path& procRoot, const fs::path& sysApps) {
    const fs::path bin = tmpRoot / "user-owned-bin";
    writeFile(bin, "binary");
    ::chmod(bin.c_str(), 0755);
    writeFile(sysApps / "user-owned.desktop",
              "[Desktop Entry]\nType=Application\nName=Fake System App\nIcon=app\nExec=" + bin.string() + "\n");
    makeFakeProc(procRoot, 4002, "user-owned-bin", 22222, bin);

    // Default enforceRootOwned=true, requiredOwnerUid=0 must reject a non-root file.
    if (::geteuid() != 0) {
        CallerVerifyOptions strictOpts;
        strictOpts.procRoot = QString::fromStdString(procRoot.string());
        strictOpts.systemApplicationsDir = QString::fromStdString(sysApps.string());
        strictOpts.enforceRootOwned = true;
        strictOpts.requiredOwnerUid = 0;

        const CallerInfo res = verifyCallerPid(4002, strictOpts);
        assert(!res.isVerifiedApp());
        assert(res.kind == CallerKind::UnverifiedBinary);
        assert(res.rejectReason.contains("root-owned"));
    }

    // World-writable binary must always be rejected even when owner check matches.
    const fs::path wbin = tmpRoot / "writable-bin";
    writeFile(wbin, "binary");
    ::chmod(wbin.c_str(), 0777);
    writeFile(sysApps / "writable.desktop",
              "[Desktop Entry]\nType=Application\nName=Writable App\nIcon=app\nExec=" + wbin.string() + "\n");
    makeFakeProc(procRoot, 4003, "writable-bin", 33333, wbin);

    CallerVerifyOptions opts;
    opts.procRoot = QString::fromStdString(procRoot.string());
    opts.systemApplicationsDir = QString::fromStdString(sysApps.string());
    opts.enforceRootOwned = true;
    opts.requiredOwnerUid = ::geteuid();

    const CallerInfo wres = verifyCallerPid(4003, opts);
    assert(!wres.isVerifiedApp());
    assert(wres.rejectReason.contains("writable"));
}

void test_interpreter_callers_rejected(const fs::path& procRoot, const fs::path& sysApps) {
    assert(isInterpreterOrWrapper("/usr/bin/bash"));
    assert(isInterpreterOrWrapper("/usr/bin/sh"));
    assert(isInterpreterOrWrapper("/usr/bin/python3.14"));
    assert(isInterpreterOrWrapper("/usr/bin/perl"));
    assert(isInterpreterOrWrapper("/usr/bin/node"));
    assert(isInterpreterOrWrapper("/usr/bin/pkexec"));
    assert(!isInterpreterOrWrapper("/usr/bin/tinexus-settings-ui"));

    int pid = 4100;
    for (const char* interp : {"/usr/bin/bash", "/usr/bin/sh", "/usr/bin/python3"}) {
        if (!fs::exists(interp)) continue;
        makeFakeProc(procRoot, pid, "interp", 44444, interp);
        CallerVerifyOptions opts;
        opts.procRoot = QString::fromStdString(procRoot.string());
        opts.systemApplicationsDir = QString::fromStdString(sysApps.string());
        const CallerInfo res = verifyCallerPid(pid, opts);
        assert(!res.isVerifiedApp());
        assert(res.kind == CallerKind::ShellOrScript);
        assert(res.appName.isEmpty());
        ++pid;
    }
}

void test_exited_and_ambiguous_rejected(const fs::path& tmpRoot, const fs::path& procRoot, const fs::path& sysApps) {
    // Exited process (PID directory missing).
    CallerVerifyOptions opts;
    opts.procRoot = QString::fromStdString(procRoot.string());
    opts.systemApplicationsDir = QString::fromStdString(sysApps.string());
    opts.enforceRootOwned = true;
    opts.requiredOwnerUid = ::geteuid();

    const CallerInfo missing = verifyCallerPid(999999, opts);
    assert(!missing.isVerifiedApp());
    assert(missing.kind == CallerKind::Unknown);

    // Deleted executable symlink target rejected.
    makeFakeProc(procRoot, 4200, "gone", 55555, "/tmp/nonexistent-bin (deleted)");
    const CallerInfo deleted = verifyCallerPid(4200, opts);
    assert(!deleted.isVerifiedApp());

    // Ambiguous duplicate .desktop files matching the same binary must be rejected.
    const fs::path dupBin = tmpRoot / "dup-app";
    writeFile(dupBin, "binary");
    ::chmod(dupBin.c_str(), 0755);
    writeFile(sysApps / "dup1.desktop",
              "[Desktop Entry]\nType=Application\nName=App One\nIcon=one\nExec=" + dupBin.string() + "\n");
    writeFile(sysApps / "dup2.desktop",
              "[Desktop Entry]\nType=Application\nName=App Two\nIcon=two\nExec=" + dupBin.string() + " --alt\n");
    makeFakeProc(procRoot, 4201, "dup-app", 66666, dupBin);
    const CallerInfo dupRes = verifyCallerPid(4201, opts);
    assert(!dupRes.isVerifiedApp());
    assert(dupRes.rejectReason.contains("ambiguous"));
}

void test_valid_unique_match_and_display(const fs::path& tmpRoot, const fs::path& procRoot, const fs::path& sysApps) {
    const fs::path okBin = tmpRoot / "verified-app";
    writeFile(okBin, "binary");
    ::chmod(okBin.c_str(), 0755);
    writeFile(sysApps / "verified-app.desktop",
              "[Desktop Entry]\nType=Application\nName=App Installer\nIcon=system-software-install\nNoDisplay=true\nExec=" + okBin.string() + " --install %f\n");
    makeFakeProc(procRoot, 4300, "verified-app", 77777, okBin);

    CallerVerifyOptions opts;
    opts.procRoot = QString::fromStdString(procRoot.string());
    opts.systemApplicationsDir = QString::fromStdString(sysApps.string());
    opts.enforceRootOwned = true;
    opts.requiredOwnerUid = ::geteuid();

    const CallerInfo ok = verifyCallerPid(4300, opts);
    assert(ok.isVerifiedApp());
    assert(ok.appName == "App Installer");
    assert(ok.appIcon == "system-software-install");

    // Verified app + mapped PackageKit action
    const ActionDisplay d1 = buildActionDisplay(
        "org.freedesktop.packagekit.package-remove",
        "Authentication is required to remove software",
        {},
        ok);
    assert(!d1.isCommandPrompt);
    assert(d1.headerTitle == "App Installer wants to remove software");
    assert(d1.allowButtonText == "Allow");
    assert(d1.categoryTint == "green");
    assert(d1.targetPackageText.isEmpty());

    // Never invent a target package from command_line
    const QString longCmd = "/usr/bin/systemctl restart bluetooth.service --some-very-long-option=" + QString(260, QLatin1Char('x'));
    CallerInfo shellCaller;
    shellCaller.kind = CallerKind::ShellOrScript;
    const ActionDisplay dCmd = buildActionDisplay(
        "org.freedesktop.policykit.exec",
        "Authentication is required to run a program as another user",
        {{"command_line", longCmd}},
        shellCaller);
    assert(dCmd.isCommandPrompt);
    assert(dCmd.allowButtonText == "Run");
    assert(dCmd.commandText == longCmd); // Full command preserved, never truncated
    assert(dCmd.targetPackageText.isEmpty());
    assert(!dCmd.commandMissing);

    // Command missing (live polkitd 127 case when only subject-pid/caller-pid arrive)
    const ActionDisplay dNoCmd = buildActionDisplay(
        "org.freedesktop.policykit.exec",
        "Authentication is required to run a program as another user",
        {},
        shellCaller);
    assert(dNoCmd.isCommandPrompt);
    assert(dNoCmd.commandMissing);
    assert(dNoCmd.commandText.isEmpty());

    // Only show package when polkit explicitly provides it
    const ActionDisplay dPkg = buildActionDisplay(
        "org.freedesktop.packagekit.package-install",
        "Authentication is required to install software",
        {{"package", "example-pkg"}},
        ok);
    assert(dPkg.targetPackageText == "example-pkg");

    // Unverified caller falls back to generic shield + polkit message
    CallerInfo unknown;
    const ActionDisplay dUnk = buildActionDisplay(
        "org.freedesktop.udisks2.filesystem-mount-system",
        "Authentication is required to mount the filesystem",
        {},
        unknown);
    assert(dUnk.headerTitle == "Authentication required");
    assert(dUnk.subtitle == "Authentication is required to mount the filesystem");
    assert(dUnk.appStatusText == "not identified");
    assert(dUnk.categoryTint == "accent");

    // New Tinexus update actions map cleanly
    const ActionDisplay dRef = buildActionDisplay("io.tinexus.updates.refresh", "msg", {}, ok);
    assert(dRef.headerTitle == "App Installer wants to check for system updates");
    const ActionDisplay dUpg = buildActionDisplay("io.tinexus.updates.upgrade", "msg", {}, ok);
    assert(dUpg.headerTitle == "App Installer wants to install system updates");
}

} // namespace

int main() {
    const fs::path tmpRoot = fs::temp_directory_path() / ("tinexus_polkit_verify_" + std::to_string(::getpid()));
    const fs::path tmpHome = tmpRoot / "home";
    const fs::path procRoot = tmpRoot / "proc";
    const fs::path sysApps = tmpRoot / "sys_apps";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpHome, ec);
    fs::create_directories(procRoot, ec);
    fs::create_directories(sysApps, ec);

    test_stat_parser_handles_spaces_and_parens();
    test_desktop_exec_parser();
    test_user_local_desktop_spoof_rejected(tmpHome, procRoot, sysApps);
    test_non_root_and_writable_rejected(tmpRoot, procRoot, sysApps);
    test_interpreter_callers_rejected(procRoot, sysApps);
    test_exited_and_ambiguous_rejected(tmpRoot, procRoot, sysApps);
    test_valid_unique_match_and_display(tmpRoot, procRoot, sysApps);

    fs::remove_all(tmpRoot, ec);
    std::cout << "[PASS] All PolkitCallerVerifier unit and spoof tests passed.\n";
    return 0;
}
