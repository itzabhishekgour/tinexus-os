// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/RuntimePaths.hpp"
#include "common/SplashRenderer.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <linux/fb.h>
#include <string>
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

void handle_signal(int /*sig*/) {
    g_stop_requested = 1;
}

std::string resolve_splash_pid_path() {
    // Live ISO initramfs and systemd boot splash run as root without a user session;
    // write to /run/tinexus-splash/splash.pid so the compositor handover finds it cleanly.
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

void write_pid_files() {
    const std::string p = resolve_splash_pid_path();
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
    }
}

void remove_pid_files() {
    if (!g_active_pid_path.empty()) {
        ::unlink(g_active_pid_path.c_str());
        g_active_pid_path.clear();
    }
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

    bool open_device(const char* dev_path, int max_attempts = 40) {
        close_device();
        for (int attempt = 0; attempt < max_attempts; ++attempt) {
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

    bool needs_rebind() const {
        if (fd < 0 || !ptr) return true;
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

int main() {
    struct sigaction sa {};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);

    write_pid_files();
    hide_tty_cursor();

    FramebufferTarget fb;
    if (!fb.open_device("/dev/fb0", 40)) {
        remove_pid_files();
        return 0;
    }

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

    using Clock = std::chrono::steady_clock;
    const auto start_tp = Clock::now();
    auto last_fb_check = start_tp;

    constexpr auto kFrameBudget = std::chrono::milliseconds(kSpinnerPeriodMs / kSpinnerFrameCount); // 20 ms = 50 fps

    while (!g_stop_requested) {
        const auto now = Clock::now();
        const float elapsed = std::chrono::duration<float>(now - start_tp).count();

        if (now - last_fb_check >= std::chrono::milliseconds(200)) {
            last_fb_check = now;
            if (fb.needs_rebind()) {
                if (!fb.open_device("/dev/fb0", 50)) {
                    break;
                }
                fb.fill_bg();
                m = compute_splash_metrics(fb.width, fb.height);
                draw_logo(fb, m, raw_img, raw_w, raw_h);
                spin_buf.assign(static_cast<size_t>(m.spinner_size) * static_cast<size_t>(m.spinner_size), 0xFF000000u);
            }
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

    // Do NOT clear framebuffer to black on SIGTERM — compositor splash curtain takes over seamlessly.
    if (raw_img) {
        stbi_image_free(raw_img);
    }
    remove_pid_files();
    return 0;
}
