// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "AppPackageInspector.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace tinexus::app_installer {

struct InstalledAppRecord {
    std::string app_id;
    std::string name;
    std::string kind;          // "tar", "appimage", "deb"
    std::string version;
    std::string source_path;
    std::string app_dir;
    std::string desktop_file;
    std::string icon_file;
    std::string exec_path;
    std::string deb_package;
    uint64_t size_bytes{0};
    int64_t installed_at_epoch{0};
};

struct InstallResult {
    bool ok{false};
    bool cancelled{false};
    bool needs_exec_picker{false};
    std::string error;
    InstalledAppRecord record;
    std::filesystem::path extracted_dir; // populated for extract_only()
};

struct UninstallResult {
    bool ok{false};
    std::string error;
};

struct DebPackageMeta {
    bool installed{false};
    std::string status;
    bool essential{false};
    bool is_protected_flag{false};
    std::string priority;
    std::string section;
    std::string source;
    std::string version;
};

struct ProtectionVerdict {
    bool is_protected{false};
    std::string reason;
};

struct RemovalSimulationResult {
    bool ok{false};             // true iff simulation succeeded and ONLY target package would be removed
    bool refused_extra{false};  // true if simulation succeeded but would remove/install other packages
    std::vector<std::string> would_remove;
    std::vector<std::string> would_install;
    std::string reason;
};

struct InstallPlanResult {
    bool ok{false};             // true iff plan succeeded AND is safe (no protected target/upgrade, no remove, no downgrade)
    bool refused{false};        // true if policy/safety refused the plan
    bool parse_error{false};    // true if simulation failed or output could not be parsed
    std::vector<std::string> to_install;
    std::vector<std::string> to_upgrade;
    std::vector<std::string> to_remove;
    std::vector<std::string> to_downgrade;
    std::string reason;
};

struct OtherAppRecord {
    std::string desktop_id;
    std::string desktop_file;
    std::string name;
    std::string icon_file;
    std::string exec_cmd;
    std::string source_kind;    // "deb" | "manual"
    std::string deb_package;
    bool is_protected{false};
    std::string protected_reason;
    bool can_open{false};
    bool can_uninstall{false};
};

class UserAppStore {
public:
    static std::filesystem::path data_home();
    static std::filesystem::path apps_root();
    static std::filesystem::path manifests_dir();
    static std::filesystem::path deb_icons_dir();
    static std::filesystem::path desktop_dir();
    static std::filesystem::path icons_root();

    // Sweeps orphaned .staging-* directories left behind by a crash.
    static size_t sweep_orphan_staging_dirs();

    // Atomically installs a .tar.* archive or .AppImage strictly per-user (no root).
    // On failure, disk full, or cancel, leaves zero half-installed leftovers.
    static InstallResult install_user_package(
        const PackageInfo& info,
        const std::string& chosen_rel_exec = {},
        std::atomic<bool>* cancel = nullptr,
        const std::function<void(uint64_t done_bytes, uint64_t total_bytes, const std::string& current_file)>& progress = {},
        uint64_t simulated_free_bytes_override = UINT64_MAX);

    // Safe extract-only (no .desktop file, no manifest).
    static InstallResult extract_only(
        const std::filesystem::path& archive_path,
        const std::filesystem::path& destination_parent,
        std::atomic<bool>* cancel = nullptr,
        const std::function<void(uint64_t done_bytes, uint64_t total_bytes, const std::string& current_file)>& progress = {},
        uint64_t simulated_free_bytes_override = UINT64_MAX);

    // Record a .deb installed via PackageKit so Uninstall knows we added it.
    static bool record_deb_install(const PackageInfo& info, std::string& out_error);
    static bool remove_manifest_only(const std::string& app_id);

    // Enriches an older .deb manifest (name == package or missing icon) using already-installed
    // desktop/icon files without reinstalling or modifying system files.
    static void enrich_deb_record(InstalledAppRecord& rec,
                                  const std::vector<std::filesystem::path>& extra_data_roots = {});

    static std::vector<InstalledAppRecord> list_installed();
    static bool find_by_id_or_desktop(const std::string& id_or_desktop, InstalledAppRecord& out_record);
    static bool can_uninstall(const std::string& id_or_desktop);

    // Removes ONLY files tracked in the app's manifest (never touches foreign apps).
    static UninstallResult uninstall_user_app(const std::string& app_id);

    // Protection policy & read-only pre-password removal simulation for .deb apps.
    static ProtectionVerdict evaluate_package_protection(const std::string& pkg_name, const DebPackageMeta& meta);
    static ProtectionVerdict evaluate_deb_install_protection(const std::string& pkg_name, const DebPackageMeta& installed_meta);
    static ProtectionVerdict evaluate_deb_dependency_protection(const std::string& pkg_name,
                                                                const DebPackageMeta& meta,
                                                                bool is_upgrade);
    static DebPackageMeta query_deb_package_meta(const std::string& pkg_name);
    static ProtectionVerdict check_deb_protected(const std::string& pkg_name);
    static ProtectionVerdict check_deb_install_protected(const std::string& pkg_name);
    static bool check_deb_already_installed(const std::string& pkg_name,
                                            const std::string& deb_version,
                                            std::string& out_installed_version);
    static RemovalSimulationResult parse_apt_simulation_output(const std::string& target_pkg,
                                                               int exit_code,
                                                               const std::string& stdout_data,
                                                               const std::string& stderr_data);
    static RemovalSimulationResult simulate_deb_removal(const std::string& pkg_name);

    // Pre-auth .deb install simulation & cross-engine agreement check (apt-get -s + PackageKit SIMULATE).
    static InstallPlanResult parse_apt_install_simulation_output(const std::string& target_pkg,
                                                               int exit_code,
                                                               const std::string& stdout_data,
                                                               const std::string& stderr_data);
    static InstallPlanResult simulate_deb_install_apt(const std::filesystem::path& deb_path,
                                                      const std::string& target_pkg);
    static InstallPlanResult verify_and_merge_install_plans(
        const std::string& target_pkg,
        const InstallPlanResult& apt_plan,
        const InstallPlanResult& pk_plan,
        const std::function<ProtectionVerdict(const std::string&)>& prot_checker = {},
        const std::function<ProtectionVerdict(const std::string&, bool is_upgrade)>& dep_prot_checker = {});

    // Parses a Desktop Entry Exec= line into an argv vector (strips %f/%u/etc., never uses /bin/sh).
    static std::vector<std::string> parse_desktop_exec_argv(const std::string& exec_line);

    // Discovers visible launcher apps NOT managed by our App Installer manifests.
    static std::vector<OtherAppRecord> list_other_installed_apps(
        const std::vector<InstalledAppRecord>& installer_apps,
        const std::vector<std::filesystem::path>& extra_data_roots = {},
        const std::function<std::string(const std::string& desktop_path)>& deb_owner_override = {},
        const std::function<DebPackageMeta(const std::string& pkg)>& meta_override = {});
};

} // namespace tinexus::app_installer
