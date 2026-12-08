// SPDX-License-Identifier: GPL-2.0-or-later
#include <QCoreApplication>
#include <QFile>
#include <QXmlStreamReader>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "serviced/daemon_spec.hpp"
#include "serviced/dep_graph.hpp"
#include "serviced/process_manager.hpp"
#include "serviced/runtime_socket.hpp"

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

namespace {

void test_dbus_policy_xml() {
    QFile f(QStringLiteral(TINEXUS_SOURCE_DIR "/data/dbus/io.tinexus.shell.Supervisor.conf"));
    TEST_CHECK(f.open(QIODevice::ReadOnly | QIODevice::Text));

    QXmlStreamReader xml(&f);
    bool seen_busconfig = false;
    bool seen_user_tinexus = false;
    bool root_allow_own = false;
    bool root_allow_send = false;
    bool root_allow_recv = false;
    bool console_allow_own = false;
    bool console_send_supervisor = false;
    bool console_send_introspectable = false;
    bool console_send_properties = false;
    bool console_send_peer = false;
    bool console_allow_recv = false;
    bool default_seen = false;
    bool default_deny_own = false;
    bool default_deny_send = false;
    bool default_has_allow = false;

    const auto sup = QLatin1String("io.tinexus.shell.Supervisor");
    QString current_policy_kind;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.name();
            if (name == QLatin1String("busconfig")) {
                seen_busconfig = true;
            } else if (name == QLatin1String("policy")) {
                const auto attrs = xml.attributes();
                if (attrs.hasAttribute(QLatin1String("user"))) {
                    current_policy_kind = QStringLiteral("user:") + attrs.value(QLatin1String("user")).toString();
                    if (current_policy_kind == QLatin1String("user:tinexus")) {
                        seen_user_tinexus = true;
                    }
                } else if (attrs.hasAttribute(QLatin1String("at_console")) &&
                           attrs.value(QLatin1String("at_console")) == QLatin1String("true")) {
                    current_policy_kind = QStringLiteral("at_console");
                } else if (attrs.hasAttribute(QLatin1String("context"))) {
                    current_policy_kind = QStringLiteral("context:") + attrs.value(QLatin1String("context")).toString();
                    if (current_policy_kind == QLatin1String("context:default")) {
                        default_seen = true;
                    }
                } else {
                    current_policy_kind.clear();
                }
            } else if (name == QLatin1String("allow")) {
                const auto attrs = xml.attributes();
                const auto own_val = attrs.value(QLatin1String("own"));
                const auto send_val = attrs.value(QLatin1String("send_destination"));
                const auto iface_val = attrs.value(QLatin1String("send_interface"));
                const auto recv_val = attrs.value(QLatin1String("receive_sender"));

                if (current_policy_kind == QLatin1String("context:default")) {
                    default_has_allow = true;
                } else if (current_policy_kind == QLatin1String("user:root")) {
                    if (own_val == sup) root_allow_own = true;
                    if (send_val == sup) root_allow_send = true;
                    if (recv_val == sup) root_allow_recv = true;
                } else if (current_policy_kind == QLatin1String("at_console")) {
                    if (own_val == sup) console_allow_own = true;
                    if (send_val == sup) {
                        if (iface_val == sup) console_send_supervisor = true;
                        else if (iface_val == QLatin1String("org.freedesktop.DBus.Introspectable")) console_send_introspectable = true;
                        else if (iface_val == QLatin1String("org.freedesktop.DBus.Properties")) console_send_properties = true;
                        else if (iface_val == QLatin1String("org.freedesktop.DBus.Peer")) console_send_peer = true;
                    }
                    if (recv_val == sup) console_allow_recv = true;
                }
            } else if (name == QLatin1String("deny") &&
                       current_policy_kind == QLatin1String("context:default")) {
                const auto attrs = xml.attributes();
                if (attrs.value(QLatin1String("own")) == sup) {
                    default_deny_own = true;
                }
                if (attrs.value(QLatin1String("send_destination")) == sup) {
                    default_deny_send = true;
                }
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("policy")) {
            current_policy_kind.clear();
        }
    }

    TEST_CHECK(!xml.hasError());
    TEST_CHECK(seen_busconfig);
    TEST_CHECK(!seen_user_tinexus);
    TEST_CHECK(root_allow_own);
    TEST_CHECK(root_allow_send);
    TEST_CHECK(root_allow_recv);
    TEST_CHECK(!console_allow_own);
    TEST_CHECK(console_send_supervisor);
    TEST_CHECK(console_send_introspectable);
    TEST_CHECK(console_send_properties);
    TEST_CHECK(console_send_peer);
    TEST_CHECK(console_allow_recv);
    TEST_CHECK(default_seen);
    TEST_CHECK(default_deny_own);
    TEST_CHECK(default_deny_send);
    TEST_CHECK(!default_has_allow);
    std::cout << "[PASS] test_dbus_policy_xml\n";
}

void test_monitor_restart_control_socket() {
    namespace fs = std::filesystem;
    const char* prev_xdg = ::getenv("XDG_RUNTIME_DIR");
    const std::string saved_xdg = prev_xdg ? prev_xdg : "";
    const fs::path base = fs::temp_directory_path() / ("tx_sup_policy_test_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);
    ::setenv("XDG_RUNTIME_DIR", base.c_str(), 1);

    tinexus::serviced::DependencyGraph graph;
    tinexus::serviced::DaemonSpec critical_svc;
    critical_svc.id = "comp";
    critical_svc.executable = "/bin/true";
    critical_svc.critical = true;
    graph.add_service(critical_svc);

    tinexus::serviced::DaemonSpec restartable_svc;
    restartable_svc.id = "dock";
    restartable_svc.executable = "/bin/true";
    restartable_svc.critical = false;
    graph.add_service(restartable_svc);

    tinexus::serviced::ProcessManager pm(graph);
    tinexus::serviced::RuntimeControlSocket sock(pm);
    TEST_CHECK(sock.start());

    const fs::path sock_path = base / "tinexus" / "runtime.sock";
    struct stat st {};
    TEST_CHECK(::stat(sock_path.c_str(), &st) == 0);
    TEST_CHECK((st.st_mode & 0777) == 0600);

    int sv[2]{-1, -1};
    TEST_CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    TEST_CHECK(tinexus::serviced::RuntimeControlSocket::is_caller_authorized(sv[0], ::getuid()));

    sock.process_command(sv[0], "restart comp\n");
    sock.process_command(sv[0], "restart dock\n");
    char buf[512]{};
    const ssize_t n = ::read(sv[1], buf, sizeof(buf) - 1);
    TEST_CHECK(n > 0);
    const std::string reply(buf, static_cast<size_t>(n));
    TEST_CHECK(reply.find("ERR blocked_critical_service") != std::string::npos);
    TEST_CHECK(reply.find("OK restarted dock") != std::string::npos);

    ::close(sv[0]);
    ::close(sv[1]);
    sock.stop();
    pm.stop_all_services();

    fs::remove_all(base, ec);
    if (!saved_xdg.empty()) {
        ::setenv("XDG_RUNTIME_DIR", saved_xdg.c_str(), 1);
    } else {
        ::unsetenv("XDG_RUNTIME_DIR");
    }
    std::cout << "[PASS] test_monitor_restart_control_socket\n";
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    test_dbus_policy_xml();
    test_monitor_restart_control_socket();
    std::cout << "[PASS] unit_test_supervisor_policy\n";
    return 0;
}
