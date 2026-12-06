// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-screenshot (Native Wayland Screenshot Utility)
// Supports --full (Print / Super+Shift+3) and --area (Super+Shift+4)
// Pure C++20, zero shell invocation, XDG Pictures/Screenshots + Clipboard + Chime
// ============================================================================
#include "common/AudioUtils.hpp"
#include "common/RuntimePaths.hpp"
#include "common/logger.hpp"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

enum class CaptureMode {
    Full,
    Area
};

std::string trim_whitespace(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    return s.substr(start);
}

std::string expand_home(std::string value, const std::string& home) {
    if (value.rfind("$HOME", 0) == 0) {
        return home + value.substr(5);
    }
    if (value.rfind("~/", 0) == 0) {
        return home + value.substr(1);
    }
    return value;
}

std::string resolve_pictures_dir() {
    const char* xdg_pic = std::getenv("XDG_PICTURES_DIR");
    if (xdg_pic && *xdg_pic) {
        return xdg_pic;
    }

    const char* home_env = std::getenv("HOME");
    std::string home = (home_env && *home_env) ? home_env : "/tmp";

    const char* xdg_cfg_env = std::getenv("XDG_CONFIG_HOME");
    fs::path user_dirs_file = (xdg_cfg_env && *xdg_cfg_env)
        ? fs::path(xdg_cfg_env) / "user-dirs.dirs"
        : fs::path(home) / ".config" / "user-dirs.dirs";

    std::error_code ec;
    if (fs::exists(user_dirs_file, ec)) {
        std::ifstream f(user_dirs_file);
        std::string line;
        while (std::getline(f, line)) {
            if (line.rfind("XDG_PICTURES_DIR=", 0) == 0) {
                std::string val = line.substr(17);
                if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
                    val = val.substr(1, val.size() - 2);
                }
                val = expand_home(val, home);
                if (!val.empty()) {
                    return val;
                }
            }
        }
    }

    return (fs::path(home) / "Pictures").string();
}

std::string build_output_path(const fs::path& dir) {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_now{};
    localtime_r(&tt, &tm_now);

    char ts[32];
    std::strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &tm_now);

    fs::path candidate = dir / (std::string("Screenshot_") + ts + ".png");
    std::error_code ec;
    int suffix = 1;
    while (fs::exists(candidate, ec)) {
        candidate = dir / (std::string("Screenshot_") + ts + "-" + std::to_string(suffix++) + ".png");
    }
    return candidate.string();
}

void ensure_wayland_env() {
    const char* xdg_runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!xdg_runtime || !*xdg_runtime) {
        std::string fallback = "/run/user/" + std::to_string(::getuid());
        ::setenv("XDG_RUNTIME_DIR", fallback.c_str(), 1);
        xdg_runtime = std::getenv("XDG_RUNTIME_DIR");
    }
    const char* wl_disp = std::getenv("WAYLAND_DISPLAY");
    if (!wl_disp || !*wl_disp) {
        ::setenv("WAYLAND_DISPLAY", "wayland-0", 1);
    }
    const char* dbus_env = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if ((!dbus_env || !*dbus_env) && xdg_runtime && *xdg_runtime) {
        fs::path bus_path = fs::path(xdg_runtime) / "bus";
        std::error_code ec;
        if (fs::exists(bus_path, ec)) {
            std::string addr = "unix:path=" + bus_path.string();
            ::setenv("DBUS_SESSION_BUS_ADDRESS", addr.c_str(), 1);
        }
    }
}

int run_exec_capture_stdout(const std::vector<std::string>& args, std::string& out_stdout) {
    if (args.empty()) return -1;

    int pipefd[2]{-1, -1};
    if (::pipe2(pipefd, O_CLOEXEC) != 0) {
        return -1;
    }

    pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        ::close(pipefd[0]);
        ::dup2(pipefd[1], STDOUT_FILENO);
        ::close(pipefd[1]);

        int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDIN_FILENO);
            if (devnull > 2) ::close(devnull);
        }

        std::vector<char*> c_args;
        c_args.reserve(args.size() + 1);
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);

        ::execvp(c_args[0], c_args.data());
        _exit(127);
    }

    ::close(pipefd[1]);
    char buf[256];
    ssize_t n = 0;
    while ((n = ::read(pipefd[0], buf, sizeof(buf))) > 0) {
        out_stdout.append(buf, static_cast<size_t>(n));
    }
    ::close(pipefd[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

int run_exec_with_stdin_file(const std::vector<std::string>& args, const std::string& stdin_file) {
    if (args.empty()) return -1;

    pid_t pid = ::fork();
    if (pid < 0) return -1;

    if (pid == 0) {
        int in_fd = stdin_file.empty() ? ::open("/dev/null", O_RDONLY) : ::open(stdin_file.c_str(), O_RDONLY);
        if (in_fd >= 0) {
            ::dup2(in_fd, STDIN_FILENO);
            if (in_fd > 2) ::close(in_fd);
        }
        int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            if (devnull > 2) ::close(devnull);
        }

        std::vector<char*> c_args;
        c_args.reserve(args.size() + 1);
        for (const auto& a : args) {
            c_args.push_back(const_cast<char*>(a.c_str()));
        }
        c_args.push_back(nullptr);

        ::execvp(c_args[0], c_args.data());
        _exit(127);
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return -1;
}

void send_desktop_notification(const std::string& title, const std::string& body, bool is_error) {
    std::vector<std::string> args = {
        "/usr/bin/notify-send",
        "-a", "Tinexus",
        "-i", is_error ? "dialog-error" : "camera-photo",
        title,
        body
    };
    if (!fs::exists(args[0])) {
        args[0] = "notify-send";
    }
    run_exec_with_stdin_file(args, "");
}

void print_usage() {
    std::cout << "Usage: tinexus-screenshot [--full | --area] [--output <path.png>]\n"
              << "  --full            Capture full screen (default)\n"
              << "  --area            Interactive region selection via slurp\n"
              << "  --output <path>   Explicit output PNG path\n";
}

} // namespace

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("screenshot");
    ensure_wayland_env();

    CaptureMode mode = CaptureMode::Full;
    std::string explicit_output;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--full" || arg == "-f") {
            mode = CaptureMode::Full;
        } else if (arg == "--area" || arg == "-a" || arg == "--region") {
            mode = CaptureMode::Area;
        } else if ((arg == "--output" || arg == "-o") && i + 1 < argc) {
            explicit_output = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            print_usage();
            return 0;
        }
    }

    std::string region_geometry;
    if (mode == CaptureMode::Area) {
        std::string slurp_bin = fs::exists("/usr/bin/slurp") ? "/usr/bin/slurp" : "slurp";
        std::string raw_out;
        int slurp_rc = run_exec_capture_stdout({slurp_bin}, raw_out);
        region_geometry = trim_whitespace(raw_out);
        if (slurp_rc != 0 || region_geometry.empty()) {
            tinexus::log::info("[Screenshot] Interactive region capture cancelled by user.");
            return 0;
        }
    }

    std::string out_path;
    if (!explicit_output.empty()) {
        out_path = explicit_output;
        std::error_code ec;
        fs::path parent = fs::path(out_path).parent_path();
        if (!parent.empty()) {
            fs::create_directories(parent, ec);
        }
    } else {
        fs::path screenshots_dir = fs::path(resolve_pictures_dir()) / "Screenshots";
        std::error_code ec;
        fs::create_directories(screenshots_dir, ec);
        if (ec) {
            tinexus::log::error("[Screenshot] Failed to create '{}': {}", screenshots_dir.string(), ec.message());
            send_desktop_notification("Screenshot Failed", "Could not create Screenshots directory", true);
            return 1;
        }
        out_path = build_output_path(screenshots_dir);
    }

    std::string grim_bin = fs::exists("/usr/bin/grim") ? "/usr/bin/grim" : "grim";
    std::vector<std::string> grim_args = {grim_bin};
    if (mode == CaptureMode::Area && !region_geometry.empty()) {
        grim_args.push_back("-g");
        grim_args.push_back(region_geometry);
    }
    grim_args.push_back(out_path);

    int grim_rc = run_exec_with_stdin_file(grim_args, "");
    if (grim_rc != 0 || !fs::exists(out_path)) {
        tinexus::log::error("[Screenshot] grim capture failed (rc={}) for '{}'", grim_rc, out_path);
        send_desktop_notification("Screenshot Failed", "Unable to capture Wayland display", true);
        return 1;
    }

    // Copy PNG image directly to Wayland clipboard via wl-copy (non-shell stdin redirect)
    bool copied_clipboard = false;
    std::string wl_copy_bin = fs::exists("/usr/bin/wl-copy") ? "/usr/bin/wl-copy" : "wl-copy";
    if (run_exec_with_stdin_file({wl_copy_bin, "--type", "image/png"}, out_path) == 0) {
        copied_clipboard = true;
    } else {
        tinexus::log::warn("[Screenshot] wl-copy failed or unavailable; PNG saved to disk only.");
    }

    // Play shutter/chime sound asynchronously
    tinexus::hardware::AudioUtils::play_chime();

    std::string file_name = fs::path(out_path).filename().string();
    std::string body = copied_clipboard
        ? ("Saved " + file_name + " and copied to clipboard")
        : ("Saved to " + out_path);
    send_desktop_notification("Screenshot Captured", body, false);

    tinexus::log::info("[Screenshot] Captured {} -> '{}' (clipboard={})",
                       mode == CaptureMode::Area ? "area" : "full",
                       out_path,
                       copied_clipboard ? "yes" : "no");
    return 0;
}
