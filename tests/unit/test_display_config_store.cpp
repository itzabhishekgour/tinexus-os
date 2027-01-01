// SPDX-License-Identifier: GPL-2.0-or-later
#include "comp/output/display_config_store.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

int main() {
    using namespace tinexus::comp;
    const std::string dir = "/tmp/tinexus-disp-store-test-" + std::to_string(::getpid());
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    // 1. Stable IDs & order-independent profile keys
    const std::string id_a = DisplayConfigStore::make_stable_id("Acme", "Panel1", "S001", "eDP-1");
    const std::string id_b = DisplayConfigStore::make_stable_id("Vendor", "Mon2", "S002", "HDMI-A-1");
    const std::string id_c = DisplayConfigStore::make_stable_id("", "", "", "DP-2");
    CHECK(id_a == "edid:Acme:Panel1:S001");
    CHECK(id_c == "conn:DP-2");
    CHECK(DisplayConfigStore::make_profile_key({id_b, id_a}) ==
          DisplayConfigStore::make_profile_key({id_a, id_b}));

    // 2. Round-trip atomic save/load for 3 monitors
    DisplayConfigStore store;
    DisplayLayoutProfile p3{};
    p3.profile_key = DisplayConfigStore::make_profile_key({id_a, id_b, id_c});
    p3.projection_mode = 0;
    p3.entries = {
        {id_a, "eDP-1", true, false, 0, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
        {id_b, "HDMI-A-1", true, true, 1920, -120, 2560, 1440, 144000, 1.25f, 1, true, ""},
        {id_c, "DP-2", false, false, 4480, 0, 1920, 1080, 60000, 1.0f, 3, false, id_a},
    };
    store.upsert_profile(p3);
    const std::string disp_path = dir + "/displays.toml";
    CHECK(store.save_atomic(disp_path));

    DisplayConfigStore loaded;
    CHECK(loaded.load(disp_path));
    const auto* got = loaded.find_profile(p3.profile_key);
    CHECK(got != nullptr);
    CHECK(got->entries.size() == 3);
    CHECK(got->entries[1].primary && !got->entries[0].primary);
    CHECK(got->entries[1].x == 1920 && got->entries[1].y == -120);
    CHECK(got->entries[1].transform == 1 && got->entries[1].vrr);
    CHECK(std::fabs(got->entries[1].scale - 1.25f) < 0.01f);
    CHECK(!got->entries[2].enabled && got->entries[2].mirror_of == id_a);

    // 3. Safety invariant: never allow all outputs disabled or zero primaries
    std::vector<OutputProfileEntry> unsafe = {
        {id_a, "eDP-1", false, false, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
        {id_b, "HDMI-A-1", false, true, 1920, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
    };
    DisplayConfigStore::ensure_safe_layout(unsafe);
    CHECK(unsafe[0].enabled && unsafe[0].primary);
    CHECK(!unsafe[1].primary);

    // 4. Legacy settings.toml migration applies to primary only (not secondary)
    const std::string leg_path = dir + "/settings.toml";
    {
        std::ofstream out(leg_path);
        out << "resolution = \"1600x900\"\n";
        out << "refresh_mhz = 90000\n";
        out << "display_scale_idx = 2\n";
        out << "vrr_enabled = true\n";
        out << "[dock]\n";
        out << "resolution = \"999x999\"\n";
    }
    const auto leg = DisplayConfigStore::load_legacy_settings(leg_path);
    CHECK(leg.present && leg.width == 1600 && leg.height == 900);
    CHECK(leg.refresh_mhz == 90000 && std::fabs(leg.scale - 1.5f) < 0.01f && leg.vrr_enabled);
    const auto mig = loaded.build_migrated_profile("k", {
        {id_a, "eDP-1", true, true, 0, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
        {id_b, "HDMI-A-1", true, false, 1920, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
    }, leg);
    CHECK(mig.entries[0].width == 1600 && mig.entries[0].scale == 1.5f && mig.entries[0].vrr);
    CHECK(mig.entries[1].width == 1366 && mig.entries[1].scale == 1.0f && !mig.entries[1].vrr);

    // 5. Mirror aspect-ratio letterbox math
    auto lb_wide_to_sq = DisplayConfigStore::compute_mirror_letterbox(1920, 1080, 1280, 1024);
    CHECK(lb_wide_to_sq.x == 0 && lb_wide_to_sq.width == 1280);
    CHECK(lb_wide_to_sq.height == 720 && lb_wide_to_sq.y == 152);
    auto lb_sq_to_wide = DisplayConfigStore::compute_mirror_letterbox(1280, 1024, 1920, 1080);
    CHECK(lb_sq_to_wide.y == 0 && lb_sq_to_wide.height == 1080);
    CHECK(lb_sq_to_wide.width == 1350 && lb_sq_to_wide.x == 285);
    auto lb_port = DisplayConfigStore::compute_mirror_letterbox(1920, 1080, 1080, 1920);
    CHECK(lb_port.x == 0 && lb_port.width == 1080 && lb_port.height < 1920 && lb_port.y > 0);

    // 6. KI-066 unified DisplayProjectionMode normalization & legacy migration
    using tinexus::ipcd::protocol::DisplayProjectionMode;
    {
        DisplayLayoutProfile p_builtin_only{};
        p_builtin_only.profile_key = "single-builtin";
        p_builtin_only.projection_mode = static_cast<uint8_t>(DisplayProjectionMode::Single);
        p_builtin_only.entries = {
            {id_a, "eDP-1", true, true, 0, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
            {id_b, "HDMI-A-1", false, false, 1920, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        DisplayConfigStore::normalize_profile_projection(p_builtin_only);
        CHECK(p_builtin_only.projection_mode == static_cast<uint8_t>(DisplayProjectionMode::Single));
        CHECK(p_builtin_only.entries[0].enabled && !p_builtin_only.entries[1].enabled);

        DisplayLayoutProfile p_legacy3{};
        p_legacy3.profile_key = "legacy-3";
        p_legacy3.projection_mode = tinexus::ipcd::protocol::kLegacyProjectionBuiltInOnly;
        p_legacy3.entries = {
            {id_b, "HDMI-A-1", true, true, 0, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
            {id_a, "eDP-1", false, false, 1366, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
        };
        DisplayConfigStore::normalize_profile_projection(p_legacy3);
        CHECK(p_legacy3.projection_mode == static_cast<uint8_t>(DisplayProjectionMode::Single));
        CHECK(p_legacy3.entries[1].enabled && p_legacy3.entries[1].primary);
        CHECK(!p_legacy3.entries[0].enabled);

        DisplayLayoutProfile p_all_off{};
        p_all_off.profile_key = "all-off";
        p_all_off.projection_mode = static_cast<uint8_t>(DisplayProjectionMode::Single);
        p_all_off.entries = {
            {id_a, "eDP-1", false, false, 0, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
            {id_b, "HDMI-A-1", false, false, 1920, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        DisplayConfigStore::normalize_profile_projection(p_all_off);
        CHECK(p_all_off.entries[0].enabled || p_all_off.entries[1].enabled);

        DisplayLayoutProfile p_invalid{};
        p_invalid.profile_key = "invalid-mode";
        p_invalid.projection_mode = 99;
        p_invalid.entries = {
            {id_a, "eDP-1", true, true, 0, 0, 1920, 1080, 120000, 1.0f, 0, false, ""},
        };
        DisplayConfigStore::normalize_profile_projection(p_invalid);
        CHECK(p_invalid.projection_mode == static_cast<uint8_t>(DisplayProjectionMode::Extend));
    }

    // 7. Single-source-of-truth scale lookup & legacy settings.toml healing
    {
        auto sc_exact = loaded.find_output_scale(id_b, "HDMI-A-1", {id_a, id_b, id_c});
        CHECK(sc_exact.has_value() && std::fabs(*sc_exact - 1.25f) < 0.01f);
        auto sc_missing = loaded.find_output_scale("conn:DP-99", "DP-99");
        CHECK(!sc_missing.has_value());

        CHECK(DisplayConfigStore::nearest_scale_index(1.0f) == 0);
        CHECK(DisplayConfigStore::nearest_scale_index(1.25f) == 1);
        CHECK(DisplayConfigStore::nearest_scale_index(1.5f) == 2);
        CHECK(DisplayConfigStore::nearest_scale_index(2.0f) == 3);

        const std::string heal_path = dir + "/settings_heal.toml";
        {
            std::ofstream out(heal_path);
            out << "# keep comment\n"
                << "theme_mode = \"Light\"\n"
                << "display_scale_idx = 2\n"
                << "[wallpaper]\n"
                << "path = \"/usr/share/tinexus/wallpapers/test.png\"\n"
                << "[display]\n"
                << "scale = 1.5\n"
                << "resolution = \"auto\"\n"
                << "[dock]\n"
                << "dock_icon_size = 66\n";
        }
        // First call heals 1.5 (idx 2) -> 1.0 (idx 0)
        CHECK(DisplayConfigStore::sync_legacy_scale_in_settings(heal_path, 1.0f));
        {
            std::ifstream in(heal_path);
            std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            CHECK(body.find("# keep comment") != std::string::npos);
            CHECK(body.find("theme_mode = \"Light\"") != std::string::npos);
            CHECK(body.find("display_scale_idx = 0") != std::string::npos);
            CHECK(body.find("scale = 1\n") != std::string::npos);
            CHECK(body.find("dock_icon_size = 66") != std::string::npos);
            CHECK(body.find("display_scale_idx = 2") == std::string::npos);
        }
        // Second call is a no-op (zero rewrite)
        CHECK(!DisplayConfigStore::sync_legacy_scale_in_settings(heal_path, 1.0f));
        // Missing file returns false without creating it
        const std::string missing_path = dir + "/does_not_exist.toml";
        CHECK(!DisplayConfigStore::sync_legacy_scale_in_settings(missing_path, 1.0f));
        CHECK(!std::filesystem::exists(missing_path, ec));
    }

    // 8. Forced save failure must log failing step + errno and clean up .tmp
    {
        auto run_capturing_logs = [&](auto&& fn) -> std::string {
            const std::string log_path = dir + "/captured_log.txt";
            std::fflush(stdout);
            std::fflush(stderr);
            const int saved_out = ::dup(STDOUT_FILENO);
            const int saved_err = ::dup(STDERR_FILENO);
            const int lfd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            CHECK(saved_out >= 0 && saved_err >= 0 && lfd >= 0);
            ::dup2(lfd, STDOUT_FILENO);
            ::dup2(lfd, STDERR_FILENO);
            ::close(lfd);
            fn();
            std::fflush(stdout);
            std::fflush(stderr);
            ::dup2(saved_out, STDOUT_FILENO);
            ::dup2(saved_err, STDERR_FILENO);
            ::close(saved_out);
            ::close(saved_err);
            std::ifstream in(log_path);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };

        // 8a. Target path is a directory -> open/write/fchmod/fsync succeed, rename() fails with EISDIR (21)
        const std::string target_is_dir = dir + "/target_dir_displays.toml";
        std::filesystem::create_directories(target_is_dir, ec);
        bool ok = true;
        const std::string rename_logs = run_capturing_logs([&]() {
            ok = store.save_atomic(target_is_dir);
        });
        CHECK(!ok);
        CHECK(!std::filesystem::exists(target_is_dir + ".tmp", ec));
        if (rename_logs.find("rename") == std::string::npos ||
            rename_logs.find("errno=21") == std::string::npos) {
            std::fprintf(stderr, "FAIL: save_atomic() rename failure did not log step+errno. Got: '%s'\n",
                         rename_logs.c_str());
            std::filesystem::remove_all(dir, ec);
            return 1;
        }

        // 8b. sync_legacy_scale_in_settings() fails when settings.toml.tmp is a directory -> logs open + errno=21
        const std::string sync_fail_path = dir + "/settings_sync_fail.toml";
        {
            std::ofstream out(sync_fail_path);
            out << "display_scale_idx = 2\n[display]\nscale = 1.5\n";
        }
        std::filesystem::create_directories(sync_fail_path + ".tmp", ec);
        bool sync_ok = true;
        const std::string sync_logs = run_capturing_logs([&]() {
            sync_ok = DisplayConfigStore::sync_legacy_scale_in_settings(sync_fail_path, 1.0f);
        });
        CHECK(!sync_ok);
        if (sync_logs.find("open") == std::string::npos ||
            sync_logs.find("errno=21") == std::string::npos) {
            std::fprintf(stderr, "FAIL: sync_legacy_scale_in_settings() failure did not log step+errno. Got: '%s'\n",
                         sync_logs.c_str());
            std::filesystem::remove_all(dir, ec);
            return 1;
        }
        // Original settings file must remain untouched.
        {
            std::ifstream in(sync_fail_path);
            const std::string body((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            CHECK(body.find("display_scale_idx = 2") != std::string::npos);
        }
    }

    // 9. should_start_output_disabled(): generic saved profile check + safety invariant.
    {
        DisplayConfigStore start_store;
        DisplayLayoutProfile prof{};
        OutputProfileEntry a{};
        a.id = "id:alpha";
        a.connector = "out-a";
        a.enabled = true;
        a.primary = true;
        OutputProfileEntry b{};
        b.id = "id:beta";
        b.connector = "out-b";
        b.enabled = false;
        b.primary = false;
        prof.projection_mode = 2;
        prof.profile_key = DisplayConfigStore::make_profile_key({a.id, b.id});
        prof.entries = {a, b};
        start_store.upsert_profile(prof);

        // Existing enabled output + saved disabled second output -> start disabled.
        CHECK(start_store.should_start_output_disabled(b.id, b.connector, {a}));
        // Existing output NOT enabled -> safety invariant refuses to disable the new output.
        OutputProfileEntry a_off = a;
        a_off.enabled = false;
        CHECK(!start_store.should_start_output_disabled(b.id, b.connector, {a_off}));
        // First output alone -> never disabled.
        CHECK(!start_store.should_start_output_disabled(a.id, a.connector, {}));
        // Unknown display combination -> never disabled.
        CHECK(!start_store.should_start_output_disabled("id:gamma", "out-c", {a}));
        // Saved enabled output -> never disabled.
        CHECK(!start_store.should_start_output_disabled(a.id, a.connector, {b}));
    }

    // 10. resolve_non_overlapping_extend_layout(): universal nearest-edge snap.
    {
        auto overlaps = [](const OutputProfileEntry& a, const OutputProfileEntry& b) {
            auto lsize = [](const OutputProfileEntry& e) {
                const double sc = static_cast<double>(std::clamp(e.scale, 0.5f, 4.0f));
                int32_t lw = static_cast<int32_t>(std::lround(static_cast<double>(e.width) / sc));
                int32_t lh = static_cast<int32_t>(std::lround(static_cast<double>(e.height) / sc));
                if ((e.transform % 2) == 1) std::swap(lw, lh);
                return std::pair<int32_t, int32_t>{lw, lh};
            };
            const auto [aw, ah] = lsize(a);
            const auto [bw, bh] = lsize(b);
            return a.x < b.x + bw && a.x + aw > b.x && a.y < b.y + bh && a.y + ah > b.y;
        };

        // Exact x=-1197 overlap: 1366x768 left of 1920x1080 primary snaps to -1366,0 (169px shift).
        std::vector<OutputProfileEntry> left_ov = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, -1197, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(left_ov));
        CHECK(left_ov[0].x == 0 && left_ov[0].y == 0);
        CHECK(left_ov[1].x == -1366 && left_ov[1].y == 0);
        CHECK(!overlaps(left_ov[0], left_ov[1]));

        // Right-side overlap snaps flush right.
        std::vector<OutputProfileEntry> right_ov = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, 1500, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(right_ov));
        CHECK(right_ov[1].x == 1920 && right_ov[1].y == 0);

        // Top/bottom overlap snaps vertically when that is nearest.
        std::vector<OutputProfileEntry> top_ov = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, 300, -700, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(top_ov));
        CHECK(top_ov[1].x == 300 && top_ov[1].y == -768);

        // Scale + 90-degree transform: 2000x1000 @2x rotated 90deg -> logical 500x1000.
        std::vector<OutputProfileEntry> rot_ov = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, -400, 0, 2000, 1000, 60000, 2.0f, 1, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(rot_ov));
        CHECK(rot_ov[1].x == -500 && rot_ov[1].y == 0);
        CHECK(!overlaps(rot_ov[0], rot_ov[1]));

        // Exact (0,0) origin collision snaps right of primary.
        std::vector<OutputProfileEntry> same_origin = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, 0, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(same_origin));
        CHECK(same_origin[1].x == 1920 && same_origin[1].y == 0);

        // 3-output layout: valid second output stays untouched, third overlapping output snaps cleanly.
        std::vector<OutputProfileEntry> three = {
            {"id:a", "out-a", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:b", "out-b", true, false, 1920, 0, 1280, 720, 60000, 1.0f, 0, false, ""},
            {"id:c", "out-c", true, false, 3000, 0, 1280, 720, 60000, 1.0f, 0, false, ""},
        };
        CHECK(DisplayConfigStore::resolve_non_overlapping_extend_layout(three));
        CHECK(three[0].x == 0 && three[1].x == 1920);
        CHECK(!overlaps(three[0], three[1]) && !overlaps(three[0], three[2]) && !overlaps(three[1], three[2]));
        CHECK(three[2].x == 3200 && three[2].y == 0);

        // Mirror entries and disabled entries are ignored.
        std::vector<OutputProfileEntry> mir_and_off = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:m", "out-m", true, false, 0, 0, 1366, 768, 60000, 1.0f, 0, false, "id:p"},
            {"id:d", "out-d", false, false, 0, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(!DisplayConfigStore::resolve_non_overlapping_extend_layout(mir_and_off));
        CHECK(mir_and_off[1].x == 0 && mir_and_off[2].x == 0);

        // Already non-overlapping layout is a no-op.
        std::vector<OutputProfileEntry> clean = {
            {"id:p", "out-p", true, true, 0, 0, 1920, 1080, 60000, 1.0f, 0, false, ""},
            {"id:s", "out-s", true, false, -1366, 0, 1366, 768, 60000, 1.0f, 0, false, ""},
        };
        CHECK(!DisplayConfigStore::resolve_non_overlapping_extend_layout(clean));
    }

    std::filesystem::remove_all(dir, ec);
    std::printf("PASS: test_display_config_store\n");
    return 0;
}
