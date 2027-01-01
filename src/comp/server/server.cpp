// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/server/server.hpp"
#include "comp/backend/backend.hpp"
#include "comp/output/output_manager.hpp"
#include "comp/cursor/cursor_manager.hpp"
#include "comp/workspace/workspace_manager.hpp"
#include "comp/render/frame_scheduler.hpp"
#include "comp/input/shortcut_engine.hpp"
#include "comp/input/seat_manager.hpp"
#include "common/logger.hpp"
#include "common/RuntimePaths.hpp"
#include "common/RestoreClient.hpp"
#include "common/AudioUtils.hpp"
#include "common/BacklightUtils.hpp"
#include <thread>
#include <chrono>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <poll.h>

#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/dock_protocol.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include "comp/focus/focus_manager.hpp"

#include <wayland-server-core.h>

static int handle_cmd_fifo(int fd, uint32_t mask, void* data) {
    if (mask & WL_EVENT_READABLE) {
        auto* backend = static_cast<tinexus::comp::Backend*>(data);
        char buf[1024];
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            std::istringstream iss(buf);
            std::string cmd;
            while (std::getline(iss, cmd)) {
                while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == '\n')) {
                    cmd.pop_back();
                }
                if (cmd.empty()) continue;
                if (cmd.starts_with("focus ")) {
                    std::string app_id = cmd.substr(6);
                    backend->focus_app(app_id);
                } else if (cmd.starts_with("click_ssd")) {
                    tinexus::log::info("[Server] Simulating click at cursor position via FIFO");
                    backend->simulate_click(0x110, 1);
                    backend->simulate_click(0x110, 0);
                } else if (cmd.starts_with("btn_down")) {
                    tinexus::log::info("[Server] Simulating button down via FIFO");
                    backend->simulate_click(0x110, 1);
                } else if (cmd.starts_with("btn_up")) {
                    tinexus::log::info("[Server] Simulating button up via FIFO");
                    backend->simulate_click(0x110, 0);
                } else if (cmd.starts_with("click")) {
                    tinexus::log::info("[Server] Simulating pointer click via FIFO");
                    tinexus::comp::SeatManager::instance().notify_button(0, 0x110, 1);
                    tinexus::comp::SeatManager::instance().notify_button(0, 0x110, 0);
                } else if (cmd.starts_with("fullscreen")) {
                    tinexus::log::info("[Server] Fullscreen toggle via FIFO");
                    backend->fullscreen_active_window();
                } else if (cmd.starts_with("show_desktop")) {
                    tinexus::log::info("[Server] Show desktop (minimize) via FIFO");
                    backend->show_desktop_minimize();
                } else if (cmd.starts_with("restore_desktop")) {
                    tinexus::log::info("[Server] Restore desktop via FIFO");
                    backend->show_desktop_restore();
                } else if (cmd.starts_with("lock")) {
                    tinexus::log::info("[Server] Lock requested via FIFO");
                    backend->request_lock();
                } else if (cmd.starts_with("screenshot ")) {
                    std::string path = cmd.substr(11);
                    while (!path.empty() && path.back() == ' ') path.pop_back();
                    tinexus::log::info("[Server] Requested screenshot to '{}'", path);
                    backend->dump_screenshot(path);
                } else if (cmd.starts_with("warp ")) {
                    double x = 0, y = 0;
                    if (sscanf(cmd.c_str() + 5, "%lf %lf", &x, &y) == 2) {
                        backend->warp_cursor(x, y);
                    }
                } else if (cmd.starts_with("dump_output_frame ")) {
                    char conn_buf[128]{};
                    char path_buf[512]{};
                    if (sscanf(cmd.c_str() + 18, "%127s %511s", conn_buf, path_buf) == 2) {
                        backend->dump_output_frame(conn_buf, path_buf);
                    }
                } else if (cmd.starts_with("dump_layout ")) {
                    std::string path = cmd.substr(12);
                    while (!path.empty() && path.back() == ' ') path.pop_back();
                    backend->dump_layout_state(path);
                } else if (cmd.starts_with("move_win ")) {
                    char app_buf[128]{};
                    int32_t mx = 0, my = 0;
                    if (sscanf(cmd.c_str() + 9, "%127s %d %d", app_buf, &mx, &my) == 3) {
                        backend->move_window_for_test(app_buf, mx, my);
                    }
                } else if (cmd.starts_with("hotplug_add ")) {
                    uint32_t hw = 0, hh = 0;
                    if (sscanf(cmd.c_str() + 12, "%u %u", &hw, &hh) == 2) {
                        backend->headless_add_output_for_test(hw, hh);
                    }
                } else if (cmd.starts_with("hotplug_remove ")) {
                    std::string conn = cmd.substr(15);
                    while (!conn.empty() && conn.back() == ' ') conn.pop_back();
                    backend->headless_remove_output_for_test(conn);
                } else if (cmd.starts_with("inject_key ")) {
                    uint32_t kc = 0, st = 0;
                    if (sscanf(cmd.c_str() + 11, "%u %u", &kc, &st) == 2) {
                        backend->inject_key_for_test(kc, st);
                    }
                }
            }
        }
    }
    return 1;
}

namespace tinexus::comp {

static TinexusServer* s_instance = nullptr;

TinexusServer* TinexusServer::instance() {
    return s_instance;
}

TinexusServer::TinexusServer() {
    s_instance = this;
}

TinexusServer::~TinexusServer() {
    if (s_instance == this) s_instance = nullptr;
    stop();
    
    // Shutdown backend before destroying display
    if (m_backend) {
        m_backend->shutdown();
        m_backend.reset();
    }

    close_ipc_connection();
    close_ctl_socket();
    if (m_sig_pipe_source) {
        wl_event_source_remove(m_sig_pipe_source);
        m_sig_pipe_source = nullptr;
    }
    if (m_cmd_fifo_source) {
        wl_event_source_remove(m_cmd_fifo_source);
        m_cmd_fifo_source = nullptr;
    }
    if (m_cmd_fifo_fd >= 0) {
        ::close(m_cmd_fifo_fd);
        m_cmd_fifo_fd = -1;
    }

    if (m_wl_display) {
        wl_display_destroy_clients(m_wl_display);
        wl_display_destroy(m_wl_display);
        m_wl_display = nullptr;
    }

    if (m_sig_pipe[0] >= 0) { ::close(m_sig_pipe[0]); m_sig_pipe[0] = -1; }
    if (m_sig_pipe[1] >= 0) { ::close(m_sig_pipe[1]); m_sig_pipe[1] = -1; }
}

void TinexusServer::release_display_for_reexec() noexcept {
    if (m_ipc_retry_timer) {
        wl_event_source_remove(m_ipc_retry_timer);
        m_ipc_retry_timer = nullptr;
    }
    close_ipc_connection();
    close_ctl_socket();
    if (m_sig_pipe_source) {
        wl_event_source_remove(m_sig_pipe_source);
        m_sig_pipe_source = nullptr;
    }
    if (m_cmd_fifo_source) {
        wl_event_source_remove(m_cmd_fifo_source);
        m_cmd_fifo_source = nullptr;
    }
    if (m_cmd_fifo_fd >= 0) {
        ::close(m_cmd_fifo_fd);
        m_cmd_fifo_fd = -1;
    }
    if (m_wl_display) {
        wl_display_destroy_clients(m_wl_display);
        wl_display_destroy(m_wl_display);
        m_wl_display = nullptr;
    }
    m_wl_loop = nullptr;
    if (m_sig_pipe[0] >= 0) { ::close(m_sig_pipe[0]); m_sig_pipe[0] = -1; }
    if (m_sig_pipe[1] >= 0) { ::close(m_sig_pipe[1]); m_sig_pipe[1] = -1; }
}

void TinexusServer::clear_fds_after_reexec_close() noexcept {
    m_ipc_socket = -1;
    m_cmd_fifo_fd = -1;
    m_ctl_sock_fd = -1;
    m_ctl_clients.clear();
    m_sig_pipe[0] = -1;
    m_sig_pipe[1] = -1;
}

void TinexusServer::setup_ctl_socket() {
    close_ctl_socket();
    if (!m_wl_loop || !tinexus::common::RuntimePaths::ensure_runtime_dir()) {
        return;
    }
    const std::string sock_path = tinexus::common::RuntimePaths::get_comp_ctl_socket_path();
    if (sock_path.empty() || sock_path.size() >= sizeof(sockaddr_un::sun_path)) {
        log::warn("TinexusServer: comp-ctl socket path too long or empty.");
        return;
    }
    struct stat st{};
    if (::lstat(sock_path.c_str(), &st) == 0) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != ::getuid()) {
            log::warn("TinexusServer: Refusing to replace unsafe comp-ctl path '{}'", sock_path);
            return;
        }
        ::unlink(sock_path.c_str());
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        log::warn("TinexusServer: Failed to create comp-ctl socket: {}", strerror(errno));
        return;
    }
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, sock_path.c_str(), sock_path.size());
    if (::bind(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        log::warn("TinexusServer: Failed to bind comp-ctl socket '{}': {}", sock_path, strerror(errno));
        ::close(fd);
        return;
    }
    ::chmod(sock_path.c_str(), 0600);
    if (::listen(fd, 16) != 0) {
        log::warn("TinexusServer: Failed to listen on comp-ctl socket '{}': {}", sock_path, strerror(errno));
        ::close(fd);
        ::unlink(sock_path.c_str());
        return;
    }
    m_ctl_sock_fd = fd;
    m_ctl_sock_path = sock_path;
    m_ctl_sock_source = wl_event_loop_add_fd(m_wl_loop, m_ctl_sock_fd, WL_EVENT_READABLE, handle_ctl_accept, this);
    if (!m_ctl_sock_source) {
        close_ctl_socket();
    }
}

void TinexusServer::close_ctl_socket() noexcept {
    while (!m_ctl_clients.empty()) {
        auto c = std::move(m_ctl_clients.back());
        m_ctl_clients.pop_back();
        if (c->source) {
            wl_event_source_remove(c->source);
            c->source = nullptr;
        }
        if (c->fd >= 0) {
            ::close(c->fd);
            c->fd = -1;
        }
    }
    if (m_ctl_sock_source) {
        wl_event_source_remove(m_ctl_sock_source);
        m_ctl_sock_source = nullptr;
    }
    if (m_ctl_sock_fd >= 0) {
        ::close(m_ctl_sock_fd);
        m_ctl_sock_fd = -1;
    }
    if (!m_ctl_sock_path.empty()) {
        ::unlink(m_ctl_sock_path.c_str());
        m_ctl_sock_path.clear();
    }
}

void TinexusServer::remove_ctl_client(CtlClient* client) noexcept {
    if (!client) return;
    if (client->source) {
        wl_event_source_remove(client->source);
        client->source = nullptr;
    }
    if (client->fd >= 0) {
        ::close(client->fd);
        client->fd = -1;
    }
    for (auto it = m_ctl_clients.begin(); it != m_ctl_clients.end(); ++it) {
        if (it->get() == client) {
            m_ctl_clients.erase(it);
            break;
        }
    }
}

int TinexusServer::handle_ctl_accept(int fd, uint32_t mask, void* data) {
    auto* self = static_cast<TinexusServer*>(data);
    if (!self || !(mask & WL_EVENT_READABLE)) {
        return 0;
    }
    constexpr size_t kMaxCtlClients = 16;
    for (int i = 0; i < 16; ++i) {
        int cfd = ::accept4(fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (cfd < 0) {
            break;
        }
        if (self->m_ctl_clients.size() >= kMaxCtlClients) {
            static constexpr const char kBusy[] = "MISS\n";
            (void)::send(cfd, kBusy, sizeof(kBusy) - 1, MSG_NOSIGNAL | MSG_DONTWAIT);
            ::close(cfd);
            continue;
        }
        auto client = std::make_unique<CtlClient>();
        client->server = self;
        client->fd = cfd;
        client->source = wl_event_loop_add_fd(self->m_wl_loop, cfd,
                                              WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
                                              handle_ctl_client, client.get());
        if (!client->source) {
            ::close(cfd);
            continue;
        }
        self->m_ctl_clients.push_back(std::move(client));
    }
    return 0;
}

int TinexusServer::handle_ctl_client(int fd, uint32_t mask, void* data) {
    auto* client = static_cast<CtlClient*>(data);
    if (!client || !client->server) {
        return 0;
    }
    TinexusServer* self = client->server;
    if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
        self->remove_ctl_client(client);
        return 0;
    }
    if (!(mask & WL_EVENT_READABLE)) {
        return 0;
    }

    char tmp[512];
    ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
    if (n == 0) {
        self->remove_ctl_client(client);
        return 0;
    }
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return 0;
        }
        self->remove_ctl_client(client);
        return 0;
    }
    client->buf.append(tmp, static_cast<size_t>(n));
    if (client->buf.size() > 512) {
        static constexpr const char kMiss[] = "MISS\n";
        (void)::send(fd, kMiss, sizeof(kMiss) - 1, MSG_NOSIGNAL | MSG_DONTWAIT);
        self->remove_ctl_client(client);
        return 0;
    }

    const size_t nl = client->buf.find('\n');
    if (nl == std::string::npos) {
        return 0;
    }

    std::string line = client->buf.substr(0, nl);
    while (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }

    bool ok = false;
    if (self->m_backend) {
        if (line.starts_with("restore ")) {
            const std::string app_id = line.substr(8);
            if (tinexus::common::is_valid_ctl_app_id(app_id)) {
                ok = self->m_backend->restore_window_by_app_id(app_id);
            }
        } else if (line == "lock_confirm") {
            (void)self->m_backend->request_lock();
            ok = self->m_backend->is_locked();
        } else if (line == "is_locked") {
            ok = self->m_backend->is_locked();
        }
    }
    const char* reply = ok ? "OK\n" : "MISS\n";
    (void)::send(fd, reply, std::strlen(reply), MSG_NOSIGNAL | MSG_DONTWAIT);
    self->remove_ctl_client(client);
    return 0;
}

bool TinexusServer::initialize() {
    log::info("Initializing Tinexus Compositor Server Subsystems...");

    m_wl_display = wl_display_create();
    if (!m_wl_display) {
        log::error("TinexusServer: Failed to create Wayland display!");
        return false;
    }

    m_wl_loop = wl_display_get_event_loop(m_wl_display);
    if (!m_wl_loop) {
        log::error("TinexusServer: Failed to get Wayland event loop!");
        return false;
    }

    if (::pipe2(m_sig_pipe, O_NONBLOCK | O_CLOEXEC) == 0) {
        m_sig_pipe_source = wl_event_loop_add_fd(m_wl_loop, m_sig_pipe[0], WL_EVENT_READABLE, handle_signal_fd, this);
    }

    // 1. Initialize workspaces before backend so per-workspace scene trees are created
    WorkspaceManager::instance().initialize_default_workspaces(9);
    WorkspaceManager::instance().set_state_callback([this]() {
        notify_workspace_state();
    });

    // 2. Create Backend (Wlroots by default)
    m_backend = create_wlroots_backend(m_wl_display);
    if (!m_backend) {
        log::error("TinexusServer: Failed to instantiate backend.");
        return false;
    }

    // 3. Initialize backend (this creates wlr_backend, renderer, allocator, etc)
    if (!m_backend->initialize()) {
        log::error("TinexusServer: Failed to initialize backend.");
        return false;
    }

    // Initialize FIFO command socket for simple IPC (e.g., focus requests)
    tinexus::common::RuntimePaths::ensure_runtime_dir();
    std::string fifo_path = tinexus::common::RuntimePaths::get_comp_fifo_path();
    unlink(fifo_path.c_str());
    mkfifo(fifo_path.c_str(), 0600);
    m_cmd_fifo_fd = open(fifo_path.c_str(), O_RDWR | O_NONBLOCK);
    if (m_cmd_fifo_fd >= 0) {
        m_cmd_fifo_source = wl_event_loop_add_fd(m_wl_loop, m_cmd_fifo_fd, WL_EVENT_READABLE, handle_cmd_fifo, m_backend.get());
    }
    setup_ctl_socket();

    // Ensure XDG_RUNTIME_DIR is properly configured and directory exists with mode 0700
    std::string xdg_runtime_str;
    const char* xdg_runtime = getenv("XDG_RUNTIME_DIR");
    if (!xdg_runtime || !*xdg_runtime) {
        xdg_runtime_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
        xdg_runtime = xdg_runtime_str.c_str();
        setenv("XDG_RUNTIME_DIR", xdg_runtime, 1);
    }
    struct stat st_xdg{};
    if (stat(xdg_runtime, &st_xdg) != 0) {
        mkdir(xdg_runtime, 0700);
    } else {
        chmod(xdg_runtime, 0700);
    }

    // Clean up stale lock and socket if they exist
    const char* req_sock = getenv("TINEXUS_WAYLAND_SOCKET");
    const char* sock_target = (req_sock && *req_sock) ? req_sock : "wayland-0";
    std::string lock_file = std::string(xdg_runtime) + "/" + sock_target + ".lock";
    std::string sock_file = std::string(xdg_runtime) + "/" + sock_target;
    unlink(lock_file.c_str());
    unlink(sock_file.c_str());

    // Also support legacy /tinexus_comp_cmd in XDG_RUNTIME_DIR for backwards compatibility
    std::string legacy_path = std::string(xdg_runtime) + "/tinexus_comp_cmd";
    unlink(legacy_path.c_str());
    if (symlink(fifo_path.c_str(), legacy_path.c_str()) != 0) {
        // Legacy fallback link creation is best-effort
    }

    // 3. Add Wayland socket (honoring TINEXUS_WAYLAND_SOCKET if requested by SDDM)
    const char* socket_name = nullptr;
    if (req_sock && *req_sock) {
        if (wl_display_add_socket(m_wl_display, req_sock) == 0) {
            socket_name = req_sock;
        } else {
            log::warn("TinexusServer: Failed to bind requested socket '{}': {}", req_sock, strerror(errno));
        }
    }
    if (!socket_name) {
        socket_name = wl_display_add_socket_auto(m_wl_display);
    }
    if (!socket_name) {
        log::warn("TinexusServer: wl_display_add_socket_auto failed ({}), trying explicit wl_display_add_socket('wayland-0')...", strerror(errno));
        if (wl_display_add_socket(m_wl_display, "wayland-0") == 0) {
            socket_name = "wayland-0";
        }
    }

    if (!socket_name) {
        log::error("TinexusServer: FATAL — Failed to add Wayland socket in '{}': {}", xdg_runtime, strerror(errno));
        return false;
    }

    m_display_socket = socket_name;

    // Export WAYLAND_DISPLAY so child processes (launcher, etc.) can connect
    setenv("WAYLAND_DISPLAY", m_display_socket.c_str(), 1);
    log::info("TinexusServer: WAYLAND_DISPLAY={}", m_display_socket);

    // Verify socket file existence on disk and restrict permissions to owner (XDG_RUNTIME_DIR is 0700)
    std::string verified_sock_path = std::string(xdg_runtime) + "/" + m_display_socket;
    struct stat st_sock{};
    if (stat(verified_sock_path.c_str(), &st_sock) == 0) {
        chmod(verified_sock_path.c_str(), 0600);
        log::info("TinexusServer: Verified Wayland socket at '{}' (mode=0600)", verified_sock_path);
    } else {
        log::warn("TinexusServer: Socket stat check on '{}' returned: {}", verified_sock_path, strerror(errno));
    }

    // wl_shm is now initialized via wlr_shm_create_with_renderer() inside the backend
    setenv("WAYLAND_DISPLAY", m_display_socket.c_str(), 1);
    log::info("TinexusServer: Successfully initialized wayland server on socket '{}'", m_display_socket);

    // Setup cursor theme
    CursorManager::instance().set_theme("Adwaita", 24);

    // ── Global shortcut handler ───────────────────────────────────────────────
    ShortcutEngine::instance().set_shortcut_callback(
        [this](const std::string& shortcut_name) {
            const bool is_hw_media =
                (shortcut_name == "volume_up" || shortcut_name == "volume_down" ||
                 shortcut_name == "volume_mute" || shortcut_name == "brightness_up" ||
                 shortcut_name == "brightness_down");
            if (!is_hw_media && (m_backend->is_locked() || m_backend->is_greeter_mode())) {
                log::warn("[Server] Shortcut '{}' blocked — {} active.",
                          shortcut_name,
                          m_backend->is_locked() ? "session locked" : "greeter mode");
                return;
            }

            if (shortcut_name == "launcher_toggle") {
                // SECURITY: never spawn launcher while screen is locked
                if (m_backend->is_locked()) {
                    log::warn("[Server] Launcher blocked — screen is locked.");
                    return;
                }
                if (m_backend->toggle_launcher()) {
                    log::info("[Server] Ctrl+K: Toggled active launcher");
                    return;
                }
                log::info("[Server] Ctrl+K: Spawning tinexus-launcher directly");
                pid_t pid = fork();
                if (pid < 0) { log::error("[Server] fork() failed for launcher"); return; }
                if (pid == 0) {
                    pid_t grandchild = fork();
                    if (grandchild < 0) { _exit(1); }
                    if (grandchild == 0) {
                        // Close inherited file descriptors to prevent socket/DRM leaks
                        long open_max = ::sysconf(_SC_OPEN_MAX);
                        int max_fd = (open_max > 3 && open_max <= 4096) ? static_cast<int>(open_max) : 1024;
                        for (int fd = 3; fd < max_fd; ++fd) {
                            ::close(fd);
                        }
                        std::string rundir_str;
                        const char* rundir = getenv("XDG_RUNTIME_DIR");
                        if (!rundir || !*rundir) {
                            rundir_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
                            rundir = rundir_str.c_str();
                        }
                        setenv("XDG_RUNTIME_DIR", rundir, 1);
                        setenv("WAYLAND_DISPLAY", m_display_socket.c_str(), 1);
                        setenv("QT_QPA_PLATFORM", "wayland", 1);
                        setenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell", 1);
                        setenv("QT_PLUGIN_PATH", "/usr/lib/x86_64-linux-gnu/qt6/plugins", 0);
                        setenv("QML_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
                        setenv("QML2_IMPORT_PATH", "/usr/lib/x86_64-linux-gnu/qt6/qml:/usr/share/tinexus", 0);
                        const char* home = std::getenv("HOME");
                        if (home) {
                            std::string lib_path = std::string(home) + "/tinexus/build/debug/src/common";
                            const char* old_ld = std::getenv("LD_LIBRARY_PATH");
                            std::string new_ld = old_ld ? lib_path + ":" + old_ld : lib_path;
                            setenv("LD_LIBRARY_PATH", new_ld.c_str(), 0);
                        }
                        setsid();
                        execlp("tinexus-launcher", "tinexus-launcher", nullptr);
                        execl("/usr/bin/tinexus-launcher", "tinexus-launcher", nullptr);
                        _exit(127);
                    }
                    _exit(0);
                }
                // Wait for the intermediate child; the grandchild (launcher) is now orphaned
                int status = 0;
                waitpid(pid, &status, 0);
                return;
            }

            // ── Lock screen: Super+L ─────────────────────────────────────────
            if (shortcut_name == "lock_screen") {
                if (!m_backend->request_lock()) {
                    log::warn("[Server] Super+L: request_lock() rejected or failed");
                }
                return;
            }

            // ── Linear Desktop Stepping: Super+Ctrl+Left / Super+Ctrl+Right ──
            if (shortcut_name == "workspace_prev" || shortcut_name == "workspace_next") {
                if (m_backend->is_locked()) {
                    return;
                }
                auto& wm = WorkspaceManager::instance();
                const uint32_t total = static_cast<uint32_t>(wm.get_all_workspaces().size());
                const uint32_t cur_slot = wm.active_slot_1based();
                if (shortcut_name == "workspace_prev" && cur_slot > 1) {
                    wm.switch_to_slot(cur_slot - 1);
                } else if (shortcut_name == "workspace_next" && cur_slot < total) {
                    wm.switch_to_slot(cur_slot + 1);
                }
                return;
            }

            // ── Workspace switching: Super+1–9 ────────────────────────────────
            if (shortcut_name.rfind("workspace_switch_", 0) == 0) {
                uint32_t ws_num = static_cast<uint32_t>(
                    std::stoul(shortcut_name.substr(17))); // skip "workspace_switch_"
                log::info("[Server] Switching to workspace {}", ws_num);
                WorkspaceManager::instance().switch_workspace(ws_num);
                return;
            }

            // ── Window snapping & maximize/restore ───────────────────────────
            if (shortcut_name == "snap_left") {
                log::info("[Server] snap_left — snapping focused window to left half");
                m_backend->snap_active_window(SnapMode::Left);
                return;
            }
            if (shortcut_name == "snap_right") {
                log::info("[Server] snap_right — snapping focused window to right half");
                m_backend->snap_active_window(SnapMode::Right);
                return;
            }
            if (shortcut_name == "maximize") {
                log::info("[Server] maximize — maximizing focused window");
                m_backend->maximize_active_window();
                return;
            }
            if (shortcut_name == "restore") {
                log::info("[Server] restore — restoring focused window");
                m_backend->restore_active_window();
                return;
            }
            if (shortcut_name == "fullscreen") {
                log::info("[Server] fullscreen — toggling fullscreen on focused window");
                m_backend->fullscreen_active_window();
                return;
            }
            if (shortcut_name == "close_window") {
                if (m_backend->try_close_active_window()) {
                    log::info("[Server] close_window — closed active focused window");
                } else if (!m_backend->is_locked()) {
                    log::info("[Server] close_window on empty desktop — opening Power Dialog");
                    notify_power_dialog_requested();
                }
                return;
            }

            if (shortcut_name == "open_terminal" || shortcut_name == "open_files") {
                if (m_backend->is_locked()) {
                    log::warn("[Server] {} blocked — screen is locked.", shortcut_name);
                    return;
                }
                const char* const term_bins[] = {"tinexus-terminal", "foot", "kitty", "alacritty", "weston-terminal", nullptr};
                const char* const file_bins[] = {"tinexus-files", "thunar", "pcmanfm", "nautilus", nullptr};
                const char* const* candidates = (shortcut_name == "open_terminal") ? term_bins : file_bins;
                pid_t pid = fork();
                if (pid < 0) {
                    log::error("[Server] fork() failed for {}", shortcut_name);
                    return;
                }
                if (pid == 0) {
                    pid_t grandchild = fork();
                    if (grandchild < 0) _exit(1);
                    if (grandchild == 0) {
                        for (int fd = 3; fd < 256; ++fd) {
                            ::close(fd);
                        }
                        std::string rundir_str;
                        const char* rundir = getenv("XDG_RUNTIME_DIR");
                        if (!rundir || !*rundir) {
                            rundir_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
                            rundir = rundir_str.c_str();
                        }
                        setenv("XDG_RUNTIME_DIR", rundir, 1);
                        setenv("WAYLAND_DISPLAY", m_display_socket.c_str(), 1);
                        setenv("QT_QPA_PLATFORM", "wayland", 1);
                        setsid();
                        for (size_t i = 0; candidates[i] != nullptr; ++i) {
                            execlp(candidates[i], candidates[i], nullptr);
                        }
                        _exit(127);
                    }
                    _exit(0);
                }
                int status = 0;
                waitpid(pid, &status, 0);
                return;
            }

            // ── Alt+Tab ───────────────────────────────────────────────────────
            if (shortcut_name == "alttab_next" || shortcut_name == "alttab_prev") {
                bool reverse = (shortcut_name == "alttab_prev");
                log::info("[Server] {} — cycling window focus", shortcut_name);
                m_backend->cycle_focus(reverse);
                return;
            }

            // ── Task View / Desktop Switcher (Windows Win+Tab style): Super+Tab ──
            if (shortcut_name == "workspace_overview_toggle") {
                if (m_backend->is_locked()) {
                    log::warn("[Server] workspace_overview_toggle blocked — screen is locked.");
                    return;
                }
                log::info("[Server] Super+Tab — toggling Task View / Desktop Switcher");
                WorkspaceManager::instance().toggle_overview();
                notify_app_grid_requested();
                return;
            }

            // ── Clipboard History Popover: Super+V ──────────────────────────
            if (shortcut_name == "clipboard_history") {
                if (m_backend->is_locked()) {
                    log::warn("[Server] clipboard_history blocked — screen is locked.");
                    return;
                }
                log::info("[Server] Super+V — toggling clipboard history popover");
                notify_clipboard_history_requested();
                return;
            }

            // ── App Grid & Stage Overview: Single Super tap / Super override ─
            if (shortcut_name == "app_grid_toggle") {
                if (m_backend->is_locked()) {
                    log::warn("[Server] app_grid_toggle blocked — screen is locked.");
                    return;
                }
                log::info("[Server] app_grid_toggle — toggling AppGridOverview");
                notify_app_grid_requested();
                return;
            }

            // ── Multimedia Shortcuts ──────────────────────────────────────────
            if (shortcut_name == "volume_up") {
                int vol = tinexus::hardware::AudioUtils::step_volume(+5);
                log::info("[Server] Volume stepped up to {}%", vol);
                return;
            }
            if (shortcut_name == "volume_down") {
                int vol = tinexus::hardware::AudioUtils::step_volume(-5);
                log::info("[Server] Volume stepped down to {}%", vol);
                return;
            }
            if (shortcut_name == "volume_mute") {
                bool muted = tinexus::hardware::AudioUtils::toggle_mute();
                log::info("[Server] Volume mute toggled: {}", muted);
                return;
            }
            if (shortcut_name == "brightness_up") {
                int bl = tinexus::hardware::BacklightUtils::step_brightness(+5);
                log::info("[Server] Brightness stepped up to {}%", bl);
                return;
            }
            if (shortcut_name == "brightness_down") {
                int bl = tinexus::hardware::BacklightUtils::step_brightness(-5);
                log::info("[Server] Brightness stepped down to {}%", bl);
                return;
            }

            // ── Screenshot: Print, Super+Shift+3 (--full), Super+Shift+4 (--area) ──
            if (shortcut_name == "screenshot_full" || shortcut_name == "screenshot_area") {
                if (m_backend->is_locked()) {
                    log::warn("[Server] Screenshot blocked — screen is locked.");
                    return;
                }
                const char* mode_flag = (shortcut_name == "screenshot_area") ? "--area" : "--full";
                log::info("[Server] Spawning tinexus-screenshot {}", mode_flag);
                pid_t pid = fork();
                if (pid < 0) { log::error("[Server] fork() failed for screenshot"); return; }
                if (pid == 0) {
                    pid_t grandchild = fork();
                    if (grandchild < 0) { _exit(1); }
                    if (grandchild == 0) {
                        for (int fd = 3; fd < 256; ++fd) {
                            ::close(fd);
                        }
                        std::string rundir_str;
                        const char* rundir = getenv("XDG_RUNTIME_DIR");
                        if (!rundir || !*rundir) {
                            rundir_str = tinexus::common::RuntimePaths::get_user_runtime_dir();
                            rundir = rundir_str.c_str();
                        }
                        setenv("XDG_RUNTIME_DIR", rundir, 1);
                        setenv("WAYLAND_DISPLAY", m_display_socket.c_str(), 1);
                        setsid();
                        execl("/usr/bin/tinexus-screenshot", "tinexus-screenshot", mode_flag, nullptr);
                        execlp("tinexus-screenshot", "tinexus-screenshot", mode_flag, nullptr);
                        _exit(127);
                    }
                    _exit(0);
                }
                int status = 0;
                waitpid(pid, &status, 0);
                return;
            }

            log::warn("[Server] Unknown shortcut: {}", shortcut_name);
        });
    ShortcutEngine::instance().load_from_toml();
    log::info("[Server] ShortcutEngine registered: Ctrl+K, Alt+F4, Super+Q/Return/E/L/Arrows/1-9, Alt+Tab, Volume/Brightness keys");

    if (!m_backend->is_greeter_mode()) {
        setup_ipc_connection();
        if (m_ipc_socket < 0 && m_wl_loop) {
            m_ipc_retry_count = 0;
            m_ipc_retry_timer = wl_event_loop_add_timer(m_wl_loop, handle_ipc_retry_timer, this);
            if (m_ipc_retry_timer) {
                wl_event_source_timer_update(m_ipc_retry_timer, 500);
            }
        }
    }

    return true;
}

bool TinexusServer::run() {
    log::info("TinexusServer: Starting backend...");
    if (!m_backend->start()) {
        log::error("TinexusServer: Failed to start backend.");
        return false;
    }

    m_running = true;
    log::info("TinexusServer event loop running on socket '{}'. Dispatching Wayland client events...", m_display_socket);
    
    // Hand over control to the Wayland event loop
    wl_display_run(m_wl_display);
    return true;
}

void TinexusServer::request_async_shutdown() noexcept {
    if (m_sig_pipe[1] >= 0) {
        char b = 1;
        ssize_t n = ::write(m_sig_pipe[1], &b, 1);
        (void)n;
    }
}

int TinexusServer::handle_signal_fd(int fd, uint32_t /*mask*/, void* data) {
    char buf[32];
    while (::read(fd, buf, sizeof(buf)) > 0) {}
    auto* srv = static_cast<TinexusServer*>(data);
    if (srv) {
        tinexus::log::info("Received shutdown signal on event loop, terminating cleanly for session/VT handoff...");
        srv->stop();
    }
    return 0;
}

void TinexusServer::stop() {
    if (m_ipc_retry_timer) {
        wl_event_source_remove(m_ipc_retry_timer);
        m_ipc_retry_timer = nullptr;
    }
    if (m_running) {
        m_running = false;
        log::info("TinexusServer stopping event loop...");
        if (m_wl_display) {
            wl_display_terminate(m_wl_display);
        }
        if (m_backend) {
            m_backend->stop();
        }
    }
}

const std::string& TinexusServer::wayland_display() const noexcept {
    return m_display_socket;
}


int TinexusServer::handle_ipc_retry_timer(void* data) {
    auto* srv = static_cast<TinexusServer*>(data);
    if (!srv || (srv->m_backend && srv->m_backend->is_greeter_mode())) return 0;
    if (srv->m_ipc_socket < 0) {
        srv->setup_ipc_connection();
    }
    if (srv->m_ipc_socket >= 0) {
        if (srv->m_ipc_retry_timer) {
            wl_event_source_remove(srv->m_ipc_retry_timer);
            srv->m_ipc_retry_timer = nullptr;
        }
        return 0;
    }
    ++srv->m_ipc_retry_count;
    if (srv->m_ipc_retry_timer) {
        const int next_ms = (srv->m_ipc_retry_count < 30) ? 500 : 2000;
        wl_event_source_timer_update(srv->m_ipc_retry_timer, next_ms);
    }
    return 0;
}

void TinexusServer::close_ipc_connection() noexcept {
    if (m_ipc_source) {
        wl_event_source_remove(m_ipc_source);
        m_ipc_source = nullptr;
    }
    if (m_ipc_socket >= 0) {
        ::close(m_ipc_socket);
        m_ipc_socket = -1;
    }
    m_ipc_write_buf.clear();
    m_ipc_write_offset = 0;
    m_ipc_writable_armed = false;
}

void TinexusServer::update_ipc_event_mask() noexcept {
    if (!m_ipc_source) return;
    const bool want_writable = (m_ipc_write_offset < m_ipc_write_buf.size());
    if (want_writable == m_ipc_writable_armed) return;
    const uint32_t mask = WL_EVENT_READABLE | (want_writable ? WL_EVENT_WRITABLE : 0);
    wl_event_source_fd_update(m_ipc_source, mask);
    m_ipc_writable_armed = want_writable;
}

void TinexusServer::flush_ipc_write_queue() noexcept {
    if (m_ipc_socket < 0) return;
    while (m_ipc_write_offset < m_ipc_write_buf.size()) {
        const size_t remaining = m_ipc_write_buf.size() - m_ipc_write_offset;
        const ssize_t sent = ::send(m_ipc_socket,
                                    m_ipc_write_buf.data() + m_ipc_write_offset,
                                    remaining, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (sent > 0) {
            m_ipc_write_offset += static_cast<size_t>(sent);
        } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        } else if (sent < 0 && errno == EINTR) {
            continue;
        } else {
            log::warn("[Server] IPC write failed (errno={}) — closing and scheduling reconnect", errno);
            close_ipc_connection();
            schedule_ipc_reconnect();
            return;
        }
    }
    if (m_ipc_write_offset >= m_ipc_write_buf.size()) {
        m_ipc_write_buf.clear();
        m_ipc_write_offset = 0;
    } else if (m_ipc_write_offset > 65536) {
        m_ipc_write_buf.erase(m_ipc_write_buf.begin(),
                              m_ipc_write_buf.begin() + static_cast<ptrdiff_t>(m_ipc_write_offset));
        m_ipc_write_offset = 0;
    }
    update_ipc_event_mask();
}

bool TinexusServer::queue_ipc_bytes(const void* data, size_t len) noexcept {
    if (m_ipc_socket < 0 || !data || len == 0) return false;
    static constexpr size_t kMaxQueuedBytes = 1024u * 1024u;
    const auto* bytes = static_cast<const uint8_t*>(data);

    // If queue is empty, attempt direct non-blocking send first to avoid buffering on the common path.
    if (m_ipc_write_offset >= m_ipc_write_buf.size()) {
        size_t sent_total = 0;
        while (sent_total < len) {
            const ssize_t sent = ::send(m_ipc_socket, bytes + sent_total, len - sent_total,
                                        MSG_NOSIGNAL | MSG_DONTWAIT);
            if (sent > 0) {
                sent_total += static_cast<size_t>(sent);
            } else if (sent < 0 && errno == EINTR) {
                continue;
            } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                break;
            } else {
                log::warn("[Server] IPC send failed (errno={}) — closing and scheduling reconnect", errno);
                close_ipc_connection();
                schedule_ipc_reconnect();
                return false;
            }
        }
        if (sent_total == len) {
            return true;
        }
        // Preserve framing by queueing the exact unsent remainder in order.
        const size_t rem = len - sent_total;
        if (rem > kMaxQueuedBytes) {
            log::warn("[Server] IPC frame ({} bytes) exceeds queue cap; dropping", len);
            return false;
        }
        m_ipc_write_buf.assign(bytes + sent_total, bytes + len);
        m_ipc_write_offset = 0;
        update_ipc_event_mask();
        return true;
    }

    const size_t queued = m_ipc_write_buf.size() - m_ipc_write_offset;
    if (queued + len > kMaxQueuedBytes) {
        // Attempt a flush first, then reject if still full to preserve framing & bound memory.
        flush_ipc_write_queue();
        const size_t queued_after = m_ipc_write_buf.size() - m_ipc_write_offset;
        if (queued_after + len > kMaxQueuedBytes) {
            log::warn("[Server] IPC write queue full ({} bytes) — dropping frame ({} bytes)",
                      queued_after, len);
            return false;
        }
    }
    m_ipc_write_buf.insert(m_ipc_write_buf.end(), bytes, bytes + len);
    update_ipc_event_mask();
    return true;
}

void TinexusServer::schedule_ipc_reconnect() noexcept {
    if (m_backend && m_backend->is_greeter_mode()) return;
    if (!m_ipc_retry_timer && m_wl_loop) {
        m_ipc_retry_count = 0;
        m_ipc_retry_timer = wl_event_loop_add_timer(m_wl_loop, handle_ipc_retry_timer, this);
        if (m_ipc_retry_timer) {
            wl_event_source_timer_update(m_ipc_retry_timer, 500);
        }
    }
}

void TinexusServer::setup_ipc_connection() {
    if (m_backend && m_backend->is_greeter_mode()) {
        close_ipc_connection();
        return;
    }
    close_ipc_connection();
    m_ipc_socket = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (m_ipc_socket >= 0) {
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
        strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
        if (connect(m_ipc_socket, (struct sockaddr*)&addr, sizeof(addr)) == 0 || errno == EINPROGRESS) {
            if (m_wl_loop) {
                m_ipc_source = wl_event_loop_add_fd(m_wl_loop, m_ipc_socket, WL_EVENT_READABLE, handle_ipc_fd, this);
            }
            if (!m_ipc_source) {
                close_ipc_connection();
                log::warn("[Server] Failed to register ipcd event source");
                return;
            }
            log::info("[Server] Connected to ipcd at {}", addr.sun_path);
            
            // Subscribe to dock & display control messages
            uint16_t sub_types[] = {
                static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_ICON_POSITION),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_RESTORE_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_RAISE_AND_FOCUS),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_BLUR_REGION),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_SET_CONFIG),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_SET_PROJECTION),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_LAYOUT_APPLY),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_KEEP_CHANGES),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_REVERT_CHANGES),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_IDENTIFY_REQ),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SWITCH_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::LAUNCHER_BLUR_REGION),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHORTCUTS_RELOAD),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHORTCUTS_INHIBIT),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SETTINGS_RELOAD),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_LAUNCH_STARTED),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_LAUNCH_ON_WORKSPACE),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_SELECT_INDEX),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::MOVE_WINDOW_TO_WORKSPACE),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SNAPSHOT_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_STATE),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_BLUR_REGION),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHELL_CLIENT_DISCONNECTED),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLIPBOARD_PASTE_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::CLOSE_WINDOW_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUS_WINDOW_REQUEST),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_SLOTS_SHM_INFO),
                static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_CLIENT_ACK)
            };
            
            for (uint16_t t : sub_types) {
                struct {
                    tinexus::ipcd::protocol::Header hdr;
                    uint16_t topic;
                } __attribute__((packed)) msg;
                msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
                msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
                msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::MessageType::SYS_SUBSCRIBE_TOPIC);
                msg.hdr.payload_len = sizeof(msg.topic);
                msg.topic = t;
                queue_ipc_bytes(&msg, sizeof(msg));
            }
            notify_window_thumb_shm_info();
            notify_workspace_state();
        } else {
            close_ipc_connection();
            log::warn("[Server] Failed to connect to ipcd persistent socket");
        }
    }
}

int TinexusServer::handle_ipc_fd(int fd, uint32_t mask, void* data) {
    auto* srv = static_cast<TinexusServer*>(data);
    if (mask & (WL_EVENT_ERROR | WL_EVENT_HANGUP)) {
        log::warn("[Server] IPC socket error/hangup — closing and scheduling reconnect");
        if (srv) {
            srv->close_ipc_connection();
            srv->schedule_ipc_reconnect();
        } else if (fd >= 0) {
            ::close(fd);
        }
        return 0;
    }
    if (!srv) {
        return 0;
    }
    if (mask & WL_EVENT_WRITABLE) {
        srv->flush_ipc_write_queue();
        if (!(mask & WL_EVENT_READABLE)) {
            return 1;
        }
    }
    
    tinexus::ipcd::protocol::Header hdr;
    ssize_t n = recv(fd, &hdr, sizeof(hdr), MSG_PEEK);
    if (n == sizeof(hdr)) {
        if (hdr.magic != tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC) {
            // drop bad byte
            char c;
            recv(fd, &c, 1, 0);
            return 1;
        }
        // Bug 5: removed unused payload_vec (allocated but never used) and
        // the dead recv(fd,nullptr,0,MSG_PEEK) (UB; no-op on Linux).
        // buf is the sole read target for the full hdr+data frame.
        std::vector<uint8_t> buf(sizeof(hdr) + hdr.payload_len);
        n = recv(fd, buf.data(), buf.size(), MSG_DONTWAIT);
        if (n == static_cast<ssize_t>(buf.size())) {
            srv->process_ipc_message(hdr.msg_type, buf.data() + sizeof(hdr), hdr.payload_len);
        }

    } else if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
        log::warn("[Server] IPC socket closed — scheduling reconnect");
        srv->close_ipc_connection();
        srv->schedule_ipc_reconnect();
        return 0;
    }
    return 1;
}

void TinexusServer::process_ipc_message(uint16_t msg_type, const void* payload, uint32_t payload_len) {
    using namespace tinexus::ipcd::protocol;
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_SET_CONFIG) &&
        payload_len >= sizeof(DisplayApplyPayload)) {
        const auto* p = static_cast<const DisplayApplyPayload*>(payload);
        char safe_conn[65]{};
        std::memcpy(safe_conn, p->connector, sizeof(p->connector));
        if (m_backend) {
            m_backend->apply_display_config(
                safe_conn, p->width, p->height, p->refresh_mhz, p->scale,
                p->vrr_enabled != 0, p->night_light != 0, p->flags,
                p->night_light_temp > 0 ? p->night_light_temp : 4000);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_SET_PROJECTION) &&
        payload_len >= sizeof(DisplayProjectionPayload)) {
        const auto* p = static_cast<const DisplayProjectionPayload*>(payload);
        char safe_ext[65]{};
        std::memcpy(safe_ext, p->preferred_external, sizeof(p->preferred_external));
        if (m_backend) {
            m_backend->apply_display_projection(p->mode, safe_ext);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_LAYOUT_APPLY) &&
        payload_len >= sizeof(DisplayLayoutApplyPayload)) {
        DisplayLayoutApplyPayload layout{};
        std::memcpy(&layout, payload, sizeof(layout));
        if (m_backend) {
            m_backend->apply_display_layout(layout);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_KEEP_CHANGES)) {
        if (m_backend) {
            m_backend->keep_display_changes();
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_REVERT_CHANGES)) {
        if (m_backend) {
            m_backend->revert_display_changes();
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::DISPLAY_IDENTIFY_REQ)) {
        if (m_backend) {
            m_backend->identify_displays();
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::WORKSPACE_SWITCH_REQUEST) &&
        payload_len >= sizeof(WorkspaceSwitchPayload)) {
        const auto* p = static_cast<const WorkspaceSwitchPayload*>(payload);
        if (p->workspace_id > 0) {
            WorkspaceManager::instance().switch_workspace(p->workspace_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::MOVE_WINDOW_TO_WORKSPACE) &&
        payload_len >= sizeof(MoveWindowWorkspacePayload)) {
        const auto* p = static_cast<const MoveWindowWorkspacePayload*>(payload);
        if (m_backend && p->window_id != 0 && p->target_workspace_id > 0) {
            m_backend->move_window_to_workspace(p->window_id, p->target_workspace_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::WORKSPACE_SNAPSHOT_REQUEST)) {
        if (m_backend) {
            m_backend->refresh_window_thumbnails(true);
        }
        notify_window_thumb_shm_info();
        notify_workspace_state();
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_STATE) &&
        payload_len >= sizeof(ShellBlurStatePayload)) {
        const auto* p = static_cast<const ShellBlurStatePayload*>(payload);
        if (m_backend) {
            m_backend->update_shell_blur_opacity(p->opacity, p->app_grid_active != 0);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_REGION) &&
        payload_len >= sizeof(SurfaceBlurRegionPayload)) {
        const auto* p = static_cast<const SurfaceBlurRegionPayload*>(payload);
        if (m_backend) {
            m_backend->update_surface_blur_regions(*p);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SHELL_CLIENT_DISCONNECTED) &&
        payload_len >= sizeof(ShellClientDisconnectedPayload)) {
        const auto* p = static_cast<const ShellClientDisconnectedPayload*>(payload);
        if (p->was_shortcuts_inhibitor != 0) {
            ShortcutEngine::instance().set_inhibited(false);
        }
        if (p->was_shell_owner != 0 && m_backend) {
            m_backend->on_shell_client_disconnected(p->owner_pid);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::CLIPBOARD_PASTE_REQUEST)) {
        if (m_backend) {
            m_backend->synthesize_paste();
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::CLOSE_WINDOW_REQUEST) &&
        payload_len >= sizeof(CloseWindowPayload)) {
        const auto* p = static_cast<const CloseWindowPayload*>(payload);
        if (m_backend && p->window_id != 0) {
            m_backend->close_window_by_id(p->window_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::FOCUS_WINDOW_REQUEST) &&
        payload_len >= sizeof(CloseWindowPayload)) {
        const auto* p = static_cast<const CloseWindowPayload*>(payload);
        if (m_backend && p->window_id != 0) {
            m_backend->focus_window_by_id(p->window_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DockMessageType::DOCK_ICON_POSITION) &&
        payload_len >= sizeof(DockIconPositionPayload)) {
        const auto* p = static_cast<const DockIconPositionPayload*>(payload);
        char safe_app[129]{};
        std::memcpy(safe_app, p->app_id, sizeof(p->app_id));
        if (m_backend && safe_app[0] != '\0') {
            m_backend->update_dock_icon_position(safe_app, p->x, p->y, p->w, p->h);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DockMessageType::DOCK_BLUR_REGION) &&
        payload_len >= sizeof(DockBlurRegionPayload)) {
        const auto* p = static_cast<const DockBlurRegionPayload*>(payload);
        if (m_backend) {
            m_backend->update_dock_blur_region(p->x, p->y, p->w, p->h,
                                               p->corner_radius, p->visible != 0);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::LAUNCHER_BLUR_REGION) &&
        payload_len >= sizeof(LauncherBlurRegionPayload)) {
        const auto* p = static_cast<const LauncherBlurRegionPayload*>(payload);
        if (m_backend) {
            m_backend->update_launcher_blur_region(p->x, p->y, p->w, p->h,
                                                   p->corner_radius, p->visible != 0);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SHORTCUTS_RELOAD)) {
        ShortcutEngine::instance().load_from_toml();
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SHORTCUTS_INHIBIT) &&
        payload_len >= sizeof(ShortcutInhibitPayload)) {
        const auto* p = static_cast<const ShortcutInhibitPayload*>(payload);
        ShortcutEngine::instance().set_inhibited(p->inhibited != 0);
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::SETTINGS_RELOAD)) {
        if (m_backend) {
            m_backend->reload_runtime_settings();
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::APP_LAUNCH_STARTED) &&
        payload_len >= sizeof(AppLaunchStartedPayload)) {
        const auto* p = static_cast<const AppLaunchStartedPayload*>(payload);
        char safe_app[129]{};
        std::memcpy(safe_app, p->app_id, sizeof(p->app_id));
        if (m_backend && safe_app[0] != '\0') {
            m_backend->notify_app_launching(safe_app);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::APP_LAUNCH_ON_WORKSPACE) &&
        payload_len >= sizeof(AppLaunchOnWorkspacePayload)) {
        const auto* p = static_cast<const AppLaunchOnWorkspacePayload*>(payload);
        char safe_app[129]{};
        std::memcpy(safe_app, p->app_id, sizeof(p->app_id));
        if (m_backend && safe_app[0] != '\0') {
            m_backend->notify_app_launching_on_workspace(safe_app, p->target_workspace_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::ALTTAB_SELECT_INDEX) &&
        payload_len >= sizeof(AltTabSelectPayload)) {
        const auto* p = static_cast<const AltTabSelectPayload*>(payload);
        if (m_backend) {
            m_backend->select_alttab_index(p->index, p->commit != 0);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::PREVIEW_SLOTS_SHM_INFO) &&
        payload_len >= sizeof(PreviewSlotsShmInfoPayload)) {
        const auto* p = static_cast<const PreviewSlotsShmInfoPayload*>(payload);
        char safe_name[65]{};
        std::memcpy(safe_name, p->shm_name, sizeof(p->shm_name));
        if (m_backend && safe_name[0] != '\0') {
            m_backend->set_preview_slots_shm_name(safe_name);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DisplayMessageType::PREVIEW_CLIENT_ACK) &&
        payload_len >= sizeof(PreviewAckPayload)) {
        const auto* p = static_cast<const PreviewAckPayload*>(payload);
        if (m_backend) {
            m_backend->on_preview_client_ack(p->live_gpu_active != 0, p->session_id);
        }
        return;
    }
    if (msg_type == static_cast<uint16_t>(DockMessageType::DOCK_RESTORE_REQUEST) && payload_len >= sizeof(DockNotifyPayload)) {
        const auto* p = static_cast<const DockNotifyPayload*>(payload);
        if (m_backend) {
            m_backend->restore_window_by_app_id(p->app_id);
        }
    }
    else if (msg_type == static_cast<uint16_t>(DockMessageType::DOCK_RAISE_AND_FOCUS) && payload_len >= sizeof(DockNotifyPayload)) {
        const auto* p = static_cast<const DockNotifyPayload*>(payload);
        if (m_backend) {
            m_backend->focus_app(p->app_id);
        }
        
        if (m_ipc_socket < 0) {
            setup_ipc_connection();
        }
        if (m_ipc_socket >= 0) {
            struct {
                Header hdr;
                DockFocusChangedPayload pld;
            } __attribute__((packed)) msg{};
            msg.hdr.magic = TINEXUS_IPC_MAGIC;
            msg.hdr.version = TINEXUS_IPC_VERSION_1;
            msg.hdr.msg_type = static_cast<uint16_t>(DockMessageType::DOCK_NOTIFY_FOCUS_CHANGED);
            msg.hdr.payload_len = sizeof(msg.pld);
            snprintf(msg.pld.app_id, sizeof(msg.pld.app_id), "%s", p->app_id);
            msg.pld.is_focused = 1;
            queue_ipc_bytes(&msg, sizeof(msg));
        }
    }
}

void TinexusServer::notify_window_minimized(const std::string& app_id) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockNotifyPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_NOTIFY_MINIMIZED);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

void TinexusServer::notify_window_restored(const std::string& app_id) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockNotifyPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_NOTIFY_RESTORED);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

void TinexusServer::notify_app_started(const std::string& app_id) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockNotifyPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_NOTIFY_APP_STARTED);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

void TinexusServer::notify_app_closed(const std::string& app_id) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockNotifyPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_NOTIFY_APP_CLOSED);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

void TinexusServer::notify_app_focus_changed(const std::string& app_id, uint8_t is_focused) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockFocusChangedPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_NOTIFY_FOCUS_CHANGED);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        msg.pld.is_focused = is_focused;
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

void TinexusServer::notify_focused_window(const std::string& app_id, const std::string& title,
                                          bool is_focused, bool is_fullscreen) {
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::FocusedWindowPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::FOCUSED_WINDOW_CHANGED);
        msg.hdr.payload_len = sizeof(msg.pld);
        std::strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        std::strncpy(msg.pld.title, title.c_str(), sizeof(msg.pld.title) - 1);
        msg.pld.is_focused = is_focused ? 1 : 0;
        msg.pld.is_fullscreen = is_fullscreen ? 1 : 0;
        queue_ipc_bytes(&msg, sizeof(msg));
    }
    notify_workspace_windows_state();
}

void TinexusServer::notify_window_thumb_shm_info() {
    if (!m_backend) return;
    const std::string shm_name = m_backend->get_thumb_shm_name();
    if (shm_name.empty()) return;
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::WindowThumbShmInfoPayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WINDOW_THUMB_SHM_INFO);
    msg.hdr.payload_len = sizeof(msg.pld);
    std::strncpy(msg.pld.shm_name, shm_name.c_str(), sizeof(msg.pld.shm_name) - 1);
    msg.pld.slot_count = 24;
    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::notify_workspace_windows_state() {
    if (!m_backend) return;
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::WorkspaceWindowsPayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_WINDOWS_STATE);
    msg.hdr.payload_len = sizeof(msg.pld);

    m_backend->fill_workspace_windows_payload(msg.pld);
    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::notify_workspace_state() {
    auto& ws_mgr = WorkspaceManager::instance();
    if (m_backend) {
        m_backend->sync_focus_for_workspace(ws_mgr.active_workspace_id());
    }
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    const Workspace* active_ws = ws_mgr.active_workspace();

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::WorkspaceStatePayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_STATE_CHANGED);
    msg.hdr.payload_len = sizeof(msg.pld);

    msg.pld.active_id = ws_mgr.active_workspace_id();
    msg.pld.active_slot = ws_mgr.active_slot_1based();
    msg.pld.fullscreen_count = ws_mgr.fullscreen_space_count();
    msg.pld.desktop_count = static_cast<uint32_t>(ws_mgr.get_all_workspaces().size()) - msg.pld.fullscreen_count;
    msg.pld.active_spaces = ws_mgr.active_or_populated_space_count();
    msg.pld.is_fullscreen = ws_mgr.is_active_space_fullscreen() ? 1 : 0;
    msg.pld.is_transitioning = (ws_mgr.has_active_animation() || ws_mgr.in_gesture()) ? 1 : 0;
    if (active_ws && !active_ws->name.empty()) {
        std::strncpy(msg.pld.label, active_ws->name.c_str(), sizeof(msg.pld.label) - 1);
    } else {
        std::snprintf(msg.pld.label, sizeof(msg.pld.label), "Desktop %u", msg.pld.active_id);
    }

    queue_ipc_bytes(&msg, sizeof(msg));

    // Broadcast ordered Desktop + Dedicated Fullscreen Space metadata so Overview shows
    // each fullscreen Space directly after its originating Desktop (never creating empty
    // desktops from fullscreen IDs >= 100).
    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::WorkspaceSpacesPayload pld;
    } __attribute__((packed)) smsg{};
    smsg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    smsg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    smsg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::WORKSPACE_SPACES_LIST);
    smsg.hdr.payload_len = sizeof(smsg.pld);
    smsg.pld.active_id = ws_mgr.active_workspace_id();
    uint32_t out_cnt = 0;
    uint32_t desk_cnt = 0;
    for (const auto& ws : ws_mgr.get_all_workspaces()) {
        if (ws_mgr.is_pending_destroy(ws.id)) continue;
        if (ws.kind == WorkspaceKind::Desktop) ++desk_cnt;
        if (out_cnt >= tinexus::ipcd::protocol::kMaxSpaceListEntries) continue;
        auto& ent = smsg.pld.entries[out_cnt++];
        ent.space_id = ws.id;
        ent.restore_workspace_id = (ws.kind == WorkspaceKind::Fullscreen) ? ws.restore_workspace_id : 0u;
        ent.owner_window_id = (ws.kind == WorkspaceKind::Fullscreen) ? ws.owner_window_id : 0ull;
        ent.kind = (ws.kind == WorkspaceKind::Fullscreen) ? 1u : 0u;
        ent.is_active = ws.is_active ? 1u : 0u;
        if (!ws.name.empty()) {
            std::strncpy(ent.label, ws.name.c_str(), sizeof(ent.label) - 1);
        }
    }
    smsg.pld.desktop_count = desk_cnt;
    smsg.pld.total_count = out_cnt;
    queue_ipc_bytes(&smsg, sizeof(smsg));

    notify_workspace_windows_state();
}

void TinexusServer::notify_alttab_state(const tinexus::ipcd::protocol::AltTabStatePayload& state) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    if (state.visible != 0) {
        notify_window_thumb_shm_info();
    }

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::AltTabStatePayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_STATE_CHANGED);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld = state;

    queue_ipc_bytes(&msg, sizeof(msg));
    notify_workspace_windows_state();
}

void TinexusServer::notify_alttab_thumb_revs(const tinexus::ipcd::protocol::AltTabThumbRevsPayload& revs) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::AltTabThumbRevsPayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::ALTTAB_THUMB_REVS);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld = revs;

    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::notify_display_config_result(bool ok,
                                                 bool pending_confirmation,
                                                 uint8_t revert_seconds_remaining,
                                                 bool reverted,
                                                 const std::string& message) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::DisplayConfigResultPayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_CONFIG_RESULT);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld.ok = ok ? 1 : 0;
    msg.pld.pending_confirmation = pending_confirmation ? 1 : 0;
    msg.pld.revert_seconds_remaining = revert_seconds_remaining;
    msg.pld.reverted = reverted ? 1 : 0;
    std::strncpy(msg.pld.message, message.c_str(), sizeof(msg.pld.message) - 1);

    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::notify_display_identify(const tinexus::ipcd::protocol::DisplayIdentifyStatePayload& state) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::DisplayIdentifyStatePayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::DISPLAY_IDENTIFY_STATE);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld = state;

    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::notify_preview_mode_state(bool live_gpu_active) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::PreviewModePayload pld;
    } __attribute__((packed)) msg{};

    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::PREVIEW_MODE_STATE);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld.live_gpu_active = live_gpu_active ? 1u : 0u;

    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::send_empty_ipc_message(tinexus::ipcd::protocol::DisplayMessageType msg_type) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    tinexus::ipcd::protocol::Header hdr{};
    hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(msg_type);
    hdr.payload_len = 0;

    queue_ipc_bytes(&hdr, sizeof(hdr));
}

void TinexusServer::notify_power_dialog_requested() {
    send_empty_ipc_message(tinexus::ipcd::protocol::DisplayMessageType::POWER_DIALOG_REQUEST);
}

void TinexusServer::notify_clipboard_history_requested() {
    send_empty_ipc_message(tinexus::ipcd::protocol::DisplayMessageType::CLIPBOARD_HISTORY_TOGGLE);
}

void TinexusServer::notify_app_grid_requested() {
    send_empty_ipc_message(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_TOGGLE);
}

void TinexusServer::notify_app_grid_gesture(uint8_t action) {
    if (m_ipc_socket < 0) {
        setup_ipc_connection();
    }
    if (m_ipc_socket < 0) return;

    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::AppGridGesturePayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::APP_GRID_GESTURE_ACTION);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld.action = action;
    queue_ipc_bytes(&msg, sizeof(msg));
}

void TinexusServer::query_dock_icon_position(const std::string& app_id) {
    if (app_id.empty()) return;
    if (m_ipc_socket < 0) setup_ipc_connection();
    if (m_ipc_socket >= 0) {
        struct {
            tinexus::ipcd::protocol::Header hdr;
            tinexus::ipcd::protocol::DockQueryIconPositionPayload pld;
        } __attribute__((packed)) msg{};
        msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
        msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
        msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DockMessageType::DOCK_QUERY_ICON_POSITION);
        msg.hdr.payload_len = sizeof(msg.pld);
        strncpy(msg.pld.app_id, app_id.c_str(), sizeof(msg.pld.app_id) - 1);
        queue_ipc_bytes(&msg, sizeof(msg));
    }
}

} // namespace tinexus::comp
