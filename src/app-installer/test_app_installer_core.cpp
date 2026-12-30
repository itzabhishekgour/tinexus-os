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
#include <sys/wait.h>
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

std::string make_fake_png_bytes(uint32_t w, uint32_t h, size_t pad_bytes = 5000) {
    // Valid PNG signature + IHDR chunk (enough for IHDR dimension parser) + padding.
    std::string out;
    const unsigned char hdr[] = {
        137, 80, 78, 71, 13, 10, 26, 10,
        0, 0, 0, 13,
        'I', 'H', 'D', 'R',
        static_cast<unsigned char>((w >> 24) & 0xFF),
        static_cast<unsigned char>((w >> 16) & 0xFF),
        static_cast<unsigned char>((w >> 8) & 0xFF),
        static_cast<unsigned char>(w & 0xFF),
        static_cast<unsigned char>((h >> 24) & 0xFF),
        static_cast<unsigned char>((h >> 16) & 0xFF),
        static_cast<unsigned char>((h >> 8) & 0xFF),
        static_cast<unsigned char>(h & 0xFF),
        8, 6, 0, 0, 0,
        0, 0, 0, 0
    };
    out.assign(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    out.append(pad_bytes, '\0');
    return out;
}

void test_metadata_and_icon_scoring_layouts(const std::filesystem::path& tmp) {
    const std::string mono_svg =
        "<svg width=\"128\" height=\"128\" viewBox=\"0 0 128 128\" xmlns=\"http://www.w3.org/2000/svg\">"
        "<path d=\"M0 0h128v128H0z\" fill=\"#3C3C3C\"/><path d=\"M10 10h20v20H10z\" fill=\"#3C3C3C\"/></svg>";
    const std::string color_svg =
        "<svg width=\"128\" height=\"128\" viewBox=\"0 0 128 128\" xmlns=\"http://www.w3.org/2000/svg\">"
        "<defs><linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"#1E88E5\"/>"
        "<stop offset=\"1\" stop-color=\"#42A5F5\"/></linearGradient></defs>"
        "<rect width=\"128\" height=\"128\" rx=\"24\" fill=\"url(#g)\"/>"
        "<circle cx=\"64\" cy=\"64\" r=\"28\" fill=\"#FFCA28\"/></svg>";
    const std::string png_16 = make_fake_png_bytes(16, 16, 300);
    const std::string png_256 = make_fake_png_bytes(256, 256, 8000);
    const std::string png_banner = make_fake_png_bytes(800, 200, 8000);

    const auto prev_dir = tmp / "icon_previews";
    std::filesystem::create_directories(prev_dir);

    // Layout A: bundled .desktop + hicolor 256x256 PNG beats monochrome SVG listed first
    const auto tar_a = tmp / "generic-dl-12345.tar.gz";
    build_tar_gz(tar_a, {
        {"mytool/out/media/glyph-light.svg", mono_svg, 0644, AE_IFREG, "", false},
        {"mytool/banner.png", png_banner, 0644, AE_IFREG, "", false},
        {"mytool/bin/mytool", "#!/bin/sh\nexit 0\n", 0755, AE_IFREG, "", false},
        {"mytool/share/applications/mytool.desktop",
         "[Desktop Entry]\nType=Application\nName=My Tool\nComment=Handy app\nExec=bin/mytool\nIcon=mytool\n",
         0644, AE_IFREG, "", false},
        {"mytool/share/icons/hicolor/256x256/apps/mytool.png", png_256, 0644, AE_IFREG, "", false},
    });
    const auto info_a = AppPackageInspector::inspect(tar_a, prev_dir / "a");
    assert(info_a.ok);
    assert(info_a.display_name == "My Tool");
    assert(info_a.metadata_source == ".desktop");
    assert(info_a.icon_rel_path == "share/icons/hicolor/256x256/apps/mytool.png");
    assert(info_a.selected_rel_exec == "bin/mytool");
    assert(info_a.metadata_confident);
    assert(!info_a.extracted_icon_preview_path.empty());

    // Layout B: product.json IDE-style archive (random filename, mono SVG first, helper chrome-sandbox)
    const auto tar_b = tmp / "editor-stable-x64-999999.tar.gz";
    build_tar_gz(tar_b, {
        {"Editor-linux-x64/resources/app/out/media/letterpress-dark.svg", mono_svg, 0644, AE_IFREG, "", false},
        {"Editor-linux-x64/chrome-sandbox", "\x7f""ELFstub", 0755, AE_IFREG, "", false},
        {"Editor-linux-x64/bin/acme-ide", "#!/bin/sh\nexit 0\n", 0755, AE_IFREG, "", false},
        {"Editor-linux-x64/resources/app/product.json",
         "{\n  \"nameShort\": \"Acme\",\n  \"nameLong\": \"Acme Studio IDE\",\n"
         "  \"applicationName\": \"acme-ide\",\n  \"linuxIconName\": \"acme\",\n  \"version\": \"3.4.5\"\n}\n",
         0644, AE_IFREG, "", false},
        {"Editor-linux-x64/resources/app/resources/linux/acme.png", png_256, 0644, AE_IFREG, "", false},
    });
    const auto info_b = AppPackageInspector::inspect(tar_b, prev_dir / "b");
    assert(info_b.ok);
    assert(info_b.display_name == "Acme Studio IDE");
    assert(info_b.version == "3.4.5");
    assert(info_b.metadata_source == "product.json");
    assert(info_b.icon_rel_path == "resources/app/resources/linux/acme.png");
    assert(info_b.selected_rel_exec == "bin/acme-ide");
    assert(info_b.metadata_confident);

    // Layout C: AppStream metainfo.xml + pixmaps PNG beats tiny 16x16 icon
    const auto tar_c = tmp / "pkg-c-0.9.tar.gz";
    build_tar_gz(tar_c, {
        {"pkgc/share/icons/hicolor/16x16/apps/tiny.png", png_16, 0644, AE_IFREG, "", false},
        {"pkgc/bin/pkgc", "#!/bin/sh\nexit 0\n", 0755, AE_IFREG, "", false},
        {"pkgc/share/metainfo/org.example.pkgc.metainfo.xml",
         "<component><name>Star Notes</name><summary>Fast notes</summary>"
         "<releases><release version=\"0.9.1\"/></releases></component>",
         0644, AE_IFREG, "", false},
        {"pkgc/share/pixmaps/star-notes.png", png_256, 0644, AE_IFREG, "", false},
    });
    const auto info_c = AppPackageInspector::inspect(tar_c, prev_dir / "c");
    assert(info_c.ok);
    assert(info_c.display_name == "Star Notes");
    assert(info_c.version == "0.9.1");
    assert(info_c.description == "Fast notes");
    assert(info_c.metadata_source == "metainfo.xml");
    assert(info_c.icon_rel_path == "share/pixmaps/star-notes.png");
    assert(info_c.metadata_confident);

    // Layout D: package.json productName + colorful SVG beats monochrome UI SVG
    const auto tar_d = tmp / "nodeapp-bundle.tar.gz";
    build_tar_gz(tar_d, {
        {"nodeapp/assets/icon-symbolic.svg", mono_svg, 0644, AE_IFREG, "", false},
        {"nodeapp/nodeapp", "#!/bin/sh\nexit 0\n", 0755, AE_IFREG, "", false},
        {"nodeapp/package.json",
         "{\"name\":\"nodeapp\",\"productName\":\"Wave Player\",\"version\":\"2.1.0\",\"description\":\"Music\"}",
         0644, AE_IFREG, "", false},
        {"nodeapp/assets/wave-player.svg", color_svg, 0644, AE_IFREG, "", false},
    });
    const auto info_d = AppPackageInspector::inspect(tar_d, prev_dir / "d");
    assert(info_d.ok);
    assert(info_d.display_name == "Wave Player");
    assert(info_d.version == "2.1.0");
    assert(info_d.metadata_source == "package.json");
    assert(info_d.icon_rel_path == "assets/wave-player.svg");
    assert(info_d.metadata_confident);

    // Layout E: uncertain metadata (no desktop/json/xml, only monochrome SVG) -> metadata_confident == false
    const auto tar_e = tmp / "mystery-999.tar.gz";
    build_tar_gz(tar_e, {
        {"dist/mystery", "#!/bin/sh\nexit 0\n", 0755, AE_IFREG, "", false},
        {"dist/ui/dot-light.svg", mono_svg, 0644, AE_IFREG, "", false},
    });
    const auto info_e = AppPackageInspector::inspect(tar_e, prev_dir / "e");
    assert(info_e.ok);
    assert(!info_e.metadata_confident);

    // Layout F: user-edited name + custom disk icon override during install
    const std::string custom_home = (tmp / "home_override").string();
    ::setenv("HOME", custom_home.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (custom_home + "/.local/share").c_str(), 1);
    const auto custom_icon = tmp / "custom_icon.png";
    {
        std::ofstream ofs(custom_icon, std::ios::binary);
        ofs.write(png_256.data(), static_cast<std::streamsize>(png_256.size()));
    }
    PackageInfo edited = info_e;
    edited.display_name = "Custom Renamed App";
    edited.suggested_app_id = AppPackageInspector::sanitize_app_id(edited.display_name);
    edited.icon_rel_path.clear();
    edited.extracted_icon_preview_path = custom_icon;
    const auto inst_f = UserAppStore::install_user_package(edited);
    assert(inst_f.ok);
    assert(inst_f.record.name == "Custom Renamed App");
    assert(!inst_f.record.icon_file.empty());
    assert(std::filesystem::exists(inst_f.record.icon_file));
    assert(UserAppStore::uninstall_user_app(inst_f.record.app_id).ok);
}

void test_deb_version_gate() {
    assert(!check_packagekit_version_string("").allowed);
    assert(!check_packagekit_version_string("1.3.4-3").allowed);
    assert(check_packagekit_version_string("1.3.4-3ubuntu1").allowed);
    assert(check_packagekit_version_string("1.3.4-3ubuntu1.1").allowed);
    assert(check_packagekit_version_string("1.3.4-3ubuntu1.2").allowed);
    assert(check_packagekit_version_string("1.3.5-1").allowed);
}

void build_dummy_deb(const std::filesystem::path& stage_dir,
                     const std::filesystem::path& out_deb,
                     const std::string& control_text) {
    std::filesystem::create_directories(stage_dir / "DEBIAN");
    {
        std::ofstream cf(stage_dir / "DEBIAN" / "control", std::ios::binary | std::ios::trunc);
        cf << control_text;
    }
    const std::string cmd_check = "/usr/bin/dpkg-deb";
    assert(std::filesystem::exists(cmd_check));
    const pid_t pid = ::fork();
    assert(pid >= 0);
    if (pid == 0) {
        const std::string s = stage_dir.string();
        const std::string o = out_deb.string();
        char* const argv[] = {
            const_cast<char*>("/usr/bin/dpkg-deb"),
            const_cast<char*>("--root-owner-group"),
            const_cast<char*>("--build"),
            const_cast<char*>(s.c_str()),
            const_cast<char*>(o.c_str()),
            nullptr
        };
        ::execv(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

void test_deb_metadata_and_old_record_enrichment(const std::filesystem::path& tmp) {
    const std::string custom_home = (tmp / "home_deb_test").string();
    ::setenv("HOME", custom_home.c_str(), 1);
    ::setenv("XDG_DATA_HOME", (custom_home + "/.local/share").c_str(), 1);

    const std::string mono_svg =
        "<svg width=\"128\" height=\"128\" viewBox=\"0 0 128 128\" xmlns=\"http://www.w3.org/2000/svg\">"
        "<path d=\"M0 0h128v128H0z\" fill=\"#3C3C3C\"/></svg>";
    const std::string png_256 = make_fake_png_bytes(256, 256, 6000);

    // 1. Dummy .deb with multiple .desktop entries (NoDisplay, URL handler, real main app) + mono SVG + real PNG
    const auto deb1_stage = tmp / "deb1_stage";
    std::filesystem::create_directories(deb1_stage / "usr/share/applications");
    std::filesystem::create_directories(deb1_stage / "usr/share/icons/hicolor/256x256/apps");
    std::filesystem::create_directories(deb1_stage / "usr/share/dummyide/media");
    {
        std::ofstream f(deb1_stage / "usr/share/applications/dummyide-url-handler.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Dummy URL Handler\nExec=/usr/bin/dummyide %U\nMimeType=x-scheme-handler/dummy;\n";
    }
    {
        std::ofstream f(deb1_stage / "usr/share/applications/dummyide-hidden.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Dummy Hidden\nNoDisplay=true\nExec=/usr/bin/dummyide\n";
    }
    {
        std::ofstream f(deb1_stage / "usr/share/applications/org.example.DummyIDE.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Dummy Studio IDE\nComment=Edit code\nExec=/usr/bin/dummyide %F\nIcon=dummyide\nCategories=Development;IDE;\n";
    }
    {
        std::ofstream f(deb1_stage / "usr/share/dummyide/media/ui-light.svg", std::ios::binary);
        f << mono_svg;
    }
    {
        std::ofstream f(deb1_stage / "usr/share/icons/hicolor/256x256/apps/dummyide.png", std::ios::binary);
        f.write(png_256.data(), static_cast<std::streamsize>(png_256.size()));
    }
    const auto deb1_path = tmp / "dummyide_1.0_amd64.deb";
    build_dummy_deb(deb1_stage, deb1_path,
        "Package: dummyide\nVersion: 1.0.0\nArchitecture: amd64\nMaintainer: Test <t@example.invalid>\nDescription: Dummy IDE\n");

    const auto prev1 = tmp / "deb_prev1";
    const auto info1 = AppPackageInspector::inspect(deb1_path, prev1);
    assert(info1.ok);
    assert(info1.display_name == "Dummy Studio IDE");
    assert(info1.deb_desktop_id == "org.example.DummyIDE.desktop");
    assert(!info1.extracted_icon_preview_path.empty());
    assert(info1.icon_rel_path.find("dummyide.png") != std::string::npos);

    // record_deb_install copies icon to private deb_icons_dir; remove_manifest_only deletes BOTH
    std::string err;
    assert(UserAppStore::record_deb_install(info1, err));
    InstalledAppRecord rec1;
    assert(UserAppStore::find_by_id_or_desktop("deb-dummyide", rec1));
    assert(rec1.name == "Dummy Studio IDE");
    assert(!rec1.icon_file.empty());
    assert(std::filesystem::exists(rec1.icon_file));
    const std::filesystem::path saved_icon = rec1.icon_file;
    assert(UserAppStore::remove_manifest_only("deb-dummyide"));
    assert(!std::filesystem::exists(saved_icon));
    assert(!UserAppStore::find_by_id_or_desktop("deb-dummyide", rec1));

    // 2. Dummy .deb with NO .desktop file -> keeps package name and empty icon (DEB badge)
    const auto deb2_stage = tmp / "deb2_stage";
    std::filesystem::create_directories(deb2_stage / "usr/bin");
    {
        std::ofstream f(deb2_stage / "usr/bin/mycli");
        f << "#!/bin/sh\necho hi\n";
    }
    const auto deb2_path = tmp / "mycli_1.0_amd64.deb";
    build_dummy_deb(deb2_stage, deb2_path,
        "Package: mycli\nVersion: 1.0.0\nArchitecture: amd64\nMaintainer: Test <t@example.invalid>\nDescription: CLI tool\n");
    const auto info2 = AppPackageInspector::inspect(deb2_path, tmp / "deb_prev2");
    assert(info2.ok);
    assert(info2.display_name == "mycli");
    assert(info2.extracted_icon_preview_path.empty());

    // 3. Corrupt / broken .deb -> fails cleanly without hanging
    const auto bad_deb = tmp / "broken.deb";
    {
        std::ofstream f(bad_deb, std::ios::binary);
        f << "not-a-valid-deb-archive";
    }
    const auto info_bad = AppPackageInspector::inspect(bad_deb, tmp / "deb_prev_bad");
    assert(!info_bad.ok);

    // 4. Pre-cancelled inspect exits cleanly with cancelled=true
    std::atomic<bool> already_cancelled{true};
    const auto info_can = AppPackageInspector::inspect(deb1_path, tmp / "deb_prev_can", &already_cancelled);
    assert(!info_can.ok && info_can.cancelled);

    // 5. Old-format manifest enrichment (no reinstall needed)
    const auto fake_sys_share = tmp / "fake_usr_share";
    std::filesystem::create_directories(fake_sys_share / "applications");
    std::filesystem::create_directories(fake_sys_share / "icons/hicolor/256x256/apps");
    {
        std::ofstream f(fake_sys_share / "applications/oldapp.desktop");
        f << "[Desktop Entry]\nType=Application\nName=Legacy App Display Name\nIcon=oldapp\nCategories=Utility;\n";
    }
    {
        std::ofstream f(fake_sys_share / "icons/hicolor/256x256/apps/oldapp.png", std::ios::binary);
        f.write(png_256.data(), static_cast<std::streamsize>(png_256.size()));
    }
    InstalledAppRecord old_rec;
    old_rec.app_id = "deb-oldapp";
    old_rec.kind = "deb";
    old_rec.deb_package = "oldapp";
    old_rec.name = "oldapp";
    old_rec.icon_file = "";
    UserAppStore::enrich_deb_record(old_rec, {fake_sys_share});
    assert(old_rec.name == "Legacy App Display Name");
    assert(old_rec.icon_file.find("oldapp.png") != std::string::npos);
}

void test_other_apps_protection_and_simulation(const std::filesystem::path& tmp) {
    // 1. Package protection policy
    DebPackageMeta normal_web;
    normal_web.installed = true;
    normal_web.status = "install ok installed";
    normal_web.priority = "optional";
    normal_web.section = "web";
    assert(!UserAppStore::evaluate_package_protection("google-chrome-stable", normal_web).is_protected);
    assert(!UserAppStore::evaluate_package_protection("firefox", normal_web).is_protected);

    DebPackageMeta not_inst = normal_web;
    not_inst.installed = false;
    assert(UserAppStore::evaluate_package_protection("firefox", not_inst).is_protected);

    // Tinexus packages (by name or source)
    assert(UserAppStore::evaluate_package_protection("tinexus-core", normal_web).is_protected);
    assert(UserAppStore::evaluate_package_protection("tinexus-shell", normal_web).is_protected);
    DebPackageMeta tnx_src = normal_web;
    tnx_src.source = "tinexus";
    assert(UserAppStore::evaluate_package_protection("custom-helper", tnx_src).is_protected);

    // Essential / Protected / Required / Important
    DebPackageMeta ess = normal_web; ess.essential = true;
    assert(UserAppStore::evaluate_package_protection("my-tool", ess).is_protected);
    DebPackageMeta prot = normal_web; prot.is_protected_flag = true;
    assert(UserAppStore::evaluate_package_protection("my-tool", prot).is_protected);
    DebPackageMeta req = normal_web; req.priority = "required";
    assert(UserAppStore::evaluate_package_protection("my-tool", req).is_protected);
    DebPackageMeta imp = normal_web; imp.priority = "important";
    assert(UserAppStore::evaluate_package_protection("my-tool", imp).is_protected);

    // System sections & infrastructure packages
    for (const char* sec : {"admin", "base", "main/kernel", "metapackages", "libs"}) {
        DebPackageMeta s = normal_web; s.section = sec;
        assert(UserAppStore::evaluate_package_protection("my-tool", s).is_protected);
    }
    for (const char* pkg : {"systemd", "sddm", "plymouth", "libqt6core6t64", "mesa-vulkan-drivers",
                            "pipewire", "network-manager", "apt", "dpkg", "xdg-desktop-portal", "foot"}) {
        assert(UserAppStore::evaluate_package_protection(pkg, normal_web).is_protected);
    }

    // 2. Removal simulation parser
    const auto ok_sim = UserAppStore::parse_apt_simulation_output(
        "demo-browser", 0, "Remv demo-browser [1.2.3]\n", "");
    assert(ok_sim.ok && !ok_sim.refused_extra);
    assert(ok_sim.would_remove.size() == 1 && ok_sim.would_remove[0] == "demo-browser");

    const auto extra_sim = UserAppStore::parse_apt_simulation_output(
        "demo-browser", 0, "Remv demo-browser [1.2.3]\nRemv demo-desktop [1.0]\n", "");
    assert(!extra_sim.ok && extra_sim.refused_extra);
    assert(extra_sim.would_remove.size() == 2);
    assert(extra_sim.reason.find("demo-desktop") != std::string::npos);

    const auto inst_sim = UserAppStore::parse_apt_simulation_output(
        "demo-browser", 0, "Remv demo-browser [1.2.3]\nInst demo-alt [2.0]\n", "");
    assert(!inst_sim.ok && inst_sim.refused_extra);
    assert(inst_sim.reason.find("demo-alt") != std::string::npos);

    assert(!UserAppStore::parse_apt_simulation_output("demo-browser", 100, "", "E: Broken").ok);
    assert(!UserAppStore::parse_apt_simulation_output("demo-browser", 0, "0 to remove\n", "").ok);

    // 3. Exec= parser strips field codes and keeps quoted args safely
    const auto argv = UserAppStore::parse_desktop_exec_argv("\"/opt/My App/bin\" --flag %U \"a b\"");
    assert(argv.size() == 3);
    assert(argv[0] == "/opt/My App/bin");
    assert(argv[1] == "--flag");
    assert(argv[2] == "a b");

    // 4. list_other_installed_apps filtering + ownership + protection
    const auto root = tmp / "other_apps_share";
    const auto apps = root / "applications";
    std::filesystem::create_directories(apps);
    auto write_df = [&](const std::string& name, const std::string& body) {
        std::ofstream f(apps / name);
        f << body;
    };
    write_df("browser.desktop", "[Desktop Entry]\nType=Application\nName=Demo Browser\nExec=/bin/true %U\nCategories=Network;\n");
    write_df("tinexus-sys.desktop", "[Desktop Entry]\nType=Application\nName=Tinexus Core Tool\nExec=/bin/true\nCategories=System;\n");
    write_df("manual.desktop", "[Desktop Entry]\nType=Application\nName=Manual Tool\nExec=/bin/true\nCategories=Utility;\n");
    write_df("hidden.desktop", "[Desktop Entry]\nType=Application\nName=Hidden\nExec=/bin/true\nNoDisplay=true\nCategories=Utility;\n");
    write_df("dead.desktop", "[Desktop Entry]\nType=Application\nName=Dead\nTryExec=/no/such/binary\nExec=/bin/true\nCategories=Utility;\n");
    write_df("url.desktop", "[Desktop Entry]\nType=Application\nName=Handler\nExec=/bin/true %u\nMimeType=x-scheme-handler/foo;\n");
    write_df("managed.desktop", "[Desktop Entry]\nType=Application\nName=Managed App\nExec=/bin/true\nCategories=Utility;\nX-Tinexus-Installer-Id=managed-1\n");

    InstalledAppRecord managed;
    managed.app_id = "managed-1";
    managed.desktop_file = (apps / "managed.desktop").string();

    const auto owner_fn = [&](const std::string& path) -> std::string {
        if (path.find("browser.desktop") != std::string::npos) return "demo-browser";
        if (path.find("tinexus-sys.desktop") != std::string::npos) return "tinexus-core";
        return {};
    };
    const auto meta_fn = [&](const std::string& pkg) -> DebPackageMeta {
        DebPackageMeta m = normal_web;
        if (pkg == "tinexus-core") m.priority = "required";
        return m;
    };

    const auto found = UserAppStore::list_other_installed_apps({managed}, {root}, owner_fn, meta_fn);
    assert(found.size() == 3);
    bool saw_browser = false, saw_tinexus = false, saw_manual = false;
    for (const auto& r : found) {
        if (r.desktop_id == "browser.desktop") {
            saw_browser = (r.source_kind == "deb" && r.can_uninstall && !r.is_protected && r.can_open);
        } else if (r.desktop_id == "tinexus-sys.desktop") {
            saw_tinexus = (r.source_kind == "deb" && !r.can_uninstall && r.is_protected && r.can_open);
        } else if (r.desktop_id == "manual.desktop") {
            saw_manual = (r.source_kind == "manual" && !r.can_uninstall && r.can_open);
        }
    }
    assert(saw_browser && saw_tinexus && saw_manual);
}

void test_symlink_chain_loop_and_icon_guards(const std::filesystem::path& tmp) {
    // 1. Symlink chain escape: a/b -> "..", c -> "a/b/.." (passes lexical check, escapes on disk!)
    const auto chain_tar = tmp / "chain_escape.tar.gz";
    build_tar_gz(chain_tar, {
        {"a/b", "", 0777, AE_IFLNK, "..", false},
        {"c", "", 0777, AE_IFLNK, "a/b/..", false},
    });
    const auto chain_dst = tmp / "chain_extract";
    std::filesystem::create_directories(chain_dst);
    const auto chain_res = SafeArchiveExtractor::extract_to_dir(chain_tar, chain_dst, false);
    assert(!chain_res.ok);
    assert(std::filesystem::is_empty(chain_dst));

    // 2. Extract Only must also reject & clean up symlink chain escape
    const auto ext_parent = tmp / "ext_parent_chain";
    std::filesystem::create_directories(ext_parent);
    const auto ext_res = UserAppStore::extract_only(chain_tar, ext_parent);
    assert(!ext_res.ok);
    assert(std::filesystem::is_empty(ext_parent));

    // 3. Symlink loop: x -> "y", y -> "x"
    const auto loop_tar = tmp / "sym_loop.tar.gz";
    build_tar_gz(loop_tar, {
        {"x", "", 0777, AE_IFLNK, "y", false},
        {"y", "", 0777, AE_IFLNK, "x", false},
    });
    const auto loop_dst = tmp / "loop_extract";
    std::filesystem::create_directories(loop_dst);
    const auto loop_res = SafeArchiveExtractor::extract_to_dir(loop_tar, loop_dst, false);
    assert(!loop_res.ok);
    assert(std::filesystem::is_empty(loop_dst));

    // 4. Forged icon_rel_path pointing to a symlink escaping final_dir (defense in depth)
    const auto icon_xdg = tmp / "icon_guard_xdg";
    const auto apps_root = icon_xdg / "tinexus" / "apps";
    std::filesystem::create_directories(apps_root);
    const auto outside_secret = apps_root / "secret.png";
    {
        std::ofstream sf(outside_secret);
        sf << "TOP_SECRET_OUTSIDE";
    }
    ::setenv("HOME", tmp.c_str(), 1);
    ::setenv("XDG_DATA_HOME", icon_xdg.c_str(), 1);

    const auto forged_tar = tmp / "forged_icon.tar.gz";
    const std::string fake_elf = "\x7f" "ELFfakebin";
    build_tar_gz(forged_tar, {
        {"bin/app", fake_elf, 0755, AE_IFREG, "", false},
        {"real.png", "OK_ICON", 0644, AE_IFREG, "", false},
    });
    // Also verify forged symlink icon_rel_path cannot be copied even if placed inside final_dir directly
    PackageInfo forged_info = AppPackageInspector::inspect(forged_tar);
    assert(forged_info.ok);
    // Replace icon_rel_path with a symlink target test via UserAppStore::copy helper scenario:
    // Use an AppImage-like direct symlink preview path (which goes through install_icon_for_app without final_dir)
    const auto sym_preview = tmp / "preview_link.png";
    std::error_code ec;
    std::filesystem::remove(sym_preview, ec);
    std::filesystem::create_symlink(outside_secret, sym_preview);
    forged_info.icon_rel_path.clear();
    forged_info.extracted_icon_preview_path = sym_preview;
    const auto ir = UserAppStore::install_user_package(forged_info);
    assert(ir.ok);
    assert(ir.record.icon_file.empty());
    UserAppStore::uninstall_user_app(ir.record.app_id);
}

void test_deb_install_protection_and_plan_verification() {
    DebPackageMeta not_inst;
    DebPackageMeta normal;
    normal.installed = true;
    normal.status = "install ok installed";
    normal.priority = "optional";
    normal.section = "utils";

    // Protected names blocked even when NOT installed
    assert(UserAppStore::evaluate_deb_install_protection("tinexus-core", not_inst).is_protected);
    assert(UserAppStore::evaluate_deb_install_protection("systemd", not_inst).is_protected);
    assert(UserAppStore::evaluate_deb_install_protection("apt", not_inst).is_protected);
    assert(UserAppStore::evaluate_deb_install_protection("sddm", not_inst).is_protected);

    // Installed Essential / Priority: required blocked even with harmless name
    DebPackageMeta ess = normal;
    ess.essential = true;
    assert(UserAppStore::evaluate_deb_install_protection("my-helper", ess).is_protected);
    DebPackageMeta req = normal;
    req.priority = "required";
    assert(UserAppStore::evaluate_deb_install_protection("my-helper", req).is_protected);

    // Normal third-party app allowed
    assert(!UserAppStore::evaluate_deb_install_protection("safe-demo", not_inst).is_protected);
    assert(!UserAppStore::evaluate_deb_install_protection("safe-demo", normal).is_protected);

    // apt-get -s install parser
    const auto ok_apt = UserAppStore::parse_apt_install_simulation_output(
        "safe-demo", 0, "Inst safe-demo (1.0.0 local-deb [all])\nConf safe-demo (1.0.0 local-deb [all])\n", "");
    assert(ok_apt.ok && !ok_apt.refused && !ok_apt.parse_error);
    assert(ok_apt.to_install == std::vector<std::string>({"safe-demo"}));

    const auto conflict_apt = UserAppStore::parse_apt_install_simulation_output(
        "conflict-pkg", 0,
        "The following packages will be REMOVED:\n  firefox\n"
        "Remv firefox [162.0.2~build1]\n"
        "Inst conflict-pkg (1.0.0 local-deb [all])\n", "");
    assert(!conflict_apt.ok && conflict_apt.refused);
    assert(conflict_apt.to_remove == std::vector<std::string>({"firefox"}));

    const auto down_apt = UserAppStore::parse_apt_install_simulation_output(
        "firefox", 0,
        "The following packages will be DOWNGRADED:\n  firefox\n"
        "Inst firefox [162.0.2~build1] (1.0.0 local-deb [all])\n", "");
    assert(!down_apt.ok && down_apt.refused);
    assert(down_apt.to_downgrade == std::vector<std::string>({"firefox"}));

    assert(UserAppStore::parse_apt_install_simulation_output("safe-demo", 100, "", "E: Broken").parse_error);
    assert(UserAppStore::parse_apt_install_simulation_output("safe-demo", 0, "0 upgraded, 0 newly installed\n", "").parse_error);
    const auto offline_apt = UserAppStore::parse_apt_install_simulation_output(
        "safe-demo", 100, "", "Err:1 http://archive.ubuntu.com/ubuntu resolute/main amd64 foo amd64 1.0\n  Temporary failure resolving 'archive.ubuntu.com'\n");
    assert(offline_apt.parse_error && offline_apt.refused);
    assert(offline_apt.reason.find("No connection to the server") != std::string::npos);

    // Cross-engine verification
    auto mock_prot = [](const std::string& p) -> ProtectionVerdict {
        if (p == "tinexus-core") return {true, "Tinexus platform package"};
        return {false, {}};
    };

    InstallPlanResult pk_ok;
    pk_ok.ok = true;
    pk_ok.to_install = {"safe-demo"};
    const auto merged_ok = UserAppStore::verify_and_merge_install_plans("safe-demo", ok_apt, pk_ok, mock_prot);
    assert(merged_ok.ok && !merged_ok.refused);

    // Engine disagreement must refuse
    InstallPlanResult pk_extra;
    pk_extra.ok = true;
    pk_extra.to_install = {"safe-demo", "extra-dep"};
    const auto merged_disagree = UserAppStore::verify_and_merge_install_plans("safe-demo", ok_apt, pk_extra, mock_prot);
    assert(!merged_disagree.ok && merged_disagree.refused);

    // Protected upgrade must refuse
    InstallPlanResult upg_prot;
    upg_prot.ok = true;
    upg_prot.to_upgrade = {"tinexus-core"};
    const auto merged_prot = UserAppStore::verify_and_merge_install_plans("safe-demo", upg_prot, upg_prot, mock_prot);
    assert(!merged_prot.ok && merged_prot.refused);

    // Removal or downgrade in either engine must refuse
    InstallPlanResult pk_rem;
    pk_rem.refused = true;
    pk_rem.to_install = {"safe-demo"};
    pk_rem.to_remove = {"firefox"};
    const auto merged_rem = UserAppStore::verify_and_merge_install_plans("safe-demo", ok_apt, pk_rem, mock_prot);
    assert(!merged_rem.ok && merged_rem.refused);
    assert(merged_rem.to_remove == std::vector<std::string>({"firefox"}));

    // Dependency policy: normal deps (xdg-utils, libnss3, libgtk-3-0t64) allowed for both install and upgrade;
    // Tinexus, essential, and OS core upgrades refused.
    DebPackageMeta lib_meta;
    lib_meta.installed = true;
    lib_meta.status = "install ok installed";
    lib_meta.priority = "optional";
    lib_meta.section = "libs";

    DebPackageMeta xdg_meta = lib_meta;
    xdg_meta.section = "utils";

    assert(!UserAppStore::evaluate_deb_dependency_protection("xdg-utils", xdg_meta, false).is_protected);
    assert(!UserAppStore::evaluate_deb_dependency_protection("xdg-utils", xdg_meta, true).is_protected);
    assert(!UserAppStore::evaluate_deb_dependency_protection("libnss3", lib_meta, false).is_protected);
    assert(!UserAppStore::evaluate_deb_dependency_protection("libnss3", lib_meta, true).is_protected);
    assert(!UserAppStore::evaluate_deb_dependency_protection("libgtk-3-0t64", lib_meta, true).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("tinexus-core", normal, false).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("tinexus-shell", normal, true).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("my-ess", ess, false).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("systemd", normal, true).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("libc6", lib_meta, true).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("apt", normal, true).is_protected);
    assert(UserAppStore::evaluate_deb_dependency_protection("sddm", normal, true).is_protected);

    InstallPlanResult dep_apt;
    dep_apt.ok = true;
    dep_apt.to_install = {"safe-demo", "xdg-utils"};
    dep_apt.to_upgrade = {"libnss3"};
    auto mock_dep_prot = [&](const std::string& p, bool is_upg) -> ProtectionVerdict {
        const DebPackageMeta& m = (p == "xdg-utils") ? xdg_meta : lib_meta;
        return UserAppStore::evaluate_deb_dependency_protection(p, m, is_upg);
    };
    const auto merged_deps = UserAppStore::verify_and_merge_install_plans("safe-demo", dep_apt, dep_apt, mock_prot, mock_dep_prot);
    assert(merged_deps.ok && !merged_deps.refused);

    // Empty (0-byte) and truncated .deb files report clear empty/incomplete error message
    {
        char dt[] = "/tmp/tnx-empty-deb-XXXXXX";
        char* dpath = ::mkdtemp(dt);
        assert(dpath != nullptr);
        const std::filesystem::path ddir(dpath);
        const auto zero_deb = ddir / "zero.deb";
        { std::ofstream z(zero_deb, std::ios::binary); }
        const auto zi = AppPackageInspector::inspect(zero_deb);
        assert(!zi.ok);
        assert(zi.error.find("empty") != std::string::npos);

        const auto trunc_deb = ddir / "truncated.deb";
        { std::ofstream tr(trunc_deb, std::ios::binary); tr << "!<ar"; }
        const auto ti = AppPackageInspector::inspect(trunc_deb);
        assert(!ti.ok);
        assert(ti.error.find("incomplete") != std::string::npos);
        std::error_code ec;
        std::filesystem::remove_all(ddir, ec);
    }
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
    test_metadata_and_icon_scoring_layouts(tmp);
    test_deb_metadata_and_old_record_enrichment(tmp);
    test_other_apps_protection_and_simulation(tmp);
    test_symlink_chain_loop_and_icon_guards(tmp);
    test_deb_install_protection_and_plan_verification();
    test_deb_version_gate();

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::puts("unit_test_app_installer_core: PASS");
    return 0;
}
