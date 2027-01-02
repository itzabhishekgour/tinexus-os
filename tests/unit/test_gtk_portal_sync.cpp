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

    const fs::path repo(TINEXUS_SOURCE_DIR);
    const std::string gtk4_dark = read_all(repo / "data/gtk/gtk-4.0/gtk.css");
    const std::string gtk4_light = read_all(repo / "data/gtk/gtk-4.0/gtk-light.css");

    const fs::path tmp = fs::temp_directory_path() / ("tx-gtk-sync-" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    // Isolate XDG_CONFIG_HOME / HOME and disconnect D-Bus so host desktop & gsettings are untouched.
    ::setenv("XDG_CONFIG_HOME", tmp.c_str(), 1);
    ::setenv("HOME", tmp.c_str(), 1);
    ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/tinexus-test-bus", 1);

    const fs::path gtk3_dir = tmp / "gtk-3.0";
    const fs::path gtk4_dir = tmp / "gtk-4.0";
    fs::create_directories(gtk3_dir);
    fs::create_directories(gtk4_dir);

    write_all(gtk4_dir / "gtk-dark.css", gtk4_dark);
    write_all(gtk4_dir / "gtk-light.css", gtk4_light);

    // Case 1: gtk-4.0/gtk.css missing -> created from active variant
    sync_system_portal_theme(false);
    require(fs::exists(gtk4_dir / "gtk.css"), "missing gtk-4.0/gtk.css should be created");
    require(read_all(gtk4_dir / "gtk.css") == gtk4_light, "missing gtk-4.0/gtk.css should receive light variant");

    // Case 2: gtk-4.0/gtk.css exactly matches shipped light -> overwritten with dark variant
    sync_system_portal_theme(true);
    require(read_all(gtk4_dir / "gtk.css") == gtk4_dark, "shipped light gtk-4.0/gtk.css should update to dark");

    // Case 3: gtk-4.0/gtk.css exactly matches shipped dark -> overwritten with light variant
    sync_system_portal_theme(false);
    require(read_all(gtk4_dir / "gtk.css") == gtk4_light, "shipped dark gtk-4.0/gtk.css should update to light");

    // Case 4: gtk-4.0/gtk.css user-edited WITH Tinexus header -> left in place verbatim
    const std::string edited_gtk4 = gtk4_dark + "\n/* user custom rule */\nwindow { opacity: 0.98; }\n";
    write_all(gtk4_dir / "gtk.css", edited_gtk4);
    sync_system_portal_theme(false);
    require(read_all(gtk4_dir / "gtk.css") == edited_gtk4, "user-edited gtk-4.0/gtk.css must be preserved");
    require(!fs::exists(gtk4_dir / "gtk.css.tinexus-backup"), "must not rename gtk-4.0/gtk.css");

    // Case 5: gtk-4.0/gtk.css fully custom -> left in place verbatim
    const std::string custom_gtk4 = "button { color: #ff00ff; }\n";
    write_all(gtk4_dir / "gtk.css", custom_gtk4);
    sync_system_portal_theme(true);
    require(read_all(gtk4_dir / "gtk.css") == custom_gtk4, "fully custom gtk-4.0/gtk.css must be preserved");

    // Case 6: gtk-3.0 & gtk-4.0 settings.ini preserve comments, blank lines, extra keys, and other sections
    const std::string initial_ini =
        "# top comment\n"
        "\n"
        "[OtherSection]\n"
        "gtk-theme-name=KeepMeInOther\n"
        "foo=bar\n"
        "\n"
        "[Settings]\n"
        "# user font comment\n"
        "gtk-font-name=Inter 11\n"
        "gtk-theme-name=OldTheme\n"
        "gtk-cursor-theme-name=Bibata\n"
        "\n"
        "; semicolon comment\n"
        "gtk-application-prefer-dark-theme=0\n"
        "\n"
        "[Trailing]\n"
        "keep=yes\n";
    write_all(gtk3_dir / "settings.ini", initial_ini);
    write_all(gtk4_dir / "settings.ini", initial_ini);

    sync_system_portal_theme(true);

    for (const fs::path& ini : {gtk3_dir / "settings.ini", gtk4_dir / "settings.ini"}) {
        const std::string out = read_all(ini);
        require(out.find("# top comment\n") != std::string::npos, "settings.ini top comment lost");
        require(out.find("[OtherSection]\ngtk-theme-name=KeepMeInOther\nfoo=bar\n") != std::string::npos,
                "settings.ini [OtherSection] modified");
        require(out.find("# user font comment\n") != std::string::npos, "settings.ini inline comment lost");
        require(out.find("gtk-font-name=Inter 11\n") != std::string::npos, "settings.ini gtk-font-name lost");
        require(out.find("gtk-cursor-theme-name=Bibata\n") != std::string::npos, "settings.ini gtk-cursor-theme-name lost");
        require(out.find("; semicolon comment\n") != std::string::npos, "settings.ini semicolon comment lost");
        require(out.find("[Trailing]\nkeep=yes\n") != std::string::npos, "settings.ini [Trailing] lost");
        require(out.find("gtk-application-prefer-dark-theme=1\n") != std::string::npos,
                "settings.ini prefer-dark-theme not updated to 1");
        require(out.find("gtk-icon-theme-name=Papirus-Dark\n") != std::string::npos,
                "settings.ini missing icon-theme-name=Papirus-Dark");
        require(out.find("gtk-decoration-layout=:maximize,minimize,close\n") != std::string::npos,
                "settings.ini missing decoration-layout");
        require(out.find("gtk-theme-name=OldTheme") == std::string::npos,
                "settings.ini old gtk-theme-name still present");
    }

    fs::remove_all(tmp);
    std::cout << "PASS: test_gtk_portal_sync\n";
    return 0;
}
