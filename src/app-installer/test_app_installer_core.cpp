// SPDX-License-Identifier: GPL-2.0-or-later
#include "AppPackageInspector.hpp"
#include "DebVersionGate.hpp"
#include "SafeArchiveExtractor.hpp"
#include "UserAppStore.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace tinexus::app_installer;

namespace {

struct TarSpec {
    std::string path;
    std::string content;
    mode_t mode{0644};
    int filetype{AE_IFREG};
    std::string link_target;
    bool hardlink{false};
};

void build_tar_gz(const std::filesystem::path& out_path, const std::vector<TarSpec>& entries) {
    struct archive* a = archive_write_new();
    assert(a != nullptr);
    assert(archive_write_add_filter_gzip(a) == ARCHIVE_OK);
    assert(archive_write_set_format_pax_restricted(a) == ARCHIVE_OK);
    assert(archive_write_open_filename(a, out_path.c_str()) == ARCHIVE_OK);

    for (const auto& e : entries) {
        struct archive_entry* ae = archive_entry_new();
        archive_entry_set_pathname(ae, e.path.c_str());
        archive_entry_set_filetype(ae, static_cast<unsigned int>(e.filetype));
        archive_entry_set_perm(ae, e.mode);
        if (e.filetype == AE_IFLNK) {
            archive_entry_set_symlink(ae, e.link_target.c_str());
            archive_entry_set_size(ae, 0);
        } else if (e.hardlink) {
            archive_entry_set_hardlink(ae, e.link_target.c_str());
            archive_entry_set_size(ae, 0);
        } else if (e.filetype == AE_IFDIR) {
            archive_entry_set_size(ae, 0);
        } else {
            archive_entry_set_size(ae, static_cast<la_int64_t>(e.content.size()));
        }
        assert(archive_write_header(a, ae) == ARCHIVE_OK);
        if (e.filetype == AE_IFREG && !e.hardlink && !e.content.empty()) {
            const auto w = archive_write_data(a, e.content.data(), e.content.size());
            assert(w == static_cast<la_ssize_t>(e.content.size()));
        }
        archive_entry_free(ae);
    }
    assert(archive_write_close(a) == ARCHIVE_OK);
    archive_write_free(a);
}

void test_path_and_symlink_guards(const std::filesystem::path& tmp) {
    std::string clean;
    assert(!SafeArchiveExtractor::normalize_relative_path("/etc/passwd", clean));
    assert(!SafeArchiveExtractor::normalize_relative_path("../evil", clean));
    assert(!SafeArchiveExtractor::normalize_relative_path("app/../../evil", clean));
    assert(!SafeArchiveExtractor::normalize_relative_path("app\\evil", clean));
    assert(SafeArchiveExtractor::normalize_relative_path("./app/bin/run", clean));
    assert(clean == "app/bin/run");

    assert(!SafeArchiveExtractor::is_safe_symlink_target("app/link", "/etc/passwd"));
    assert(!SafeArchiveExtractor::is_safe_symlink_target("app/link", "../../escape"));
    assert(SafeArchiveExtractor::is_safe_symlink_target("app/bin/link", "../lib/foo.so"));

    const auto trav = tmp / "trav.tar.gz";
    build_tar_gz(trav, {{"../escape.txt", "bad", 0644, AE_IFREG, "", false}});
    std::vector<ArchiveEntryInfo> entries;
    uint64_t total = 0;
    std::string root, err;
    assert(!SafeArchiveExtractor::list_entries(trav, entries, total, root, err));

    const auto badsym = tmp / "badsym.tar.gz";
    build_tar_gz(badsym, {{"app/link", "", 0777, AE_IFLNK, "../../etc/shadow", false}});
    assert(!SafeArchiveExtractor::list_entries(badsym, entries, total, root, err));

    const auto badhl = tmp / "badhl.tar.gz";
    build_tar_gz(badhl, {{"app/hl", "", 0644, AE_IFREG, "/etc/passwd", true}});
    assert(!SafeArchiveExtractor::list_entries(badhl, entries, total, root, err));

    const auto badfifo = tmp / "badfifo.tar.gz";
    build_tar_gz(badfifo, {{"app/pipe", "", 0644, AE_IFIFO, "", false}});
    assert(!SafeArchiveExtractor::list_entries(badfifo, entries, total, root, err));
}

void test_bundled_desktop_validation() {
    const std::vector<std::string> files = {"myapp/bin/myapp", "myapp/share/myapp.png"};
    // Escaping Exec -> rejected
    const auto bad_abs = AppPackageInspector::parse_and_validate_desktop_bytes(
        "[Desktop Entry]\nType=Application\nName=Evil\nExec=/bin/sh -c id\n", "evil.desktop", files, "myapp");
    assert(!bad_abs.valid);
    const auto bad_trav = AppPackageInspector::parse_and_validate_desktop_bytes(
        "[Desktop Entry]\nType=Application\nName=Evil\nExec=../../bin/sh\n", "evil.desktop", files, "myapp");
    assert(!bad_trav.valid);
    const auto bad_meta = AppPackageInspector::parse_and_validate_desktop_bytes(
        "[Desktop Entry]\nType=Application\nName=Evil\nExec=bin/myapp; id\n", "evil.desktop", files, "myapp");
    assert(!bad_meta.valid);
    // Valid inside app folder -> accepted
    const auto good = AppPackageInspector::parse_and_validate_desktop_bytes(
        "[Desktop Entry]\nType=Application\nName=MyApp\nExec=bin/myapp %U\n", "myapp.desktop", files, "myapp");
    assert(good.valid);
    assert(good.resolved_rel_exec == "myapp/bin/myapp" || good.resolved_rel_exec == "bin/myapp");
}

void test_install_uninstall_cancel_diskfull_orphan(const std::filesystem::path& tmp) {
    const auto data_home = tmp / "xdg-data";
    ::setenv("HOME", tmp.c_str(), 1);
    ::setenv("XDG_DATA_HOME", data_home.c_str(), 1);

    // Valid tar.gz with setuid executable + internal relative symlink + PNG icon
    const auto good_tar = tmp / "good-app-1.0.tar.gz";
    const std::string fake_elf = "\x7f" "ELFfakebin";
    build_tar_gz(good_tar, {
        {"good-app/bin/goodapp", fake_elf, 04775, AE_IFREG, "", false},
        {"good-app/lib/libfoo.so", "libdata", 0644, AE_IFREG, "", false},
        {"good-app/bin/liblink", "", 0777, AE_IFLNK, "../lib/libfoo.so", false},
        {"good-app/goodapp.png", "fakepng", 0644, AE_IFREG, "", false},
    });

    const PackageInfo info = AppPackageInspector::inspect(good_tar);
    assert(info.ok);
    assert(info.kind == PackageKind::TarArchive);
    assert(info.selected_rel_exec == "bin/goodapp");

    // Simulated disk full must fail and leave nothing behind
    const auto df_res = UserAppStore::install_user_package(info, {}, nullptr, {}, 1024);
    assert(!df_res.ok);
    assert(UserAppStore::list_installed().empty());

    // Pre-cancelled install must leave nothing behind
    std::atomic<bool> cancel{true};
    const auto cn_res = UserAppStore::install_user_package(info, {}, &cancel);
    assert(!cn_res.ok && cn_res.cancelled);
    assert(UserAppStore::list_installed().empty());

    // Normal install succeeds, strips setuid/world-writable, writes icon + desktop + manifest
    const auto res = UserAppStore::install_user_package(info);
    assert(res.ok);
    struct stat est {};
    assert(::stat(res.record.exec_path.c_str(), &est) == 0);
    assert((est.st_mode & S_ISUID) == 0);
    assert((est.st_mode & S_IWOTH) == 0);
    assert(std::filesystem::exists(res.record.icon_file));
    assert(std::filesystem::exists(res.record.desktop_file));
    assert(UserAppStore::can_uninstall(res.record.app_id));

    // Foreign app without manifest must be refused by Uninstall
    const auto foreign_desktop = UserAppStore::desktop_dir() / "foreign.desktop";
    std::ofstream(foreign_desktop) << "[Desktop Entry]\nName=Foreign\nExec=/bin/true\n";
    assert(!UserAppStore::can_uninstall("foreign.desktop"));
    assert(!UserAppStore::uninstall_user_app("foreign.desktop").ok);
    assert(std::filesystem::exists(foreign_desktop));

    // Real uninstall removes app dir, icon, desktop entry, and manifest
    const auto ur = UserAppStore::uninstall_user_app(res.record.app_id);
    assert(ur.ok);
    assert(!std::filesystem::exists(res.record.app_dir));
    assert(!std::filesystem::exists(res.record.icon_file));
    assert(!std::filesystem::exists(res.record.desktop_file));
    assert(UserAppStore::list_installed().empty());

    // Orphan .staging-* sweep
    const auto orphan = UserAppStore::apps_root() / ".staging-crashed-123";
    std::filesystem::create_directories(orphan);
    assert(UserAppStore::sweep_orphan_staging_dirs() == 1);
    assert(!std::filesystem::exists(orphan));

    // Extract-only leaves no .desktop and no manifest
    const auto ext_parent = tmp / "downloads";
    std::filesystem::create_directories(ext_parent);
    const auto ex = UserAppStore::extract_only(good_tar, ext_parent);
    assert(ex.ok);
    assert(std::filesystem::exists(ex.extracted_dir / "bin/goodapp"));
    assert(UserAppStore::list_installed().empty());
}

void test_deb_version_gate() {
    assert(!check_packagekit_version_string("").allowed);
    assert(!check_packagekit_version_string("1.3.4-3").allowed);
    assert(!check_packagekit_version_string("1.3.4-3ubuntu1").allowed);
    assert(check_packagekit_version_string("1.3.4-3ubuntu1.1").allowed);
    assert(check_packagekit_version_string("1.3.4-3ubuntu1.2").allowed);
    assert(check_packagekit_version_string("1.3.5-1").allowed);
}

} // namespace

int main() {
    char tmpl[] = "/tmp/tnx-appinst-test-XXXXXX";
    char* raw = ::mkdtemp(tmpl);
    assert(raw != nullptr);
    const std::filesystem::path tmp(raw);

    test_path_and_symlink_guards(tmp);
    test_bundled_desktop_validation();
    test_install_uninstall_cancel_diskfull_orphan(tmp);
    test_deb_version_gate();

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::puts("unit_test_app_installer_core: PASS");
    return 0;
}
