// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/AppearanceUtils.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;

static void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

static std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    require(in.is_open(), "failed to open file for read");
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void write_all(const fs::path& p, const std::string& body) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    require(out.is_open(), "failed to open file for write");
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    require(out.good(), "failed to write file");
}

int main() {
    using tinexus::common::sync_system_portal_theme;

    const fs::path tmp = fs::temp_directory_path() / ("tx-qt5ct-sync-" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    // Isolate XDG_CONFIG_HOME / HOME and disconnect D-Bus/dconf so host desktop & gsettings are untouched.
    ::setenv("XDG_CONFIG_HOME", tmp.c_str(), 1);
    ::setenv("HOME", tmp.c_str(), 1);
    ::setenv("GSETTINGS_BACKEND", "memory", 1);
    ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/tinexus-test-bus", 1);

    const fs::path qt5_dir = tmp / "qt5ct";
    const fs::path colors_dir = qt5_dir / "colors";
    const fs::path dark_scheme = colors_dir / "TinexusDark.conf";
    const fs::path light_scheme = colors_dir / "TinexusLight.conf";
    const fs::path qt5_conf = qt5_dir / "qt5ct.conf";

    // Case 1: Fresh user -> creates both color schemes and qt5ct.conf with defaults
    sync_system_portal_theme(true);
    require(fs::exists(dark_scheme), "missing TinexusDark.conf should be created");
    require(fs::exists(light_scheme), "missing TinexusLight.conf should be created");
    require(fs::exists(qt5_conf), "missing qt5ct.conf should be created");
    const std::string fresh_conf = read_all(qt5_conf);
    require(fresh_conf.find("[Appearance]\n") != std::string::npos, "fresh qt5ct.conf missing [Appearance]");
    require(fresh_conf.find("color_scheme_path=" + dark_scheme.string() + "\n") != std::string::npos,
            "fresh qt5ct.conf missing dark color_scheme_path");
    require(fresh_conf.find("custom_palette=true\n") != std::string::npos, "fresh qt5ct.conf missing custom_palette");
    require(fresh_conf.find("icon_theme=Papirus-Dark\n") != std::string::npos, "fresh qt5ct.conf missing icon_theme");
    require(fresh_conf.find("style=Fusion\n") != std::string::npos, "fresh qt5ct.conf missing default style");

    // Case 2: Exact shipped color schemes stay identical on Light switch and qt5ct.conf updates
    sync_system_portal_theme(false);
    require(read_all(qt5_conf).find("color_scheme_path=" + light_scheme.string() + "\n") != std::string::npos,
            "light switch should update color_scheme_path");
    require(read_all(qt5_conf).find("icon_theme=Papirus\n") != std::string::npos,
            "light switch should update icon_theme");

    // Case 3: User-edited TinexusDark.conf & TinexusLight.conf -> preserved verbatim
    const std::string custom_dark = "[ColorScheme]\n# my dark tweak\nactive_colors=#ff000000\n";
    const std::string custom_light = "[ColorScheme]\n# my light tweak\nactive_colors=#ffffffff\n";
    write_all(dark_scheme, custom_dark);
    write_all(light_scheme, custom_light);
    sync_system_portal_theme(true);
    require(read_all(dark_scheme) == custom_dark, "user-edited TinexusDark.conf must be preserved");
    require(read_all(light_scheme) == custom_light, "user-edited TinexusLight.conf must be preserved");

    // Case 4: Existing qt5ct.conf with extra sections, comments, blank lines, and custom style/dialogs
    const std::string custom_conf =
        "# top qt5ct comment\n"
        "\n"
        "[Fonts]\n"
        "fixed=\"JetBrains Mono,11,-1,5,50,0,0,0,0,0\"\n"
        "general=\"Inter,10,-1,5,50,0,0,0,0,0\"\n"
        "\n"
        "[Appearance]\n"
        "# user appearance comment\n"
        "color_scheme_path=/old/path.conf\n"
        "custom_palette=false\n"
        "icon_theme=OldIcons\n"
        "standard_dialogs=gtk3\n"
        "style=Breeze\n"
        "\n"
        "[Interface]\n"
        "double_click_interval=400\n";
    write_all(qt5_conf, custom_conf);
    sync_system_portal_theme(false);
    const std::string out = read_all(qt5_conf);
    require(out.find("# top qt5ct comment\n") != std::string::npos, "qt5ct.conf top comment lost");
    require(out.find("[Fonts]\nfixed=\"JetBrains Mono,11,-1,5,50,0,0,0,0,0\"\n") != std::string::npos,
            "qt5ct.conf [Fonts] section lost");
    require(out.find("# user appearance comment\n") != std::string::npos, "qt5ct.conf appearance comment lost");
    require(out.find("standard_dialogs=gtk3\n") != std::string::npos, "qt5ct.conf user standard_dialogs overwritten");
    require(out.find("style=Breeze\n") != std::string::npos, "qt5ct.conf user style overwritten");
    require(out.find("[Interface]\ndouble_click_interval=400\n") != std::string::npos,
            "qt5ct.conf [Interface] section lost");
    require(out.find("color_scheme_path=" + light_scheme.string() + "\n") != std::string::npos,
            "qt5ct.conf color_scheme_path not updated");
    require(out.find("custom_palette=true\n") != std::string::npos, "qt5ct.conf custom_palette not updated");
    require(out.find("icon_theme=Papirus\n") != std::string::npos, "qt5ct.conf icon_theme not updated");

    // Case 5: Symlink qt5ct.conf must not be replaced
    const fs::path real_target = tmp / "real-qt5ct.conf";
    write_all(real_target, custom_conf);
    fs::remove(qt5_conf);
    fs::create_symlink(real_target, qt5_conf);
    sync_system_portal_theme(true);
    require(fs::is_symlink(qt5_conf), "symlink qt5ct.conf must remain a symlink");
    require(read_all(real_target) == custom_conf, "symlink target must not be modified");

    fs::remove_all(tmp);
    std::cout << "PASS: test_qt5ct_portal_sync\n";
    return 0;
}
