// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "SubprocessHelper.hpp"
#include <string>

namespace tinexus::app_installer {

// Minimum PackageKit version containing the CVE-2026-41651 fix on Ubuntu 26.04
// (resolute-security 1.3.4-3ubuntu1, LP: #2148512; strict dpkg version comparison only).
// Note: 1.3.4-3ubuntu1.1 (LP: #2148474) separately fixed allow_deps=false on RemovePackages.
inline constexpr const char* kMinPackageKitVersion = "1.3.4-3ubuntu1";

struct PackageKitGateResult {
    bool allowed{false};
    std::string installed_version;
    std::string reason;
};

inline std::string trim_version(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    return s.substr(start);
}

inline PackageKitGateResult check_packagekit_version_string(const std::string& raw_version) {
    PackageKitGateResult out;
    out.installed_version = trim_version(raw_version);
    if (out.installed_version.empty()) {
        out.allowed = false;
        out.reason = "PackageKit is not installed. Installing .deb packages requires PackageKit "
                     "version " + std::string(kMinPackageKitVersion) + " or newer (CVE-2026-41651 fix).";
        return out;
    }

    const auto cmp = run_argv({
        "/usr/bin/dpkg", "--compare-versions",
        out.installed_version, "ge", kMinPackageKitVersion
    });
    if (cmp.started && cmp.exit_code == 0) {
        out.allowed = true;
        return out;
    }

    out.allowed = false;
    out.reason = "PackageKit " + out.installed_version + " is older than " +
                 std::string(kMinPackageKitVersion) +
                 ", which fixes CVE-2026-41651. Update PackageKit before installing .deb files.";
    return out;
}

inline PackageKitGateResult check_host_packagekit_cve_gate() {
    const auto q = run_argv({
        "/usr/bin/dpkg-query", "-W", "-f=${Status}\t${Version}\n", "packagekit"
    });
    if (!q.started || q.exit_code != 0) {
        return check_packagekit_version_string("");
    }
    const auto tab = q.stdout_data.find('\t');
    if (tab == std::string::npos) {
        return check_packagekit_version_string("");
    }
    const std::string status = q.stdout_data.substr(0, tab);
    if (status.find("install ok installed") == std::string::npos) {
        return check_packagekit_version_string("");
    }
    return check_packagekit_version_string(q.stdout_data.substr(tab + 1));
}

} // namespace tinexus::app_installer
