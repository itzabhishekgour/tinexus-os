// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_SERVER_HPP
#define TINEXUS_COMP_SERVER_HPP

#include "comp/server/global_registry.hpp"
#include "comp/server/surface_tree.hpp"
#include "comp/backend/backend.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include <string>
#include <memory>
#include <vector>
#include <chrono>

struct wl_display;
struct wl_event_loop;
struct wl_event_source;

namespace tinexus::comp {

class TinexusServer {
public:
    static TinexusServer* instance();

    TinexusServer();
    ~TinexusServer();

    bool initialize();
    bool run();
    void stop();
    void request_async_shutdown() noexcept;
    void release_display_for_reexec() noexcept;
    void clear_fds_after_reexec_close() noexcept;
    
    void notify_window_minimized(const std::string& app_id);
    void notify_window_restored(const std::string& app_id);
    void notify_app_started(const std::string& app_id);
    void notify_app_closed(const std::string& app_id);
    void notify_app_focus_changed(const std::string& app_id, uint8_t is_focused);
    void notify_focused_window(const std::string& app_id, const std::string& title, bool is_focused, bool is_fullscreen);
    void notify_workspace_state();
    void notify_workspace_windows_state();
    void notify_window_thumb_shm_info();
    void notify_alttab_state(const tinexus::ipcd::protocol::AltTabStatePayload& state);
    void notify_alttab_thumb_revs(const tinexus::ipcd::protocol::AltTabThumbRevsPayload& revs);
    void notify_preview_mode_state(bool live_gpu_active);
    void notify_display_config_result(bool ok, bool pending_confirmation,
                                      uint8_t revert_seconds_remaining, bool reverted,
                                      const std::string& message);
    void notify_display_identify(const tinexus::ipcd::protocol::DisplayIdentifyStatePayload& state);
    void notify_power_dialog_requested();
    void notify_clipboard_history_requested();
    void notify_app_grid_requested();
    void notify_app_grid_gesture(uint8_t action);
    void query_dock_icon_position(const std::string& app_id);

    [[nodiscard]] const std::string& wayland_display() const noexcept;
    [[nodiscard]] struct wl_display* display_handle() const noexcept { return m_wl_display; }
    [[nodiscard]] GlobalRegistry& registry() noexcept { return m_registry; }
    [[nodiscard]] SurfaceTree& surface_tree() noexcept { return m_surface_tree; }
    [[nodiscard]] Backend* backend() const noexcept { return m_backend.get(); }

private:
    struct wl_display* m_wl_display{nullptr};
    struct wl_event_loop* m_wl_loop{nullptr};
    std::string m_display_socket{"wayland-0"};
    bool m_running{false};
    
    std::unique_ptr<Backend> m_backend;
    
    GlobalRegistry m_registry;
    SurfaceTree m_surface_tree;

    int m_ipc_socket{-1};
    int m_ipc_retry_count{0};
    struct wl_event_source* m_ipc_source{nullptr};
    struct wl_event_source* m_ipc_retry_timer{nullptr};
    std::vector<uint8_t> m_ipc_write_buf;
    size_t m_ipc_write_offset{0};
    bool m_ipc_writable_armed{false};
    int m_sig_pipe[2]{-1, -1};
    struct wl_event_source* m_sig_pipe_source{nullptr};
    int m_cmd_fifo_fd{-1};
    struct wl_event_source* m_cmd_fifo_source{nullptr};
    struct CtlClient {
        TinexusServer* server{nullptr};
        int fd{-1};
        struct wl_event_source* source{nullptr};
        std::string buf;
    };
    int m_ctl_sock_fd{-1};
    struct wl_event_source* m_ctl_sock_source{nullptr};
    std::string m_ctl_sock_path;
    std::vector<std::unique_ptr<CtlClient>> m_ctl_clients;
    static int handle_ctl_accept(int fd, uint32_t mask, void* data);
    static int handle_ctl_client(int fd, uint32_t mask, void* data);
    void setup_ctl_socket();
    void close_ctl_socket() noexcept;
    void remove_ctl_client(CtlClient* client) noexcept;
    static int handle_ipc_fd(int fd, uint32_t mask, void* data);
    static int handle_ipc_retry_timer(void* data);
    static int handle_signal_fd(int fd, uint32_t mask, void* data);
    void setup_ipc_connection();
    void close_ipc_connection() noexcept;
    void schedule_ipc_reconnect() noexcept;
    bool queue_ipc_bytes(const void* data, size_t len) noexcept;
    void flush_ipc_write_queue() noexcept;
    void update_ipc_event_mask() noexcept;
    void send_empty_ipc_message(tinexus::ipcd::protocol::DisplayMessageType msg_type);
    void process_ipc_message(uint16_t msg_type, const void* payload, uint32_t payload_len);
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_SERVER_HPP
