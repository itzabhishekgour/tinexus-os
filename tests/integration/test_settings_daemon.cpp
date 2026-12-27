// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cassert>
#include <cstdlib>
#include <atomic>
#include <chrono>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "common/logger.hpp"
#include "settings/config_store.hpp"
#include "settings/schema_validator.hpp"
#include "settings/settings_daemon.hpp"

void test_schema_validation() {
    assert(tinexus::settings::SchemaValidator::validate_theme("dark"));
    assert(tinexus::settings::SchemaValidator::validate_theme("light"));
    assert(!tinexus::settings::SchemaValidator::validate_theme("invalid_theme"));

    assert(tinexus::settings::SchemaValidator::validate_scale(1.25f));
    assert(!tinexus::settings::SchemaValidator::validate_scale(99.0f));

    std::cout << "[PASS] test_schema_validation\n";
}

void test_atomic_config_store() {
    auto config_path = std::filesystem::current_path() / "test_settings.toml";
    auto& store = tinexus::settings::ConfigStore::instance();

    assert(store.save_settings_atomic(config_path));
    assert(std::filesystem::exists(config_path));

    assert(store.load_settings(config_path));
    assert(store.get_settings().theme == "dark");
    assert(store.get_settings().wallpaper_dark_path == "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png");
    assert(store.get_settings().wallpaper_light_path == "/usr/share/tinexus/wallpapers/tinexus-glass-light.png");
    assert(store.get_settings().wallpaper_path == "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png");

    auto st = store.get_settings();
    st.theme = "light";
    store.update_settings(st);
    assert(store.save_settings_atomic(config_path));
    assert(store.load_settings(config_path));
    assert(store.get_settings().theme == "light");
    assert(store.get_settings().wallpaper_path == "/usr/share/tinexus/wallpapers/tinexus-glass-light.png");

    std::filesystem::remove(config_path);
    std::cout << "[PASS] test_atomic_config_store\n";
}

void test_settings_daemon_updates() {
    auto& daemon = tinexus::settings::SettingsDaemon::instance();
    auto config_path = std::filesystem::current_path() / "test_daemon_settings.toml";
    assert(daemon.initialize(config_path));

    assert(daemon.update_theme("light"));
    assert(tinexus::settings::ConfigStore::instance().get_settings().wallpaper_path ==
           "/usr/share/tinexus/wallpapers/tinexus-glass-light.png");
    assert(daemon.update_theme("dark"));
    assert(tinexus::settings::ConfigStore::instance().get_settings().wallpaper_path ==
           "/usr/share/tinexus/wallpapers/tinexus-glass-dark.png");
    assert(!daemon.update_theme("invalid_theme"));

    assert(daemon.update_scale(1.5f));
    assert(!daemon.update_scale(50.0f));

    std::filesystem::remove(config_path);
    std::cout << "[PASS] test_settings_daemon_updates\n";
}

void test_dock_display_options_migration() {
    auto require = [](bool cond, const char* msg) {
        if (!cond) {
            std::cerr << "[FAIL] test_dock_display_options_migration: " << msg << "\n";
            std::exit(1);
        }
    };
    auto& store = tinexus::settings::ConfigStore::instance();
    auto cfg = std::filesystem::current_path() / "test_dock_migration.toml";

    // Case 1: Fresh config (no dock keys) -> both ON by default
    {
        std::ofstream out(cfg);
        out << "[general]\ntheme = \"dark\"\n";
    }
    require(store.load_settings(cfg), "load fresh config");
    require(store.get_settings().dock_show_hover_title, "fresh hover title defaults true");
    require(store.get_settings().dock_show_running_indicators, "fresh running indicators defaults true");

    // Case 2: Legacy dock_show_indicators = false -> hover title stays OFF, running indicators come back ON
    {
        std::ofstream out(cfg);
        out << "[dock]\ndock_show_indicators = false\n";
    }
    require(store.load_settings(cfg), "load legacy config");
    require(!store.get_settings().dock_show_hover_title, "legacy off keeps hover title off");
    require(store.get_settings().dock_show_running_indicators, "legacy off restores running indicators on");

    // Case 3: Explicit new keys override legacy key cleanly
    {
        std::ofstream out(cfg);
        out << "[dock]\ndock_show_indicators = false\ndock_show_hover_title = true\ndock_show_running_indicators = false\n";
    }
    require(store.load_settings(cfg), "load explicit split config");
    require(store.get_settings().dock_show_hover_title, "explicit hover title true wins");
    require(!store.get_settings().dock_show_running_indicators, "explicit running indicators false wins");

    // Case 4: Round-trip atomic save keeps explicit keys
    require(store.save_settings_atomic(cfg), "save split config");
    require(store.load_settings(cfg), "reload split config");
    require(store.get_settings().dock_show_hover_title, "saved hover title stays true");
    require(!store.get_settings().dock_show_running_indicators, "saved running indicators stays false");

    std::filesystem::remove(cfg);
    std::filesystem::remove(cfg.string() + ".lock");
    std::cout << "[PASS] test_dock_display_options_migration\n";
}

namespace {

bool verify_snapshot_consistent(const tinexus::settings::PlatformSettings& st,
                                int& out_slot,
                                int& out_iter) {
    if (st.resolution.size() < 4 || st.resolution.front() != 'w') return false;
    const auto i_pos = st.resolution.find('i');
    if (i_pos == std::string::npos || i_pos <= 1 || i_pos + 1 >= st.resolution.size()) return false;
    int slot = -1;
    int iter = -1;
    try {
        slot = std::stoi(st.resolution.substr(1, i_pos - 1));
        iter = std::stoi(st.resolution.substr(i_pos + 1));
    } catch (...) {
        return false;
    }
    const int expected_refresh = 50000 + slot * 1000 + iter;
    const uint32_t expected_timeout = static_cast<uint32_t>(100 + slot * 100 + iter);
    if (st.refresh_mhz != expected_refresh) return false;
    if (st.screen_timeout_min != expected_timeout) return false;
    const std::string expected_theme = (slot % 2 == 0) ? "dark" : "light";
    if (st.theme != expected_theme) return false;
    out_slot = slot;
    out_iter = iter;
    return true;
}

void write_tagged_snapshot(tinexus::settings::ConfigStore& store,
                           int slot,
                           int iter) {
    auto st = store.generate_defaults();
    st.theme = (slot % 2 == 0) ? "dark" : "light";
    st.resolution = "w" + std::to_string(slot) + "i" + std::to_string(iter);
    st.refresh_mhz = 50000 + slot * 1000 + iter;
    st.screen_timeout_min = static_cast<uint32_t>(100 + slot * 100 + iter);
    store.update_settings(st);
}

void assert_no_temp_files(const std::filesystem::path& dir) {
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        const std::string name = entry.path().filename().string();
        if (name.find(".tmp") != std::string::npos) {
            std::cerr << "[FAIL] leftover temp file found: " << entry.path() << "\n";
            std::exit(1);
        }
    }
}

void test_concurrent_atomic_writers() {
    auto require = [](bool cond, const char* msg) {
        if (!cond) {
            std::cerr << "[FAIL] test_concurrent_atomic_writers: " << msg << "\n";
            std::exit(1);
        }
    };

    const auto tmp_dir = std::filesystem::temp_directory_path() /
                         ("tinexus-configstore-race-" + std::to_string(::getpid()));
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    require(std::filesystem::create_directories(tmp_dir, ec) && !ec, "create temp dir");
    const auto cfg = tmp_dir / "settings.toml";

    // Seed initial consistent snapshot before spawning readers/writers.
    {
        tinexus::settings::ConfigStore seed;
        write_tagged_snapshot(seed, 0, 0);
        require(seed.save_settings_atomic(cfg), "seed initial snapshot");
    }

    // 1. Multi-process concurrent writers + 1 concurrent reader
    constexpr int kProcs = 8;
    constexpr int kItersPerProc = 40;
    std::vector<pid_t> children;
    children.reserve(kProcs + 1);

    // Concurrent reader checking every load sees a complete, non-torn snapshot.
    pid_t reader_pid = ::fork();
    require(reader_pid >= 0, "fork reader");
    if (reader_pid == 0) {
        tinexus::settings::ConfigStore reader;
        int reads = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (reads < 200 && std::chrono::steady_clock::now() < deadline) {
            if (!reader.load_settings(cfg)) {
                _exit(2);
            }
            int s = -1, it = -1;
            if (!verify_snapshot_consistent(reader.get_settings(), s, it)) {
                _exit(3);
            }
            ++reads;
        }
        _exit(reads > 0 ? 0 : 4);
    }
    children.push_back(reader_pid);

    for (int p = 1; p <= kProcs; ++p) {
        pid_t pid = ::fork();
        require(pid >= 0, "fork writer");
        if (pid == 0) {
            tinexus::settings::ConfigStore proc_store;
            for (int i = 1; i <= kItersPerProc; ++i) {
                write_tagged_snapshot(proc_store, p, i);
                if (!proc_store.save_settings_atomic(cfg)) {
                    _exit(10 + (p & 7));
                }
            }
            _exit(0);
        }
        children.push_back(pid);
    }

    for (pid_t pid : children) {
        int status = 0;
        require(::waitpid(pid, &status, 0) == pid, "waitpid child");
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            std::cerr << "[FAIL] child pid=" << pid << " failed with status=" << status
                      << " exit=" << (WIFEXITED(status) ? WEXITSTATUS(status) : -1) << "\n";
            std::filesystem::remove_all(tmp_dir, ec);
            std::exit(1);
        }
    }

    assert_no_temp_files(tmp_dir);
    {
        tinexus::settings::ConfigStore check;
        require(check.load_settings(cfg), "load after multiprocess writes");
        int s = -1, it = -1;
        require(verify_snapshot_consistent(check.get_settings(), s, it),
                "consistent snapshot after multiprocess writes");
        require(s >= 1 && s <= kProcs && it >= 1 && it <= kItersPerProc,
                "snapshot written by a writer process");
    }

    // 2. Multi-thread concurrent writers within a single process
    constexpr int kThreads = 4;
    constexpr int kItersPerThread = 30;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 1; t <= kThreads; ++t) {
        threads.emplace_back([&cfg, &failures, t]() {
            tinexus::settings::ConfigStore thread_store;
            for (int i = 1; i <= kItersPerThread; ++i) {
                write_tagged_snapshot(thread_store, 100 + t, i);
                if (!thread_store.save_settings_atomic(cfg)) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }
    require(failures.load() == 0, "zero failures from multithread writers");
    assert_no_temp_files(tmp_dir);

    {
        tinexus::settings::ConfigStore check;
        require(check.load_settings(cfg), "load after multithread writes");
        int s = -1, it = -1;
        require(verify_snapshot_consistent(check.get_settings(), s, it),
                "consistent snapshot after multithread writes");
        require(s >= 101 && s <= 100 + kThreads && it >= 1 && it <= kItersPerThread,
                "snapshot written by a writer thread");
    }

    // 3. Verify permissions: config and lock file are never world-writable.
    struct stat cfg_st {};
    require(::stat(cfg.c_str(), &cfg_st) == 0, "stat config file");
    require((cfg_st.st_mode & S_IWOTH) == 0, "config file not world-writable");

    const std::string lock_path = cfg.string() + ".lock";
    struct stat lock_st {};
    require(::stat(lock_path.c_str(), &lock_st) == 0, "stat lock file");
    require((lock_st.st_mode & 0077) == 0, "lock file restricted to owner (0600)");

    std::filesystem::remove_all(tmp_dir, ec);
    std::cout << "[PASS] test_concurrent_atomic_writers\n";
}

} // namespace

int main() {
    tinexus::log::set_component_name("integration_test_settings");
    tinexus::log::info("Running Integration Test Suite for Settings Daemon (tinexus-settings)...");

    test_schema_validation();
    test_atomic_config_store();
    test_settings_daemon_updates();
    test_dock_display_options_migration();
    test_concurrent_atomic_writers();

    tinexus::log::info("All Settings Daemon integration tests passed 100%!");
    return 0;
}
