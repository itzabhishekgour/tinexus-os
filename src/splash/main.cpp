// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/RuntimePaths.hpp"
#include "common/SplashRenderer.hpp"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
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

using tinexus::common::splash::BgrtImage;
using tinexus::common::splash::SplashLayout;
using tinexus::common::splash::build_splash_layout;
using tinexus::common::splash::load_acpi_bgrt;
using tinexus::common::splash::splash_sdf_pill;
using tinexus::common::splash::splash_smoothstep;

volatile sig_atomic_t g_stop_requested = 0;

void handle_signal(int /*sig*/) {
    g_stop_requested = 1;
}

std::string resolve_splash_pid_path() {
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
        ssize_t written = ::write(fd, body.data(), body.size());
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
        int fd = ::open(tty, O_WRONLY | O_NONBLOCK);
        if (fd >= 0) {
            ssize_t ignored = ::write(fd, seq, seq_len);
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
        "/tinexus-logo.png",
        "/usr/share/tinexus/tinexus-logo.png",
        "/etc/tinexus/logo.png",
        "assets/logo/tinexus-logo.png",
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

float read_progress_target() {
    std::vector<std::string> candidates;
    const std::string sub = tinexus::common::RuntimePaths::ensure_secure_subdir("splash");
    if (!sub.empty()) {
        candidates.push_back(sub + "/progress");
    }
    if (::geteuid() == 0) {
        candidates.emplace_back("/run/tinexus-splash/progress");
        candidates.emplace_back("/run/splash_progress");
    }
    for (const auto& p : candidates) {
        struct stat st {};
        if (::lstat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::getuid()) {
            continue;
        }
        std::ifstream f(p);
        if (f.is_open()) {
            int val = -1;
            if (f >> val) {
                return std::clamp(static_cast<float>(val) / 100.0f, 0.0f, 1.0f);
            }
        }
    }
    return 0.0f;
}

inline float ease_out_cubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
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

    inline uint32_t pack_pixel(uint8_t r, uint8_t g, uint8_t b) const {
        if (bpp == 32) {
            return (static_cast<uint32_t>(r) << red_shift) |
                   (static_cast<uint32_t>(g) << green_shift) |
                   (static_cast<uint32_t>(b) << blue_shift);
        }
        return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }

    void clear_screen_black() {
        if (!ptr) return;
        const size_t row_bytes = static_cast<size_t>(width) * static_cast<size_t>(bpp / 8);
        for (int y = 0; y < height; ++y) {
            uint8_t* dst = ptr + (static_cast<size_t>(y) + yoffset) * line_length +
                           static_cast<size_t>(xoffset) * static_cast<size_t>(bpp / 8);
            std::memset(dst, 0, row_bytes);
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
                            static_cast<uint8_t>((c >> 16) & 0xFF),
                            static_cast<uint8_t>((c >> 8) & 0xFF),
                            static_cast<uint8_t>(c & 0xFF));
                    }
                }
            } else {
                uint16_t* dst16 = reinterpret_cast<uint16_t*>(row) + xoffset;
                for (int x = x0; x < x1; ++x) {
                    const uint32_t c = src_row[x - rx];
                    dst16[x] = static_cast<uint16_t>(pack_pixel(
                        static_cast<uint8_t>((c >> 16) & 0xFF),
                        static_cast<uint8_t>((c >> 8) & 0xFF),
                        static_cast<uint8_t>(c & 0xFF)));
                }
            }
        }
    }
};

void draw_bgrt_onto_fb(FramebufferTarget& fb, const SplashLayout& l, const BgrtImage& bgrt, float alpha) {
    if (!l.has_bgrt || !bgrt.valid) return;
    std::vector<uint32_t> buf(static_cast<size_t>(l.bgrt_w) * static_cast<size_t>(l.bgrt_h), 0);
    for (int y = 0; y < l.bgrt_h; ++y) {
        for (int x = 0; x < l.bgrt_w; ++x) {
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(l.bgrt_w) + static_cast<size_t>(x)) * 4u;
            const float a = (static_cast<float>(bgrt.rgba[idx + 3]) / 255.0f) * alpha;
            const uint32_t ir = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[idx + 0] * a + 0.5f), 0, 255));
            const uint32_t ig = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[idx + 1] * a + 0.5f), 0, 255));
            const uint32_t ib = static_cast<uint32_t>(std::clamp(static_cast<int>(bgrt.rgba[idx + 2] * a + 0.5f), 0, 255));
            buf[static_cast<size_t>(y) * static_cast<size_t>(l.bgrt_w) + static_cast<size_t>(x)] =
                (ir << 16) | (ig << 8) | ib;
        }
    }
    fb.blit_rect(l.bgrt_x, l.bgrt_y, l.bgrt_w, l.bgrt_h, buf.data());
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

    BgrtImage bgrt = load_acpi_bgrt();

    fb.clear_screen_black();
    SplashLayout l = build_splash_layout(fb.width, fb.height, raw_img, raw_w, raw_h, bgrt);
    if (l.has_bgrt) {
        draw_bgrt_onto_fb(fb, l, bgrt, 1.0f);
    }

    using Clock = std::chrono::steady_clock;
    const auto start_tp = Clock::now();
    auto last_tp = start_tp;
    auto last_prog_poll = start_tp - std::chrono::seconds(1);
    auto last_fb_check = start_tp;
    auto last_bgrt_redraw = start_tp;
    bool bgrt_dirty = false;

    float smoothed_progress = 0.0f;
    float target_progress = 0.0f;

    constexpr float kIntroDuration = 0.55f;
    constexpr auto kFrameBudget = std::chrono::microseconds(16667);

    while (!g_stop_requested) {
        const auto now = Clock::now();
        const float dt = std::clamp(
            std::chrono::duration<float>(now - last_tp).count(), 0.001f, 0.05f);
        last_tp = now;
        const float elapsed = std::chrono::duration<float>(now - start_tp).count();

        if (now - last_fb_check >= std::chrono::milliseconds(200)) {
            last_fb_check = now;
            if (!bgrt.valid) {
                bgrt = load_acpi_bgrt();
                if (bgrt.valid) {
                    fb.clear_screen_black();
                    l = build_splash_layout(fb.width, fb.height, raw_img, raw_w, raw_h, bgrt);
                    bgrt_dirty = true;
                }
            }
            if (fb.needs_rebind()) {
                if (!fb.open_device("/dev/fb0", 50)) {
                    break;
                }
                fb.clear_screen_black();
                l = build_splash_layout(fb.width, fb.height, raw_img, raw_w, raw_h, bgrt);
                bgrt_dirty = true;
            }
        }

        // Refresh BGRT region periodically (~500ms) or after rebind so fbcon resets never hide OEM logo
        if (l.has_bgrt && (bgrt_dirty || now - last_bgrt_redraw >= std::chrono::milliseconds(500))) {
            last_bgrt_redraw = now;
            bgrt_dirty = false;
            draw_bgrt_onto_fb(fb, l, bgrt, 1.0f);
        }

        const float master_alpha = ease_out_cubic(elapsed / kIntroDuration);

        if (now - last_prog_poll >= std::chrono::milliseconds(100)) {
            last_prog_poll = now;
            target_progress = std::max(target_progress, read_progress_target());
        }
        smoothed_progress += (target_progress - smoothed_progress) * (1.0f - std::exp(-dt * 6.5f));

        const float breath = 0.5f + 0.5f * std::sin(elapsed * 2.5f);
        const float halo_peak_alpha = (0.07f + 0.06f * breath) * master_alpha;

        const float sweep_cycle = std::fmod(elapsed * 0.72f, 1.0f);
        const float sweep_center = -0.25f + sweep_cycle * 1.50f;
        const float inv_halo_r2 = 1.0f / static_cast<float>(std::max(1, l.halo_r * l.halo_r));

        for (int py = l.rect_y0; py < l.rect_y1; ++py) {
            uint32_t* out_row = l.backbuf.data() + static_cast<size_t>(py - l.rect_y0) * static_cast<size_t>(l.rect_w);
            const float dy_c = static_cast<float>(py) + 0.5f - l.logo_cy;
            const float dy_c2 = dy_c * dy_c;

            const bool in_logo_y = l.show_tinexus_logo && py >= l.logo_y && py < l.logo_y + l.logo_h;
            const bool in_bar_y = py >= l.bar_y - 2 && py < l.bar_y + l.bar_h + 2;

            for (int px = l.rect_x0; px < l.rect_x1; ++px) {
                float r = 0.0f, g = 0.0f, b = 0.0f;

                if (l.show_tinexus_logo) {
                    const float dx_c = static_cast<float>(px) + 0.5f - l.logo_cx;
                    const float norm_r2 = (dx_c * dx_c + dy_c2) * inv_halo_r2;
                    if (norm_r2 < 1.0f) {
                        const float falloff = 1.0f - norm_r2;
                        const float glow = falloff * falloff * halo_peak_alpha;
                        r += 56.0f * glow;
                        g += 189.0f * glow;
                        b += 248.0f * glow;
                    }
                }

                if (in_logo_y && px >= l.logo_x && px < l.logo_x + l.logo_w) {
                    const size_t lidx =
                        (static_cast<size_t>(py - l.logo_y) * static_cast<size_t>(l.logo_w) +
                         static_cast<size_t>(px - l.logo_x)) * 4u;
                    const float la = (static_cast<float>(l.logo_pixels[lidx + 3]) / 255.0f) * master_alpha;
                    if (la > 0.002f) {
                        const float inv_la = 1.0f - la;
                        r = static_cast<float>(l.logo_pixels[lidx + 0]) * la + r * inv_la;
                        g = static_cast<float>(l.logo_pixels[lidx + 1]) * la + g * inv_la;
                        b = static_cast<float>(l.logo_pixels[lidx + 2]) * la + b * inv_la;
                    }
                }

                if (in_bar_y && px >= l.bar_x - 2 && px < l.bar_x + l.bar_w + 2) {
                    const float dist = splash_sdf_pill(static_cast<float>(px) + 0.5f,
                                                       static_cast<float>(py) + 0.5f,
                                                       l.bar_cx, l.bar_cy, l.bar_half_w, l.bar_half_h);
                    const float cov = splash_smoothstep(0.75f, -0.75f, dist) * master_alpha;
                    if (cov > 0.002f) {
                        float tr = 27.0f, tg = 32.0f, tb = 44.0f;
                        const float u = static_cast<float>(px - l.bar_x) / static_cast<float>(l.bar_w);

                        const float d_sweep = std::fabs(u - sweep_center);
                        const float pulse = std::max(0.0f, 1.0f - d_sweep / 0.22f);
                        const float pulse_ease = pulse * pulse * (3.0f - 2.0f * pulse);
                        tr += 155.0f * pulse_ease * 0.55f;
                        tg += 185.0f * pulse_ease * 0.65f;
                        tb += 210.0f * pulse_ease * 0.75f;

                        if (smoothed_progress > 0.005f) {
                            const float fill_aa = splash_smoothstep(
                                smoothed_progress + 0.01f, smoothed_progress - 0.01f, u);
                            if (fill_aa > 0.001f) {
                                const float fr = 226.0f + 24.0f * pulse_ease;
                                const float fg = 235.0f + 16.0f * pulse_ease;
                                const float fill_b = 248.0f + 7.0f * pulse_ease;
                                tr = tr * (1.0f - fill_aa) + fr * fill_aa;
                                tg = tg * (1.0f - fill_aa) + fg * fill_aa;
                                tb = tb * (1.0f - fill_aa) + fill_b * fill_aa;
                            }
                        }

                        const float inv_cov = 1.0f - cov;
                        r = tr * cov + r * inv_cov;
                        g = tg * cov + g * inv_cov;
                        b = tb * cov + b * inv_cov;
                    }
                }

                const uint32_t ir = static_cast<uint32_t>(std::clamp(static_cast<int>(r + 0.5f), 0, 255));
                const uint32_t ig = static_cast<uint32_t>(std::clamp(static_cast<int>(g + 0.5f), 0, 255));
                const uint32_t ib = static_cast<uint32_t>(std::clamp(static_cast<int>(b + 0.5f), 0, 255));
                out_row[px - l.rect_x0] = (ir << 16) | (ig << 8) | ib;
            }
        }

        fb.blit_rect(l.rect_x0, l.rect_y0, l.rect_w, l.rect_h, l.backbuf.data());

        const auto work_end = Clock::now();
        const auto elapsed_frame = work_end - now;
        if (elapsed_frame < kFrameBudget) {
            std::this_thread::sleep_for(kFrameBudget - elapsed_frame);
        }
    }

    // Do NOT clear framebuffer to black on SIGTERM — tinexus-comp's KMS splash curtain takes over seamlessly!
    if (raw_img) {
        stbi_image_free(raw_img);
    }
    remove_pid_files();
    return 0;
}
