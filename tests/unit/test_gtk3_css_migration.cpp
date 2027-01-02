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
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    require(out.is_open(), "failed to open file for write");
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    require(out.good(), "failed to write file");
}

int main() {
    using tinexus::common::Gtk3CssMigrationResult;
    using tinexus::common::migrate_legacy_gtk3_user_css;

    const fs::path repo(TINEXUS_SOURCE_DIR);
    const std::string shipped_dark = read_all(repo / "data/gtk/gtk-3.0/gtk.css");
    const std::string shipped_light = read_all(repo / "data/gtk/gtk-3.0/gtk-light.css");

    const fs::path tmp = fs::temp_directory_path() / ("tx-gtk3-mig-" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    const fs::path css = tmp / "gtk.css";
    const fs::path bkp = tmp / "gtk.css.tinexus-backup";

    // 1. Missing file -> None
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::None, "missing -> None");
    require(!fs::exists(bkp), "no backup for missing file");

    // 2. Untouched shipped dark file -> DeletedExactMatch, no backup created
    write_all(css, shipped_dark);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::DeletedExactMatch, "shipped dark -> deleted");
    require(!fs::exists(css), "shipped dark removed");
    require(!fs::exists(bkp), "no backup for shipped dark");

    // 3. Untouched shipped light file -> DeletedExactMatch, no backup created
    write_all(css, shipped_light);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::DeletedExactMatch, "shipped light -> deleted");
    require(!fs::exists(css), "shipped light removed");
    require(!fs::exists(bkp), "no backup for shipped light");

    // 4. User-edited file WITH Tinexus header -> BackedUp (never deleted!)
    const std::string edited_with_header = shipped_dark + "\n/* user tweak */\nbutton { opacity: 0.9; }\n";
    write_all(css, edited_with_header);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::BackedUp, "edited with header -> backed up");
    require(!fs::exists(css), "edited with header moved out of gtk.css");
    require(fs::exists(bkp), "backup created for edited file");
    require(read_all(bkp) == edited_with_header, "backup preserves edited bytes");

    // 5. Existing backup -> SkippedBackupExists (never overwrite backup, preserve gtk.css!)
    const std::string custom_second = "window { background: #123456; }\n";
    write_all(css, custom_second);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::SkippedBackupExists, "existing backup -> skipped");
    require(fs::exists(css), "gtk.css preserved when backup exists");
    require(read_all(css) == custom_second, "gtk.css content preserved");
    require(read_all(bkp) == edited_with_header, "existing backup never overwritten");

    // 6. Fully custom user file (when no backup exists) -> BackedUp
    fs::remove(bkp);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::BackedUp, "custom -> backed up");
    require(!fs::exists(css), "custom moved out of gtk.css");
    require(fs::exists(bkp), "backup created for custom file");
    require(read_all(bkp) == custom_second, "backup preserves custom bytes");

    // 7. Oversized file (> 64 KiB) with Tinexus header -> BackedUp (never deleted!)
    fs::remove(bkp);
    const std::string huge = shipped_dark + std::string(70000, ' ');
    write_all(css, huge);
    require(migrate_legacy_gtk3_user_css(css) == Gtk3CssMigrationResult::BackedUp, "huge -> backed up");
    require(!fs::exists(css), "huge moved out of gtk.css");
    require(read_all(bkp) == huge, "backup preserves huge bytes");

    fs::remove_all(tmp);
    std::cout << "PASS: test_gtk3_css_migration\n";
    return 0;
}
