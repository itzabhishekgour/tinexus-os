// SPDX-License-Identifier: GPL-2.0-or-later
#include "serviced/power_profile_service.hpp"
#include "serviced/dbus_auth.hpp"
#include "common/DBusNames.hpp"
#include "common/logger.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;

namespace tinexus::serviced {

namespace {

std::string g_last_applied_mode = "balanced";

std::string normalize_power_profile(const std::string& raw_mode) {
    std::string mode = raw_mode;
    std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (mode == "power-saver" || mode == "low-power" || mode == "powersave" || mode == "quiet") {
        return "power-saver";
    }
    if (mode == "performance") {
        return "performance";
    }
    return "balanced";
}

bool ppd_set_profile(const std::string& normalized_mode) {
    static constexpr const char* kCandidates[2][3] = {
        {"net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
        {"org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
    };
    sd_bus* bus = nullptr;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        if (bus) sd_bus_unref(bus);
        return false;
    }
    bool ok = false;
    for (const auto& c : kCandidates) {
        sd_bus_error err = SD_BUS_ERROR_NULL;
        int r = sd_bus_set_property(bus, c[0], c[1], c[2], "ActiveProfile", &err, "s", normalized_mode.c_str());
        sd_bus_error_free(&err);
        if (r >= 0) {
            ok = true;
            break;
        }
    }
    sd_bus_unref(bus);
    return ok;
}

bool ppd_get_profile(std::string& out_mode) {
    static constexpr const char* kCandidates[2][3] = {
        {"net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
        {"org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
    };
    sd_bus* bus = nullptr;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        if (bus) sd_bus_unref(bus);
        return false;
    }
    bool ok = false;
    for (const auto& c : kCandidates) {
        sd_bus_error err = SD_BUS_ERROR_NULL;
        char* val = nullptr;
        int r = sd_bus_get_property_string(bus, c[0], c[1], c[2], "ActiveProfile", &err, &val);
        sd_bus_error_free(&err);
        if (r >= 0 && val) {
            out_mode = val;
            std::free(val);
            ok = true;
            break;
        }
        if (val) std::free(val);
    }
    sd_bus_unref(bus);
    return ok;
}

bool apply_kernel_power_profile(const std::string& raw_mode, std::string& out_backend) {
    std::string mode = raw_mode;
    std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    int idx = 1;
    const char* acpi_mode = "balanced";
    const char* epp_mode = "balance_performance";
    const char* gov_cands[4] = {"schedutil", "ondemand", "powersave", nullptr};

    if (mode == "power-saver" || mode == "low-power" || mode == "powersave" || mode == "quiet") {
        idx = 0;
        acpi_mode = "low-power";
        epp_mode = "power";
        gov_cands[0] = "powersave";
        gov_cands[1] = "conservative";
        gov_cands[2] = nullptr;
    } else if (mode == "performance") {
        idx = 2;
        acpi_mode = "performance";
        epp_mode = "performance";
        gov_cands[0] = "performance";
        gov_cands[1] = "schedutil";
        gov_cands[2] = nullptr;
    }

    (void)idx;
    bool applied = false;

    std::error_code ec;
    if (fs::exists("/sys/firmware/acpi/platform_profile", ec)) {
        std::string avail;
        {
            std::ifstream af("/sys/firmware/acpi/platform_profile_choices");
            if (af.is_open()) std::getline(af, avail);
        }
        std::string target = acpi_mode;
        if (idx == 0 && avail.find("low-power") == std::string::npos && avail.find("quiet") != std::string::npos) {
            target = "quiet";
        }
        std::ofstream pp("/sys/firmware/acpi/platform_profile");
        if (pp.is_open()) {
            pp << target << "\n";
            pp.flush();
            if (!pp.fail()) {
                applied = true;
                out_backend = "platform_profile";
            }
        }
    }

    if (fs::exists("/sys/devices/system/cpu", ec)) {
        bool cpu_ok = false;
        for (const auto& entry : fs::directory_iterator("/sys/devices/system/cpu", ec)) {
            const std::string name = entry.path().filename().string();
            if (name.rfind("cpu", 0) != 0 || name.size() < 4 || !std::isdigit(static_cast<unsigned char>(name[3]))) {
                continue;
            }
            const fs::path cpufreq = entry.path() / "cpufreq";
            if (!fs::exists(cpufreq, ec)) continue;

            std::string avail;
            {
                std::ifstream af(cpufreq / "scaling_available_governors");
                if (af.is_open()) std::getline(af, avail);
            }
            for (int i = 0; gov_cands[i] != nullptr; ++i) {
                const std::string cand = gov_cands[i];
                if (!avail.empty() && avail.find(cand) == std::string::npos) continue;
                std::ofstream gf(cpufreq / "scaling_governor");
                if (gf.is_open()) {
                    gf << cand << "\n";
                    gf.flush();
                    if (!gf.fail()) cpu_ok = true;
                    break;
                }
            }
            std::ofstream epf(cpufreq / "energy_performance_preference");
            if (epf.is_open()) {
                epf << epp_mode << "\n";
                epf.flush();
                if (!epf.fail()) cpu_ok = true;
            }
        }
        if (cpu_ok) {
            applied = true;
            if (out_backend.empty()) out_backend = "cpufreq";
            else out_backend += "+cpufreq";
        }
    }

    // Limit CPU turbo boost on Intel/AMD when Power Saver is requested
    {
        std::ofstream nt("/sys/devices/system/cpu/intel_pstate/no_turbo");
        if (nt.is_open()) {
            nt << (idx == 0 ? "1\n" : "0\n");
            nt.flush();
            if (!nt.fail()) applied = true;
        }
        std::ofstream boost("/sys/devices/system/cpu/cpufreq/boost");
        if (boost.is_open()) {
            boost << (idx == 0 ? "0\n" : "1\n");
            boost.flush();
            if (!boost.fail()) applied = true;
        }
    }

    if (applied) {
        g_last_applied_mode = (idx == 0) ? "power-saver" : (idx == 2 ? "performance" : "balanced");
    }
    return applied;
}

const sd_bus_vtable supervisor_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("SetPowerProfile", "s", "bs", PowerProfileService::method_set_power_profile, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetPowerProfile", "", "s", PowerProfileService::method_get_power_profile, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

} // namespace

PowerProfileService::~PowerProfileService() {
    stop();
}

bool PowerProfileService::start() {
    bool any = false;
    auto setup_bus = [&](sd_bus*& bus, sd_bus_slot*& slot, bool is_system) {
        int r = is_system ? sd_bus_open_system(&bus) : sd_bus_open_user(&bus);
        if (r < 0 || !bus) {
            bus = nullptr;
            return;
        }
        r = sd_bus_add_object_vtable(
            bus,
            &slot,
            tinexus::common::dbus::path::Supervisor,
            tinexus::common::dbus::interface::Supervisor,
            supervisor_vtable,
            const_cast<BusAuthContext*>(is_system ? &kSystemBusAuthCtx : &kSessionBusAuthCtx));
        if (r < 0) {
            log::warn("PowerProfileService: vtable failed on {} bus: {}", is_system ? "system" : "session", strerror(-r));
            return;
        }
        r = sd_bus_request_name(bus, tinexus::common::dbus::service::Supervisor, 0);
        if (r < 0) {
            log::warn("PowerProfileService: request_name '{}' failed on {} bus: {}",
                      tinexus::common::dbus::service::Supervisor,
                      is_system ? "system" : "session",
                      strerror(-r));
            return;
        }
        log::info("PowerProfileService: Registered {} on {} bus",
                  tinexus::common::dbus::service::Supervisor,
                  is_system ? "system" : "session");
        any = true;
    };

    if (::geteuid() == 0) {
        setup_bus(m_sys_bus, m_sys_slot, true);
    } else {
        log::info("PowerProfileService: Skipping system bus claim for {} (non-root uid={}; using session bus + power-profiles-daemon)",
                  tinexus::common::dbus::service::Supervisor, ::geteuid());
    }
    setup_bus(m_sess_bus, m_sess_slot, false);
    return any;
}

void PowerProfileService::stop() {
    if (m_sys_slot) { sd_bus_slot_unref(m_sys_slot); m_sys_slot = nullptr; }
    if (m_sys_bus)  { sd_bus_unref(m_sys_bus); m_sys_bus = nullptr; }
    if (m_sess_slot) { sd_bus_slot_unref(m_sess_slot); m_sess_slot = nullptr; }
    if (m_sess_bus)  { sd_bus_unref(m_sess_bus); m_sess_bus = nullptr; }
}

int PowerProfileService::get_system_fd() const {
    return m_sys_bus ? sd_bus_get_fd(m_sys_bus) : -1;
}

int PowerProfileService::get_session_fd() const {
    return m_sess_bus ? sd_bus_get_fd(m_sess_bus) : -1;
}

void PowerProfileService::process_pending() {
    auto pump = [](sd_bus* bus) {
        if (!bus) return;
        for (;;) {
            int r = sd_bus_process(bus, nullptr);
            if (r <= 0) break;
        }
    };
    pump(m_sys_bus);
    pump(m_sess_bus);
}

int PowerProfileService::method_set_power_profile(sd_bus_message* m, void* userdata, sd_bus_error*) {
    if (!authorize_dbus_caller(m,
                               is_system_bus_userdata(userdata),
                               "org.freedesktop.UPower.PowerProfiles.switch-profile",
                               false)) {
        return 1;
    }
    const char* mode = nullptr;
    int r = sd_bus_message_read(m, "s", &mode);
    if (r < 0 || !mode) {
        return sd_bus_reply_method_errorf(m, SD_BUS_ERROR_INVALID_ARGS, "Invalid power profile mode");
    }
    const std::string normalized = normalize_power_profile(mode);
    std::string backend;
    bool ok = false;
    if (ppd_set_profile(normalized)) {
        ok = true;
        backend = "power-profiles-daemon";
        g_last_applied_mode = normalized;
    } else {
        ok = apply_kernel_power_profile(normalized, backend);
    }
    log::info("PowerProfileService: SetPowerProfile('{}') -> ok={} backend='{}'", normalized, ok, backend);
    return sd_bus_reply_method_return(m, "bs", ok ? 1 : 0, backend.c_str());
}

int PowerProfileService::method_get_power_profile(sd_bus_message* m, void* userdata, sd_bus_error*) {
    if (!authorize_dbus_caller(m,
                               is_system_bus_userdata(userdata),
                               "org.freedesktop.UPower.PowerProfiles.read-profile",
                               false,
                               /*allow_same_uid_without_polkit=*/true)) {
        return 1;
    }
    std::string active;
    if (ppd_get_profile(active) && !active.empty()) {
        g_last_applied_mode = active;
        return sd_bus_reply_method_return(m, "s", active.c_str());
    }
    return sd_bus_reply_method_return(m, "s", g_last_applied_mode.c_str());
}

} // namespace tinexus::serviced
