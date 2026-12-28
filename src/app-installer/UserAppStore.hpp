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
};

} // namespace tinexus::app_installer
