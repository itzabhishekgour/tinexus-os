// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/AppId.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RestoreClient.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

static void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p);
    assert(out.is_open());
    out << content;
}

static void test_plain_app_launch() {
    using tinexus::common::is_plain_app_launch;

    assert(is_plain_app_launch("/usr/bin/tinexus-files"));
    assert(is_plain_app_launch("tinexus-files %u"));
    assert(is_plain_app_launch("/usr/bin/tinexus-edit %F"));
    assert(is_plain_app_launch("env FOO=bar /usr/bin/tinexus-terminal"));
    assert(is_plain_app_launch("/usr/bin/env A=1 B=2 google-chrome %U"));
    assert(is_plain_app_launch("\"/usr/bin/my app\" %f"));

    // Must return false when arguments, flags, URLs, files, or terminal flag exist
    assert(!is_plain_app_launch(""));
    assert(!is_plain_app_launch("   "));
    assert(!is_plain_app_launch("htop", true));
    assert(!is_plain_app_launch("tinexus-settings-ui --page sound"));
    assert(!is_plain_app_launch("tinexus-terminal -e htop"));
    assert(!is_plain_app_launch("tinexus-files /tmp"));
    assert(!is_plain_app_launch("tinexus-files trash://"));
    assert(!is_plain_app_launch("google-chrome https://example.org"));
    assert(!is_plain_app_launch("/usr/bin/tinexus-edit notes.txt"));
    assert(!is_plain_app_launch("env FOO=bar"));
}

static void test_ctl_app_id_validation() {
    using tinexus::common::is_valid_ctl_app_id;

    assert(is_valid_ctl_app_id("tinexus-files"));
    assert(is_valid_ctl_app_id("io.tinexus.shell.settings"));
    assert(is_valid_ctl_app_id("Demo Browser"));

    assert(!is_valid_ctl_app_id(""));
    assert(!is_valid_ctl_app_id("bad\nline"));
    assert(!is_valid_ctl_app_id("bad\rline"));
    assert(!is_valid_ctl_app_id(std::string(300, 'a')));
}

static void test_single_instance_policy() {
    using tinexus::common::should_restore_existing_window;
    using tinexus::common::try_restore_single_instance_on_launch;

    // Exact allowlisted Tinexus single-instance apps
    assert(should_restore_existing_window("tinexus-settings"));
    assert(should_restore_existing_window("tinexus-settings.desktop"));
    assert(should_restore_existing_window("tinexus-settings-ui"));
    assert(should_restore_existing_window("io.tinexus.shell.Settings"));
    assert(should_restore_existing_window("tinexus-about"));
    assert(should_restore_existing_window("/usr/bin/tinexus-about"));
    assert(should_restore_existing_window("tinexus-monitor"));
    assert(should_restore_existing_window("tinexus-monitor.desktop"));

    // Third-party SingleMainWindow=true
    assert(should_restore_existing_window("custom-single-app", true));

    // Everything else MUST spawn normally (no substring false positives)
    assert(!should_restore_existing_window("google-chrome"));
    assert(!should_restore_existing_window("tinexus-files"));
    assert(!should_restore_existing_window("tinexus-terminal"));
    assert(!should_restore_existing_window("tinexus-edit"));
    assert(!should_restore_existing_window("tinexus-calc"));
    assert(!should_restore_existing_window("gnome-system-monitor"));
    assert(!should_restore_existing_window("my-about-app"));
    assert(!should_restore_existing_window("dconf-settings"));
    assert(!should_restore_existing_window(""));

    // Non-single-instance or non-plain launches never restore
    assert(!try_restore_single_instance_on_launch("google-chrome", "/usr/bin/google-chrome"));
    assert(!try_restore_single_instance_on_launch("tinexus-files", "/usr/bin/tinexus-files"));
    assert(!try_restore_single_instance_on_launch("tinexus-terminal", "/usr/bin/tinexus-terminal"));
    assert(!try_restore_single_instance_on_launch("tinexus-settings", "/usr/bin/tinexus-settings-ui --page sound"));
    assert(!try_restore_single_instance_on_launch("custom-single-app", "/usr/bin/true file.txt", false, true));
    assert(!try_restore_single_instance_on_launch("custom-single-app", "/usr/bin/true", true, true));
}

static void test_desktop_actions_and_exact_matching() {
    const fs::path tmp = fs::temp_directory_path() / "tinexus_test_desktop_actions";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    const fs::path apps_dir = tmp / "applications";

    write_file(apps_dir / "tinexus-files.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Files\n"
               "Exec=/usr/bin/tinexus-files\n"
               "Icon=tinexus-files\n"
               "Terminal=false\n"
               "Actions=new-window;\n\n"
               "[Desktop Action new-window]\n"
               "Name=New Window\n"
               "Exec=/usr/bin/tinexus-files\n");

    write_file(apps_dir / "tinexus-terminal.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Tinexus Terminal\n"
               "Exec=/usr/bin/tinexus-terminal\n"
               "Icon=utilities-terminal\n"
               "Terminal=false\n"
               "Actions=new-window;\n\n"
               "[Desktop Action new-window]\n"
               "Name=New Window\n"
               "Exec=/usr/bin/tinexus-terminal\n");

    write_file(apps_dir / "tinexus-settings.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Settings\n"
               "Exec=/usr/bin/tinexus-settings-ui\n"
               "Icon=tinexus-settings\n"
               "Terminal=false\n");

    write_file(apps_dir / "demo-browser.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Demo Browser\n"
               "Exec=/usr/bin/true %U\n"
               "StartupWMClass=DemoBrowserWM\n"
               "Terminal=false\n"
               "Actions=new-window;private;\n\n"
               "[Desktop Action new-window]\n"
               "Name=Open New Window\n"
               "Exec=/usr/bin/true --new-window\n\n"
               "[Desktop Action private]\n"
               "Name=Private Window\n"
               "Exec=/usr/bin/true --incognito\n");

    write_file(apps_dir / "org.kde.heaptrack.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Heaptrack\n"
               "Exec=/usr/bin/true\n"
               "StartupWMClass=heaptrack_gui\n"
               "Terminal=false\n");

    write_file(apps_dir / "single-main-demo.desktop",
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Single Main Demo\n"
               "Exec=/usr/bin/true %U\n"
               "StartupWMClass=SingleMainDemoWM\n"
               "SingleMainWindow=true\n"
               "Terminal=false\n");

    ::setenv("XDG_DATA_HOME", tmp.c_str(), 1);
    ::setenv("XDG_DATA_DIRS", tmp.c_str(), 1);

    auto& resolver = tinexus::common::DesktopEntryResolver::instance();
    resolver.reload();

    // Direct DesktopEntryFilter parsing
    tinexus::common::desktop::DesktopFilterOptions opts;
    opts.check_try_exec = false;
    opts.check_exec_exists = false;
    opts.allow_no_display = true;
    opts.apply_blocklist = false;
    opts.require_exec = false;
    auto parsed = tinexus::common::desktop::parse_desktop_entry(apps_dir / "demo-browser.desktop", opts);
    assert(parsed.has_value());
    assert(parsed->actions.size() == 2);
    auto nw = tinexus::common::desktop::find_new_window_action(parsed->actions);
    assert(nw.has_value());
    assert(nw->id == "new-window");
    assert(nw->exec == "/usr/bin/true --new-window");

    // Resolver action lookup
    assert(resolver.find_new_window_action("tinexus-files").has_value());
    assert(resolver.find_new_window_action("tinexus-terminal").has_value());
    assert(!resolver.find_new_window_action("tinexus-settings").has_value());

    // Exact matching via desktop_id and StartupWMClass
    assert(resolver.matches_app_id_exact("DemoBrowserWM", "demo-browser"));
    assert(resolver.matches_app_id_exact("demo-browser", "DemoBrowserWM"));
    assert(resolver.matches_app_id_exact("heaptrack_gui", "org.kde.heaptrack"));
    assert(resolver.matches_app_id_exact("org.kde.heaptrack", "heaptrack_gui"));
    assert(resolver.matches_app_id_exact("io.tinexus.shell.Settings", "tinexus-settings"));
    assert(resolver.matches_app_id_exact("tinexus-settings-ui", "tinexus-settings.desktop"));
    assert(resolver.matches_app_id_exact("tinexus-files", "tinexus-files.desktop"));

    // Reject false substring matches
    assert(!resolver.matches_app_id_exact("gnome-terminal", "tinexus-terminal"));
    assert(!resolver.matches_app_id_exact("demo", "demo-browser"));
    assert(!resolver.matches_app_id_exact("browser", "DemoBrowserWM"));
    assert(!resolver.matches_app_id_exact("files-helper", "tinexus-files"));
    assert(!resolver.matches_app_id_exact("", "tinexus-files"));

    // SingleMainWindow=true parsed accurately
    auto smw_entry = resolver.resolve_exact("single-main-demo");
    assert(smw_entry.has_value());
    assert(smw_entry->single_main_window == true);
    auto chrome_like = resolver.resolve_exact("demo-browser");
    assert(chrome_like.has_value());
    assert(chrome_like->single_main_window == false);

    fs::remove_all(tmp, ec);
}

int main() {
    test_plain_app_launch();
    test_ctl_app_id_validation();
    test_single_instance_policy();
    test_desktop_actions_and_exact_matching();
    std::printf("PASS: unit_test_desktop_actions\n");
    return 0;
}
