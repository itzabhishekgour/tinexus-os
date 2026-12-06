// SPDX-License-Identifier: GPL-2.0-or-later
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "tinexus/client.hpp"

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

namespace {

class TempUnixSocket {
public:
    TempUnixSocket() {
        m_path = "/tmp/tx_sdk_test_" + std::to_string(::getpid()) + ".sock";
        ::unlink(m_path.c_str());

        m_fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        TEST_CHECK(m_fd >= 0);

        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        TEST_CHECK(m_path.size() < sizeof(addr.sun_path));
        std::memcpy(addr.sun_path, m_path.c_str(), m_path.size() + 1);
        TEST_CHECK(::bind(m_fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0);
        TEST_CHECK(::listen(m_fd, 4) == 0);
    }

    ~TempUnixSocket() {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        ::unlink(m_path.c_str());
    }

    [[nodiscard]] const std::string& path() const noexcept { return m_path; }

private:
    int m_fd{-1};
    std::string m_path;
};

} // namespace

void test_sdk_client_connection() {
    tinexus::Client client;
    TEST_CHECK(!client.is_connected());

    // Offline endpoint must fail closed instead of faking success.
    auto missing_res = client.connect("/tmp/tinexus_nonexistent_sdk_socket_99999.sock");
    TEST_CHECK(missing_res.is_error());
    TEST_CHECK(!client.is_connected());

    // Real AF_UNIX listener must succeed.
    TempUnixSocket listener;
    auto conn_res = client.connect(listener.path());
    TEST_CHECK(conn_res.is_ok());
    TEST_CHECK(conn_res.value() == true);
    TEST_CHECK(client.is_connected());

    client.disconnect();
    TEST_CHECK(!client.is_connected());

    std::cout << "[PASS] test_sdk_client_connection\n";
}

void test_sdk_search_service() {
    tinexus::Client client;

    // Disconnected search calls must fail with ENOTCONN.
    auto disconnected_res = client.search().query("firefox");
    TEST_CHECK(disconnected_res.is_error());
    TEST_CHECK(disconnected_res.error().code == ENOTCONN);

    TempUnixSocket listener;
    TEST_CHECK(client.connect(listener.path()).is_ok());

    auto empty_res = client.search().query("");
    TEST_CHECK(empty_res.is_error());
    TEST_CHECK(empty_res.error().code == EINVAL);

    // Connected query reports ENOTSUP honestly until D-Bus search RPC is bound.
    auto res = client.search().query("firefox");
    TEST_CHECK(res.is_error());
    TEST_CHECK(res.error().code == ENOTSUP);

    auto fut = client.search().query_async("firefox");
    auto async_res = fut.get();
    TEST_CHECK(async_res.is_error());
    TEST_CHECK(async_res.error().code == ENOTSUP);

    std::cout << "[PASS] test_sdk_search_service (sync & async)\n";
}

void test_sdk_action_service() {
    tinexus::Client client;

    tinexus::ActionRequest req;
    req.type = tinexus::ActionType::AppLaunch;
    req.target = "/bin/true";

    auto disconnected_res = client.actions().execute(req);
    TEST_CHECK(disconnected_res.is_error());
    TEST_CHECK(disconnected_res.error().code == ENOTCONN);

    TempUnixSocket listener;
    TEST_CHECK(client.connect(listener.path()).is_ok());

    auto res = client.actions().execute(req);
    TEST_CHECK(res.is_error());
    TEST_CHECK(res.error().code == ENOTSUP);

    std::cout << "[PASS] test_sdk_action_service\n";
}

int main() {
    std::cout << "Running Developer SDK Unit Test Suite...\n";
    test_sdk_client_connection();
    test_sdk_search_service();
    test_sdk_action_service();
    std::cout << "All SDK unit tests passed 100%!\n";
    return 0;
}
