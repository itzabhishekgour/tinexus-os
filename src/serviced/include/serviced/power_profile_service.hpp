// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SERVICED_POWER_PROFILE_SERVICE_HPP
#define TINEXUS_SERVICED_POWER_PROFILE_SERVICE_HPP

#include <systemd/sd-bus.h>

namespace tinexus::serviced {

class PowerProfileService {
public:
    static PowerProfileService& instance() {
        static PowerProfileService inst;
        return inst;
    }

    PowerProfileService(const PowerProfileService&) = delete;
    PowerProfileService& operator=(const PowerProfileService&) = delete;

    bool start();
    void stop();

    int get_system_fd() const;
    int get_session_fd() const;
    void process_pending();

    static int method_set_power_profile(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
    static int method_get_power_profile(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);

private:
    PowerProfileService() = default;
    ~PowerProfileService();

    sd_bus* m_sys_bus{nullptr};
    sd_bus_slot* m_sys_slot{nullptr};
    sd_bus* m_sess_bus{nullptr};
    sd_bus_slot* m_sess_slot{nullptr};
};

} // namespace tinexus::serviced

#endif // TINEXUS_SERVICED_POWER_PROFILE_SERVICE_HPP
