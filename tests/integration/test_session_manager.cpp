// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdlib>
#include <iostream>
#include "common/logger.hpp"
#include "session/session_manager.hpp"
#include "session/env_bootstrap.hpp"
#include "session/autostart_parser.hpp"

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

void test_session_environment_bootstrap() {
    ::unsetenv("WAYLAND_DISPLAY");
    auto& env = tinexus::session::EnvironmentBootstrapper::instance();
    TEST_CHECK(env.bootstrap_environment());

    auto map = env.get_environment_map();
    TEST_CHECK(map["WAYLAND_DISPLAY"] == "wayland-0");
    TEST_CHECK(map["XDG_CURRENT_DESKTOP"] == "Tinexus:wlroots");
    TEST_CHECK(map["XDG_SESSION_TYPE"] == "wayland");

    std::cout << "[PASS] test_session_environment_bootstrap\n";
}

void test_session_autostart_parsing() {
    auto& autostart = tinexus::session::AutostartParser::instance();
    auto entries = autostart.parse_autostart_directory("/etc/xdg/autostart");
    TEST_CHECK(!entries.empty());

    size_t launched = autostart.launch_autostart_apps(entries);
    TEST_CHECK(launched >= 1);

    std::cout << "[PASS] test_session_autostart_parsing\n";
}

void test_session_lifecycle_transitions() {
    auto& session = tinexus::session::SessionManager::instance();
    TEST_CHECK(session.state() == tinexus::session::SessionState::Stopped);

    TEST_CHECK(session.start_session(true)); // Dry-run start
    TEST_CHECK(session.state() == tinexus::session::SessionState::Running);

    TEST_CHECK(session.stop_session());
    TEST_CHECK(session.state() == tinexus::session::SessionState::Stopped);

    std::cout << "[PASS] test_session_lifecycle_transitions\n";
}

int main() {
    tinexus::log::set_component_name("integration_test_session");
    tinexus::log::info("Running Integration Test Suite for Session Manager (tinexus-session)...");

    test_session_environment_bootstrap();
    test_session_autostart_parsing();
    test_session_lifecycle_transitions();

    tinexus::log::info("All Session Manager integration tests passed 100%!");
    return 0;
}
