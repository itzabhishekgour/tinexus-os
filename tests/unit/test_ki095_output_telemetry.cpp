// SPDX-License-Identifier: Apache-2.0
#include "common/OutputTelemetry.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

bool check(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

} // namespace

int main() {
    bool ok = true;

    // 1. Single non-mirrored output -> empty set
    {
        const std::string single =
            "output|eDP-1|1920x1080|120015|1|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Maker|Model|Serial\n"
            "projection|0\n";
        ok &= check("Single output has no mirrored connectors",
                    tinexus::common::parse_mirrored_outputs_text(single).empty());
    }

    // 2. Two outputs in Extend mode -> empty set
    {
        const std::string extend =
            "output|eDP-1|1920x1080|120015|1|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Maker|Model|1\n"
            "output|HDMI-A-1|1920x1080|60000|1|0|0|1920x1080@60000|1920x1080@60000|1|1920|0|0|0||Ext|Disp|2\n"
            "projection|0\n";
        ok &= check("Extend mode has no mirrored connectors",
                    tinexus::common::parse_mirrored_outputs_text(extend).empty());
    }

    // 3. Mirror mode -> HDMI-A-1 identified as mirrored, eDP-1 not mirrored
    {
        const std::string mirror =
            "output|eDP-1|1920x1080|120015|1|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Maker|Model|1\n"
            "output|HDMI-A-1|1920x1080|60000|1|0|0|1920x1080@60000|1920x1080@60000|1|0|0|0|0|eDP-1|Ext|Disp|2\n"
            "projection|1\n";
        const auto s = tinexus::common::parse_mirrored_outputs_text(mirror);
        ok &= check("Mirror mode detects HDMI-A-1 only",
                    s.size() == 1 && s.contains("HDMI-A-1") && !s.contains("eDP-1"));
    }

    // 4. Truncated / malformed lines ignored safely
    {
        const std::string bad =
            "output|eDP-1|short|line\n"
            "unrelated|a|b|c|d|e|f|g|h|i|j|k|l|m|n|o\n"
            "output||1920x1080|60000|1|0|0|m|p|1|0|0|0|0|eDP-1|mk|md|sr\n";
        ok &= check("Malformed lines yield empty set",
                    tinexus::common::parse_mirrored_outputs_text(bad).empty());
    }

    // 5. Missing file fails open (empty set)
    {
        const fs::path missing = fs::temp_directory_path() / "tinexus_nonexistent_outputs_ki095";
        std::error_code ec;
        fs::remove(missing, ec);
        ok &= check("Missing outputs file returns empty set",
                    tinexus::common::read_mirrored_outputs(missing).empty());
    }

    // 6. Temp file roundtrip: Mirror -> Extend transition
    {
        const fs::path tmp = fs::temp_directory_path() / "tinexus_test_ki095_outputs";
        {
            std::ofstream f(tmp);
            f << "output|HEADLESS-1|1280x720|60000|1|0|0|m|p|1|0|0|0|1||A|B|1\n"
              << "output|HEADLESS-2|1280x720|60000|1|0|0|m|p|1|0|0|0|0|HEADLESS-1|C|D|2\n";
        }
        const auto m1 = tinexus::common::read_mirrored_outputs(tmp);
        ok &= check("Temp file Mirror detects HEADLESS-2",
                    m1.size() == 1 && m1.contains("HEADLESS-2"));
        {
            std::ofstream f(tmp);
            f << "output|HEADLESS-1|1280x720|60000|1|0|0|m|p|1|0|0|0|1||A|B|1\n"
              << "output|HEADLESS-2|1280x720|60000|1|0|0|m|p|1|1280|0|0|0||C|D|2\n";
        }
        const auto m2 = tinexus::common::read_mirrored_outputs(tmp);
        ok &= check("Temp file Extend clears mirrored set", m2.empty());
        std::error_code ec;
        fs::remove(tmp, ec);
    }

    return ok ? 0 : 1;
}
