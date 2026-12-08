// SPDX-License-Identifier: Apache-2.0
#include "common/HardwareConfig.hpp"
#include "common/RuntimePaths.hpp"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <pwd.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

namespace fs = std::filesystem;

namespace tinexus::hardware {

std::string HardwareConfig::default_config_path() {
    const std::string home = tinexus::common::RuntimePaths::get_home_dir();
    if (!home.empty() && fs::exists(home)) {
        return (fs::path(home) / ".config" / "tinexus" / "hardware.toml").string();
    }
    return "/etc/tinexus/hardware.toml";
}

HardwareSettings HardwareConfig::load(const std::string& custom_path) {
    HardwareSettings settings{};
    std::string path = custom_path.empty() ? default_config_path() : custom_path;

    if (!fs::exists(path)) {
        // Fallback to system-level config if user-level doesn't exist
        if (custom_path.empty() && fs::exists("/etc/tinexus/hardware.toml")) {
            path = "/etc/tinexus/hardware.toml";
        } else {
            return settings;
        }
    }

    std::ifstream file(path);
    if (!file.is_open()) return settings;

    std::string line;
    std::string current_section;
    while (std::getline(file, line)) {
        // Trim whitespace
        auto start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        auto end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        if (line.empty() || line[0] == '#') continue;

        if (line.front() == '[' && line.back() == ']') {
            current_section = line.substr(1, line.length() - 2);
            continue;
        }

        auto eq_pos = line.find('=');
        if (eq_pos == std::string::npos) continue;

        std::string key = line.substr(0, eq_pos);
        std::string val = line.substr(eq_pos + 1);

        auto trim_str = [](std::string& s) {
            auto s_idx = s.find_first_not_of(" \t\r\n\"");
            auto e_idx = s.find_last_not_of(" \t\r\n\"");
            if (s_idx != std::string::npos && e_idx != std::string::npos) {
                s = s.substr(s_idx, e_idx - s_idx + 1);
            }
        };
        trim_str(key);
        trim_str(val);

        if (current_section == "audio") {
            if (key == "volume") {
                try {
                    int v = std::stoi(val);
                    settings.volume = std::clamp(v, 0, 100);
                } catch (...) {}
            } else if (key == "muted") {
                settings.muted = (val == "true" || val == "1");
            }
        } else if (current_section == "display") {
            if (key == "brightness") {
                try {
                    int b = std::stoi(val);
                    settings.brightness = std::clamp(b, 5, 100);
                } catch (...) {}
            }
        }
    }

    return settings;
}

bool HardwareConfig::save(const HardwareSettings& settings, const std::string& custom_path) {
    std::string target_path = custom_path.empty() ? default_config_path() : custom_path;
    if (target_path.empty()) return false;

    try {
        fs::path p(target_path);
        const fs::path parent_path = p.has_parent_path() ? p.parent_path() : fs::path(".");

        // Determine if running as root and target parent resides inside a non-root user's home directory.
        bool need_chown = false;
        uid_t target_uid = 0;
        gid_t target_gid = 0;
        if (::geteuid() == 0) {
            std::error_code norm_ec;
            std::string parent_norm = fs::weakly_canonical(parent_path, norm_ec).string();
            if (norm_ec || parent_norm.empty()) {
                parent_norm = parent_path.lexically_normal().string();
            }
            while (parent_norm.size() > 1 && parent_norm.back() == '/') {
                parent_norm.pop_back();
            }
            ::setpwent();
            while (struct passwd* pw = ::getpwent()) {
                if (pw->pw_uid == 0 || !pw->pw_dir || pw->pw_dir[0] != '/') continue;
                std::string dir_str = pw->pw_dir;
                while (dir_str.size() > 1 && dir_str.back() == '/') {
                    dir_str.pop_back();
                }
                std::error_code home_ec;
                std::string home_norm = fs::weakly_canonical(dir_str, home_ec).string();
                if (home_ec || home_norm.empty()) {
                    home_norm = fs::path(dir_str).lexically_normal().string();
                }
                while (home_norm.size() > 1 && home_norm.back() == '/') {
                    home_norm.pop_back();
                }
                if (!home_norm.empty() && home_norm != "/" &&
                    (parent_norm == home_norm ||
                     (parent_norm.size() > home_norm.size() &&
                      parent_norm.compare(0, home_norm.size(), home_norm) == 0 &&
                      parent_norm[home_norm.size()] == '/'))) {
                    need_chown = true;
                    target_uid = pw->pw_uid;
                    target_gid = pw->pw_gid;
                    break;
                }
            }
            ::endpwent();
        }

        if (p.has_parent_path() && !fs::exists(p.parent_path())) {
            std::error_code ec;
            fs::create_directories(p.parent_path(), ec);
            if (ec) return false;
        }

        std::ostringstream payload;
        payload << "# Tinexus Platform Hardware Configuration\n";
        payload << "# Automatically generated by Tinexus Desktop Shell\n\n";
        payload << "[audio]\n";
        payload << "volume = " << std::clamp(settings.volume, 0, 100) << "\n";
        payload << "muted = " << (settings.muted ? "true" : "false") << "\n\n";
        payload << "[display]\n";
        payload << "brightness = " << std::clamp(settings.brightness, 5, 100) << "\n";
        const std::string data = payload.str();

        std::string tmp_path = target_path + ".tmp";
        if (::unlink(tmp_path.c_str()) != 0 && errno != ENOENT) {
            return false;
        }

        int fd = ::open(tmp_path.c_str(),
                        O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                        0644);
        if (fd < 0) {
            return false;
        }

        auto fail_cleanup = [&]() -> bool {
            ::close(fd);
            ::unlink(tmp_path.c_str());
            return false;
        };

        size_t written = 0;
        while (written < data.size()) {
            ssize_t n = ::write(fd, data.data() + written, data.size() - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                return fail_cleanup();
            }
            if (n == 0) {
                return fail_cleanup();
            }
            written += static_cast<size_t>(n);
        }

        if (::fsync(fd) != 0) {
            return fail_cleanup();
        }

        if (need_chown && ::fchown(fd, target_uid, target_gid) != 0) {
            return fail_cleanup();
        }

        if (::close(fd) != 0) {
            ::unlink(tmp_path.c_str());
            return false;
        }

        std::error_code ec;
        fs::rename(tmp_path, target_path, ec);
        if (ec) {
            ::unlink(tmp_path.c_str());
            return false;
        }

        return true;
    } catch (...) {
        return false;
    }
}

} // namespace tinexus::hardware
