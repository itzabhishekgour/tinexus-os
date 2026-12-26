// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cassert>
#include <cstdlib>
#include <fstream>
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
    std::cout << "[PASS] test_dock_display_options_migration\n";
}

int main() {
    tinexus::log::set_component_name("integration_test_settings");
    tinexus::log::info("Running Integration Test Suite for Settings Daemon (tinexus-settings)...");

    test_schema_validation();
    test_atomic_config_store();
    test_settings_daemon_updates();
    test_dock_display_options_migration();

    tinexus::log::info("All Settings Daemon integration tests passed 100%!");
    return 0;
}
