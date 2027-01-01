// Copyright (c) 2026 Abhishek Gour
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wlroots_backend_internal.hpp"

namespace tinexus::comp {

bool WlrootsBackend::is_authorized_lock_surface(const struct wlr_surface* surface) const noexcept {
        if (!surface) {
            return false;
        }
        struct wlr_surface* root = wlr_surface_get_root_surface(const_cast<struct wlr_surface*>(surface));
        if (!root) {
            root = const_cast<struct wlr_surface*>(surface);
        }
        if (m_lock_surface && (surface == m_lock_surface || root == m_lock_surface)) {
            return true;
        }
        for (const auto& ls : m_lock_surfaces) {
            if (ls && ls->lock_surface && ls->lock_surface->surface &&
                (surface == ls->lock_surface->surface || root == ls->lock_surface->surface)) {
                return true;
            }
        }
        return false;
    }

void WlrootsBackend::sync_locked_flag() noexcept {
        m_is_locked = m_ext_session_locked || m_lock_sm.is_locked() || (m_greeter_mode && m_greeter_locked);
        FocusManager::instance().set_session_locked(m_is_locked);
    }

void WlrootsBackend::set_locked(bool locked) noexcept {
        if (m_greeter_mode) {
            m_greeter_locked = locked;
            sync_locked_flag();
            log::info("[Backend] Greeter lock state: {}", m_is_locked ? "LOCKED" : "UNLOCKED");
            return;
        }
        if (locked) {
            request_lock();
        } else {
            log::warn("[Backend] Ignoring unauthenticated set_locked(false) in user session mode");
        }
    }

bool WlrootsBackend::is_locked() const noexcept { return m_is_locked; }

bool WlrootsBackend::is_greeter_mode() const noexcept { return m_greeter_mode; }

void WlrootsBackend::append_lock_log_file(log::Level lvl, std::string_view msg) noexcept {
        static constexpr size_t kMaxLockLogBytes = 256 * 1024;
        static constexpr size_t kKeepTailBytes   = 128 * 1024;
        const std::string rt = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!tinexus::common::RuntimePaths::ensure_private_dir(rt)) {
            return;
        }
        const std::string log_path = rt + "/lock.log";
        const char* lvl_str = (lvl == log::Level::Warn) ? "WARN"
                            : (lvl == log::Level::Error) ? "ERROR" : "INFO";
        const auto now_s = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string line = std::format("[{}] [{}] {}\n", now_s, lvl_str, msg);

        struct stat st{};
        if (::lstat(log_path.c_str(), &st) == 0) {
            if (S_ISLNK(st.st_mode) || st.st_uid != ::getuid()) {
                ::unlink(log_path.c_str());
            } else if (S_ISREG(st.st_mode) &&
                       static_cast<size_t>(st.st_size) + line.size() > kMaxLockLogBytes) {
                std::string tail;
                int rfd = ::open(log_path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
                if (rfd >= 0) {
                    const off_t skip = (st.st_size > static_cast<off_t>(kKeepTailBytes))
                        ? (st.st_size - static_cast<off_t>(kKeepTailBytes)) : 0;
                    if (skip == 0 || ::lseek(rfd, skip, SEEK_SET) >= 0) {
                        char buf[4096];
                        ssize_t n = 0;
                        while ((n = ::read(rfd, buf, sizeof(buf))) > 0) {
                            tail.append(buf, static_cast<size_t>(n));
                        }
                        if (skip > 0) {
                            const auto nl = tail.find('\n');
                            if (nl != std::string::npos) {
                                tail.erase(0, nl + 1);
                            }
                        }
                    }
                    ::close(rfd);
                }
                const std::string tmp = log_path + ".tmp";
                ::unlink(tmp.c_str());
                int wfd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
                if (wfd >= 0) {
                    const std::string payload = tail + line;
                    ssize_t written = 0;
                    while (written < static_cast<ssize_t>(payload.size())) {
                        ssize_t w = ::write(wfd, payload.data() + written,
                                            payload.size() - static_cast<size_t>(written));
                        if (w > 0) written += w;
                        else if (errno == EINTR) continue;
                        else break;
                    }
                    ::fsync(wfd);
                    ::close(wfd);
                    ::rename(tmp.c_str(), log_path.c_str());
                    return;
                }
            }
        }

        int fd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) {
            ::fchmod(fd, 0600);
            ssize_t written = 0;
            while (written < static_cast<ssize_t>(line.size())) {
                ssize_t w = ::write(fd, line.data() + written, line.size() - static_cast<size_t>(written));
                if (w > 0) written += w;
                else if (errno == EINTR) continue;
                else break;
            }
            ::close(fd);
        }
    }

std::string WlrootsBackend::canonicalize_exe_path(const std::string& p) noexcept {
        std::error_code ec;
        std::filesystem::path can = std::filesystem::weakly_canonical(p, ec);
        if (!ec && !can.empty()) {
            return can.string();
        }
        return p;
    }

void WlrootsBackend::resolve_lock_binary_path() noexcept {
        std::vector<std::string> candidates;
        char self_buf[4096]{};
        ssize_t self_len = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
        if (self_len > 0) {
            self_buf[self_len] = '\0';
            std::filesystem::path self_dir = std::filesystem::path(self_buf).parent_path();
            if (self_dir != "/usr/bin") {
                candidates.push_back((self_dir / "tinexus-lock").string());
            }
        }
        candidates.push_back("/usr/bin/tinexus-lock");
        for (const auto& cand : candidates) {
            if (::access(cand.c_str(), X_OK) == 0) {
                m_lock_bin_path = canonicalize_exe_path(cand);
                log_lock_ctl(log::Level::Info, "[LockCtl] Resolved lock client binary: '{}'", m_lock_bin_path);
                return;
            }
        }
        m_lock_bin_path = "/usr/bin/tinexus-lock";
        log_lock_ctl(log::Level::Warn, "[LockCtl] Defaulting lock client binary path to '{}'", m_lock_bin_path);
    }

void WlrootsBackend::update_lock_cover_geometry() noexcept {
        if (!m_scene_tree_overlay || !m_output_layout) return;
        const bool should_show = !m_greeter_mode && (m_lock_sm.is_locked() || m_ext_session_locked) && !m_shutting_down;
        if (!should_show) {
            if (m_lock_cover_rect) {
                wlr_scene_node_set_enabled(&m_lock_cover_rect->node, false);
            }
            return;
        }
        struct wlr_box layout_box{};
        wlr_output_layout_get_box(m_output_layout, nullptr, &layout_box);
        if (layout_box.width <= 0 || layout_box.height <= 0) {
            return;
        }
        if (m_lock_cover_rect) {
            wlr_scene_node_destroy(&m_lock_cover_rect->node);
            m_lock_cover_rect = nullptr;
        }
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        m_lock_cover_rect = wlr_scene_rect_create(
            m_scene_tree_overlay, layout_box.width, layout_box.height, black);
        if (m_lock_cover_rect) {
            wlr_scene_node_set_position(&m_lock_cover_rect->node, layout_box.x, layout_box.y);
            wlr_scene_node_set_enabled(&m_lock_cover_rect->node, true);
            wlr_scene_node_lower_to_bottom(&m_lock_cover_rect->node);
        }
        // Always keep ext-session-lock surfaces above the safety cover rect.
        for (const auto& ls : m_lock_surfaces) {
            if (ls && ls->scene_tree) {
                wlr_scene_node_raise_to_top(&ls->scene_tree->node);
            }
        }
    }

bool WlrootsBackend::verify_lock_peer(int client_fd, pid_t& out_pid) const noexcept {
        out_pid = -1;
        struct ucred cred{};
        socklen_t len = sizeof(cred);
        if (::getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
            len != sizeof(cred)) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] SO_PEERCRED failed: {}", std::strerror(errno));
            return false;
        }
        if (cred.uid != ::getuid() || cred.pid <= 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer uid={} pid={} rejected (expected uid={})",
                         cred.uid, cred.pid, ::getuid());
            return false;
        }
        const pid_t tracked = m_lock_sm.tracked_pid();
        if (tracked <= 0 || cred.pid != tracked) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer pid={} != tracked lock pid={}", cred.pid, tracked);
            return false;
        }
        char proc_exe[64]{};
        std::snprintf(proc_exe, sizeof(proc_exe), "/proc/%d/exe", static_cast<int>(cred.pid));
        char exe_buf[4096]{};
        ssize_t n = ::readlink(proc_exe, exe_buf, sizeof(exe_buf) - 1);
        if (n <= 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] readlink({}) failed: {}", proc_exe, std::strerror(errno));
            return false;
        }
        exe_buf[n] = '\0';
        std::string exe_path(exe_buf);
        static constexpr const char kDeletedSuffix[] = " (deleted)";
        if (exe_path.size() >= sizeof(kDeletedSuffix) - 1 &&
            exe_path.compare(exe_path.size() - (sizeof(kDeletedSuffix) - 1),
                             sizeof(kDeletedSuffix) - 1, kDeletedSuffix) == 0) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Rejecting peer pid={} with deleted executable '{}'",
                         cred.pid, exe_path);
            return false;
        }
        const std::string canon_exe = canonicalize_exe_path(exe_path);
        if (exe_path != m_lock_bin_path && canon_exe != m_lock_bin_path) {
            log_lock_ctl(log::Level::Warn, "[LockCtl] Peer pid={} exe '{}' does not match '{}'",
                         cred.pid, exe_path, m_lock_bin_path);
            return false;
        }
        out_pid = cred.pid;
        return true;
    }

void WlrootsBackend::close_lock_ctl_client(LockCtlClientConn* conn) noexcept {
        if (!conn) return;
        if (conn->src) {
            wl_event_source_remove(conn->src);
            conn->src = nullptr;
        }
        if (conn->fd >= 0) {
            ::close(conn->fd);
            conn->fd = -1;
        }
        auto it = std::find_if(m_lock_ctl_clients.begin(), m_lock_ctl_clients.end(),
            [conn](const auto& p) { return p.get() == conn; });
        if (it != m_lock_ctl_clients.end()) {
            m_lock_ctl_clients.erase(it);
        }
    }

void WlrootsBackend::send_lock_ctl_reply(int fd, std::string_view msg) noexcept {
        ssize_t sent = 0;
        while (sent < static_cast<ssize_t>(msg.size())) {
            ssize_t w = ::send(fd, msg.data() + sent,
                               msg.size() - static_cast<size_t>(sent), MSG_NOSIGNAL);
            if (w > 0) {
                sent += w;
            } else if (errno == EINTR) {
                continue;
            } else {
                break;
            }
        }
    }

int WlrootsBackend::handle_lock_ctl_client_fd(int fd, uint32_t mask, void* data) {
        auto* conn = static_cast<LockCtlClientConn*>(data);
        if (!conn || !conn->backend) return 0;
        WlrootsBackend* self = conn->backend;
        if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
            self->close_lock_ctl_client(conn);
            return 0;
        }
        char buf[64]{};
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                return 0;
            }
            self->close_lock_ctl_client(conn);
            return 0;
        }
        conn->buf.append(buf, static_cast<size_t>(n));
        if (conn->buf.size() > 64) {
            send_lock_ctl_reply(fd, "denied\n");
            self->close_lock_ctl_client(conn);
            return 0;
        }
        auto nl = conn->buf.find('\n');
        if (nl == std::string::npos) {
            return 0;
        }
        std::string cmd = conn->buf.substr(0, nl);
        while (!cmd.empty() && cmd.back() == '\r') {
            cmd.pop_back();
        }
        pid_t peer_pid = -1;
        if (cmd == "subscribe_keys" && self->verify_lock_peer(fd, peer_pid)) {
            conn->subscribed_keys = true;
            conn->buf.erase(0, nl + 1);
            const std::string line = tinexus::common::lockkeys::format_lock_ctl_keys_line(
                self->m_caps_locked, self->m_num_locked, self->m_has_numpad);
            send_lock_ctl_reply(fd, line);
            return 0;
        }
        if (cmd == "unlock" && self->verify_lock_peer(fd, peer_pid)) {
            if (self->m_lock_sm.unlock_request(peer_pid, monotonic_ms())) {
                log_lock_ctl(log::Level::Info, "[LockCtl] Authenticated unlock accepted for pid={}", peer_pid);
                send_lock_ctl_reply(fd, "ok\n");
                if (self->m_lock_unlock_timeout_timer) {
                    wl_event_source_timer_update(self->m_lock_unlock_timeout_timer, 1500);
                } else if (struct wl_event_loop* loop = wl_display_get_event_loop(self->m_display)) {
                    self->m_lock_unlock_timeout_timer =
                        wl_event_loop_add_timer(loop, handle_lock_unlock_timeout, self);
                    if (self->m_lock_unlock_timeout_timer) {
                        wl_event_source_timer_update(self->m_lock_unlock_timeout_timer, 1500);
                    }
                }
                self->close_lock_ctl_client(conn);
                return 0;
            }
        }
        log_lock_ctl(log::Level::Warn, "[LockCtl] Denied control request cmd='{}'", cmd);
        send_lock_ctl_reply(fd, "denied\n");
        self->close_lock_ctl_client(conn);
        return 0;
    }

int WlrootsBackend::handle_lock_ctl_accept(int listen_fd, uint32_t mask, void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) return 0;
        struct wl_event_loop* loop = wl_display_get_event_loop(self->m_display);
        if (!loop) return 0;
        for (;;) {
            int cfd = ::accept4(listen_fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (cfd < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (self->m_lock_ctl_clients.size() >= 16) {
                ::close(cfd);
                continue;
            }
            auto conn = std::make_unique<LockCtlClientConn>();
            conn->fd = cfd;
            conn->backend = self;
            conn->src = wl_event_loop_add_fd(loop, cfd, WL_EVENT_READABLE, handle_lock_ctl_client_fd, conn.get());
            if (!conn->src) {
                ::close(cfd);
                continue;
            }
            self->m_lock_ctl_clients.push_back(std::move(conn));
        }
        return 0;
    }

void WlrootsBackend::setup_lock_ctl_socket() noexcept {
        if (m_lock_ctl_listen_fd >= 0) return;
        const std::string runtime_dir = tinexus::common::RuntimePaths::get_runtime_dir();
        if (!tinexus::common::RuntimePaths::ensure_private_dir(runtime_dir)) {
            log_lock_ctl(log::Level::Error, "[LockCtl] Failed to ensure private runtime dir '{}'", runtime_dir);
            return;
        }
        m_lock_ctl_sock_path = runtime_dir + "/lock-ctl.sock";
        struct sockaddr_un addr{};
        if (m_lock_ctl_sock_path.size() >= sizeof(addr.sun_path)) {
            log_lock_ctl(log::Level::Error, "[LockCtl] Socket path too long: '{}'", m_lock_ctl_sock_path);
            m_lock_ctl_sock_path.clear();
            return;
        }
        ::unlink(m_lock_ctl_sock_path.c_str());
        int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] socket() failed: {}", std::strerror(errno));
            return;
        }
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, m_lock_ctl_sock_path.c_str(), sizeof(addr.sun_path) - 1);
        if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] bind({}) failed: {}", m_lock_ctl_sock_path, std::strerror(errno));
            ::close(fd);
            return;
        }
        ::chmod(m_lock_ctl_sock_path.c_str(), 0600);
        if (::listen(fd, 8) != 0) {
            log_lock_ctl(log::Level::Error, "[LockCtl] listen() failed: {}", std::strerror(errno));
            ::close(fd);
            ::unlink(m_lock_ctl_sock_path.c_str());
            return;
        }
        struct wl_event_loop* loop = wl_display_get_event_loop(m_display);
        if (!loop) {
            ::close(fd);
            return;
        }
        m_lock_ctl_listen_fd = fd;
        m_lock_ctl_listen_src = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, handle_lock_ctl_accept, this);
        log_lock_ctl(log::Level::Info, "[LockCtl] Listening on '{}' (0600)", m_lock_ctl_sock_path);
    }

void WlrootsBackend::clear_lock_process_monitors() noexcept {
        if (m_lock_pidfd_src) {
            wl_event_source_remove(m_lock_pidfd_src);
            m_lock_pidfd_src = nullptr;
        }
        if (m_lock_pidfd >= 0) {
            ::close(m_lock_pidfd);
            m_lock_pidfd = -1;
        }
        if (m_lock_reap_poll_timer) {
            wl_event_source_remove(m_lock_reap_poll_timer);
            m_lock_reap_poll_timer = nullptr;
        }
        if (m_lock_unlock_timeout_timer) {
            wl_event_source_remove(m_lock_unlock_timeout_timer);
            m_lock_unlock_timeout_timer = nullptr;
        }
    }

void WlrootsBackend::finish_unlock_transition() noexcept {
        set_lock_surface(nullptr);
        sync_locked_flag();
        update_lock_cover_geometry();
        set_layer_surfaces_enabled(true);
        restore_top_window_focus();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        log_lock_ctl(log::Level::Info, "[LockCtl] Session transitioned cleanly to UNLOCKED");
    }

void WlrootsBackend::schedule_lock_respawn(int delay_ms) noexcept {
        if (m_stopping || m_shutting_down || m_greeter_mode) return;
        struct wl_event_loop* loop = m_display ? wl_display_get_event_loop(m_display) : nullptr;
        if (!loop) return;
        if (!m_lock_respawn_timer) {
            m_lock_respawn_timer = wl_event_loop_add_timer(loop, handle_lock_respawn_timer, this);
        }
        if (m_lock_respawn_timer) {
            wl_event_source_timer_update(m_lock_respawn_timer, delay_ms);
        }
    }

void WlrootsBackend::handle_lock_process_exited(pid_t pid, int status) noexcept {
        const bool was_expected = (m_lock_sm.state() == LockState::UNLOCKING);
        clear_lock_process_monitors();
        if (m_stopping || m_shutting_down) return;
        const auto respawn = m_lock_sm.lock_client_exited(pid, was_expected);
        sync_locked_flag();
        if (respawn.finished_unlock || m_lock_sm.state() == LockState::UNLOCKED) {
            finish_unlock_transition();
            return;
        }
        set_lock_surface(nullptr);
        FocusManager::instance().set_keyboard_focus(nullptr);
        FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        invalidate_unlocked_composed_buffers();
        update_lock_cover_geometry();
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        if (respawn.should_respawn) {
            const int delay = (respawn.backoff_ms > 0) ? respawn.backoff_ms : 250;
            log_lock_ctl(log::Level::Warn,
                         "[LockCtl] tinexus-lock (pid={}) exited unexpectedly (status={}) while LOCKED; respawning in {}ms",
                         pid, status, delay);
            schedule_lock_respawn(delay);
        }
    }

int WlrootsBackend::handle_lock_pidfd(int /*fd*/, uint32_t /*mask*/, void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self) return 0;
        const pid_t pid = self->m_lock_sm.tracked_pid();
        int status = 0;
        if (pid > 0) {
            pid_t w = ::waitpid(pid, &status, WNOHANG);
            if (w == 0) return 0;
        }
        self->handle_lock_process_exited(pid, status);
        return 0;
    }

int WlrootsBackend::handle_lock_reap_poll(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self) return 0;
        const pid_t pid = self->m_lock_sm.tracked_pid();
        if (pid <= 0) {
            self->clear_lock_process_monitors();
            return 0;
        }
        int status = 0;
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == 0) {
            if (self->m_lock_reap_poll_timer) {
                wl_event_source_timer_update(self->m_lock_reap_poll_timer, 200);
            }
            return 0;
        }
        self->handle_lock_process_exited(pid, status);
        return 0;
    }

int WlrootsBackend::handle_lock_respawn_timer(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_stopping || self->m_shutting_down || self->m_greeter_mode) return 0;
        if (self->m_current_lock != nullptr) return 0;
        if (self->m_lock_sm.state() == LockState::LOCKED && self->m_lock_sm.tracked_pid() <= 0) {
            self->spawn_tracked_lock_client();
        }
        return 0;
    }

int WlrootsBackend::handle_lock_unlock_timeout(void* data) {
        auto* self = static_cast<WlrootsBackend*>(data);
        if (!self || self->m_shutting_down) return 0;
        if (self->m_lock_sm.should_force_unlock_timeout(monotonic_ms())) {
            const pid_t pid = self->m_lock_sm.tracked_pid();
            if (pid > 0) {
                log_lock_ctl(log::Level::Warn, "[LockCtl] Unlock grace timeout expired for pid={}, sending SIGKILL", pid);
                if (::kill(pid, SIGKILL) != 0 && errno == ESRCH) {
                    int st = 0;
                    ::waitpid(pid, &st, WNOHANG);
                    self->handle_lock_process_exited(pid, st);
                }
            }
        }
        return 0;
    }

bool WlrootsBackend::spawn_tracked_lock_client() noexcept {
        if (m_greeter_mode || m_stopping || m_shutting_down) return false;
        if (m_lock_sm.tracked_pid() > 0) return true;
        if (m_lock_bin_path.empty()) resolve_lock_binary_path();

        const std::string rundir_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
        std::string wayland_disp = m_wayland_socket;
        if (wayland_disp.empty()) {
            const char* wd = std::getenv("WAYLAND_DISPLAY");
            wayland_disp = (wd && *wd) ? wd : "wayland-0";
        }
        const std::string bin_path = m_lock_bin_path;

        clear_lock_process_monitors();
        pid_t pid = ::fork();
        if (pid < 0) {
            log_lock_ctl(log::Level::Error,
                         "[LockCtl] fork() failed while locked: {}; keeping black cover and scheduling retry",
                         std::strerror(errno));
            schedule_lock_respawn(150);
            return false;
        }
        if (pid == 0) {
            std::signal(SIGCHLD, SIG_DFL);
            std::signal(SIGPIPE, SIG_DFL);
            long open_max = ::sysconf(_SC_OPEN_MAX);
            int max_fd = (open_max > 3 && open_max <= 4096) ? static_cast<int>(open_max) : 1024;
            for (int fd = 3; fd < max_fd; ++fd) {
                ::close(fd);
            }
            ::setenv("XDG_RUNTIME_DIR", rundir_str.c_str(), 1);
            ::setenv("WAYLAND_DISPLAY", wayland_disp.c_str(), 1);
            ::setenv("QT_QPA_PLATFORM", "wayland", 1);
            ::setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);
            ::setenv("QT_PLUGIN_PATH", "/usr/lib/x86_64-linux-gnu/qt6/plugins", 0);
            ::setenv("QML_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
            ::setenv("QML2_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
            ::setsid();
            const char* const argv[] = { bin_path.c_str(), nullptr };
            ::execv(bin_path.c_str(), const_cast<char* const*>(argv));
            ::_exit(127);
        }

        m_lock_sm.lock_client_started(pid);
        sync_locked_flag();
        struct wl_event_loop* loop = m_display ? wl_display_get_event_loop(m_display) : nullptr;
        if (loop) {
            int pfd = static_cast<int>(::syscall(SYS_pidfd_open, pid, 0));
            if (pfd >= 0) {
                ::fcntl(pfd, F_SETFD, FD_CLOEXEC);
                m_lock_pidfd = pfd;
                m_lock_pidfd_src = wl_event_loop_add_fd(loop, pfd, WL_EVENT_READABLE, handle_lock_pidfd, this);
            } else if (errno == ESRCH) {
                int st = 0;
                ::waitpid(pid, &st, WNOHANG);
                handle_lock_process_exited(pid, st);
                return false;
            } else {
                m_lock_reap_poll_timer = wl_event_loop_add_timer(loop, handle_lock_reap_poll, this);
                if (m_lock_reap_poll_timer) {
                    wl_event_source_timer_update(m_lock_reap_poll_timer, 200);
                }
            }
        }
        log_lock_ctl(log::Level::Info, "[LockCtl] Spawned tracked lock client '{}' (pid={})", bin_path, pid);
        return true;
    }

bool WlrootsBackend::request_lock() noexcept {
        if (m_greeter_mode || m_shutting_down) {
            return false;
        }
        const bool transitioned = m_lock_sm.request_lock();
        sync_locked_flag();
        if (!transitioned) {
            return true;
        }
        log_lock_ctl(log::Level::Info, "[LockCtl] Session entering fail-closed LOCKED state");
        dismiss_launcher();
        set_lock_surface(nullptr);
        set_layer_surfaces_enabled(false);
        invalidate_unlocked_composed_buffers();
        update_lock_cover_geometry();
        FocusManager::instance().set_keyboard_focus(nullptr);
        FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        mark_all_outputs_overlay_dirty(true);
        schedule_all_outputs_frame();
        return spawn_tracked_lock_client();
    }

void WlrootsBackend::cleanup_lock_control() noexcept {
        clear_lock_process_monitors();
        if (m_lock_respawn_timer) {
            wl_event_source_remove(m_lock_respawn_timer);
            m_lock_respawn_timer = nullptr;
        }
        while (!m_lock_ctl_clients.empty()) {
            close_lock_ctl_client(m_lock_ctl_clients.back().get());
        }
        if (m_lock_ctl_listen_src) {
            wl_event_source_remove(m_lock_ctl_listen_src);
            m_lock_ctl_listen_src = nullptr;
        }
        if (m_lock_ctl_listen_fd >= 0) {
            ::close(m_lock_ctl_listen_fd);
            m_lock_ctl_listen_fd = -1;
        }
        if (!m_lock_ctl_sock_path.empty()) {
            ::unlink(m_lock_ctl_sock_path.c_str());
            m_lock_ctl_sock_path.clear();
        }
    }

void WlrootsBackend::set_lock_surface(struct wlr_surface* surface) noexcept {
        if (m_lock_surface == surface) return;
        if (m_lock_surface_destroy_listener.link.next) {
            wl_list_remove(&m_lock_surface_destroy_listener.link);
            m_lock_surface_destroy_listener.link.next = nullptr;
        }
        m_lock_surface = surface;
        if (m_lock_surface) {
            m_lock_surface_destroy_listener.notify = [](struct wl_listener* l, void*) {
                WlrootsBackend* b = wl_container_of(l, b, m_lock_surface_destroy_listener);
                if (b->m_lock_surface_destroy_listener.link.next) {
                    wl_list_remove(&b->m_lock_surface_destroy_listener.link);
                    b->m_lock_surface_destroy_listener.link.next = nullptr;
                }
                b->m_lock_surface = nullptr;
                if (b->m_is_locked) {
                    FocusManager::instance().set_keyboard_focus(nullptr);
                    FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
                }
            };
            wl_signal_add(&m_lock_surface->events.destroy, &m_lock_surface_destroy_listener);
        }
    }

void WlrootsBackend::handle_new_session_lock(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_new_session_lock_listener);
        auto* lock = static_cast<struct wlr_session_lock_v1*>(data);
        if (self->m_current_lock != nullptr) {
            log::warn("[SessionLock] Session is already locked; rejecting duplicate lock request");
            wlr_session_lock_v1_destroy(lock);
            return;
        }

        log::info("[SessionLock] ext-session-lock-v1: lock requested (lock={})", static_cast<void*>(lock));
        self->m_current_lock = lock;
        self->m_ext_session_locked = true;
        self->sync_locked_flag();
        self->dismiss_launcher();
        self->set_layer_surfaces_enabled(false);
        self->invalidate_unlocked_composed_buffers();
        self->update_lock_cover_geometry();
        FocusManager::instance().set_keyboard_focus(nullptr);
        FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        self->mark_all_outputs_overlay_dirty(true);

        self->m_session_lock_new_surface_listener.notify = handle_session_lock_new_surface;
        wl_signal_add(&lock->events.new_surface, &self->m_session_lock_new_surface_listener);

        self->m_session_lock_unlock_listener.notify = handle_session_lock_unlock;
        wl_signal_add(&lock->events.unlock, &self->m_session_lock_unlock_listener);

        self->m_session_lock_destroy_listener.notify = handle_session_lock_destroy;
        wl_signal_add(&lock->events.destroy, &self->m_session_lock_destroy_listener);
    }

void WlrootsBackend::handle_session_lock_new_surface(struct wl_listener* listener, void* data) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_new_surface_listener);
        auto* lock_surface = static_cast<struct wlr_session_lock_surface_v1*>(data);
        log::info("[SessionLock] New lock surface: surface={} output={}",
                  static_cast<void*>(lock_surface->surface), static_cast<void*>(lock_surface->output));

        auto wrapper = std::make_unique<SessionLockSurfaceWrapper>();
        wrapper->lock_surface = lock_surface;
        wrapper->backend = self;

        wrapper->scene_tree = wlr_scene_subsurface_tree_create(self->m_scene_tree_overlay, lock_surface->surface);
        if (!wrapper->scene_tree) {
            log::error("[SessionLock] wlr_scene_subsurface_tree_create returned null for lock surface");
            return;
        }
        wrapper->scene_tree_destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, scene_tree_destroy);
            safe_remove_listener(wrap->scene_tree_destroy);
            wrap->scene_tree = nullptr;
        };
        wl_signal_add(&wrapper->scene_tree->node.events.destroy, &wrapper->scene_tree_destroy);
        lock_surface->data = wrapper.get();

        struct wlr_box box{0, 0, 0, 0};
        if (lock_surface->output) {
            wlr_output_layout_get_box(self->m_output_layout, lock_surface->output, &box);
            int w = lock_surface->output->width;
            int h = lock_surface->output->height;
            wlr_output_effective_resolution(lock_surface->output, &w, &h);
            box.width = w;
            box.height = h;
        }
        wlr_scene_node_set_position(&wrapper->scene_tree->node, box.x, box.y);
        wlr_session_lock_surface_v1_configure(lock_surface, static_cast<uint32_t>(box.width), static_cast<uint32_t>(box.height));

        wrapper->destroy.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, destroy);
            if (!wrap || !wrap->backend) return;
            WlrootsBackend* b = wrap->backend;
            if (wrap->lock_surface && b->m_lock_surface == wrap->lock_surface->surface) {
                b->set_lock_surface(nullptr);
            }
            if (wrap->destroy.link.next) { wl_list_remove(&wrap->destroy.link); wrap->destroy.link.next = nullptr; }
            if (wrap->commit.link.next)  { wl_list_remove(&wrap->commit.link);  wrap->commit.link.next  = nullptr; }
            safe_remove_listener(wrap->scene_tree_destroy);
            if (wrap->scene_tree) {
                wlr_scene_node_destroy(&wrap->scene_tree->node);
                wrap->scene_tree = nullptr;
            }
            auto it = std::find_if(b->m_lock_surfaces.begin(), b->m_lock_surfaces.end(),
                [wrap](const auto& p) { return p.get() == wrap; });
            if (it != b->m_lock_surfaces.end()) {
                b->m_lock_surfaces.erase(it);
            }
        };
        wl_signal_add(&lock_surface->events.destroy, &wrapper->destroy);

        wrapper->commit.notify = [](struct wl_listener* l, void* /*data*/) {
            SessionLockSurfaceWrapper* wrap = wl_container_of(l, wrap, commit);
            if (!wrap || !wrap->backend || !wrap->lock_surface) return;
            struct wlr_surface* surface = wrap->lock_surface->surface;
            if (surface && surface->mapped) {
                struct wlr_output* prim = wrap->backend->get_primary_output();
                const bool is_primary = (prim == nullptr || wrap->lock_surface->output == prim);
                if (wrap->scene_tree) {
                    wlr_scene_node_raise_to_top(&wrap->scene_tree->node);
                }
                if (wrap->backend->m_lock_surface == nullptr || is_primary) {
                    wrap->backend->set_lock_surface(surface);
                    FocusManager::instance().set_keyboard_focus(surface);
                }
                wrap->backend->dismiss_splash_curtain("ext-session-lock");
                wrap->backend->mark_output_overlay_dirty(wrap->lock_surface->output, true);
            }
        };
        wl_signal_add(&lock_surface->surface->events.commit, &wrapper->commit);

        const bool first_surface = self->m_lock_surfaces.empty();
        self->m_lock_surfaces.push_back(std::move(wrapper));
        self->update_lock_cover_geometry();
        if (first_surface && self->m_current_lock) {
            wlr_session_lock_v1_send_locked(self->m_current_lock);
        }
    }

void WlrootsBackend::handle_session_lock_unlock(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_unlock_listener);
        log::info("[SessionLock] Session UNLOCKED by authorized protocol client");
        self->m_ext_session_locked = false;
        self->m_ext_lock_respawn_attempts = 0;
        if (self->m_lock_sm.tracked_pid() <= 0 && self->m_lock_sm.state() == LockState::LOCKED) {
            self->m_lock_sm.reset();
            if (self->m_lock_respawn_timer) {
                wl_event_source_timer_update(self->m_lock_respawn_timer, 0);
            }
        }
        self->sync_locked_flag();
        self->set_lock_surface(nullptr);
        self->set_layer_surfaces_enabled(true);
        self->mark_all_outputs_overlay_dirty(true);

        self->m_current_lock = nullptr;

        if (self->m_active_toplevel) {
            self->focus_toplevel(self->m_active_toplevel);
        } else if (!self->m_toplevels.empty()) {
            self->focus_toplevel(self->m_toplevels.back().get());
        } else {
            FocusManager::instance().set_keyboard_focus(nullptr);
        }
    }

void WlrootsBackend::handle_session_lock_destroy(struct wl_listener* listener, void* /*data*/) {
        WlrootsBackend* self = wl_container_of(listener, self, m_session_lock_destroy_listener);
        log::info("[SessionLock] Lock object destroyed");
        if (self->m_session_lock_new_surface_listener.link.next) {
            wl_list_remove(&self->m_session_lock_new_surface_listener.link);
            self->m_session_lock_new_surface_listener.link.next = nullptr;
        }
        if (self->m_session_lock_unlock_listener.link.next) {
            wl_list_remove(&self->m_session_lock_unlock_listener.link);
            self->m_session_lock_unlock_listener.link.next = nullptr;
        }
        if (self->m_session_lock_destroy_listener.link.next) {
            wl_list_remove(&self->m_session_lock_destroy_listener.link);
            self->m_session_lock_destroy_listener.link.next = nullptr;
        }
        self->m_current_lock = nullptr;
        // Decision 2: if lock was destroyed without unlock (e.g. client crash), keep safety cover active.
        self->sync_locked_flag();
        if (self->m_is_locked) {
            self->set_lock_surface(nullptr);
            FocusManager::instance().set_keyboard_focus(nullptr);
            FocusManager::instance().update_pointer_focus(PickResult{nullptr, 0.0, 0.0}, 0);
        }
        self->invalidate_unlocked_composed_buffers();
        self->update_lock_cover_geometry();
        if (self->m_ext_session_locked && !self->m_stopping && !self->m_shutting_down && !self->m_greeter_mode &&
            self->m_lock_sm.tracked_pid() <= 0) {
            static constexpr size_t kMaxExtLockRespawnAttempts = 5;
            if (self->m_ext_lock_respawn_attempts < kMaxExtLockRespawnAttempts) {
                const auto& backoffs = LockStateMachine::kRespawnBackoffsMs;
                const int delay_ms = backoffs[std::min(self->m_ext_lock_respawn_attempts, backoffs.size() - 1)];
                ++self->m_ext_lock_respawn_attempts;
                (void)self->m_lock_sm.request_lock();
                self->sync_locked_flag();
                log::warn("[SessionLock] ext-session-lock-v1 client died while locked; respawning tinexus-lock in {}ms (attempt {}/{})",
                          delay_ms, self->m_ext_lock_respawn_attempts, kMaxExtLockRespawnAttempts);
                self->schedule_lock_respawn(delay_ms);
            } else {
                log::error("[SessionLock] ext-session-lock-v1 client died and max respawn attempts ({}) exhausted; keeping black lock cover active",
                           kMaxExtLockRespawnAttempts);
            }
        }
    }

} // namespace tinexus::comp
