// SPDX-License-Identifier: GPL-2.0-or-later
#include "session/shutdown_inhibitor.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p);
    f << content << "\n";
}

bool check(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

fs::path make_temp_root(const std::string& tag) {
    fs::path root = fs::temp_directory_path() / ("tinexus_test_shutdown_inh_" + tag);
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    return root;
}

} // namespace

int main() {
    bool ok = true;

    // 1. Missing directory -> false
    {
        fs::path missing = fs::temp_directory_path() / "tinexus_nonexistent_power_supply_xyz";
        ok &= check("Missing power_supply dir returns false",
                    !tinexus::session::is_critical_battery(missing));
    }

    // 2. AC-only -> false
    {
        fs::path root = make_temp_root("ac_only");
        write_file(root / "AC0" / "type", "Mains");
        write_file(root / "AC0" / "online", "1");
        ok &= check("AC-only returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 3. Discharging at 3% -> true (never block!)
    {
        fs::path root = make_temp_root("crit_3");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "3");
        ok &= check("Discharging 3% returns true",
                    tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 4. Discharging at boundary 5% -> true
    {
        fs::path root = make_temp_root("crit_5");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "5");
        ok &= check("Discharging 5% returns true",
                    tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 5. Discharging at 10% -> false
    {
        fs::path root = make_temp_root("norm_10");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "10");
        ok &= check("Discharging 10% returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 6. Charging at 2% -> false (plugged in, safe to ask apps)
    {
        fs::path root = make_temp_root("charging_2");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Charging");
        write_file(root / "BAT0" / "capacity", "2");
        ok &= check("Charging 2% returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    // 7. Corrupt capacity string -> false (fail-safe)
    {
        fs::path root = make_temp_root("corrupt");
        write_file(root / "BAT0" / "type", "Battery");
        write_file(root / "BAT0" / "status", "Discharging");
        write_file(root / "BAT0" / "capacity", "abc");
        ok &= check("Corrupt capacity returns false",
                    !tinexus::session::is_critical_battery(root));
        fs::remove_all(root);
    }

    return ok ? 0 : 1;
}
