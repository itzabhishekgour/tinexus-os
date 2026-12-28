// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tinexus::app_installer {

struct ArchiveEntryInfo {
    std::string path;        // normalized relative path without leading "./"
    bool is_dir{false};
    bool is_symlink{false};
    bool is_executable{false};
    uint64_t size_bytes{0};
    std::string link_target;
};

struct ArchiveSafetyLimits {
    uint64_t max_total_bytes{4ull * 1024ull * 1024ull * 1024ull}; // 4 GiB
    uint64_t max_file_bytes{2ull * 1024ull * 1024ull * 1024ull};  // 2 GiB
    uint64_t free_space_headroom{64ull * 1024ull * 1024ull};      // 64 MiB
    size_t max_entries{250000};
};

struct ArchiveExtractResult {
    bool ok{false};
    bool cancelled{false};
    uint64_t bytes_written{0};
    size_t entries_written{0};
    std::string error;
    std::string common_root; // non-empty if all entries share a single top-level directory
};

class SafeArchiveExtractor {
public:
    static bool normalize_relative_path(const std::string& raw, std::string& out_clean);
    static bool is_safe_symlink_target(const std::string& entry_rel_path,
                                       const std::string& raw_target);

    // Read-only listing without writing any files to disk.
    // Optional capture_filter returns max bytes to read for an entry (0 = skip body).
    using EntryCaptureFilter = std::function<size_t(const ArchiveEntryInfo& entry)>;
    using EntryCaptureCallback = std::function<void(const ArchiveEntryInfo& entry, std::string&& bytes)>;

    static bool list_entries(const std::filesystem::path& archive_path,
                             std::vector<ArchiveEntryInfo>& out_entries,
                             uint64_t& out_total_bytes,
                             std::string& out_common_root,
                             std::string& out_error,
                             const ArchiveSafetyLimits& limits = {},
                             const EntryCaptureFilter& capture_filter = {},
                             const EntryCaptureCallback& capture_cb = {});

    // Read-only streaming inspection from an already-open tar stream FD (e.g. dpkg-deb --fsys-tarfile).
    // Does not take ownership of fd. Checks cancel between headers and data blocks.
    static bool read_tar_stream_fd(int fd,
                                   std::atomic<bool>* cancel,
                                   bool& out_cancelled,
                                   std::string& out_error,
                                   const ArchiveSafetyLimits& limits,
                                   const EntryCaptureFilter& capture_filter,
                                   const EntryCaptureCallback& capture_cb);

    // Read-only single-pass extraction of selected regular files into memory.
    // Paths in wanted_rel_paths must be normalized relative paths (after optional strip_common_root).
    static bool read_selected_entries(const std::filesystem::path& archive_path,
                                      const std::vector<std::string>& wanted_rel_paths,
                                      const std::string& strip_common_root,
                                      std::unordered_map<std::string, std::string>& out_bytes,
                                      size_t max_bytes_per_file = 2u * 1024u * 1024u);

    // Safe streaming extraction into dst_dir (which must already exist and be private).
    // On failure or cancel, removes everything it created inside dst_dir.
    static ArchiveExtractResult extract_to_dir(
        const std::filesystem::path& archive_path,
        const std::filesystem::path& dst_dir,
        bool strip_common_root,
        const ArchiveSafetyLimits& limits = {},
        std::atomic<bool>* cancel = nullptr,
        const std::function<void(uint64_t done_bytes, uint64_t total_bytes, const std::string& current_file)>& progress = {},
        uint64_t expected_total_bytes = 0,
        uint64_t simulated_free_bytes_override = UINT64_MAX);
};

} // namespace tinexus::app_installer
