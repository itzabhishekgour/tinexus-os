// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

void WlrootsBackend::write_user_runtime_env_atomic(const std::vector<std::string>& lines) {
        if (!tinexus::common::RuntimePaths::ensure_runtime_dir()) {
            return;
        }
        const std::string env_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
        const std::string tmp_path = env_path + ".tmp";
        int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0) return;

        std::string payload;
        for (const auto& l : lines) {
            payload += l;
            payload += '\n';
        }
        size_t written = 0;
        bool ok = true;
        while (written < payload.size()) {
            ssize_t n = ::write(fd, payload.data() + written, payload.size() - written);
            if (n < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            written += static_cast<size_t>(n);
        }
        if (ok) {
            ::fchmod(fd, 0600);
            ::fsync(fd);
        }
        ::close(fd);
        std::error_code ec;
        if (ok) {
            std::filesystem::rename(tmp_path, env_path, ec);
            if (ec) {
                std::filesystem::remove(tmp_path, ec);
            }
        } else {
            std::filesystem::remove(tmp_path, ec);
        }
    }

void WlrootsBackend::clear_user_runtime_env_keys(const std::vector<std::string>& keys_to_drop) {
        const std::string env_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
        std::error_code ec;
        if (!std::filesystem::exists(env_path, ec)) return;
        std::vector<std::string> lines;
        std::ifstream in(env_path);
        if (!in.is_open()) return;
        std::string line;
        bool changed = false;
        while (std::getline(in, line)) {
            bool drop = false;
            for (const auto& k : keys_to_drop) {
                if (line.rfind(k + "=", 0) == 0) {
                    drop = true;
                    changed = true;
                    break;
                }
            }
            if (!drop) lines.push_back(line);
        }
        in.close();
        if (changed) {
            write_user_runtime_env_atomic(lines);
        }
    }

void WlrootsBackend::propagate_display_env(const char* display_name) {
        if (!display_name || !*display_name) return;
        setenv("DISPLAY", display_name, 1);
        log::info("[XWayland] DISPLAY set to '{}' in compositor process.", display_name);

        // 1. Atomically update per-user $XDG_RUNTIME_DIR/tinexus/env (mode 0600)
        try {
            tinexus::common::RuntimePaths::ensure_runtime_dir();
            const std::string user_env = tinexus::common::RuntimePaths::get_runtime_dir() + "/env";
            std::vector<std::string> lines;
            std::ifstream in(user_env);
            if (in.is_open()) {
                std::string line;
                while (std::getline(in, line)) {
                    if (line.rfind("DISPLAY=", 0) != 0) {
                        lines.push_back(line);
                    }
                }
                in.close();
            }
            lines.push_back(std::string("DISPLAY=") + display_name);
            write_user_runtime_env_atomic(lines);
            log::info("[XWayland] Propagated DISPLAY='{}' to {}", display_name, user_env);
        } catch (const std::exception& e) {
            log::warn("[XWayland] Failed to write DISPLAY to user runtime env: {}", e.what());
        }

        // 2. Propagate to systemd user manager via sd_bus SetEnvironment
        sd_bus* bus = nullptr;
        int r = sd_bus_open_user(&bus);
        if (r >= 0 && bus) {
            sd_bus_message* m = nullptr;
            r = sd_bus_message_new_method_call(
                bus, &m,
                "org.freedesktop.systemd1",
                "/org/freedesktop/systemd1",
                "org.freedesktop.systemd1.Manager",
                "SetEnvironment");
            if (r >= 0 && m) {
                r = sd_bus_message_open_container(m, 'a', "s");
                if (r >= 0) {
                    std::string disp_entry = std::string("DISPLAY=") + display_name;
                    sd_bus_message_append(m, "s", disp_entry.c_str());
                    sd_bus_message_close_container(m);
                    sd_bus_error error = SD_BUS_ERROR_NULL;
                    r = sd_bus_call(bus, m, 0, &error, nullptr);
                    if (r < 0) {
                        log::warn("[XWayland] sd_bus SetEnvironment error: {}",
                                  error.message ? error.message : "unknown");
                    } else {
                        log::info("[XWayland] Successfully set DISPLAY in systemd user manager via sd_bus.");
                    }
                    sd_bus_error_free(&error);
                }
                sd_bus_message_unref(m);
            }
            sd_bus_unref(bus);
        } else {
            log::warn("[XWayland] sd_bus_open_user returned {} (user session bus not available)", r);
        }
    }

} // namespace tinexus::comp
