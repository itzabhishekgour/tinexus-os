// SPDX-License-Identifier: Apache-2.0
#ifndef TINEXUS_COMMON_DBUS_POWER_HPP
#define TINEXUS_COMMON_DBUS_POWER_HPP

namespace tinexus::common::dbus_power {

bool poweroff();
bool reboot();
bool suspend();
bool logout();
bool is_lock_on_sleep_enabled();

} // namespace tinexus::common::dbus_power

#endif // TINEXUS_COMMON_DBUS_POWER_HPP
