// SPDX-License-Identifier: GPL-2.0-or-later
#include "clipd/clipboard_history.hpp"
#include "wlr-data-control-unstable-v1-client-protocol.h"

#include <common/DBusNames.hpp>
#include <common/logger.hpp>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <poll.h>
#include <string>
#include <systemd/sd-bus.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include <wayland-client.h>

namespace fs = std::filesystem;

namespace {

constexpr const char* kManagedMimeMarker = "application/x-tinexus-managed";

std::atomic<bool> g_running{true};

void handle_signal(int /*sig*/) {
    g_running = false;
}

std::string resolve_settings_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        return std::string(xdg) + "/tinexus/settings.toml";
    }
    const char* home = std::getenv("HOME");
    return std::string(home && *home ? home : "/tmp") + "/.config/tinexus/settings.toml";
}

size_t read_clipboard_limit_from_toml() {
    std::ifstream in(resolve_settings_path());
    if (!in.is_open()) {
        in.open("/etc/tinexus/settings.toml");
    }
    if (!in.is_open()) {
        return tinexus::clipd::kDefaultHistoryLimit;
    }

    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
        if (key != "clipboard_history_size") continue;
        std::string val = line.substr(eq + 1);
        size_t start = val.find_first_not_of(" \t\"");
        if (start == std::string::npos) break;
        val = val.substr(start);
        try {
            int parsed = std::stoi(val);
            return static_cast<size_t>(std::clamp(
                parsed,
                static_cast<int>(tinexus::clipd::kMinHistoryLimit),
                static_cast<int>(tinexus::clipd::kMaxHistoryLimit)));
        } catch (const std::exception&) {
            break;
        }
    }
    return tinexus::clipd::kDefaultHistoryLimit;
}

bool contains_mime(const std::vector<std::string>& mimes, const char* target) {
    for (const auto& m : mimes) {
        if (m == target) return true;
    }
    return false;
}

bool write_all_nonblocking(int fd, const std::vector<uint8_t>& data) {
    size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (offset < data.size()) {
        ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
        if (n > 0) {
            offset += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) return false;
            struct pollfd pfd{.fd = fd, .events = POLLOUT, .revents = 0};
            const int rem = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
            if (::poll(&pfd, 1, std::max(1, rem)) <= 0) return false;
            continue;
        }
        return false;
    }
    return true;
}

struct OfferState {
    zwlr_data_control_offer_v1* offer{nullptr};
    std::vector<std::string> mimes;
};

struct ClipDaemon {
    wl_display* display{nullptr};
    wl_registry* registry{nullptr};
    wl_seat* seat{nullptr};
    zwlr_data_control_manager_v1* manager{nullptr};
    zwlr_data_control_device_v1* device{nullptr};
    zwlr_data_control_source_v1* active_source{nullptr};

    sd_bus* bus{nullptr};
    sd_bus_slot* bus_slot{nullptr};
    sd_bus_slot* settings_slot{nullptr};

    tinexus::clipd::ClipboardHistory history;
    tinexus::clipd::ClipboardEntry published_entry;
    bool owns_selection{false};
    bool suppress_next_null{false};
    bool needs_republish{false};

    std::unordered_map<zwlr_data_control_offer_v1*, std::unique_ptr<OfferState>> pending_offers;
    std::unique_ptr<OfferState> pending_read_offer;

    ~ClipDaemon();

    bool init_wayland();
    bool init_dbus();
    void shutdown();

    void queue_offer_read(zwlr_data_control_offer_v1* offer);
    void process_pending_events();
    bool read_offer_mime(zwlr_data_control_offer_v1* offer,
                         const std::string& mime,
                         size_t max_bytes,
                         std::vector<uint8_t>& out);
    void consume_pending_offer();
    bool publish_entry(const tinexus::clipd::ClipboardEntry& entry);
    void clear_all();
    void emit_history_changed();
};

ClipDaemon::~ClipDaemon() {
    shutdown();
}

void offer_handle_offer(void* data, zwlr_data_control_offer_v1* /*offer*/, const char* mime_type) {
    if (!data || !mime_type) return;
    auto* state = static_cast<OfferState*>(data);
    if (!contains_mime(state->mimes, mime_type)) {
        state->mimes.emplace_back(mime_type);
    }
}

const zwlr_data_control_offer_v1_listener kOfferListener = {
    .offer = offer_handle_offer,
};

void source_handle_send(void* data,
                        zwlr_data_control_source_v1* source,
                        const char* mime_type,
                        int32_t fd) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    if (!daemon || source != daemon->active_source || !mime_type) {
        ::close(fd);
        return;
    }

    for (const auto& payload : daemon->published_entry.payloads) {
        if (payload.mime_type == mime_type) {
            write_all_nonblocking(fd, payload.data);
            ::close(fd);
            return;
        }
    }

    // Serve plain UTF-8 fallback when a client requests an equivalent plain-text MIME alias
    const bool asks_plain_alias =
        (std::strcmp(mime_type, "text/plain") == 0 ||
         std::strcmp(mime_type, "text/plain;charset=utf-8") == 0 ||
         std::strcmp(mime_type, "UTF8_STRING") == 0);
    if (asks_plain_alias) {
        for (const auto& payload : daemon->published_entry.payloads) {
            if (payload.mime_type == "text/plain;charset=utf-8" ||
                payload.mime_type == "text/plain" ||
                payload.mime_type == "UTF8_STRING") {
                write_all_nonblocking(fd, payload.data);
                ::close(fd);
                return;
            }
        }
    }

    ::close(fd);
}

void source_handle_cancelled(void* data, zwlr_data_control_source_v1* source) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    zwlr_data_control_source_v1_destroy(source);
    if (daemon && daemon->active_source == source) {
        daemon->active_source = nullptr;
        daemon->owns_selection = false;
    }
}

const zwlr_data_control_source_v1_listener kSourceListener = {
    .send = source_handle_send,
    .cancelled = source_handle_cancelled,
};

void device_handle_data_offer(void* data,
                              zwlr_data_control_device_v1* /*device*/,
                              zwlr_data_control_offer_v1* id) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    if (!daemon || !id) return;

    auto state = std::make_unique<OfferState>();
    state->offer = id;
    zwlr_data_control_offer_v1_add_listener(id, &kOfferListener, state.get());
    daemon->pending_offers[id] = std::move(state);
}

void device_handle_selection(void* data,
                             zwlr_data_control_device_v1* /*device*/,
                             zwlr_data_control_offer_v1* id) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    if (!daemon) return;

    if (!id) {
        if (daemon->pending_read_offer) {
            if (daemon->pending_read_offer->offer) {
                zwlr_data_control_offer_v1_destroy(daemon->pending_read_offer->offer);
            }
            daemon->pending_read_offer.reset();
        }
        if (daemon->suppress_next_null) {
            daemon->suppress_next_null = false;
        } else if (!daemon->owns_selection && daemon->history.latest() != nullptr) {
            daemon->needs_republish = true;
        }
        return;
    }

    daemon->suppress_next_null = false;
    daemon->queue_offer_read(id);
}

void device_handle_finished(void* data, zwlr_data_control_device_v1* device) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    zwlr_data_control_device_v1_destroy(device);
    if (daemon && daemon->device == device) {
        daemon->device = nullptr;
    }
}

void device_handle_primary_selection(void* data,
                                     zwlr_data_control_device_v1* /*device*/,
                                     zwlr_data_control_offer_v1* id) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    if (!daemon || !id) return;
    daemon->pending_offers.erase(id);
    zwlr_data_control_offer_v1_destroy(id);
}

const zwlr_data_control_device_v1_listener kDeviceListener = {
    .data_offer = device_handle_data_offer,
    .selection = device_handle_selection,
    .finished = device_handle_finished,
    .primary_selection = device_handle_primary_selection,
};

void registry_handle_global(void* data,
                            wl_registry* registry,
                            uint32_t name,
                            const char* interface,
                            uint32_t version) {
    auto* daemon = static_cast<ClipDaemon*>(data);
    if (!daemon || !interface) return;

    if (std::strcmp(interface, wl_seat_interface.name) == 0 && !daemon->seat) {
        daemon->seat = static_cast<wl_seat*>(
            wl_registry_bind(registry, name, &wl_seat_interface, std::min<uint32_t>(version, 5U)));
    } else if (std::strcmp(interface, zwlr_data_control_manager_v1_interface.name) == 0 && !daemon->manager) {
        daemon->manager = static_cast<zwlr_data_control_manager_v1*>(
            wl_registry_bind(registry,
                             name,
                             &zwlr_data_control_manager_v1_interface,
                             std::min<uint32_t>(version, 2U)));
    }
}

void registry_handle_global_remove(void* /*data*/, wl_registry* /*registry*/, uint32_t /*name*/) {}

const wl_registry_listener kRegistryListener = {
    .global = registry_handle_global,
    .global_remove = registry_handle_global_remove,
};

void ClipDaemon::queue_offer_read(zwlr_data_control_offer_v1* offer) {
    auto it = pending_offers.find(offer);
    std::unique_ptr<OfferState> state;
    if (it != pending_offers.end()) {
        state = std::move(it->second);
        pending_offers.erase(it);
    } else {
        state = std::make_unique<OfferState>();
        state->offer = offer;
    }

    if (contains_mime(state->mimes, kManagedMimeMarker)) {
        owns_selection = true;
        zwlr_data_control_offer_v1_destroy(offer);
        return;
    }

    owns_selection = false;
    if (pending_read_offer && pending_read_offer->offer) {
        zwlr_data_control_offer_v1_destroy(pending_read_offer->offer);
    }
    pending_read_offer = std::move(state);
}

bool ClipDaemon::read_offer_mime(zwlr_data_control_offer_v1* offer,
                                 const std::string& mime,
                                 size_t max_bytes,
                                 std::vector<uint8_t>& out) {
    out.clear();
    int pipefd[2]{-1, -1};
    if (::pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) != 0) {
        return false;
    }

    zwlr_data_control_offer_v1_receive(offer, mime.c_str(), pipefd[1]);
    ::close(pipefd[1]);
    wl_display_flush(display);

    const int wl_fd = wl_display_get_fd(display);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    uint8_t buf[8192];

    while (true) {
        // Pump compositor events while reading so our own active source never stalls a transfer.
        wl_display_dispatch_pending(display);
        wl_display_flush(display);

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            break;
        }
        const int timeout_ms = static_cast<int>(
            std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));

        struct pollfd fds[2]{
            {.fd = pipefd[0], .events = POLLIN, .revents = 0},
            {.fd = wl_fd, .events = POLLIN, .revents = 0},
        };
        int r = ::poll(fds, 2, timeout_ms);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) {
            break;
        }

        if (fds[1].revents & (POLLERR | POLLHUP)) {
            break;
        }
        if (fds[1].revents & POLLIN) {
            if (wl_display_dispatch(display) < 0) {
                break;
            }
        }

        if (fds[0].revents & (POLLIN | POLLHUP)) {
            bool eof = false;
            while (true) {
                ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
                if (n > 0) {
                    const size_t chunk = static_cast<size_t>(n);
                    if (out.size() + chunk > max_bytes) {
                        ::close(pipefd[0]);
                        out.clear();
                        return false;
                    }
                    out.insert(out.end(), buf, buf + chunk);
                } else if (n == 0) {
                    eof = true;
                    break;
                } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                } else if (errno == EINTR) {
                    continue;
                } else {
                    eof = true;
                    break;
                }
            }
            if (eof) {
                ::close(pipefd[0]);
                return !out.empty();
            }
        } else if (fds[0].revents & POLLERR) {
            break;
        }
    }

    ::close(pipefd[0]);
    return !out.empty();
}

void ClipDaemon::consume_pending_offer() {
    if (!pending_read_offer) return;
    std::unique_ptr<OfferState> state = std::move(pending_read_offer);
    if (!state->offer) return;

    if (tinexus::clipd::ClipboardHistory::is_sensitive_offer(state->mimes)) {
        tinexus::log::info("[clipd] Skipping sensitive password-manager selection.");
        zwlr_data_control_offer_v1_destroy(state->offer);
        return;
    }

    std::vector<tinexus::clipd::MimePayload> captured;
    auto try_capture = [&](const char* mime, size_t max_bytes) {
        if (!contains_mime(state->mimes, mime)) return;
        std::vector<uint8_t> bytes;
        if (read_offer_mime(state->offer, mime, max_bytes, bytes)) {
            captured.push_back(tinexus::clipd::MimePayload{mime, std::move(bytes)});
        }
    };

    if (contains_mime(state->mimes, "text/uri-list")) {
        try_capture("text/uri-list", tinexus::clipd::kMaxTextBytes);
    }
    if (contains_mime(state->mimes, "text/plain;charset=utf-8")) {
        try_capture("text/plain;charset=utf-8", tinexus::clipd::kMaxTextBytes);
    } else if (contains_mime(state->mimes, "text/plain")) {
        try_capture("text/plain", tinexus::clipd::kMaxTextBytes);
    } else if (contains_mime(state->mimes, "UTF8_STRING")) {
        try_capture("UTF8_STRING", tinexus::clipd::kMaxTextBytes);
    }
    if (captured.empty() && contains_mime(state->mimes, "image/png")) {
        try_capture("image/png", tinexus::clipd::kMaxBinaryBytes);
    }

    zwlr_data_control_offer_v1_destroy(state->offer);

    if (!captured.empty() && history.push(std::move(captured), state->mimes)) {
        emit_history_changed();
    }
}

bool ClipDaemon::publish_entry(const tinexus::clipd::ClipboardEntry& entry) {
    if (!manager || !device || entry.payloads.empty()) {
        return false;
    }

    if (active_source) {
        zwlr_data_control_source_v1_destroy(active_source);
        active_source = nullptr;
    }

    zwlr_data_control_source_v1* src = zwlr_data_control_manager_v1_create_data_source(manager);
    if (!src) {
        return false;
    }

    published_entry = entry;
    zwlr_data_control_source_v1_add_listener(src, &kSourceListener, this);
    for (const auto& payload : published_entry.payloads) {
        zwlr_data_control_source_v1_offer(src, payload.mime_type.c_str());
        if (payload.mime_type == "text/plain;charset=utf-8" ||
            payload.mime_type == "text/plain" ||
            payload.mime_type == "UTF8_STRING") {
            if (payload.mime_type != "text/plain;charset=utf-8") {
                zwlr_data_control_source_v1_offer(src, "text/plain;charset=utf-8");
            }
            if (payload.mime_type != "text/plain") {
                zwlr_data_control_source_v1_offer(src, "text/plain");
            }
            if (payload.mime_type != "UTF8_STRING") {
                zwlr_data_control_source_v1_offer(src, "UTF8_STRING");
            }
        }
    }
    zwlr_data_control_source_v1_offer(src, kManagedMimeMarker);

    active_source = src;
    owns_selection = true;
    zwlr_data_control_device_v1_set_selection(device, src);
    wl_display_flush(display);
    return true;
}

void ClipDaemon::clear_all() {
    history.clear();
    published_entry = {};
    if (active_source) {
        zwlr_data_control_source_v1_destroy(active_source);
        active_source = nullptr;
    }
    owns_selection = false;
    needs_republish = false;
    if (device) {
        suppress_next_null = true;
        zwlr_data_control_device_v1_set_selection(device, nullptr);
        wl_display_flush(display);
    }
    emit_history_changed();
}

void ClipDaemon::emit_history_changed() {
    if (!bus) return;
    sd_bus_emit_signal(bus,
                       TINEXUS_DBUS_PATH_CLIPBOARD,
                       TINEXUS_DBUS_INTERFACE_CLIPBOARD,
                       "HistoryChanged",
                       "i",
                       static_cast<int32_t>(history.count()));
}

void ClipDaemon::process_pending_events() {
    consume_pending_offer();
    if (needs_republish) {
        needs_republish = false;
        if (const auto* latest = history.latest()) {
            publish_entry(*latest);
        }
    }
}

int method_get_history(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    sd_bus_message* reply = nullptr;
    int r = sd_bus_message_new_method_return(m, &reply);
    if (r < 0) return r;

    r = sd_bus_message_open_container(reply, SD_BUS_TYPE_ARRAY, "(issu)");
    if (r < 0) {
        sd_bus_message_unref(reply);
        return r;
    }

    const auto& entries = daemon->history.entries();
    for (size_t i = 0; i < entries.size(); ++i) {
        r = sd_bus_message_append(reply,
                                  "(issu)",
                                  static_cast<int32_t>(i),
                                  entries[i].primary_mime.c_str(),
                                  entries[i].summary.c_str(),
                                  static_cast<uint32_t>(entries[i].total_bytes));
        if (r < 0) {
            sd_bus_message_unref(reply);
            return r;
        }
    }

    r = sd_bus_message_close_container(reply);
    if (r < 0) {
        sd_bus_message_unref(reply);
        return r;
    }

    r = sd_bus_send(sd_bus_message_get_bus(m), reply, nullptr);
    sd_bus_message_unref(reply);
    return r < 0 ? r : 1;
}

int method_select_entry(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    int32_t index = -1;
    int r = sd_bus_message_read(m, "i", &index);
    if (r < 0) return r;

    bool ok = false;
    if (index >= 0) {
        if (const auto* selected = daemon->history.select(static_cast<size_t>(index))) {
            ok = daemon->publish_entry(*selected);
            if (ok) {
                daemon->emit_history_changed();
            }
        }
    }
    return sd_bus_reply_method_return(m, "b", ok ? 1 : 0);
}

int method_clear_history(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    daemon->clear_all();
    return sd_bus_reply_method_return(m, "");
}

int method_get_count(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    return sd_bus_reply_method_return(m, "i", static_cast<int32_t>(daemon->history.count()));
}

int method_get_limit(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    return sd_bus_reply_method_return(m, "i", static_cast<int32_t>(daemon->history.limit()));
}

int on_settings_config_changed(sd_bus_message* m, void* userdata, sd_bus_error* /*err*/) {
    auto* daemon = static_cast<ClipDaemon*>(userdata);
    const char* key = nullptr;
    if (sd_bus_message_read(m, "s", &key) < 0 || !key) {
        return 0;
    }
    if (std::strcmp(key, "clipboard_history_size") == 0) {
        const size_t prev_count = daemon->history.count();
        const size_t next_limit = read_clipboard_limit_from_toml();
        daemon->history.set_limit(next_limit);
        tinexus::log::info("[clipd] Updated history limit to {}", next_limit);
        if (daemon->history.count() != prev_count) {
            daemon->emit_history_changed();
        }
    }
    return 0;
}

const sd_bus_vtable kClipboardVtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetHistory", "", "a(issu)", method_get_history, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SelectEntry", "i", "b", method_select_entry, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ClearHistory", "", "", method_clear_history, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetCount", "", "i", method_get_count, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetLimit", "", "i", method_get_limit, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("HistoryChanged", "i", 0),
    SD_BUS_VTABLE_END
};

bool ClipDaemon::init_wayland() {
    display = wl_display_connect(nullptr);
    if (!display) {
        tinexus::log::error("[clipd] Failed to connect to Wayland display");
        return false;
    }

    registry = wl_display_get_registry(display);
    if (!registry) {
        tinexus::log::error("[clipd] Failed to obtain wl_registry");
        return false;
    }
    wl_registry_add_listener(registry, &kRegistryListener, this);
    wl_display_roundtrip(display);

    if (!seat || !manager) {
        tinexus::log::error("[clipd] Missing required Wayland globals (seat={}, wlr_data_control={})",
                            seat != nullptr, manager != nullptr);
        return false;
    }

    device = zwlr_data_control_manager_v1_get_data_device(manager, seat);
    if (!device) {
        tinexus::log::error("[clipd] Failed to create zwlr_data_control_device_v1");
        return false;
    }
    zwlr_data_control_device_v1_add_listener(device, &kDeviceListener, this);
    wl_display_roundtrip(display);
    process_pending_events();
    return true;
}

bool ClipDaemon::init_dbus() {
    int r = sd_bus_open_user(&bus);
    if (r < 0) {
        tinexus::log::error("[clipd] Failed to open user D-Bus: {}", std::strerror(-r));
        return false;
    }

    r = sd_bus_add_object_vtable(bus,
                                 &bus_slot,
                                 TINEXUS_DBUS_PATH_CLIPBOARD,
                                 TINEXUS_DBUS_INTERFACE_CLIPBOARD,
                                 kClipboardVtable,
                                 this);
    if (r < 0) {
        tinexus::log::error("[clipd] Failed to register Clipboard D-Bus vtable: {}", std::strerror(-r));
        return false;
    }

    r = sd_bus_request_name(bus, TINEXUS_DBUS_SERVICE_CLIPBOARD, 0);
    if (r < 0) {
        tinexus::log::error("[clipd] Failed to acquire {}: {}",
                            TINEXUS_DBUS_SERVICE_CLIPBOARD, std::strerror(-r));
        return false;
    }

    sd_bus_match_signal(bus,
                        &settings_slot,
                        nullptr,
                        TINEXUS_DBUS_PATH_SETTINGS,
                        TINEXUS_DBUS_INTERFACE_SETTINGS,
                        "ConfigChanged",
                        on_settings_config_changed,
                        this);
    return true;
}

void ClipDaemon::shutdown() {
    for (auto& [offer, _] : pending_offers) {
        if (offer) zwlr_data_control_offer_v1_destroy(offer);
    }
    pending_offers.clear();

    if (pending_read_offer && pending_read_offer->offer) {
        zwlr_data_control_offer_v1_destroy(pending_read_offer->offer);
        pending_read_offer.reset();
    }
    if (active_source) {
        zwlr_data_control_source_v1_destroy(active_source);
        active_source = nullptr;
    }
    if (device) {
        zwlr_data_control_device_v1_destroy(device);
        device = nullptr;
    }
    if (manager) {
        zwlr_data_control_manager_v1_destroy(manager);
        manager = nullptr;
    }
    if (seat) {
        wl_seat_destroy(seat);
        seat = nullptr;
    }
    if (registry) {
        wl_registry_destroy(registry);
        registry = nullptr;
    }
    if (display) {
        wl_display_disconnect(display);
        display = nullptr;
    }
    if (settings_slot) {
        sd_bus_slot_unref(settings_slot);
        settings_slot = nullptr;
    }
    if (bus_slot) {
        sd_bus_slot_unref(bus_slot);
        bus_slot = nullptr;
    }
    if (bus) {
        sd_bus_flush_close_unref(bus);
        bus = nullptr;
    }
}

} // namespace

int main() {
    std::signal(SIGTERM, handle_signal);
    std::signal(SIGINT, handle_signal);
    std::signal(SIGPIPE, SIG_IGN);

    tinexus::log::set_component_name("clipd");
    tinexus::log::info("[clipd] Starting Wayland Clipboard Persistence & History Daemon...");

    ClipDaemon daemon;
    daemon.history.set_limit(read_clipboard_limit_from_toml());

    if (!daemon.init_wayland()) {
        return 1;
    }
    if (!daemon.init_dbus()) {
        return 1;
    }

    tinexus::log::info("[clipd] Ready on {} (history limit={})",
                       TINEXUS_DBUS_SERVICE_CLIPBOARD, daemon.history.limit());

    const int wl_fd = wl_display_get_fd(daemon.display);
    while (g_running) {
        while (sd_bus_process(daemon.bus, nullptr) > 0) {}

        while (wl_display_prepare_read(daemon.display) != 0) {
            wl_display_dispatch_pending(daemon.display);
        }
        wl_display_flush(daemon.display);
        sd_bus_flush(daemon.bus);

        const int bus_fd = sd_bus_get_fd(daemon.bus);
        const int bus_events = sd_bus_get_events(daemon.bus);

        struct pollfd fds[2]{};
        int nfds = 0;
        fds[nfds++] = {.fd = wl_fd, .events = POLLIN, .revents = 0};
        if (bus_fd >= 0) {
            fds[nfds++] = {
                .fd = bus_fd,
                .events = static_cast<short>(bus_events | POLLIN),
                .revents = 0,
            };
        }

        int ret = ::poll(fds, static_cast<nfds_t>(nfds), -1);
        if (ret < 0) {
            wl_display_cancel_read(daemon.display);
            if (errno == EINTR) continue;
            tinexus::log::error("[clipd] poll() failed: {}", std::strerror(errno));
            break;
        }

        if (fds[0].revents & (POLLERR | POLLHUP)) {
            wl_display_cancel_read(daemon.display);
            tinexus::log::warn("[clipd] Wayland display disconnected; shutting down.");
            break;
        }

        if (fds[0].revents & POLLIN) {
            if (wl_display_read_events(daemon.display) < 0) {
                tinexus::log::error("[clipd] wl_display_read_events failed: {}", std::strerror(errno));
                break;
            }
            wl_display_dispatch_pending(daemon.display);
        } else {
            wl_display_cancel_read(daemon.display);
        }

        daemon.process_pending_events();

        if (nfds > 1 && (fds[1].revents & (POLLIN | POLLOUT | POLLERR | POLLHUP))) {
            while (sd_bus_process(daemon.bus, nullptr) > 0) {}
        }
    }

    tinexus::log::info("[clipd] Shutdown complete.");
    return 0;
}
