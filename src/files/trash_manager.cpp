// SPDX-License-Identifier: GPL-2.0-or-later
#include "files/trash_manager.hpp"
#include "common/logger.hpp"
#include <fstream>
#include <chrono>

namespace tinexus::files {

TrashManager& TrashManager::instance() noexcept {
    static TrashManager s_instance;
    return s_instance;
}

std::filesystem::path TrashManager::get_trash_dir() const {
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    if (xdg_data && *xdg_data) {
        return std::filesystem::path(xdg_data) / "Trash";
    }
    const char* home = std::getenv("HOME");
    std::filesystem::path base = (home && *home) ? std::filesystem::path(home) : std::filesystem::path("/home/user");
    return base / ".local/share/Trash";
}

bool TrashManager::move_to_trash(const std::filesystem::path& file_path, std::filesystem::path* out_trashed_path) {
    std::error_code ec;
    if (!std::filesystem::exists(file_path, ec)) {
        log::error("TrashManager: File '{}' does not exist", file_path.string());
        return false;
    }

    auto trash_dir = get_trash_dir();
    auto files_dir = trash_dir / "files";
    auto info_dir = trash_dir / "info";

    std::filesystem::create_directories(files_dir, ec);
    std::filesystem::create_directories(info_dir, ec);

    std::string stem = file_path.stem().string();
    std::string ext = file_path.has_extension() ? file_path.extension().string() : "";
    std::string filename = file_path.filename().string();
    auto target_files_path = files_dir / filename;
    auto target_info_path = info_dir / (filename + ".trashinfo");

    int collision_counter = 1;
    while (std::filesystem::exists(target_files_path, ec) || std::filesystem::exists(target_info_path, ec)) {
        filename = stem + " " + std::to_string(collision_counter) + ext;
        target_files_path = files_dir / filename;
        target_info_path = info_dir / (filename + ".trashinfo");
        collision_counter++;
    }

    // Move file to Trash/files
    std::filesystem::rename(file_path, target_files_path, ec);
    if (ec) {
        // Cross-filesystem fallback (e.g. /tmp tmpfs -> /root ext4)
        ec.clear();
        auto opts = std::filesystem::copy_options::recursive | std::filesystem::copy_options::copy_symlinks | std::filesystem::copy_options::overwrite_existing;
        std::filesystem::copy(file_path, target_files_path, opts, ec);
        if (ec) {
            log::error("TrashManager: Failed to move '{}' to trash files across device: {}", file_path.string(), ec.message());
            return false;
        }
        std::filesystem::remove_all(file_path, ec);
    }

    // Write Freedesktop Trash Specification .trashinfo file
    std::ofstream info_file(target_info_path);
    if (info_file.is_open()) {
        info_file << "[Trash Info]\nPath=" << std::filesystem::absolute(file_path).string() << "\nDeletionDate=";
        auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm local_tm{};
        localtime_r(&now, &local_tm);
        char time_buf[64];
        std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%dT%H:%M:%S", &local_tm);
        info_file << time_buf << "\n";
        info_file.close();
    }

    if (out_trashed_path) *out_trashed_path = target_files_path;
    log::info("TrashManager: Moved '{}' to trash -> {}", file_path.string(), target_files_path.string());
    return true;
}

bool TrashManager::restore_from_trash(const std::string& trash_item_name) {
    auto trash_dir = get_trash_dir();
    auto files_path = trash_dir / "files" / trash_item_name;
    auto info_path = trash_dir / "info" / (trash_item_name + ".trashinfo");

    std::error_code ec;
    auto src_st = std::filesystem::symlink_status(files_path, ec);
    if (ec || src_st.type() == std::filesystem::file_type::not_found) return false;

    // Read original path from .trashinfo
    std::ifstream info_file(info_path);
    std::string orig_path_str;
    if (info_file.is_open()) {
        std::string line;
        while (std::getline(info_file, line)) {
            if (line.rfind("Path=", 0) == 0) {
                orig_path_str = line.substr(5);
                break;
            }
        }
        info_file.close();
    }

    if (orig_path_str.empty()) return false;

    std::filesystem::path restore_target(orig_path_str);
    // Ensure parent directory exists
    std::filesystem::create_directories(restore_target.parent_path(), ec);

    // Never silently overwrite an existing file or symlink at the restore destination
    auto dst_st = std::filesystem::symlink_status(restore_target, ec);
    if (!ec && dst_st.type() != std::filesystem::file_type::not_found) {
        const std::string stem = restore_target.stem().string();
        const std::string ext = restore_target.has_extension() ? restore_target.extension().string() : "";
        const std::filesystem::path parent = restore_target.parent_path();
        for (int attempt = 1; attempt < 10000; ++attempt) {
            std::string suffix = (attempt == 1)
                ? " (Restored)"
                : (" (Restored " + std::to_string(attempt) + ")");
            std::filesystem::path cand = parent / (stem + suffix + ext);
            auto st = std::filesystem::symlink_status(cand, ec);
            if (ec == std::errc::no_such_file_or_directory ||
                (!ec && st.type() == std::filesystem::file_type::not_found)) {
                restore_target = std::move(cand);
                break;
            }
        }
    }

    ec.clear();
    std::filesystem::rename(files_path, restore_target, ec);
    if (ec) {
        // Cross-filesystem fallback on restore
        ec.clear();
        auto opts = std::filesystem::copy_options::recursive | std::filesystem::copy_options::copy_symlinks;
        std::filesystem::copy(files_path, restore_target, opts, ec);
        if (ec) {
            log::error("TrashManager: Failed to restore '{}' across device: {}", trash_item_name, ec.message());
            return false;
        }
        std::filesystem::remove_all(files_path, ec);
    }

    std::filesystem::remove(info_path, ec);
    log::info("TrashManager: Restored '{}' from trash to '{}'", trash_item_name, restore_target.string());
    return true;
}

} // namespace tinexus::files
