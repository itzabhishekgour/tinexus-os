// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/logger.hpp"
#include "common/version.hpp"
#include "common/RuntimePaths.hpp"
#include "ipcd/transport/unix_socket.hpp"
#include "ipcd/transport/epoll_loop.hpp"
#include "ipcd/transport/fd_passing.hpp"
#include "ipcd/security/peer_validator.hpp"
#include "ipcd/registry/service_registry.hpp"
#include "ipcd/broker/pubsub_broker.hpp"
#include "ipcd/protocol/header.hpp"
#include "ipcd/protocol/dock_protocol.hpp"
#include "ipcd/protocol/display_protocol.hpp"
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>
#include <pwd.h>
#include <cstring>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <csignal>
#include <atomic>

namespace {

// ---------------------------------------------------------------------------
// Pending read state — per-client framing buffer for edge-triggered epoll
// ---------------------------------------------------------------------------
struct ClientState {
    std::vector<uint8_t> read_buf;  // accumulates bytes until a full message arrives
    bool header_complete{false};
    tinexus::ipcd::protocol::Header hdr{};
    std::vector<int> pending_fds;   // accumulates fds received via SCM_RIGHTS
};

std::unordered_map<int, ClientState> g_client_states;
std::mutex g_state_mutex;

std::atomic<bool> g_running{true};
volatile sig_atomic_t g_wake_fd{-1};

// Single live owner tracking so secondary/test IPC clients cannot hijack shell state
// and disconnecting/crashing clients always have their state reset by subscribers.
int g_shell_owner_fd{-1};
uint32_t g_shell_owner_pid{0};
int g_shortcuts_inhibit_owner_fd{-1};
std::unordered_map<std::string, int> g_blur_ns_owners;

bool is_trusted_ipc_binary(const std::optional<tinexus::ipcd::security::PeerIdentity>& peer,
                           std::initializer_list<const char*> allowed_names) noexcept {
    if (!peer || peer->uid != ::getuid()) {
        return false;
    }
    const std::string_view exe = peer->executable_path;
    if (exe.empty() || exe == "unknown" || exe.ends_with(" (deleted)")) {
        return false;
    }
    for (const char* name : allowed_names) {
        if (exe == std::string("/usr/bin/") + name) {
            return true;
        }
    }
    // Allow sibling binaries when tinexus-ipcd runs from a non-/usr/bin build/test dir.
    char self_buf[4096]{};
    const ssize_t sn = ::readlink("/proc/self/exe", self_buf, sizeof(self_buf) - 1);
    if (sn > 0) {
        self_buf[sn] = '\0';
        const std::filesystem::path self_dir = std::filesystem::path(self_buf).parent_path();
        if (!self_dir.empty() && self_dir != "/usr/bin") {
            for (const char* name : allowed_names) {
                if (exe == (self_dir / name).string()) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool is_shell_owned_msg(uint16_t raw_msg_type) noexcept {
    using DT = tinexus::ipcd::protocol::DisplayMessageType;
    return raw_msg_type == static_cast<uint16_t>(DT::PREVIEW_SLOTS_SHM_INFO) ||
           raw_msg_type == static_cast<uint16_t>(DT::PREVIEW_CLIENT_ACK) ||
           raw_msg_type == static_cast<uint16_t>(DT::SHELL_BLUR_STATE);
}

std::string safe_blur_namespace(const std::vector<uint8_t>& payload) {
    using tinexus::ipcd::protocol::SurfaceBlurRegionPayload;
    if (payload.size() < sizeof(SurfaceBlurRegionPayload)) return {};
    const auto* p = reinterpret_cast<const SurfaceBlurRegionPayload*>(payload.data());
    char buf[sizeof(p->wl_namespace) + 1]{};
    std::memcpy(buf, p->wl_namespace, sizeof(p->wl_namespace));
    return std::string(buf);
}

void signal_handler(int) {
    g_running = false;
    const int fd = static_cast<int>(g_wake_fd);
    if (fd >= 0) {
        const uint64_t one = 1;
        ssize_t n = ::write(fd, &one, sizeof(one));
        (void)n;
    }
}

// ---------------------------------------------------------------------------
// send_frame — write a complete protocol frame (header + payload) to a fd
// Returns false on error.
// ---------------------------------------------------------------------------
bool send_frame(int fd,
                tinexus::ipcd::protocol::MessageType type,
                uint32_t sequence_id,
                const uint8_t* payload,
                uint32_t payload_len,
                const std::vector<int>& fds = {},
                uint16_t flags = 0) {
    using namespace tinexus::ipcd::protocol;
    Header out_hdr{};
    out_hdr.magic       = TINEXUS_IPC_MAGIC;
    out_hdr.version     = TINEXUS_IPC_VERSION_1;
    out_hdr.msg_type    = static_cast<uint16_t>(type);
    out_hdr.flags       = flags;
    out_hdr.sequence_id = sequence_id;
    out_hdr.payload_len = payload_len;
    out_hdr.checksum    = 0; // CRC32 reserved for v1.1

    std::vector<uint8_t> buffer;
    buffer.resize(sizeof(out_hdr) + payload_len);
    std::memcpy(buffer.data(), &out_hdr, sizeof(out_hdr));
    if (payload_len > 0 && payload != nullptr) {
        std::memcpy(buffer.data() + sizeof(out_hdr), payload, payload_len);
    }

    if (tinexus::ipcd::transport::sendmsg_with_fds(fd, buffer.data(), buffer.size(), fds) != static_cast<ssize_t>(buffer.size())) {
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// dispatch_message — full routing engine
// Called once a complete (header + payload) has been buffered.
// ---------------------------------------------------------------------------
void dispatch_message(int sender_fd,
                      const tinexus::ipcd::protocol::Header& hdr,
                      const std::vector<uint8_t>& payload,
                      const std::vector<int>& fds) {
    using namespace tinexus::ipcd;
    using MT = protocol::MessageType;
    using DM = protocol::DockMessageType;
    const uint16_t raw_msg_type = hdr.msg_type;
    if ((raw_msg_type >= static_cast<uint16_t>(DM::DOCK_QUERY_ICON_POSITION) &&
         raw_msg_type <= static_cast<uint16_t>(DM::DOCK_BLUR_REGION)) ||
        protocol::is_routed_display_message(raw_msg_type)) {
        using DT = protocol::DisplayMessageType;
        if (raw_msg_type == static_cast<uint16_t>(DT::SHELL_CLIENT_DISCONNECTED)) {
            tinexus::log::warn("[ipcd] Rejected client-originated SHELL_CLIENT_DISCONNECTED from fd={}", sender_fd);
            return;
        }
        if (is_shell_owned_msg(raw_msg_type)) {
            auto peer = tinexus::ipcd::security::PeerValidator::get_peer_identity(sender_fd);
            if (!is_trusted_ipc_binary(peer, {"tinexus-shell"})) {
                tinexus::log::warn("[ipcd] Rejected unauthorized shell state msg_type=0x{:04x} from fd={} exe='{}'",
                                   raw_msg_type, sender_fd, peer ? peer->executable_path : "unknown");
                return;
            }
            const uint32_t peer_pid = peer ? static_cast<uint32_t>(peer->pid) : 0u;
            if (g_shell_owner_fd == -1) {
                g_shell_owner_fd = sender_fd;
                g_shell_owner_pid = peer_pid;
                tinexus::log::info("[ipcd] Shell state owner set to fd={} pid={}", sender_fd, peer_pid);
            } else if (g_shell_owner_fd != sender_fd) {
                tinexus::log::warn("[ipcd] Rejected shell state msg_type=0x{:04x} from fd={} pid={} (owned by fd={} pid={})",
                                   raw_msg_type, sender_fd, peer_pid, g_shell_owner_fd, g_shell_owner_pid);
                return;
            }
        } else if (raw_msg_type == static_cast<uint16_t>(DT::SHELL_BLUR_REGION)) {
            auto peer = tinexus::ipcd::security::PeerValidator::get_peer_identity(sender_fd);
            if (!is_trusted_ipc_binary(peer, {"tinexus-shell", "tinexus-dock", "tinexus-desktop", "tinexus-files"})) {
                tinexus::log::warn("[ipcd] Rejected unauthorized SHELL_BLUR_REGION from fd={} exe='{}'",
                                   sender_fd, peer ? peer->executable_path : "unknown");
                return;
            }
            const std::string ns = safe_blur_namespace(payload);
            if (!ns.empty()) {
                auto it = g_blur_ns_owners.find(ns);
                if (it == g_blur_ns_owners.end()) {
                    g_blur_ns_owners.emplace(ns, sender_fd);
                } else if (it->second != sender_fd) {
                    tinexus::log::warn("[ipcd] Rejected SHELL_BLUR_REGION for '{}' from fd={} (owned by fd={})",
                                       ns, sender_fd, it->second);
                    return;
                }
            }
        } else if (raw_msg_type == static_cast<uint16_t>(DT::SHORTCUTS_INHIBIT)) {
            auto peer = tinexus::ipcd::security::PeerValidator::get_peer_identity(sender_fd);
            if (!is_trusted_ipc_binary(peer, {"tinexus-settings-ui"})) {
                tinexus::log::warn("[ipcd] Rejected unauthorized SHORTCUTS_INHIBIT from fd={} exe='{}'",
                                   sender_fd, peer ? peer->executable_path : "unknown");
                return;
            }
            if (payload.size() >= sizeof(protocol::ShortcutInhibitPayload)) {
                const auto* p = reinterpret_cast<const protocol::ShortcutInhibitPayload*>(payload.data());
                if (p->inhibited != 0) {
                    if (g_shortcuts_inhibit_owner_fd == -1) {
                        g_shortcuts_inhibit_owner_fd = sender_fd;
                    } else if (g_shortcuts_inhibit_owner_fd != sender_fd) {
                        tinexus::log::warn("[ipcd] Rejected SHORTCUTS_INHIBIT from fd={} (owned by fd={})",
                                           sender_fd, g_shortcuts_inhibit_owner_fd);
                        return;
                    }
                } else if (g_shortcuts_inhibit_owner_fd == sender_fd) {
                    g_shortcuts_inhibit_owner_fd = -1;
                }
            }
        }
        auto subscribers = broker::PubSubBroker::instance().get_subscribers(raw_msg_type);
        for (int sub_fd : subscribers) {
            if (sub_fd == sender_fd) continue;
            send_frame(sub_fd, static_cast<MT>(raw_msg_type), hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
        }
        tinexus::log::debug("[ipcd] Routed msg_type=0x{:04x} to {} subscriber(s)",
                            raw_msg_type, subscribers.size());
        return;
    }

    auto msg_type = static_cast<MT>(raw_msg_type);

    switch (msg_type) {

    // -----------------------------------------------------------------------
    // SYS_REGISTER_SERVICE — payload: null-terminated service name string
    // -----------------------------------------------------------------------
    case MT::SYS_REGISTER_SERVICE: {
        std::string name(reinterpret_cast<const char*>(payload.data()),
                         payload.size());
        // Strip trailing null if present
        while (!name.empty() && name.back() == '\0') name.pop_back();

        bool ok = registry::ServiceRegistry::instance().register_service(name, sender_fd, hdr.flags);
        if (ok) {
            tinexus::log::info("[ipcd] Service registered: '{}' on fd={}", name, sender_fd);
        } else {
            tinexus::log::warn("[ipcd] Duplicate service registration attempt: '{}'", name);
        }
        // Acknowledge
        uint8_t ack = ok ? 1 : 0;
        send_frame(sender_fd, MT::SYS_SERVICE_EVENT, hdr.sequence_id, &ack, 1);
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_UNREGISTER_SERVICE
    // -----------------------------------------------------------------------
    case MT::SYS_UNREGISTER_SERVICE: {
        std::string name(reinterpret_cast<const char*>(payload.data()), payload.size());
        while (!name.empty() && name.back() == '\0') name.pop_back();
        registry::ServiceRegistry::instance().unregister_service(name);
        tinexus::log::info("[ipcd] Service unregistered: '{}'", name);
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_DISCOVER_SERVICE — payload: service name to look up
    // Reply: provider_fd as little-endian int32 (-1 if not found)
    // -----------------------------------------------------------------------
    case MT::SYS_DISCOVER_SERVICE: {
        std::string name(reinterpret_cast<const char*>(payload.data()), payload.size());
        while (!name.empty() && name.back() == '\0') name.pop_back();
        auto svc = registry::ServiceRegistry::instance().lookup_service(name);
        int32_t result_fd = svc.has_value() ? svc->provider_fd : -1;
        send_frame(sender_fd, MT::SYS_SERVICE_EVENT, hdr.sequence_id,
                   reinterpret_cast<const uint8_t*>(&result_fd), sizeof(result_fd));
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_SUBSCRIBE_TOPIC — payload: uint16_t topic id
    // -----------------------------------------------------------------------
    case MT::SYS_SUBSCRIBE_TOPIC: {
        if (payload.size() >= 2) {
            uint16_t topic;
            std::memcpy(&topic, payload.data(), sizeof(topic));
            broker::PubSubBroker::instance().subscribe(topic, sender_fd);
            tinexus::log::debug("[ipcd] fd={} subscribed to topic {}", sender_fd, topic);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_UNSUBSCRIBE_TOPIC
    // -----------------------------------------------------------------------
    case MT::SYS_UNSUBSCRIBE_TOPIC: {
        if (payload.size() >= 2) {
            uint16_t topic;
            std::memcpy(&topic, payload.data(), sizeof(topic));
            broker::PubSubBroker::instance().unsubscribe(topic, sender_fd);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_PING — echo back a SYS_PONG
    // -----------------------------------------------------------------------
    case MT::SYS_PING: {
        send_frame(sender_fd, MT::SYS_PONG, hdr.sequence_id, nullptr, 0);
        tinexus::log::debug("[ipcd] PING → PONG to fd={}", sender_fd);
        break;
    }

    // -----------------------------------------------------------------------
    // SEARCH_QUERY — route to the registered "searchd" service
    // If searchd is not registered, reply with empty SEARCH_RESULT.
    // -----------------------------------------------------------------------
    case MT::SEARCH_QUERY: {
        auto svc = registry::ServiceRegistry::instance().lookup_service("searchd");
        if (svc.has_value() && svc->provider_fd != -1) {
            // Forward verbatim: searchd sees the same header + payload,
            // but the sequence_id encodes the requester fd so searchd
            // can route the reply back via ipcd.
            // We embed sender_fd in the high 16 bits of sequence_id.
            // (safe: fd values are small on Linux)
            tinexus::ipcd::protocol::Header fwd_hdr = hdr;
            // Store sender fd in flags field so searchd reply carries it back
            fwd_hdr.flags = static_cast<uint16_t>(sender_fd & 0xFFFF);

            if (write(svc->provider_fd, &fwd_hdr, sizeof(fwd_hdr)) == sizeof(fwd_hdr)) {
                if (!payload.empty()) {
                    if (write(svc->provider_fd, payload.data(), payload.size())
                        != static_cast<ssize_t>(payload.size())) {
                        tinexus::log::warn("[ipcd] Failed to forward search query payload");
                    }
                }
                tinexus::log::debug("[ipcd] SEARCH_QUERY forwarded to searchd fd={}", svc->provider_fd);
            } else {
                tinexus::log::warn("[ipcd] searchd fd write failed — service may have died");
                // Reply with empty result set so launcher doesn't hang
                send_frame(sender_fd, MT::SEARCH_RESULT, hdr.sequence_id, nullptr, 0);
            }
        } else {
            tinexus::log::warn("[ipcd] SEARCH_QUERY received but 'searchd' not registered");
            send_frame(sender_fd, MT::SEARCH_RESULT, hdr.sequence_id, nullptr, 0);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SEARCH_RESULT — reply from searchd, route back to original requester.
    // The requester fd is stored in hdr.flags by the forwarding step above.
    // -----------------------------------------------------------------------
    case MT::SEARCH_RESULT: {
        int requester_fd = static_cast<int>(hdr.flags);
        if (requester_fd > 0) {
            send_frame(requester_fd, MT::SEARCH_RESULT, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
            tinexus::log::debug("[ipcd] SEARCH_RESULT routed back to fd={} ({} bytes payload)",
                                requester_fd, payload.size());
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SHORTCUT_ACTIVATED — broadcast to all subscribers of LAUNCHER_OPEN topic
    // -----------------------------------------------------------------------
    case MT::SHORTCUT_ACTIVATED: {
        auto subscribers = broker::PubSubBroker::instance()
            .get_subscribers(static_cast<uint16_t>(MT::LAUNCHER_OPEN));
        for (int sub_fd : subscribers) {
            send_frame(sub_fd, MT::LAUNCHER_SHOW, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
        }
        tinexus::log::debug("[ipcd] SHORTCUT_ACTIVATED broadcast to {} launcher(s)",
                            subscribers.size());
        break;
    }

    // -----------------------------------------------------------------------
    // CONFIG_CHANGED / THEME_CHANGED / DISPLAY_SET_CONFIG / WORKSPACE_*
    // -----------------------------------------------------------------------
    case MT::CONFIG_CHANGED:
    case MT::THEME_CHANGED: {
        auto subscribers = broker::PubSubBroker::instance()
            .get_subscribers(hdr.msg_type);
        for (int sub_fd : subscribers) {
            send_frame(sub_fd, msg_type, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
        }
        tinexus::log::debug("[ipcd] Broadcast msg_type={} to {} subscribers",
                            raw_msg_type, subscribers.size());
        break;
    }

    // -----------------------------------------------------------------------
    // WALLPAPER_CHANGED (5002) — broadcast WallpaperChangedPayload to all
    // subscribers of topic 5002.  Subscribers: tinexus-wallpaper, tinexus-lock.
    //
    // The payload MUST be exactly sizeof(WallpaperChangedPayload) == 524 bytes.
    // Reject under-sized frames so receivers can memcpy safely.
    // -----------------------------------------------------------------------
    case MT::WALLPAPER_CHANGED: {
        constexpr uint32_t EXPECTED_PAYLOAD = 524u; // sizeof(WallpaperChangedPayload)
        if (payload.size() < EXPECTED_PAYLOAD) {
            tinexus::log::warn("[ipcd] WALLPAPER_CHANGED payload too small ({} bytes, need {}); rejected",
                               payload.size(), EXPECTED_PAYLOAD);
            break;
        }
        auto subscribers = broker::PubSubBroker::instance()
            .get_subscribers(static_cast<uint16_t>(MT::WALLPAPER_CHANGED));
        for (int sub_fd : subscribers) {
            send_frame(sub_fd, MT::WALLPAPER_CHANGED, hdr.sequence_id,
                       payload.data(), EXPECTED_PAYLOAD);
        }
        tinexus::log::info("[ipcd] WALLPAPER_CHANGED broadcast to {} subscriber(s)", subscribers.size());
        break;
    }

    // -----------------------------------------------------------------------
    // WALLPAPER_STATUS_QUERY (5003) — forwarded directly to the registered
    // 'wallpaper' service (point-to-point, not pub-sub).
    // The wallpaper daemon replies with WALLPAPER_STATUS_REPLY (5004) directly
    // to the requesting client fd, encoded in hdr.flags.
    // -----------------------------------------------------------------------
    case MT::WALLPAPER_STATUS_QUERY: {
        auto svc = registry::ServiceRegistry::instance().lookup_service("wallpaper");
        if (svc.has_value() && svc->provider_fd != -1) {
            protocol::Header fwd_hdr = hdr;
            fwd_hdr.flags = static_cast<uint16_t>(sender_fd & 0xFFFF);
            send_frame(svc->provider_fd, MT::WALLPAPER_STATUS_QUERY, fwd_hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()), {}, fwd_hdr.flags);
            tinexus::log::debug("[ipcd] WALLPAPER_STATUS_QUERY forwarded to wallpaper fd={}", svc->provider_fd);
        } else {
            tinexus::log::warn("[ipcd] WALLPAPER_STATUS_QUERY: 'wallpaper' service not registered");
            send_frame(sender_fd, MT::WALLPAPER_STATUS_REPLY, hdr.sequence_id, nullptr, 0);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // WALLPAPER_STATUS_REPLY (5004) — route reply from wallpaper daemon back
    // to the original requester (Settings UI). requester fd in hdr.flags.
    // -----------------------------------------------------------------------
    case MT::WALLPAPER_STATUS_REPLY: {
        int requester_fd = static_cast<int>(hdr.flags);
        if (requester_fd > 0) {
            send_frame(requester_fd, MT::WALLPAPER_STATUS_REPLY, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
            tinexus::log::debug("[ipcd] WALLPAPER_STATUS_REPLY routed back to fd={}", requester_fd);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // WALLPAPER_FRAME_ADVANCE (5005) — internal: dynamic schedule advances to
    // next frame.  Forwarded to the registered 'wallpaper' service only.
    // -----------------------------------------------------------------------
    case MT::WALLPAPER_FRAME_ADVANCE: {
        auto svc = registry::ServiceRegistry::instance().lookup_service("wallpaper");
        if (svc.has_value() && svc->provider_fd != -1) {
            send_frame(svc->provider_fd, MT::WALLPAPER_FRAME_ADVANCE, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_INSTALL_REQUEST — route to the registered "supervisor" service
    // Includes payload file descriptor via SCM_RIGHTS.
    // -----------------------------------------------------------------------
    case MT::SYS_INSTALL_REQUEST:
        // Legacy signed .txapp install route retired; /usr/bin/tinexus-installer is the
        // live-only Calamares OS installer script and never sends IPC install requests.
        tinexus::log::warn("[ipcd] Rejected legacy SYS_INSTALL_REQUEST (retired route)");
        send_frame(sender_fd, MT::SYS_INSTALL_FAILED, hdr.sequence_id, nullptr, 0);
        break;
    case MT::SYS_UNINSTALL_REQUEST: {
        auto peer = tinexus::ipcd::security::PeerValidator::get_peer_identity(sender_fd);
        const std::string expected_binary = "/usr/bin/tinexus-files";
        if (!peer || peer->executable_path != expected_binary) {
            tinexus::log::error("[ipcd] Rejected MSG_TYPE {}: Unauthorized binary '{}'", 
                                raw_msg_type, peer ? peer->executable_path : "unknown");
            send_frame(sender_fd, MT::SYS_UNINSTALL_FAILED, hdr.sequence_id, nullptr, 0);
            break;
        }

        auto svc = registry::ServiceRegistry::instance().lookup_service("supervisor");
        if (svc.has_value() && svc->provider_fd != -1) {
            // Forward verbatim
            tinexus::ipcd::protocol::Header fwd_hdr = hdr;
            fwd_hdr.flags = static_cast<uint16_t>(sender_fd & 0xFFFF);
            if (!send_frame(svc->provider_fd, static_cast<MT>(fwd_hdr.msg_type), fwd_hdr.sequence_id,
                            payload.data(), static_cast<uint32_t>(payload.size()), fds, fwd_hdr.flags)) {
                tinexus::log::warn("[ipcd] Failed to forward MSG_TYPE {}", raw_msg_type);
                send_frame(sender_fd, MT::SYS_UNINSTALL_FAILED, hdr.sequence_id, nullptr, 0);
            }
        } else {
            tinexus::log::warn("[ipcd] MSG_TYPE {} received but 'supervisor' not registered", raw_msg_type);
            send_frame(sender_fd, MT::SYS_UNINSTALL_FAILED, hdr.sequence_id, nullptr, 0);
        }
        break;
    }

    case MT::SYS_UNINSTALL_OK:
    case MT::SYS_UNINSTALL_FAILED: {
        int requester_fd = static_cast<int>(hdr.flags);
        if (requester_fd > 0) {
            send_frame(requester_fd, msg_type, hdr.sequence_id,
                       payload.empty() ? nullptr : payload.data(),
                       static_cast<uint32_t>(payload.size()));
            tinexus::log::debug("[ipcd] MSG_TYPE {} routed back to fd={}", raw_msg_type, requester_fd);
        }
        break;
    }

    // -----------------------------------------------------------------------
    // SYS_SHUTDOWN — graceful shutdown signal
    // -----------------------------------------------------------------------
    case MT::SYS_SHUTDOWN:
        tinexus::log::info("[ipcd] SYS_SHUTDOWN received — shutting down broker");
        g_running = false;
        break;

    default:
        tinexus::log::debug("[ipcd] Unhandled msg_type={} from fd={}", raw_msg_type, sender_fd);
        break;
    }
}

// ---------------------------------------------------------------------------
// handle_client_data — edge-triggered read: drain socket into buffer,
// dispatch complete messages as they accumulate.
// ---------------------------------------------------------------------------
void handle_client_data(int fd,
                        tinexus::ipcd::transport::EpollLoop& loop) {
    using namespace tinexus::ipcd::protocol;
    std::lock_guard<std::mutex> lock(g_state_mutex);
    auto& state = g_client_states[fd];

    // Edge-triggered: read until EAGAIN or EOF, then ALWAYS process complete buffered messages
    // before tearing down on EOF (short-lived clients send + close in one burst).
    bool peer_closed = false;
    while (true) {
        ssize_t n = tinexus::ipcd::transport::recvmsg_with_fds(fd, state.read_buf, state.pending_fds);
        if (n == 0 || (n == -1 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            peer_closed = true;
            break;
        } else if (n == -1) {
            break; // EAGAIN — no more data
        }
    }

    // Process all complete messages in the buffer
    constexpr size_t HDR_SIZE = sizeof(Header);
    while (true) {
        if (!state.header_complete) {
            if (state.read_buf.size() < HDR_SIZE) break; // wait for full header
            std::memcpy(&state.hdr, state.read_buf.data(), HDR_SIZE);

            // Validate magic + version
            if (state.hdr.magic != TINEXUS_IPC_MAGIC ||
                state.hdr.version != TINEXUS_IPC_VERSION_1) {
                tinexus::log::warn("[ipcd] Bad magic/version from fd={}, closing", fd);
                loop.unregister_fd(fd);
                for (int pfd : state.pending_fds) close(pfd);
                g_client_states.erase(fd);
                close(fd);
                return;
            }

            // Guard against absurdly large payloads (4 MB limit)
            const uint32_t payload_len = state.hdr.payload_len;
            if (payload_len > 4u * 1024u * 1024u) {
                tinexus::log::warn("[ipcd] Payload too large ({} bytes) from fd={}",
                                   payload_len, fd);
                loop.unregister_fd(fd);
                for (int pfd : state.pending_fds) close(pfd);
                g_client_states.erase(fd);
                close(fd);
                return;
            }

            state.read_buf.erase(state.read_buf.begin(),
                                 state.read_buf.begin() + static_cast<ptrdiff_t>(HDR_SIZE));
            state.header_complete = true;
        }

        // Wait for full payload
        uint32_t payload_len = state.hdr.payload_len;
        if (state.read_buf.size() < payload_len) break;

        std::vector<uint8_t> payload_vec;
        if (payload_len > 0) {
            payload_vec.assign(state.read_buf.begin(),
                               state.read_buf.begin() + payload_len);
        }

        dispatch_message(fd, state.hdr, payload_vec, state.pending_fds);

        // Clear FDs after dispatching (they have been forwarded or discarded)
        for (int pfd : state.pending_fds) {
            // If it was forwarded, sendmsg_with_fds duplicated it in the kernel for the receiver,
            // but we still need to close our local reference.
            close(pfd);
        }
        state.pending_fds.clear();

        state.read_buf.erase(state.read_buf.begin(),
                             state.read_buf.begin() + payload_len);
        state.header_complete = false;
    }

    if (peer_closed) {
        using DT = tinexus::ipcd::protocol::DisplayMessageType;
        using MT = tinexus::ipcd::protocol::MessageType;
        tinexus::log::debug("[ipcd] Client fd={} disconnected", fd);

        // Notify subscribers to reset any state owned by this client before unregistering.
        const bool was_shell = (fd == g_shell_owner_fd);
        const bool was_inhibit = (fd == g_shortcuts_inhibit_owner_fd);
        const uint32_t lost_pid = was_shell ? g_shell_owner_pid : 0u;
        if (was_shell) {
            tinexus::log::info("[ipcd] Shell state owner fd={} pid={} disconnected — releasing ownership", fd, lost_pid);
            g_shell_owner_fd = -1;
            g_shell_owner_pid = 0;
        }
        if (was_inhibit) {
            tinexus::log::info("[ipcd] Shortcuts inhibitor fd={} disconnected — releasing inhibit", fd);
            g_shortcuts_inhibit_owner_fd = -1;
        }

        tinexus::ipcd::registry::ServiceRegistry::instance().unregister_by_fd(fd);
        tinexus::ipcd::broker::PubSubBroker::instance().unsubscribe_all(fd);

        if (was_shell || was_inhibit) {
            tinexus::ipcd::protocol::ShellClientDisconnectedPayload disc{};
            disc.owner_fd = static_cast<uint32_t>(fd);
            disc.owner_pid = lost_pid;
            disc.was_shell_owner = was_shell ? 1 : 0;
            disc.was_shortcuts_inhibitor = was_inhibit ? 1 : 0;
            auto subs = tinexus::ipcd::broker::PubSubBroker::instance().get_subscribers(
                static_cast<uint16_t>(DT::SHELL_CLIENT_DISCONNECTED));
            for (int sub_fd : subs) {
                send_frame(sub_fd, static_cast<MT>(DT::SHELL_CLIENT_DISCONNECTED), 0,
                           reinterpret_cast<const uint8_t*>(&disc), sizeof(disc));
            }
        }

        for (auto it = g_blur_ns_owners.begin(); it != g_blur_ns_owners.end();) {
            if (it->second == fd) {
                tinexus::ipcd::protocol::SurfaceBlurRegionPayload clr{};
                std::strncpy(clr.wl_namespace, it->first.c_str(), sizeof(clr.wl_namespace) - 1);
                clr.visible = 0;
                clr.count = 0;
                auto subs = tinexus::ipcd::broker::PubSubBroker::instance().get_subscribers(
                    static_cast<uint16_t>(DT::SHELL_BLUR_REGION));
                for (int sub_fd : subs) {
                    send_frame(sub_fd, static_cast<MT>(DT::SHELL_BLUR_REGION), 0,
                               reinterpret_cast<const uint8_t*>(&clr), sizeof(clr));
                }
                it = g_blur_ns_owners.erase(it);
            } else {
                ++it;
            }
        }

        loop.unregister_fd(fd);

        for (int pfd : state.pending_fds) {
            close(pfd);
        }

        g_client_states.erase(fd);
        close(fd);
    }
}

} // anonymous namespace

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    tinexus::log::set_component_name("tinexus-ipcd");
    tinexus::log::info("Starting tinexus-ipcd v{} — Full IPC Broker & Message Dispatch Engine",
                       tinexus::VERSION_STRING);

    const int wake_fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wake_fd < 0) {
        tinexus::log::error("[ipcd] Fatal: Failed to create signal wake eventfd");
        return 1;
    }
    g_wake_fd = wake_fd;

    std::signal(SIGINT,  signal_handler);
    std::signal(SIGTERM, signal_handler);
    std::signal(SIGPIPE, SIG_IGN); // Never crash on broken pipe

    std::string socket_path = tinexus::common::RuntimePaths::get_ipc_socket_path();

    tinexus::ipcd::transport::UnixSocketServer server(socket_path);
    if (!server.bind_and_listen()) {
        tinexus::log::error("[ipcd] Fatal: Failed to start IPC server at {}", socket_path);
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        g_wake_fd = -1;
        ::close(wake_fd);
        return 1;
    }

    tinexus::ipcd::transport::EpollLoop loop;
    if (!loop.register_fd(server.get_fd(), EPOLLIN, (void*)(intptr_t)server.get_fd())) {
        tinexus::log::error("[ipcd] Fatal: Failed to register server fd with epoll");
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        g_wake_fd = -1;
        ::close(wake_fd);
        return 1;
    }
    if (!loop.register_fd(wake_fd, EPOLLIN, (void*)(intptr_t)wake_fd)) {
        tinexus::log::error("[ipcd] Fatal: Failed to register signal wake fd with epoll");
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        g_wake_fd = -1;
        ::close(wake_fd);
        return 1;
    }

    tinexus::log::info("[ipcd] Broker ready at {}  (magic=0x{:08X}, proto=v{}.{})",
                       socket_path,
                       tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC,
                       (tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1 >> 8) & 0xFF,
                       tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1 & 0xFF);

    loop.run([&server, &loop, wake_fd](const epoll_event& ev) {
        int fd = (int)(intptr_t)ev.data.ptr;

        if (fd == wake_fd) {
            uint64_t val = 0;
            while (::read(wake_fd, &val, sizeof(val)) > 0) {}
            g_running = false;
            loop.stop();
            return;
        }
        if (!g_running) {
            loop.stop();
            return;
        }

        if (fd == server.get_fd()) {
            // Accept new connections (may arrive in burst on edge-triggered)
            while (true) {
                int client_fd = accept4(server.get_fd(), nullptr, nullptr,
                                        SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (client_fd == -1) {
                    if (errno != EAGAIN && errno != EWOULDBLOCK) {
                        tinexus::log::error("[ipcd] accept4 failed: errno={}", errno);
                    }
                    break;
                }

                auto peer = tinexus::ipcd::security::PeerValidator::get_peer_identity(client_fd);
                if (peer && tinexus::ipcd::security::PeerValidator::is_authorized(*peer)) {
                    tinexus::log::info("[ipcd] New client: PID={} UID={} exe={}",
                                      peer->pid, peer->uid, peer->executable_path);
                    loop.register_fd(client_fd, EPOLLIN | EPOLLRDHUP,
                                     (void*)(intptr_t)client_fd);
                    // Initialise per-client framing state
                    std::lock_guard<std::mutex> lock(g_state_mutex);
                    g_client_states[client_fd] = ClientState{};
                } else {
                    tinexus::log::warn("[ipcd] Rejected unauthorized connection");
                    close(client_fd);
                }
            }
        } else {
            // Always drain readable socket data BEFORE tearing down on peer close (EPOLLRDHUP),
            // otherwise short-lived clients (send + close) lose their buffered message.
            if (ev.events & EPOLLIN) {
                handle_client_data(fd, loop);
            }
            if (ev.events & (EPOLLRDHUP | EPOLLHUP | EPOLLERR)) {
                bool still_open = false;
                {
                    std::lock_guard<std::mutex> lock(g_state_mutex);
                    still_open = (g_client_states.find(fd) != g_client_states.end());
                    if (still_open) {
                        g_client_states.erase(fd);
                    }
                }
                if (still_open) {
                    tinexus::log::debug("[ipcd] Client fd={} hang-up", fd);
                    tinexus::ipcd::registry::ServiceRegistry::instance().unregister_by_fd(fd);
                    tinexus::ipcd::broker::PubSubBroker::instance().unsubscribe_all(fd);
                    loop.unregister_fd(fd);
                    close(fd);
                }
            }
        }
        if (!g_running) {
            loop.stop();
        }
    });

    std::signal(SIGINT, SIG_DFL);
    std::signal(SIGTERM, SIG_DFL);
    g_wake_fd = -1;
    loop.unregister_fd(wake_fd);
    ::close(wake_fd);

    tinexus::log::info("[ipcd] Broker shutdown complete.");
    return 0;
}
