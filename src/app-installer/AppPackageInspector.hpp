// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "SafeArchiveExtractor.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tinexus::app_installer {

enum class PackageKind {
    Unknown,
    NotAnApp,
    TarArchive,
    AppImage,
    DebPackage,
};

struct BundledDesktopInfo {
    bool valid{false};
    std::string file_name;
    std::string name;
    std::string comment;
    std::string icon;
    std::string categories;
    std::string raw_exec;
    std::string resolved_rel_exec; // relative path inside app root, verified
    bool terminal{false};
};

struct PackageInfo {
    PackageKind kind{PackageKind::Unknown};
    bool ok{false};
    bool needs_exec_picker{false};
    bool deb_allowed{false};
    std::string error;

    std::filesystem::path source_path;
    std::string display_name;
    std::string suggested_app_id;
    std::string version;
    std::string description;
    std::string source_label;
    std::string warning;
    std::string common_root;

    uint64_t archive_size_bytes{0};
    uint64_t extracted_size_bytes{0};
    uint64_t appimage_squashfs_offset{0};

    std::string deb_package;
    std::string deb_arch;
    std::string deb_maintainer;
    std::string deb_desktop_id;
    bool cancelled{false};

    std::string selected_rel_exec;
    std::string icon_rel_path;
    std::string metadata_source;
    bool metadata_confident{false};
    std::filesystem::path extracted_icon_preview_path;
    std::vector<std::string> candidate_execs;
    std::vector<std::string> candidate_icons;
    std::vector<std::string> candidate_icon_previews;
    BundledDesktopInfo bundled_desktop;
};

class AppPackageInspector {
public:
    static PackageKind detect_kind(const std::filesystem::path& path);
    static bool find_appimage_squashfs_offset(const std::filesystem::path& path, uint64_t& out_offset);
    static std::string sanitize_app_id(const std::string& raw);
    static bool is_elf_file(const std::filesystem::path& path);

    // Parses a .desktop text blob and validates that Exec= points strictly inside app_root
    // (or, during archive inspection, matches a relative file in candidate_paths).
    static BundledDesktopInfo parse_and_validate_desktop_bytes(
        const std::string& content,
        const std::string& file_name,
        const std::vector<std::string>& allowed_rel_files,
        const std::string& common_root_to_strip);

    static bool validate_exec_inside_dir(const std::filesystem::path& app_dir,
                                         const std::filesystem::path& candidate_exec,
                                         std::string& out_error);

    static PackageInfo inspect(const std::filesystem::path& path,
                               const std::filesystem::path& preview_temp_dir = {},
                               std::atomic<bool>* cancel = nullptr);

    // Extract metadata icon/desktop from a Type 2 AppImage without ever executing it.
    static bool extract_appimage_metadata(const std::filesystem::path& appimage_path,
                                          uint64_t squashfs_offset,
                                          const std::filesystem::path& dst_dir,
                                          std::string& out_icon_path,
                                          std::string& out_desktop_content,
                                          std::string& out_desktop_name,
                                          std::atomic<bool>* cancel = nullptr);

    static std::vector<std::string> find_executables_in_dir(const std::filesystem::path& app_dir);
    static std::vector<std::string> find_icons_in_dir(const std::filesystem::path& app_dir);

    // Parses a .desktop file for display metadata and detects NoDisplay / Hidden / URL handlers.
    static bool is_main_app_desktop(const std::string& content,
                                    const std::string& file_name,
                                    std::string& out_name,
                                    std::string& out_comment,
                                    std::string& out_icon,
                                    std::string& out_exec,
                                    int& out_score,
                                    const std::string& pkg_hint = {});
};

} // namespace tinexus::app_installer
