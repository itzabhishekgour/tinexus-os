// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "common/logger.hpp"

#include <cstdint>
#include <systemd/sd-bus.h>
#include <unistd.h>

namespace tinexus::serviced {

enum class CallerAuthDecision {
    Allow,
    Deny
};

struct BusAuthContext {
    bool is_system{true};
};

inline constexpr BusAuthContext kSystemBusAuthCtx{true};
inline constexpr BusAuthContext kSessionBusAuthCtx{false};

inline bool is_system_bus_userdata(const void* userdata) noexcept {
    // Fail-closed: treat unknown/null userdata as system bus (requires Polkit for non-root).
    return !userdata || static_cast<const BusAuthContext*>(userdata)->is_system;
}

/**
 * @brief Pure authorization policy evaluator (fail-closed).
 *
 * - Missing sender credentials -> Deny.
 * - Root (euid 0) -> Allow.
 * - Session bus -> Allow strictly when caller_euid == daemon_euid.
 * - System bus -> Allow strictly when Polkit authorizes (or caller_euid == daemon_euid
 *   for read-only methods flagged with allow_same_uid_without_polkit).
 */
inline CallerAuthDecision evaluate_caller_auth(bool creds_ok,
                                               uint32_t caller_euid,
                                               uint32_t daemon_euid,
                                               bool is_system_bus,
                                               bool polkit_authorized,
                                               bool allow_same_uid_without_polkit = false) noexcept {
    if (!creds_ok) {
        return CallerAuthDecision::Deny;
    }
    if (caller_euid == 0) {
        return CallerAuthDecision::Allow;
    }
    if (!is_system_bus) {
        return (caller_euid == daemon_euid)
            ? CallerAuthDecision::Allow
            : CallerAuthDecision::Deny;
    }
    if (allow_same_uid_without_polkit && caller_euid == daemon_euid) {
        return CallerAuthDecision::Allow;
    }
    return polkit_authorized ? CallerAuthDecision::Allow : CallerAuthDecision::Deny;
}

/**
 * @brief Queries org.freedesktop.PolicyKit1.Authority.CheckAuthorization (fail-closed).
 */
inline bool check_polkit_authorized(sd_bus* bus,
                                    const char* sender_bus_name,
                                    const char* action_id,
                                    bool allow_interaction) {
    if (!bus || !sender_bus_name || sender_bus_name[0] == '\0' || !action_id || action_id[0] == '\0') {
        return false;
    }

    sd_bus_message* call = nullptr;
    int r = sd_bus_message_new_method_call(
        bus,
        &call,
        "org.freedesktop.PolicyKit1",
        "/org/freedesktop/PolicyKit1/Authority",
        "org.freedesktop.PolicyKit1.Authority",
        "CheckAuthorization");
    if (r < 0 || !call) {
        if (call) sd_bus_message_unref(call);
        return false;
    }

    // Subject: (sa{sv}) -> ("system-bus-name", {"name": <s, sender_bus_name>})
    r = sd_bus_message_open_container(call, SD_BUS_TYPE_STRUCT, "sa{sv}");
    if (r >= 0) r = sd_bus_message_append(call, "s", "system-bus-name");
    if (r >= 0) r = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sv}");
    if (r >= 0) r = sd_bus_message_open_container(call, SD_BUS_TYPE_DICT_ENTRY, "sv");
    if (r >= 0) r = sd_bus_message_append(call, "s", "name");
    if (r >= 0) r = sd_bus_message_append(call, "v", "s", sender_bus_name);
    if (r >= 0) r = sd_bus_message_close_container(call);
    if (r >= 0) r = sd_bus_message_close_container(call);
    if (r >= 0) r = sd_bus_message_close_container(call);

    // action_id (s), details (a{ss}), flags (u), cancellation_id (s)
    const uint32_t flags = allow_interaction ? 1u : 0u;
    if (r >= 0) r = sd_bus_message_append(call, "s", action_id);
    if (r >= 0) r = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{ss}");
    if (r >= 0) r = sd_bus_message_close_container(call);
    if (r >= 0) r = sd_bus_message_append(call, "us", flags, "");
    if (r < 0) {
        sd_bus_message_unref(call);
        return false;
    }

    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    r = sd_bus_call(bus, call, 5000000 /* 5s */, &err, &reply);
    sd_bus_message_unref(call);
    if (r < 0 || !reply) {
        log::warn("[dbus-auth] Polkit CheckAuthorization('{}') failed: {}",
                  action_id, err.message ? err.message : "no reply");
        sd_bus_error_free(&err);
        if (reply) sd_bus_message_unref(reply);
        return false;
    }

    int is_authorized = 0;
    int is_challenge = 0;
    r = sd_bus_message_enter_container(reply, SD_BUS_TYPE_STRUCT, "bba{ss}");
    if (r >= 0) {
        r = sd_bus_message_read(reply, "bb", &is_authorized, &is_challenge);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    return (r >= 0 && is_authorized != 0);
}

/**
 * @brief Verifies caller authorization on an incoming sd-bus method call.
 *
 * Returns true if allowed. On denial, logs a warning, sends AccessDenied reply,
 * and returns false so the caller immediately returns 1.
 */
inline bool authorize_dbus_caller(sd_bus_message* m,
                                  bool is_system_bus,
                                  const char* action_id,
                                  bool allow_interaction,
                                  bool allow_same_uid_without_polkit = false) {
    if (!m) {
        return false;
    }

    sd_bus_creds* creds = nullptr;
    uid_t caller_euid = 0;
    const bool creds_ok =
        (sd_bus_query_sender_creds(m, SD_BUS_CREDS_EUID, &creds) >= 0) &&
        creds &&
        (sd_bus_creds_get_euid(creds, &caller_euid) >= 0);
    if (creds) {
        sd_bus_creds_unref(creds);
    }

    const uint32_t daemon_euid = static_cast<uint32_t>(::geteuid());
    bool polkit_authorized = false;
    if (creds_ok && is_system_bus && caller_euid != 0 &&
        !(allow_same_uid_without_polkit && caller_euid == daemon_euid)) {
        polkit_authorized = check_polkit_authorized(
            sd_bus_message_get_bus(m),
            sd_bus_message_get_sender(m),
            action_id,
            allow_interaction);
    }

    const auto decision = evaluate_caller_auth(
        creds_ok,
        static_cast<uint32_t>(caller_euid),
        daemon_euid,
        is_system_bus,
        polkit_authorized,
        allow_same_uid_without_polkit);
    if (decision == CallerAuthDecision::Allow) {
        return true;
    }

    log::warn("[dbus-auth] Denied {} call (system_bus={}, creds_ok={}, caller_euid={}, action='{}')",
              sd_bus_message_get_member(m) ? sd_bus_message_get_member(m) : "(unknown)",
              is_system_bus,
              creds_ok,
              creds_ok ? static_cast<int64_t>(caller_euid) : -1,
              action_id ? action_id : "");
    sd_bus_reply_method_errorf(m, SD_BUS_ERROR_ACCESS_DENIED,
                               "Caller is not authorized for %s",
                               action_id ? action_id : "this action");
    return false;
}

} // namespace tinexus::serviced
