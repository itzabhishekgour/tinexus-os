// SPDX-License-Identifier: GPL-2.0-or-later
#include "SafeArchiveExtractor.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <unordered_set>

namespace tinexus::app_installer {
namespace {

struct ArchiveDeleter {
    void operator()(struct archive* a) const noexcept {
        if (a) {
            archive_read_free(a);
        }
    }
};
using ArchivePtr = std::unique_ptr<struct archive, ArchiveDeleter>;

ArchivePtr open_reader(const std::filesystem::path& path, std::string& err) {
    ArchivePtr a(archive_read_new());
    if (!a) {
        err = "Failed to initialize archive reader.";
        return nullptr;
    }
    archive_read_support_format_tar(a.get());
    archive_read_support_filter_gzip(a.get());
    archive_read_support_filter_xz(a.get());
    archive_read_support_filter_bzip2(a.get());
    archive_read_support_filter_zstd(a.get());
    archive_read_support_filter_none(a.get());

    if (archive_read_open_filename(a.get(), path.c_str(), 65536) != ARCHIVE_OK) {
        err = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Failed to open archive.";
        return nullptr;
    }
    return a;
}

std::vector<std::string> split_components(const std::string& p) {
    std::vector<std::string> parts;
    size_t i = 0;
    while (i < p.size()) {
        while (i < p.size() && p[i] == '/') ++i;
        if (i >= p.size()) break;
        size_t j = i;
        while (j < p.size() && p[j] != '/') ++j;
        parts.push_back(p.substr(i, j - i));
        i = j;
    }
    return parts;
}

bool query_free_bytes(const std::filesystem::path& dir, uint64_t& out_free) {
    struct statvfs st {};
    if (::statvfs(dir.c_str(), &st) != 0) {
        return false;
    }
    out_free = static_cast<uint64_t>(st.f_bavail) * static_cast<uint64_t>(st.f_frsize);
    return true;
}

bool has_control_chars(const std::string& s) {
    for (char c : s) {
        const auto ch = static_cast<unsigned char>(c);
        if (ch < 0x20u || ch == 0x7Fu) return true;
    }
    return false;
}

std::string strip_prefix_component(const std::string& rel, const std::string& root) {
    if (root.empty()) return rel;
    if (rel == root) return {};
    const std::string pref = root + "/";
    if (rel.rfind(pref, 0) == 0) {
        return rel.substr(pref.size());
    }
    return rel;
}

std::string detect_common_root(const std::vector<std::string>& paths) {
    std::string candidate;
    for (const auto& p : paths) {
        if (p.empty()) continue;
        const auto slash = p.find('/');
        if (slash == std::string::npos) {
            return {};
        }
        const std::string first = p.substr(0, slash);
        if (candidate.empty()) {
            candidate = first;
        } else if (candidate != first) {
            return {};
        }
    }
    return candidate;
}

bool ensure_parent_dirs_safe(const std::filesystem::path& root,
                             const std::filesystem::path& target,
                             std::string& out_error) {
    std::error_code ec;
    const auto parent = target.parent_path();
    if (parent.empty() || parent == root) return true;

    std::filesystem::path cur = root;
    const auto rel = parent.lexically_relative(root);
    for (const auto& part : rel) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            out_error = "Blocked unsafe path traversal component.";
            return false;
        }
        cur /= part;
        struct stat st {};
        if (::lstat(cur.c_str(), &st) == 0) {
            if (S_ISLNK(st.st_mode)) {
                out_error = "Blocked extraction through a symlinked directory.";
                return false;
            }
            if (!S_ISDIR(st.st_mode)) {
                out_error = "Archive path conflicts with a non-directory entry.";
                return false;
            }
        } else {
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                out_error = std::string("Failed to create directory: ") + std::strerror(errno);
                return false;
            }
        }
    }
    return true;
}

void cleanup_dir_contents(const std::filesystem::path& dir) noexcept {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        std::error_code rec_ec;
        std::filesystem::remove_all(entry.path(), rec_ec);
    }
}

} // namespace

bool SafeArchiveExtractor::normalize_relative_path(const std::string& raw, std::string& out_clean) {
    out_clean.clear();
    if (raw.empty() || has_control_chars(raw)) {
        return false;
    }
    if (raw.front() == '/') {
        return false;
    }
    if (raw.find('\\') != std::string::npos) {
        return false;
    }

    const auto parts = split_components(raw);
    std::vector<std::string> clean;
    clean.reserve(parts.size());
    for (const auto& part : parts) {
        if (part.empty() || part == ".") {
            continue;
        }
        if (part == "..") {
            return false;
        }
        clean.push_back(part);
    }

    for (size_t i = 0; i < clean.size(); ++i) {
        if (i > 0) out_clean.push_back('/');
        out_clean += clean[i];
    }
    return true;
}

bool SafeArchiveExtractor::is_safe_symlink_target(const std::string& entry_rel_path,
                                                   const std::string& raw_target) {
    if (raw_target.empty() || has_control_chars(raw_target)) {
        return false;
    }
    if (raw_target.front() == '/') {
        return false;
    }
    if (raw_target.find('\\') != std::string::npos) {
        return false;
    }

    // Walk from the symlink's parent directory depth; never allow escaping below 0.
    const auto entry_parts = split_components(entry_rel_path);
    int depth = entry_parts.empty() ? 0 : static_cast<int>(entry_parts.size()) - 1;
    for (const auto& comp : split_components(raw_target)) {
        if (comp.empty() || comp == ".") {
            continue;
        }
        if (comp == "..") {
            --depth;
            if (depth < 0) {
                return false;
            }
        } else {
            ++depth;
        }
    }
    return true;
}

bool SafeArchiveExtractor::list_entries(const std::filesystem::path& archive_path,
                                        std::vector<ArchiveEntryInfo>& out_entries,
                                        uint64_t& out_total_bytes,
                                        std::string& out_common_root,
                                        std::string& out_error,
                                        const ArchiveSafetyLimits& limits,
                                        const EntryCaptureFilter& capture_filter,
                                        const EntryCaptureCallback& capture_cb) {
    out_entries.clear();
    out_total_bytes = 0;
    out_common_root.clear();
    out_error.clear();

    ArchivePtr a = open_reader(archive_path, out_error);
    if (!a) return false;

    std::vector<std::string> all_paths;
    struct archive_entry* entry = nullptr;
    while (true) {
        const int r = archive_read_next_header(a.get(), &entry);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_OK) {
            out_error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Corrupt archive entry.";
            return false;
        }
        if (out_entries.size() >= limits.max_entries) {
            out_error = "Archive contains too many entries.";
            return false;
        }

        const char* raw_path = archive_entry_pathname(entry);
        std::string clean_path;
        if (!raw_path || !normalize_relative_path(raw_path, clean_path)) {
            out_error = std::string("Blocked unsafe path in archive: ") + (raw_path ? raw_path : "(null)");
            return false;
        }
        if (clean_path.empty()) {
            continue;
        }

        const auto ftype = archive_entry_filetype(entry);
        if (ftype != AE_IFREG && ftype != AE_IFDIR && ftype != AE_IFLNK) {
            out_error = "Blocked unsupported special file (device/FIFO/socket) in archive: " + clean_path;
            return false;
        }
        if (archive_entry_hardlink(entry) != nullptr) {
            out_error = "Blocked unsafe hardlink in archive: " + clean_path;
            return false;
        }

        ArchiveEntryInfo info;
        info.path = clean_path;
        info.is_dir = (ftype == AE_IFDIR);
        info.is_symlink = (ftype == AE_IFLNK);

        if (info.is_symlink) {
            const char* target = archive_entry_symlink(entry);
            info.link_target = target ? target : "";
            if (!is_safe_symlink_target(clean_path, info.link_target)) {
                out_error = "Blocked symlink escaping archive folder: " + clean_path + " -> " + info.link_target;
                return false;
            }
        } else if (!info.is_dir) {
            const la_int64_t sz = archive_entry_size(entry);
            if (sz < 0 || static_cast<uint64_t>(sz) > limits.max_file_bytes) {
                out_error = "Archive entry exceeds maximum allowed file size: " + clean_path;
                return false;
            }
            info.size_bytes = static_cast<uint64_t>(sz);
            if (out_total_bytes > limits.max_total_bytes - info.size_bytes) {
                out_error = "Archive exceeds maximum allowed extracted size.";
                return false;
            }
            out_total_bytes += info.size_bytes;
            const mode_t mode = archive_entry_perm(entry);
            info.is_executable = (mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0;
        }

        size_t max_capture = 0;
        if (capture_filter && capture_cb && !info.is_dir && !info.is_symlink) {
            max_capture = capture_filter(info);
        }

        all_paths.push_back(clean_path);
        const ArchiveEntryInfo entry_copy = info;
        out_entries.push_back(std::move(info));

        if (max_capture > 0 && entry_copy.size_bytes <= max_capture) {
            std::string buf;
            buf.reserve(static_cast<size_t>(entry_copy.size_bytes));
            const void* block = nullptr;
            size_t block_size = 0;
            la_int64_t offset = 0;
            bool ok_read = true;
            while (true) {
                const int dr = archive_read_data_block(a.get(), &block, &block_size, &offset);
                if (dr == ARCHIVE_EOF) break;
                if (dr < ARCHIVE_OK || buf.size() + block_size > max_capture) {
                    ok_read = false;
                    break;
                }
                buf.append(static_cast<const char*>(block), block_size);
            }
            if (ok_read) {
                capture_cb(entry_copy, std::move(buf));
            }
        } else {
            archive_read_data_skip(a.get());
        }
    }

    out_common_root = detect_common_root(all_paths);
    return true;
}

bool SafeArchiveExtractor::read_tar_stream_fd(int fd,
                                              std::atomic<bool>* cancel,
                                              bool& out_cancelled,
                                              std::string& out_error,
                                              const ArchiveSafetyLimits& limits,
                                              const EntryCaptureFilter& capture_filter,
                                              const EntryCaptureCallback& capture_cb) {
    out_cancelled = false;
    out_error.clear();
    if (fd < 0) {
        out_error = "Invalid archive stream.";
        return false;
    }

    ArchivePtr a(archive_read_new());
    if (!a) {
        out_error = "Failed to initialize archive stream reader.";
        return false;
    }
    archive_read_support_format_tar(a.get());
    archive_read_support_filter_all(a.get());
    if (archive_read_open_fd(a.get(), fd, 65536) != ARCHIVE_OK) {
        out_error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Failed to open archive stream.";
        return false;
    }

    size_t entries_seen = 0;
    struct archive_entry* entry = nullptr;
    while (true) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            out_cancelled = true;
            out_error = "Reading cancelled.";
            return false;
        }
        const int r = archive_read_next_header(a.get(), &entry);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_OK) {
            if (cancel && cancel->load(std::memory_order_relaxed)) {
                out_cancelled = true;
                out_error = "Reading cancelled.";
                return false;
            }
            out_error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Corrupt archive stream.";
            return false;
        }
        if (++entries_seen > limits.max_entries) {
            out_error = "Package contains too many entries.";
            return false;
        }

        const auto ftype = archive_entry_filetype(entry);
        const char* raw_path = archive_entry_pathname(entry);
        if (!raw_path || ftype != AE_IFREG || archive_entry_hardlink(entry) != nullptr) {
            archive_read_data_skip(a.get());
            continue;
        }

        std::string clean_path;
        if (!normalize_relative_path(raw_path, clean_path) || clean_path.empty()) {
            archive_read_data_skip(a.get());
            continue;
        }

        const la_int64_t sz = archive_entry_size(entry);
        if (sz < 0 || static_cast<uint64_t>(sz) > limits.max_file_bytes) {
            archive_read_data_skip(a.get());
            continue;
        }

        ArchiveEntryInfo info;
        info.path = std::move(clean_path);
        info.size_bytes = static_cast<uint64_t>(sz);
        const size_t max_capture = (capture_filter && capture_cb) ? capture_filter(info) : 0;
        if (max_capture == 0 || info.size_bytes > max_capture) {
            archive_read_data_skip(a.get());
            continue;
        }

        std::string buf;
        buf.reserve(static_cast<size_t>(info.size_bytes));
        const void* block = nullptr;
        size_t block_size = 0;
        la_int64_t offset = 0;
        bool ok_read = true;
        while (true) {
            if (cancel && cancel->load(std::memory_order_relaxed)) {
                out_cancelled = true;
                out_error = "Reading cancelled.";
                return false;
            }
            const int dr = archive_read_data_block(a.get(), &block, &block_size, &offset);
            if (dr == ARCHIVE_EOF) break;
            if (dr < ARCHIVE_OK || buf.size() + block_size > max_capture) {
                ok_read = false;
                break;
            }
            buf.append(static_cast<const char*>(block), block_size);
        }
        if (ok_read) {
            capture_cb(info, std::move(buf));
        }
    }
    return true;
}

ArchiveExtractResult SafeArchiveExtractor::extract_to_dir(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& dst_dir,
    bool strip_common_root,
    const ArchiveSafetyLimits& limits,
    std::atomic<bool>* cancel,
    const std::function<void(uint64_t, uint64_t, const std::string&)>& progress,
    uint64_t expected_total_bytes,
    uint64_t simulated_free_bytes_override) {
    ArchiveExtractResult res;

    // Pass 1: validate every entry before creating a single byte on disk.
    std::vector<ArchiveEntryInfo> entries;
    uint64_t listed_total = 0;
    std::string common_root;
    if (!list_entries(archive_path, entries, listed_total, common_root, res.error, limits)) {
        return res;
    }
    res.common_root = common_root;

    const uint64_t total_est = std::max(listed_total, expected_total_bytes);
    uint64_t free_bytes = simulated_free_bytes_override;
    if (free_bytes == UINT64_MAX && !query_free_bytes(dst_dir, free_bytes)) {
        res.error = "Unable to check available disk space.";
        return res;
    }
    if (free_bytes < total_est + limits.free_space_headroom) {
        res.error = "Not enough free disk space to install this archive safely.";
        return res;
    }

    // Re-validate symlink targets after optional common-root stripping (depth stays identical
    // for all children inside common_root, and any escaping symlink is already blocked above).
    ArchivePtr a = open_reader(archive_path, res.error);
    if (!a) return res;

    // Extract regular files and directories first, then symlinks (prevents symlink-write attacks).
    struct PendingSymlink {
        std::string rel_path;
        std::string target;
    };
    std::vector<PendingSymlink> pending_symlinks;

    struct archive_entry* entry = nullptr;
    while (true) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            res.cancelled = true;
            res.error = "Installation cancelled.";
            cleanup_dir_contents(dst_dir);
            return res;
        }
        const int r = archive_read_next_header(a.get(), &entry);
        if (r == ARCHIVE_EOF) break;
        if (r < ARCHIVE_OK) {
            res.error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Corrupt archive entry.";
            cleanup_dir_contents(dst_dir);
            return res;
        }

        const char* raw_path = archive_entry_pathname(entry);
        std::string clean_path;
        if (!raw_path || !normalize_relative_path(raw_path, clean_path)) {
            res.error = "Blocked unsafe path during extraction.";
            cleanup_dir_contents(dst_dir);
            return res;
        }
        if (strip_common_root) {
            clean_path = strip_prefix_component(clean_path, common_root);
        }
        if (clean_path.empty()) {
            archive_read_data_skip(a.get());
            continue;
        }

        const auto ftype = archive_entry_filetype(entry);
        const std::filesystem::path target = dst_dir / clean_path;

        if (!ensure_parent_dirs_safe(dst_dir, target, res.error)) {
            cleanup_dir_contents(dst_dir);
            return res;
        }

        if (ftype == AE_IFDIR) {
            const mode_t mode = static_cast<mode_t>((archive_entry_perm(entry) & 0755) | 0700);
            if (::mkdir(target.c_str(), mode) != 0 && errno != EEXIST) {
                res.error = std::string("Failed to create folder: ") + std::strerror(errno);
                cleanup_dir_contents(dst_dir);
                return res;
            }
            ++res.entries_written;
            archive_read_data_skip(a.get());
            continue;
        }

        if (ftype == AE_IFLNK) {
            const char* link_tgt = archive_entry_symlink(entry);
            const std::string tgt = link_tgt ? link_tgt : "";
            if (!is_safe_symlink_target(clean_path, tgt)) {
                res.error = "Blocked unsafe symlink during extraction: " + clean_path;
                cleanup_dir_contents(dst_dir);
                return res;
            }
            pending_symlinks.push_back({clean_path, tgt});
            archive_read_data_skip(a.get());
            continue;
        }

        if (ftype != AE_IFREG) {
            res.error = "Blocked unsupported entry type during extraction: " + clean_path;
            cleanup_dir_contents(dst_dir);
            return res;
        }

        // Strip setuid/setgid/sticky and world-writable bits.
        const mode_t mode = static_cast<mode_t>((archive_entry_perm(entry) & 0755) | 0600);
        const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
        if (fd < 0) {
            res.error = std::string("Failed to create file '") + clean_path + "': " + std::strerror(errno);
            cleanup_dir_contents(dst_dir);
            return res;
        }

        const void* block = nullptr;
        size_t block_size = 0;
        la_int64_t offset = 0;
        uint64_t file_written = 0;
        while (true) {
            if (cancel && cancel->load(std::memory_order_relaxed)) {
                ::close(fd);
                res.cancelled = true;
                res.error = "Installation cancelled.";
                cleanup_dir_contents(dst_dir);
                return res;
            }
            const int dr = archive_read_data_block(a.get(), &block, &block_size, &offset);
            if (dr == ARCHIVE_EOF) break;
            if (dr < ARCHIVE_OK) {
                ::close(fd);
                res.error = archive_error_string(a.get()) ? archive_error_string(a.get()) : "Archive read error.";
                cleanup_dir_contents(dst_dir);
                return res;
            }
            if (file_written + block_size > limits.max_file_bytes ||
                res.bytes_written + block_size > limits.max_total_bytes) {
                ::close(fd);
                res.error = "Archive exceeded maximum allowed extracted size.";
                cleanup_dir_contents(dst_dir);
                return res;
            }
            const char* p = static_cast<const char*>(block);
            size_t left = block_size;
            while (left > 0) {
                const ssize_t w = ::write(fd, p, left);
                if (w < 0) {
                    if (errno == EINTR) continue;
                    const int saved = errno;
                    ::close(fd);
                    res.error = (saved == ENOSPC)
                        ? "Disk full while extracting files."
                        : std::string("Write error: ") + std::strerror(saved);
                    cleanup_dir_contents(dst_dir);
                    return res;
                }
                p += w;
                left -= static_cast<size_t>(w);
            }
            file_written += block_size;
            res.bytes_written += block_size;
            if (progress) {
                progress(res.bytes_written, total_est, clean_path);
            }
        }
        ::fchmod(fd, mode);
        ::close(fd);
        ++res.entries_written;
    }

    for (const auto& sym : pending_symlinks) {
        const std::filesystem::path link_path = dst_dir / sym.rel_path;
        if (!ensure_parent_dirs_safe(dst_dir, link_path, res.error)) {
            cleanup_dir_contents(dst_dir);
            return res;
        }
        if (::symlink(sym.target.c_str(), link_path.c_str()) != 0) {
            res.error = std::string("Failed to create symlink '") + sym.rel_path + "': " + std::strerror(errno);
            cleanup_dir_contents(dst_dir);
            return res;
        }
        ++res.entries_written;
    }

    // Post-extraction on-disk verification: resolve every symlink chain and reject any
    // link that cannot be resolved (dangling or ELOOP cycle) or escapes dst_dir.
    if (!pending_symlinks.empty()) {
        std::error_code ec;
        const auto canon_dst = std::filesystem::canonical(dst_dir, ec);
        if (ec || canon_dst.empty()) {
            res.error = "Failed to verify extracted application directory.";
            cleanup_dir_contents(dst_dir);
            return res;
        }
        const std::string root_s = canon_dst.string();
        for (const auto& sym : pending_symlinks) {
            std::error_code lec;
            const auto resolved = std::filesystem::canonical(dst_dir / sym.rel_path, lec);
            if (lec || resolved.empty()) {
                res.error = "Blocked unresolvable or cyclic symlink in archive: " + sym.rel_path;
                cleanup_dir_contents(dst_dir);
                return res;
            }
            const std::string res_s = resolved.string();
            const bool inside = (res_s == root_s) ||
                                (res_s.size() > root_s.size() && res_s.rfind(root_s + "/", 0) == 0);
            if (!inside) {
                res.error = "Blocked symlink escaping application folder: " + sym.rel_path;
                cleanup_dir_contents(dst_dir);
                return res;
            }
        }
    }

    res.ok = true;
    return res;
}

bool SafeArchiveExtractor::read_selected_entries(
    const std::filesystem::path& archive_path,
    const std::vector<std::string>& wanted_rel_paths,
    const std::string& strip_common_root,
    std::unordered_map<std::string, std::string>& out_bytes,
    size_t max_bytes_per_file) {
    out_bytes.clear();
    if (wanted_rel_paths.empty()) return true;

    std::unordered_set<std::string> wanted;
    wanted.reserve(wanted_rel_paths.size() * 2);
    for (const auto& w : wanted_rel_paths) {
        std::string clean;
        if (normalize_relative_path(w, clean) && !clean.empty()) {
            wanted.insert(std::move(clean));
        }
    }
    if (wanted.empty()) return true;

    std::string err;
    ArchivePtr a = open_reader(archive_path, err);
    if (!a) return false;

    struct archive_entry* ae = nullptr;
    while (archive_read_next_header(a.get(), &ae) == ARCHIVE_OK) {
        if (out_bytes.size() == wanted.size()) break;
        const char* raw_name = archive_entry_pathname(ae);
        if (!raw_name || archive_entry_filetype(ae) != AE_IFREG || archive_entry_hardlink(ae) != nullptr) {
            archive_read_data_skip(a.get());
            continue;
        }
        std::string clean;
        if (!normalize_relative_path(raw_name, clean) || clean.empty()) {
            archive_read_data_skip(a.get());
            continue;
        }
        const std::string rel = strip_prefix_component(clean, strip_common_root);
        if (rel.empty() || !wanted.contains(rel) || out_bytes.contains(rel)) {
            archive_read_data_skip(a.get());
            continue;
        }
        const auto sz = archive_entry_size(ae);
        if (sz < 0 || static_cast<size_t>(sz) > max_bytes_per_file) {
            archive_read_data_skip(a.get());
            continue;
        }
        std::string buf;
        if (sz > 0) buf.reserve(static_cast<size_t>(sz));
        const void* block = nullptr;
        size_t block_size = 0;
        la_int64_t offset = 0;
        bool too_big = false;
        while (true) {
            const int dr = archive_read_data_block(a.get(), &block, &block_size, &offset);
            if (dr == ARCHIVE_EOF) break;
            if (dr < ARCHIVE_OK) {
                too_big = true;
                break;
            }
            if (buf.size() + block_size > max_bytes_per_file) {
                too_big = true;
                break;
            }
            buf.append(static_cast<const char*>(block), block_size);
        }
        if (!too_big) {
            out_bytes.emplace(rel, std::move(buf));
        }
    }
    return true;
}

} // namespace tinexus::app_installer
