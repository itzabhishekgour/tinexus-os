// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cstdlib>
#include "session/session_manager.hpp"
#include "session/env_bootstrap.hpp"

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

using namespace tinexus::session;

int main() {
    std::cout << "[+] Running smoke_session_bootstrap test suite..." << std::endl;

    auto& sm = SessionManager::instance();
    TEST_CHECK(sm.state() == SessionState::Stopped);

    sm.transition_state(SessionState::Starting);
    TEST_CHECK(sm.state() == SessionState::Starting);

    sm.transition_state(SessionState::Authenticating);
    sm.transition_state(SessionState::Launching);
    sm.transition_state(SessionState::Running);
    TEST_CHECK(sm.state() == SessionState::Running);

    TEST_CHECK(EnvBootstrap::apply_environment() == true);
    const char* session_type = std::getenv("XDG_SESSION_TYPE");
    const char* current_desktop = std::getenv("XDG_CURRENT_DESKTOP");

    TEST_CHECK(session_type != nullptr && std::string(session_type) == "wayland");
    TEST_CHECK(current_desktop != nullptr && std::string(current_desktop) == "Tinexus:wlroots");

    std::cout << "[+] smoke_session_bootstrap: ALL ASSERTIONS PASSED (100%)" << std::endl;
    return 0;
}
