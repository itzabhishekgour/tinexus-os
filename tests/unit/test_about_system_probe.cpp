// SPDX-License-Identifier: GPL-2.0-or-later
#include "SystemProbe.hpp"

#include <iostream>
#include <string>

using namespace tinexus::about::probe;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

void test_release_parsing() {
    const std::string rel = "VERSION=\"0.1.0+20261231.935.g420f6db\"\nCODENAME=\"Aura\"\nCHANNEL=\"stable\"\n";
    const std::string src = "Types: deb\nURIs: https://apt.tinexus.in/\nSuites: testing\n";
    const auto info = parse_release_text(rel, src, "0.0.1");
    check(info.version == "0.1.0+20261231.935.g420f6db", "release version parsed");
    check(info.codename == "Aura", "release codename parsed");
    check(info.channel == "Testing", "live APT suite overrides release channel");
    check(info.formatted_summary() == "0.1.0+20261231.935.g420f6db (Aura) • Testing", "formatted release summary");

    const auto empty = parse_release_text("", "", "");
    check(empty.formatted_summary() == "Unknown", "missing release yields Unknown");

    const std::string lsb_full =
        "DISTRIB_ID=BaseLinux\n"
        "DISTRIB_RELEASE=26.04\n"
        "DISTRIB_DESCRIPTION=\"BaseLinux 26.04.1 LTS\"\n";
    check(parse_lsb_release_description(lsb_full) == "BaseLinux 26.04.1 LTS", "lsb description parsed");

    const std::string lsb_partial =
        "# comment\n"
        "DISTRIB_ID=BaseLinux\n"
        "DISTRIB_RELEASE=26.04\n";
    check(parse_lsb_release_description(lsb_partial) == "BaseLinux 26.04", "lsb id+release fallback");
    check(parse_lsb_release_description("# only comment\n").empty(), "empty lsb returns empty");
}

void test_hardware_model_cleaning() {
    check(clean_hardware_model("To Be Filled By O.E.M.", "System Product Name") == "Unknown", "OEM placeholders yield Unknown");
    check(clean_hardware_model("ExampleCorp", "Workstation X1_X1") == "ExampleCorp Workstation X1", "duplicate _SKU trimmed");
    check(clean_hardware_model("Acme Inc", "Acme Laptop 14") == "Acme Laptop 14", "redundant vendor prefix not duplicated");
    check(clean_hardware_model("", "") == "Unknown", "empty vendor/product yields Unknown");
}

void test_displays_toml_scale() {
    const std::string toml =
        "[[profile]]\n"
        "key = \"dual\"\n"
        "[[profile.output]]\n"
        "connector = \"eDP-1\"\n"
        "enabled = true\n"
        "scale = 1.25\n"
        "[[profile.output]]\n"
        "connector = \"HDMI-A-1\"\n"
        "enabled = false\n"
        "scale = 1\n"
        "[[profile]]\n"
        "key = \"single\"\n"
        "[[profile.output]]\n"
        "connector = \"eDP-1\"\n"
        "enabled = true\n"
        "scale = 1.5\n";
    check(parse_displays_toml_scale(toml, "eDP-1") == "150%", "reads latest enabled scale for eDP-1");
    check(parse_displays_toml_scale(toml, "HDMI-A-1") == "100%", "reads scale for HDMI-A-1");
    check(parse_displays_toml_scale(toml, "DP-9") == "Unknown", "missing connector yields Unknown");
    check(parse_displays_toml_scale("", "eDP-1") == "Unknown", "empty displays.toml yields Unknown");
}

void test_cpu_details() {
    const std::string cpuinfo =
        "processor\t: 0\n"
        "model name\t: Example(R) Core(TM) X5-1234 CPU @ 2.50GHz\n"
        "cpu family\t: 6\n"
        "model\t\t: 165\n"
        "stepping\t: 2\n"
        "microcode\t: 0xfc\n"
        "physical id\t: 0\n"
        "core id\t\t: 0\n"
        "cache size\t: 8192 KB\n"
        "processor\t: 1\n"
        "physical id\t: 0\n"
        "core id\t\t: 0\n"
        "processor\t: 2\n"
        "physical id\t: 0\n"
        "core id\t\t: 1\n"
        "processor\t: 3\n"
        "physical id\t: 0\n"
        "core id\t\t: 1\n";
    const auto d = parse_cpuinfo_details(cpuinfo, "2500000", "4500000", "1024K", "8192K");
    check(d.model == "Example(R) Core(TM) X5-1234 CPU @ 2.50GHz", "raw cpu model");
    check(d.display_name == "Example\xC2\xAE Core\xE2\x84\xA2 X5-1234", "clean cpu display name");
    check(d.physical_cores == 2 && d.threads == 4, "2 physical cores, 4 threads");
    check(d.topology == "2 Cores · 4 Threads", "topology string");
    check(d.frequency == "2.50 GHz Base · 4.50 GHz Max", "frequency string");
    check(d.cache == "1 MiB L2 · 8 MiB L3", "cache string uses MiB");
    check(d.stepping == "Family 6 · Model 165 · Stepping 2", "stepping string");
    check(d.microcode == "0xfc", "microcode parsed");

    const auto empty = parse_cpuinfo_details("");
    check(empty.model == "Unknown", "empty cpuinfo model Unknown");
    check(empty.frequency == "Unknown", "empty frequency Unknown");
    check(empty.cache == "Unknown", "empty cache Unknown");
    check(empty.stepping == "Unknown", "empty stepping Unknown");
    check(empty.microcode == "Unknown", "empty microcode Unknown");
}

void test_storage_stats() {
    const unsigned long long gib = 1024ULL * 1024ULL * 1024ULL;
    const auto s = compute_storage_stats_from_values(40ULL * gib, 10ULL * gib, 8ULL * gib, "/dev/test0", "ext4");
    check(s.valid && !s.is_live_overlay, "ext4 storage valid");
    check(s.total_text == "40.0 GiB", "total GiB exact");
    check(s.used_text == "30.0 GiB", "used GiB exact");
    check(s.free_text == "8.0 GiB", "available GiB exact");
    check(s.used_percent == 75, "percent exact (75%)");

    const auto live = compute_storage_stats_from_values(8ULL * gib, 8ULL * gib - 256ULL * 1024ULL * 1024ULL, 7ULL * gib, "overlay", "overlay");
    check(live.valid && live.is_live_overlay, "overlay flagged live");
    check(live.used_text == "256 MiB", "small live overlay shown in MiB");

    const auto bad = compute_storage_stats_from_values(0, 0, 0, "", "");
    check(!bad.valid && bad.total_text == "Unknown" && bad.used_ratio == 0.0, "unreadable storage yields Unknown and 0 ratio");
}

} // namespace

int main() {
    test_release_parsing();
    test_hardware_model_cleaning();
    test_displays_toml_scale();
    test_cpu_details();
    test_storage_stats();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) FAILED.\n";
        return 1;
    }
    std::cout << "All About SystemProbe unit tests PASSED.\n";
    return 0;
}
