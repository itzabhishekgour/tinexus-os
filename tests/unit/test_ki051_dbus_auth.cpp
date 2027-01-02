// SPDX-License-Identifier: GPL-2.0-or-later
#include "serviced/logind_mimic.hpp"
#include "serviced/power_profile_service.hpp"
#include "serviced/dbus_auth.hpp"

#include <systemd/sd-bus.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <unistd.h>

static void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

static const sd_bus_vtable test_logind_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("TerminateSession", "s", "", tinexus::serviced::LogindMimic::method_terminate_session, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

static const sd_bus_vtable test_supervisor_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("SetPowerProfile", "s", "bs", tinexus::serviced::PowerProfileService::method_set_power_profile, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetPowerProfile", "", "s", tinexus::serviced::PowerProfileService::method_get_power_profile, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

int main() {
    using tinexus::serviced::CallerAuthDecision;
    using tinexus::serviced::evaluate_caller_auth;

    // 1. Pure policy matrix (fail-closed)
    require(evaluate_caller_auth(false, 0, 0, true, true) == CallerAuthDecision::Deny,
            "missing creds must deny");
    require(evaluate_caller_auth(true, 0, 1000, true, false) == CallerAuthDecision::Allow,
            "root must be allowed on system bus");
    require(evaluate_caller_auth(true, 1000, 1000, true, false, false) == CallerAuthDecision::Deny,
            "non-root mutating system-bus call without polkit must deny");
    require(evaluate_caller_auth(true, 1000, 1000, true, true, false) == CallerAuthDecision::Allow,
            "non-root mutating system-bus call with polkit must allow");
    require(evaluate_caller_auth(true, 1000, 1000, true, false, true) == CallerAuthDecision::Allow,
            "same-UID read-only system-bus call must allow");
    require(evaluate_caller_auth(true, 1001, 1000, true, false, true) == CallerAuthDecision::Deny,
            "different-UID read-only system-bus call without polkit must deny");
    require(evaluate_caller_auth(true, 1000, 1000, false, false) == CallerAuthDecision::Allow,
            "same-UID session-bus call must allow");
    require(evaluate_caller_auth(true, 1001, 1000, false, false) == CallerAuthDecision::Deny,
            "different-UID session-bus call must deny");

    if (::geteuid() == 0) {
        std::cout << "SKIP: run as non-root to verify Polkit fail-closed denial\n";
        return 77;
    }

    // Must run under an isolated session bus (e.g. via dbus-run-session).
    const char* addr = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    require(addr && addr[0] != '\0', "DBUS_SESSION_BUS_ADDRESS required (run via dbus-run-session)");

    sd_bus* server = nullptr;
    sd_bus_slot* slot = nullptr;
    require(sd_bus_open_user(&server) >= 0 && server, "failed to open server bus");
    sd_bus_slot* sup_slot = nullptr;
    sd_bus_slot* sess_slot = nullptr;
    require(sd_bus_add_object_vtable(server, &slot, "/org/freedesktop/login1",
                                     "org.freedesktop.login1.Manager", test_logind_vtable, nullptr) >= 0,
            "failed to register login1 vtable");
    require(sd_bus_add_object_vtable(server, &sup_slot, "/io/tinexus/shell/Supervisor",
                                     "io.tinexus.shell.Supervisor", test_supervisor_vtable,
                                     const_cast<tinexus::serviced::BusAuthContext*>(&tinexus::serviced::kSystemBusAuthCtx)) >= 0,
            "failed to register system supervisor vtable");
    require(sd_bus_add_object_vtable(server, &sess_slot, "/io/tinexus/shell/SupervisorSession",
                                     "io.tinexus.shell.Supervisor", test_supervisor_vtable,
                                     const_cast<tinexus::serviced::BusAuthContext*>(&tinexus::serviced::kSessionBusAuthCtx)) >= 0,
            "failed to register session supervisor vtable");
    const char* server_name = nullptr;
    require(sd_bus_get_unique_name(server, &server_name) >= 0 && server_name, "failed to get server name");
    const std::string target_name(server_name);

    std::atomic<bool> stop{false};
    std::thread pump([&]() {
        while (!stop.load()) {
            int r = sd_bus_process(server, nullptr);
            if (r < 0) break;
            if (r == 0) sd_bus_wait(server, 50000);
        }
    });

    sd_bus* client = nullptr;
    require(sd_bus_open_user(&client) >= 0 && client, "failed to open client bus");

    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message* reply = nullptr;
    int r = sd_bus_call_method(client,
                               target_name.c_str(),
                               "/org/freedesktop/login1",
                               "org.freedesktop.login1.Manager",
                               "TerminateSession",
                               &err,
                               &reply,
                               "s",
                               "999");

    // 2. Non-root caller with no Polkit authority MUST be denied (fail-closed).
    const bool login_denied = (r < 0 && sd_bus_error_has_name(&err, SD_BUS_ERROR_ACCESS_DENIED));
    if (reply) { sd_bus_message_unref(reply); reply = nullptr; }
    sd_bus_error_free(&err);

    // 3. System-bus SetPowerProfile without Polkit MUST be denied (fail-closed).
    r = sd_bus_call_method(client,
                           target_name.c_str(),
                           "/io/tinexus/shell/Supervisor",
                           "io.tinexus.shell.Supervisor",
                           "SetPowerProfile",
                           &err,
                           &reply,
                           "s",
                           "power-saver");
    const bool sys_set_denied = (r < 0 && sd_bus_error_has_name(&err, SD_BUS_ERROR_ACCESS_DENIED));
    if (reply) { sd_bus_message_unref(reply); reply = nullptr; }
    sd_bus_error_free(&err);

    // 4. Session-bus read-only GetPowerProfile by same UID MUST succeed.
    r = sd_bus_call_method(client,
                           target_name.c_str(),
                           "/io/tinexus/shell/SupervisorSession",
                           "io.tinexus.shell.Supervisor",
                           "GetPowerProfile",
                           &err,
                           &reply,
                           "");
    const bool sess_get_ok = (r >= 0);
    if (reply) { sd_bus_message_unref(reply); reply = nullptr; }
    sd_bus_error_free(&err);

    stop.store(true);
    pump.join();

    sd_bus_unref(client);
    sd_bus_slot_unref(sess_slot);
    sd_bus_slot_unref(sup_slot);
    sd_bus_slot_unref(slot);
    sd_bus_unref(server);

    require(login_denied, "expected AccessDenied for unauthorized non-root TerminateSession");
    require(sys_set_denied, "expected AccessDenied for unauthorized non-root SetPowerProfile (system bus)");
    require(sess_get_ok, "expected same-UID session-bus GetPowerProfile to succeed");
    std::cout << "PASS: test_ki051_dbus_auth\n";
    return 0;
}
