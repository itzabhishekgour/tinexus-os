// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/RuntimePaths.hpp"
#include "common/SplashRenderer.hpp"
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <limits>
#include <linux/fb.h>
#include <linux/vt.h>
#include <string>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace {

using tinexus::common::splash::SplashMetrics;
using tinexus::common::splash::compute_splash_metrics;
using tinexus::common::splash::current_spinner_frame_index;
using tinexus::common::splash::fade_in_alpha;
using tinexus::common::splash::kBgB;
using tinexus::common::splash::kBgG;
using tinexus::common::splash::kBgR;
using tinexus::common::splash::kSpinnerFrameCount;
using tinexus::common::splash::kSpinnerPeriodMs;
using tinexus::common::splash::render_logo_premultiplied_argb;
using tinexus::common::splash::render_spinner_frame_over_bg;

volatile sig_atomic_t g_stop_requested = 0;
char g_active_pid_buf[4096] = {};

void handle_signal(int /*sig*/) {
    g_stop_requested = 1;
}

void handle_sigbus(int /*sig*/) {
    // Framebuffer unbind (e.g. simpledrm -> DRM driver switch) can SIGBUS on a stale mmap;
    // unlink our PID file using async-signal-safe unlink() and exit cleanly.
    if (g_active_pid_buf[0] != '\0') {
        ::unlink(g_active_pid_buf);
        g_active_pid_buf[0] = '\0';
    }
    ::_exit(0);
}

constexpr uint64_t kDefaultMaxRuntimeMs = 90000;
constexpr uint64_t kMaxAllowedRuntimeMs = 600000;

struct SplashOptions {
    std::string fb_device{"/dev/fb0"};
    std::string pid_dir_override;
    std::string dri_clients_dir{"/sys/kernel/debug/dri"};
    uint64_t max_runtime_ms{kDefaultMaxRuntimeMs};
    bool stop_existing{false};
};

bool parse_unsigned_dec(std::string_view sv, uint64_t& out) noexcept {
    if (sv.empty()) return false;
    uint64_t val = 0;
    const char* begin = sv.data();
    const char* end = sv.data() + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, val, 10);
    if (ec != std::errc{} || ptr != end) return false;
    out = val;
    return true;
}

bool is_all_digits(std::string_view sv) noexcept {
    if (sv.empty()) return false;
    for (char c : sv) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

bool parse_args(int argc, char** argv, SplashOptions& opts) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i] ? argv[i] : "");
        auto require_value = [&](std::string_view flag, std::string& out) -> bool {
            if (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '\0') {
                (void)flag;
                return false;
            }
            out = argv[++i];
            return true;
        };
        if (arg == "--stop-existing") {
            opts.stop_existing = true;
        } else if (arg == "--fb-device") {
            if (!require_value(arg, opts.fb_device)) return false;
        } else if (arg == "--pid-dir") {
            if (!require_value(arg, opts.pid_dir_override)) return false;
        } else if (arg == "--dri-clients-dir") {
            if (!require_value(arg, opts.dri_clients_dir)) return false;
        } else if (arg == "--max-runtime-ms") {
            std::string raw;
            uint64_t parsed = 0;
            if (!require_value(arg, raw) || !parse_unsigned_dec(raw, parsed) ||
                parsed == 0 || parsed > kMaxAllowedRuntimeMs) {
                return false;
            }
            opts.max_runtime_ms = parsed;
        } else {
            return false;
        }
    }
    return true;
}

std::string resolve_splash_pid_path(const std::string& pid_dir_override) {
    if (!pid_dir_override.empty()) {
        if (tinexus::common::RuntimePaths::ensure_private_dir(pid_dir_override)) {
            return pid_dir_override + "/splash.pid";
        }
        return {};
    }
    // Live ISO initramfs and systemd boot splash run as root without a user session;
    // keep /run/tinexus-splash private (0700) and splash.pid 0600 — termination is
    // owned by the root side (self-exit on DRM master/VT/timeout or root ExecStartPre).
    const char* xdg = ::getenv("XDG_RUNTIME_DIR");
    if (::geteuid() == 0 && (!xdg || *xdg == '\0') &&
        tinexus::common::RuntimePaths::ensure_private_dir("/run/tinexus-splash")) {
        return "/run/tinexus-splash/splash.pid";
    }
    const std::string sub = tinexus::common::RuntimePaths::ensure_secure_subdir("splash");
    if (!sub.empty()) {
        return sub + "/splash.pid";
    }
    if (::geteuid() == 0 && tinexus::common::RuntimePaths::ensure_private_dir("/run/tinexus-splash")) {
        return "/run/tinexus-splash/splash.pid";
    }
    return {};
}

std::string g_active_pid_path;

void write_pid_files(const std::string& pid_dir_override) {
    const std::string p = resolve_splash_pid_path(pid_dir_override);
    if (p.empty()) return;

    const pid_t pid = ::getpid();
    const std::string body = std::to_string(pid) + "\n";

    int fd = tinexus::common::RuntimePaths::open_exclusive_file(p, 0600, O_WRONLY);
    if (fd < 0 && errno == EEXIST) {
        // Remove stale PID file only inside our verified 0700 UID-owned directory and retry O_EXCL.
        ::unlink(p.c_str());
        fd = tinexus::common::RuntimePaths::open_exclusive_file(p, 0600, O_WRONLY);
    }
    if (fd >= 0) {
        const ssize_t written = ::write(fd, body.data(), body.size());
        (void)written;
        ::close(fd);
        g_active_pid_path = p;
        if (p.size() < sizeof(g_active_pid_buf)) {
            std::memcpy(g_active_pid_buf, p.c_str(), p.size() + 1);
        }
    }
}

void remove_pid_files() {
    if (!g_active_pid_path.empty()) {
        ::unlink(g_active_pid_path.c_str());
        g_active_pid_path.clear();
    }
    g_active_pid_buf[0] = '\0';
}

bool is_tinexus_splash_pid(pid_t pid) {
    if (pid <= 1 || pid == ::getpid()) {
        return false;
    }
    std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
    if (!comm.is_open()) {
        return false;
    }
    std::string name;
    if (!std::getline(comm, name)) {
        return false;
    }
    return name.rfind("tinexus-splash", 0) == 0;
}

bool read_owned_pid_file(const std::string& pid_path, pid_t& out_pid, bool& out_corrupt_owned) {
    out_corrupt_owned = false;
    const int fd = ::open(pid_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid()) {
        ::close(fd);
        return false;
    }
    char buf[64]{};
    const ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
    ::close(fd);
    if (n <= 0) {
        out_corrupt_owned = true;
        return false;
    }
    std::string_view sv(buf, static_cast<size_t>(n));
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\n' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\n' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    uint64_t parsed = 0;
    if (!parse_unsigned_dec(sv, parsed) || parsed <= 1 ||
        parsed > static_cast<uint64_t>(std::numeric_limits<pid_t>::max())) {
        out_corrupt_owned = true;
        return false;
    }
    out_pid = static_cast<pid_t>(parsed);
    return true;
}

int stop_existing_splash(const std::string& pid_dir_override) {
    std::vector<std::string> candidates;
    if (!pid_dir_override.empty()) {
        candidates.push_back(pid_dir_override + "/splash.pid");
    } else {
        candidates.emplace_back("/run/tinexus-splash/splash.pid");
        candidates.emplace_back("/run/tinexus-splash.pid");
    }
    for (const auto& pid_path : candidates) {
        pid_t pid = 0;
        bool corrupt_owned = false;
        if (!read_owned_pid_file(pid_path, pid, corrupt_owned)) {
            if (corrupt_owned) {
                ::unlink(pid_path.c_str());
            }
            continue;
        }
        if (::kill(pid, 0) != 0 && errno == ESRCH) {
            // Stale PID file from a process that already exited abnormally.
            ::unlink(pid_path.c_str());
            continue;
        }
        if (!is_tinexus_splash_pid(pid)) {
            // PID was reused by a different process (or died mid-check); remove stale file.
            ::unlink(pid_path.c_str());
            continue;
        }
        if (::kill(pid, SIGTERM) != 0) {
            if (errno == ESRCH) {
                ::unlink(pid_path.c_str());
                continue;
            }
            if (errno == EPERM || errno == EACCES) {
                continue;
            }
            return 1;
        }
        // Wait briefly for clean handover exit (splash does not clear /dev/fb0 on SIGTERM).
        bool exited = false;
        for (int i = 0; i < 20; ++i) {
            if (::kill(pid, 0) != 0 && errno == ESRCH) {
                exited = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        if (exited) {
            ::unlink(pid_path.c_str());
        }
    }
    return 0;
}

std::vector<std::string_view> split_ws(std::string_view line) {
    std::vector<std::string_view> tokens;
    size_t pos = 0;
    while (pos < line.size()) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t' || line[pos] == '\r')) {
            ++pos;
        }
        if (pos >= line.size()) break;
        const size_t start = pos;
        while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t' && line[pos] != '\r') {
            ++pos;
        }
        tokens.emplace_back(line.data() + start, pos - start);
    }
    return tokens;
}

std::vector<std::string_view> split_last_n_ws(std::string_view line, size_t max_tokens) {
    std::vector<std::string_view> rev;
    size_t pos = line.size();
    while (pos > 0 && rev.size() < max_tokens) {
        while (pos > 0 && (line[pos - 1] == ' ' || line[pos - 1] == '\t' || line[pos - 1] == '\r')) {
            --pos;
        }
        if (pos == 0) break;
        const size_t end = pos;
        while (pos > 0 && line[pos - 1] != ' ' && line[pos - 1] != '\t' && line[pos - 1] != '\r') {
            --pos;
        }
        rev.emplace_back(line.data() + pos, end - pos);
    }
    return rev;
}

bool clients_file_has_other_drm_master(const std::string& clients_path, pid_t self_pid) {
    std::ifstream f(clients_path);
    if (!f.is_open()) {
        return false;
    }
    std::string header;
    if (!std::getline(f, header)) {
        return false;
    }
    const auto hdr_tokens = split_ws(header);
    if (hdr_tokens.size() < 4) {
        return false;
    }
    // Parse offsets from the right so command names containing spaces never shift columns.
    const size_t n = hdr_tokens.size();
    size_t master_rev = n;
    size_t pid_rev = n;
    for (size_t i = 1; i < n; ++i) {
        const size_t rev_idx = n - 1 - i;
        if (hdr_tokens[i] == "master") {
            master_rev = rev_idx;
        } else if (hdr_tokens[i] == "tgid" || (hdr_tokens[i] == "pid" && pid_rev == n)) {
            pid_rev = rev_idx;
        }
    }
    if (master_rev >= n - 1 || pid_rev >= n - 1) {
        return false;
    }

    std::string line;
    while (std::getline(f, line)) {
        const auto rev = split_last_n_ws(line, n - 1);
        if (rev.size() <= std::max(master_rev, pid_rev)) {
            continue;
        }
        if (rev[master_rev] != "y") {
            continue;
        }
        uint64_t tgid = 0;
        if (!parse_unsigned_dec(rev[pid_rev], tgid) || tgid == 0) {
            continue;
        }
        if (static_cast<pid_t>(tgid) != self_pid) {
            return true;
        }
    }
    return false;
}

bool another_drm_master_active(const std::string& dri_clients_dir, pid_t self_pid) {
    if (dri_clients_dir.empty()) {
        return false;
    }
    DIR* dir = ::opendir(dri_clients_dir.c_str());
    if (!dir) {
        return false;
    }
    bool found = false;
    while (struct dirent* ent = ::readdir(dir)) {
        const std::string_view name(ent->d_name);
        if (!is_all_digits(name)) {
            continue;
        }
        const std::string clients_path = dri_clients_dir + "/" + std::string(name) + "/clients";
        if (clients_file_has_other_drm_master(clients_path, self_pid)) {
            found = true;
            break;
        }
    }
    ::closedir(dir);
    return found;
}

int read_active_vt() noexcept {
    const int fd = ::open("/dev/tty0", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return 0;
    }
    struct vt_stat vts {};
    const int rc = ::ioctl(fd, VT_GETSTATE, &vts);
    ::close(fd);
    if (rc < 0) {
        return 0;
    }
    return static_cast<int>(vts.v_active);
}

bool should_handover(const SplashOptions& opts,
                     pid_t self_pid,
                     int initial_vt,
                     std::chrono::steady_clock::time_point start_tp) {
    if (g_stop_requested) {
        return true;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - start_tp >= std::chrono::milliseconds(opts.max_runtime_ms)) {
        return true;
    }
    if (another_drm_master_active(opts.dri_clients_dir, self_pid)) {
        return true;
    }
    if (initial_vt > 0) {
        const int cur_vt = read_active_vt();
        if (cur_vt > 0 && cur_vt != initial_vt) {
            return true;
        }
    }
    return false;
}

void hide_tty_cursor() {
    const char* seq = "\033[?25l\033[?1c";
    constexpr int seq_len = 12;
    for (const char* tty : {"/dev/tty0", "/dev/tty1"}) {
        const int fd = ::open(tty, O_WRONLY | O_NONBLOCK);
        if (fd >= 0) {
            const ssize_t ignored = ::write(fd, seq, seq_len);
            (void)ignored;
            ::close(fd);
        }
    }
}

std::string read_sysfs_trimmed(const char* path) {
    std::ifstream f(path);
    if (!f.is_open()) return {};
    std::string line;
    std::getline(f, line);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
        line.pop_back();
    }
    return line;
}

std::string find_logo_path() {
    const char* candidates[] = {
        "/usr/share/tinexus/tinexus-logo.png",
        "/etc/tinexus/logo.png",
        "assets/logo/tinexus-logo.png",
        "/tinexus-logo.png",
        nullptr
    };
    struct stat st {};
    for (int i = 0; candidates[i] != nullptr; ++i) {
        if (::stat(candidates[i], &st) == 0 && S_ISREG(st.st_mode)) {
            return candidates[i];
        }
    }
    return {};
}

struct FramebufferTarget {
    int fd{-1};
    uint8_t* ptr{nullptr};
    size_t map_size{0};
    int width{0};
    int height{0};
    int bpp{0};
    uint32_t line_length{0};
    uint32_t xoffset{0};
    uint32_t yoffset{0};
    uint32_t red_shift{16};
    uint32_t green_shift{8};
    uint32_t blue_shift{0};
    std::string fb_id;
    std::string sysfs_name;
    dev_t rdev{0};
    bool has_rdev{false};

    ~FramebufferTarget() {
        close_device();
    }

    void close_device() {
        if (ptr && ptr != MAP_FAILED) {
            ::munmap(ptr, map_size);
        }
        ptr = nullptr;
        map_size = 0;
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
        width = 0;
        height = 0;
        bpp = 0;
        line_length = 0;
    }

    bool open_device(const char* dev_path,
                     int max_attempts = 40,
                     const SplashOptions* opts = nullptr,
                     pid_t self_pid = 0,
                     int initial_vt = 0,
                     std::chrono::steady_clock::time_point start_tp = std::chrono::steady_clock::now()) {
        close_device();
        for (int attempt = 0; attempt < max_attempts; ++attempt) {
            if (g_stop_requested || (opts && should_handover(*opts, self_pid, initial_vt, start_tp))) {
                return false;
            }
            fd = ::open(dev_path, O_RDWR | O_CLOEXEC);
            if (fd >= 0) {
                struct fb_var_screeninfo vinfo {};
                struct fb_fix_screeninfo finfo {};
                if (::ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) == 0 &&
                    ::ioctl(fd, FBIOGET_FSCREENINFO, &finfo) == 0 &&
                    vinfo.xres > 0 && vinfo.yres > 0 && finfo.line_length > 0 &&
                    (vinfo.bits_per_pixel == 32 || vinfo.bits_per_pixel == 16)) {

                    width = static_cast<int>(vinfo.xres);
                    height = static_cast<int>(vinfo.yres);
                    bpp = static_cast<int>(vinfo.bits_per_pixel);
                    line_length = finfo.line_length;
                    xoffset = vinfo.xoffset;
                    yoffset = vinfo.yoffset;
                    red_shift = vinfo.red.offset;
                    green_shift = vinfo.green.offset;
                    blue_shift = vinfo.blue.offset;
                    char id_buf[17] = {};
                    std::memcpy(id_buf, finfo.id, 16);
                    fb_id = id_buf;
                    sysfs_name = read_sysfs_trimmed("/sys/class/graphics/fb0/name");
                    struct stat fd_st {};
                    if (::fstat(fd, &fd_st) == 0) {
                        rdev = fd_st.st_rdev;
                        has_rdev = true;
                    } else {
                        has_rdev = false;
                    }

                    const size_t min_len = (static_cast<size_t>(yoffset) + static_cast<size_t>(height)) *
                                           static_cast<size_t>(line_length);
                    map_size = std::max(static_cast<size_t>(finfo.smem_len), min_len);

                    ptr = static_cast<uint8_t*>(
                        ::mmap(nullptr, map_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
                    if (ptr != MAP_FAILED) {
                        return true;
                    }
                    ptr = nullptr;
                }
                close_device();
            }
            if (g_stop_requested) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        return false;
    }

    bool needs_rebind(const char* dev_path) const {
        if (fd < 0 || !ptr) return true;
        if (has_rdev && dev_path) {
            struct stat cur_st {};
            if (::stat(dev_path, &cur_st) != 0 || cur_st.st_rdev != rdev) {
                return true;
            }
        }
        struct fb_var_screeninfo vinfo {};
        struct fb_fix_screeninfo finfo {};
        if (::ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
            ::ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
            return true;
        }
        if (static_cast<int>(vinfo.xres) != width ||
            static_cast<int>(vinfo.yres) != height ||
            finfo.line_length != line_length) {
            return true;
        }
        char id_buf[17] = {};
        std::memcpy(id_buf, finfo.id, 16);
        if (fb_id != id_buf) {
            return true;
        }
        const std::string cur_name = read_sysfs_trimmed("/sys/class/graphics/fb0/name");
        if (!cur_name.empty() && !sysfs_name.empty() && cur_name != sysfs_name) {
            return true;
        }
        return false;
    }

    bool bg_was_cleared() const noexcept {
        if (!ptr || width <= 0 || height <= 0) return false;
        const uint32_t expected = pack_pixel(kBgR, kBgG, kBgB);
        const uint32_t rgb_mask = (bpp == 32)
            ? ((0xFFu << red_shift) | (0xFFu << green_shift) | (0xFFu << blue_shift))
            : 0xFFFFu;
        const int samples[5][2] = {
            {0, 0},
            {width - 1, 0},
            {0, height - 1},
            {width - 1, height - 1},
            {width / 2, 0},
        };
        for (const auto& pt : samples) {
            const uint8_t* row = ptr + (static_cast<size_t>(pt[1]) + yoffset) * line_length;
            if (bpp == 32) {
                const uint32_t* px = reinterpret_cast<const uint32_t*>(row) + xoffset;
                if ((px[pt[0]] & rgb_mask) != (expected & rgb_mask)) {
                    return true;
                }
            } else {
                const uint16_t* px = reinterpret_cast<const uint16_t*>(row) + xoffset;
                if (px[pt[0]] != static_cast<uint16_t>(expected)) {
                    return true;
                }
            }
        }
        return false;
    }

    inline uint32_t pack_pixel(uint8_t r, uint8_t g, uint8_t b) const noexcept {
        if (bpp == 32) {
            return (static_cast<uint32_t>(r) << red_shift) |
                   (static_cast<uint32_t>(g) << green_shift) |
                   (static_cast<uint32_t>(b) << blue_shift);
        }
        return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }

    void fill_bg() {
        if (!ptr) return;
        const uint32_t bg_px = pack_pixel(kBgR, kBgG, kBgB);
        std::vector<uint32_t> row32;
        std::vector<uint16_t> row16;
        if (bpp == 32) {
            row32.assign(static_cast<size_t>(width), bg_px);
        } else {
            row16.assign(static_cast<size_t>(width), static_cast<uint16_t>(bg_px));
        }
        const size_t row_bytes = static_cast<size_t>(width) * static_cast<size_t>(bpp / 8);
        for (int y = 0; y < height; ++y) {
            uint8_t* dst = ptr + (static_cast<size_t>(y) + yoffset) * line_length +
                           static_cast<size_t>(xoffset) * static_cast<size_t>(bpp / 8);
            if (bpp == 32) {
                std::memcpy(dst, row32.data(), row_bytes);
            } else {
                std::memcpy(dst, row16.data(), row_bytes);
            }
        }
    }

    void blit_rect(int rx, int ry, int rw, int rh, const uint32_t* rect_rgbx) {
        if (!ptr || !rect_rgbx) return;
        const int x0 = std::max(0, rx);
        const int y0 = std::max(0, ry);
        const int x1 = std::min(width, rx + rw);
        const int y1 = std::min(height, ry + rh);
        if (x0 >= x1 || y0 >= y1) return;

        for (int y = y0; y < y1; ++y) {
            uint8_t* row = ptr + (static_cast<size_t>(y) + yoffset) * line_length;
            const uint32_t* src_row = rect_rgbx + static_cast<size_t>(y - ry) * static_cast<size_t>(rw);

            if (bpp == 32) {
                uint32_t* dst32 = reinterpret_cast<uint32_t*>(row) + xoffset;
                if (red_shift == 16 && green_shift == 8 && blue_shift == 0) {
                    std::memcpy(dst32 + x0, src_row + (x0 - rx),
                                static_cast<size_t>(x1 - x0) * sizeof(uint32_t));
                } else {
                    for (int x = x0; x < x1; ++x) {
                        const uint32_t c = src_row[x - rx];
                        dst32[x] = pack_pixel(
                            static_cast<uint8_t>((c >> 16) & 0xFFu),
                            static_cast<uint8_t>((c >> 8) & 0xFFu),
                            static_cast<uint8_t>(c & 0xFFu));
                    }
                }
            } else {
                uint16_t* dst16 = reinterpret_cast<uint16_t*>(row) + xoffset;
                for (int x = x0; x < x1; ++x) {
                    const uint32_t c = src_row[x - rx];
                    dst16[x] = static_cast<uint16_t>(pack_pixel(
                        static_cast<uint8_t>((c >> 16) & 0xFFu),
                        static_cast<uint8_t>((c >> 8) & 0xFFu),
                        static_cast<uint8_t>(c & 0xFFu)));
                }
            }
        }
    }
};

void draw_logo(FramebufferTarget& fb, const SplashMetrics& m,
               const uint8_t* raw_img, int raw_w, int raw_h) {
    if (!raw_img || raw_w <= 0 || raw_h <= 0) return;
    const std::vector<uint32_t> logo = render_logo_premultiplied_argb(raw_img, raw_w, raw_h, m.logo_size);
    std::vector<uint32_t> composited(logo.size(), 0xFF000000u);
    for (size_t i = 0; i < logo.size(); ++i) {
        const uint32_t px = logo[i];
        const float a = static_cast<float>((px >> 24) & 0xFFu) / 255.0f;
        const float inv = 1.0f - a;
        const uint32_t r = static_cast<uint32_t>(std::clamp(
            static_cast<int>(std::lround(static_cast<float>((px >> 16) & 0xFFu) + static_cast<float>(kBgR) * inv)), 0, 255));
        const uint32_t g = static_cast<uint32_t>(std::clamp(
            static_cast<int>(std::lround(static_cast<float>((px >> 8) & 0xFFu) + static_cast<float>(kBgG) * inv)), 0, 255));
        const uint32_t b = static_cast<uint32_t>(std::clamp(
            static_cast<int>(std::lround(static_cast<float>(px & 0xFFu) + static_cast<float>(kBgB) * inv)), 0, 255));
        composited[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    fb.blit_rect(m.logo_x, m.logo_y, m.logo_size, m.logo_size, composited.data());
}

} // namespace

int main(int argc, char** argv) {
    SplashOptions opts;
    if (!parse_args(argc, argv, opts)) {
        return 2;
    }
    if (opts.stop_existing) {
        return stop_existing_splash(opts.pid_dir_override);
    }

    struct sigaction sa {};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    struct sigaction sa_bus {};
    sa_bus.sa_handler = handle_sigbus;
    sigemptyset(&sa_bus.sa_mask);
    sigaction(SIGBUS, &sa_bus, nullptr);

    using Clock = std::chrono::steady_clock;
    const auto start_tp = Clock::now();
    const pid_t self_pid = ::getpid();

    write_pid_files(opts.pid_dir_override);
    hide_tty_cursor();

    if (should_handover(opts, self_pid, 0, start_tp)) {
        remove_pid_files();
        return 0;
    }

    FramebufferTarget fb;
    if (!fb.open_device(opts.fb_device.c_str(), 40, &opts, self_pid, 0, start_tp)) {
        remove_pid_files();
        return 0;
    }

    const int initial_vt = read_active_vt();

    int raw_w = 0, raw_h = 0, raw_ch = 0;
    unsigned char* raw_img = nullptr;
    const std::string logo_path = find_logo_path();
    if (!logo_path.empty()) {
        raw_img = stbi_load(logo_path.c_str(), &raw_w, &raw_h, &raw_ch, 4);
    }

    fb.fill_bg();
    SplashMetrics m = compute_splash_metrics(fb.width, fb.height);
    draw_logo(fb, m, raw_img, raw_w, raw_h);
    std::vector<uint32_t> spin_buf(static_cast<size_t>(m.spinner_size) * static_cast<size_t>(m.spinner_size), 0xFF000000u);

    auto last_fb_check = start_tp;

    constexpr auto kFrameBudget = std::chrono::milliseconds(kSpinnerPeriodMs / kSpinnerFrameCount); // 20 ms = 50 fps

    while (!g_stop_requested) {
        const auto now = Clock::now();
        if (now - start_tp >= std::chrono::milliseconds(opts.max_runtime_ms)) {
            break;
        }
        const float elapsed = std::chrono::duration<float>(now - start_tp).count();

        if (now - last_fb_check >= std::chrono::milliseconds(100)) {
            last_fb_check = now;
            if (should_handover(opts, self_pid, initial_vt, start_tp)) {
                break;
            }
            if (fb.needs_rebind(opts.fb_device.c_str())) {
                if (!fb.open_device(opts.fb_device.c_str(), 50, &opts, self_pid, initial_vt, start_tp)) {
                    break;
                }
                if (should_handover(opts, self_pid, initial_vt, start_tp)) {
                    break;
                }
                fb.fill_bg();
                m = compute_splash_metrics(fb.width, fb.height);
                draw_logo(fb, m, raw_img, raw_w, raw_h);
                spin_buf.assign(static_cast<size_t>(m.spinner_size) * static_cast<size_t>(m.spinner_size), 0xFF000000u);
            }
        }

        if (fb.bg_was_cleared()) {
            // Never repaint over a compositor/display manager that has taken over.
            if (should_handover(opts, self_pid, initial_vt, start_tp)) {
                break;
            }
            fb.fill_bg();
            draw_logo(fb, m, raw_img, raw_w, raw_h);
        }

        const float alpha = fade_in_alpha(elapsed);
        const int frame_idx = current_spinner_frame_index();
        render_spinner_frame_over_bg(m.spinner_size, frame_idx, alpha, spin_buf.data());
        fb.blit_rect(m.spinner_x, m.spinner_y, m.spinner_size, m.spinner_size, spin_buf.data());

        const auto work_end = Clock::now();
        const auto elapsed_frame = work_end - now;
        if (elapsed_frame < kFrameBudget) {
            std::this_thread::sleep_for(kFrameBudget - elapsed_frame);
        }
    }

    // Do NOT clear framebuffer to black on handover — compositor splash curtain takes over seamlessly.
    if (raw_img) {
        stbi_image_free(raw_img);
    }
    remove_pid_files();
    return 0;
}
