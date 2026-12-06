// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <fcntl.h>
#include <unistd.h>
#include "common/logger.hpp"
#include "guard/crypto_validator.hpp"
#include "serviced/daemon_spec.hpp"
#include "serviced/dep_graph.hpp"
#include "serviced/process_manager.hpp"
#include "serviced/event_journal.hpp"
#include "serviced/heartbeat_watchdog.hpp"
#include "serviced/install_handler.hpp"

void test_daemon_status_strings() {
    assert(tinexus::serviced::daemon_status_to_string(tinexus::serviced::DaemonStatus::Running) == "RUNNING");
    assert(tinexus::serviced::daemon_status_to_string(tinexus::serviced::DaemonStatus::Ready) == "READY");
    assert(tinexus::serviced::daemon_status_to_string(tinexus::serviced::DaemonStatus::Restarting) == "RESTARTING");
    std::cout << "[PASS] test_daemon_status_strings\n";
}

void test_dep_graph_topological_sort() {
    tinexus::serviced::DependencyGraph graph;

    tinexus::serviced::DaemonSpec ipcd;
    ipcd.id = "ipcd";
    graph.add_service(ipcd);

    tinexus::serviced::DaemonSpec searchd;
    searchd.id = "searchd";
    searchd.hard_dependencies = {"ipcd"};
    graph.add_service(searchd);

    tinexus::serviced::DaemonSpec launcher;
    launcher.id = "launcher";
    launcher.hard_dependencies = {"searchd"};
    graph.add_service(launcher);

    assert(!graph.has_cycle());

    auto startup = graph.get_startup_order();
    assert(startup.size() == 3);
    assert(startup[0] == "ipcd");
    assert(startup[1] == "searchd");
    assert(startup[2] == "launcher");

    auto shutdown = graph.get_shutdown_order();
    assert(shutdown.size() == 3);
    assert(shutdown[0] == "launcher");
    assert(shutdown[1] == "searchd");
    assert(shutdown[2] == "ipcd");

    std::cout << "[PASS] test_dep_graph_topological_sort\n";
}

void test_cycle_detection() {
    tinexus::serviced::DependencyGraph graph;

    tinexus::serviced::DaemonSpec service_a;
    service_a.id = "service_a";
    service_a.hard_dependencies = {"service_b"};
    graph.add_service(service_a);

    tinexus::serviced::DaemonSpec service_b;
    service_b.id = "service_b";
    service_b.hard_dependencies = {"service_a"};
    graph.add_service(service_b);

    assert(graph.has_cycle() == true);
    std::cout << "[PASS] test_cycle_detection\n";
}

void test_event_journal() {
    tinexus::serviced::EventJournal::instance().log_event("test_service", "STATE_CHANGE", "RUNNING");
    auto events = tinexus::serviced::EventJournal::instance().get_recent_events(10);
    assert(!events.empty());
    assert(events.back().service_id == "test_service");
    assert(events.back().event_type == "STATE_CHANGE");
    std::cout << "[PASS] test_event_journal\n";
}

void test_restart_allowlist() {
    tinexus::serviced::DependencyGraph graph;
    tinexus::serviced::DaemonSpec sess;
    sess.id = "session";
    sess.executable = "tinexus-session";
    sess.critical = true;
    graph.add_service(sess);

    tinexus::serviced::DaemonSpec searchd;
    searchd.id = "searchd";
    searchd.executable = "tinexus-searchd";
    searchd.critical = false;
    graph.add_service(searchd);

    tinexus::serviced::ProcessManager pm(graph);
    assert(!pm.is_restart_allowed("session"));
    assert(!pm.is_restart_allowed("comp"));
    assert(!pm.is_restart_allowed("unknown-svc"));
    assert(!pm.is_restart_allowed("../bad"));
    assert(!pm.is_restart_allowed(""));
    assert(pm.is_restart_allowed("searchd"));
    std::cout << "[PASS] test_restart_allowlist\n";
}

void test_txapp_install_uninstall_symmetry() {
    namespace fs = std::filesystem;
    const std::string sandbox = "/tmp/tinexus-txapp-test-" + std::to_string(::getpid());
    const std::string apps_dir = sandbox + "/apps";
    const std::string desktop_dir = sandbox + "/applications";
    const std::string priv_key = sandbox + "/root.key";
    const std::string pub_key = sandbox + "/root.pub";
    const std::string cache_file = sandbox + "/trust-overrides.conf";
    const std::string payload_path = sandbox + "/payload.bin";
    const std::string sig_out_path = sandbox + "/payload.sig";

    fs::remove_all(sandbox);
    fs::create_directories(apps_dir);
    fs::create_directories(desktop_dir);

    assert(tinexus::guard::CryptoValidator::generate_keypair(priv_key, pub_key));
    {
        std::ofstream p(payload_path, std::ios::binary);
        p << "tinexus-txapp-payload-v1";
    }
    assert(tinexus::guard::CryptoValidator::sign_payload(payload_path, priv_key, sig_out_path));
    std::vector<uint8_t> sig;
    {
        std::ifstream s(sig_out_path, std::ios::binary);
        sig.assign(std::istreambuf_iterator<char>(s), std::istreambuf_iterator<char>());
    }
    assert(sig.size() == 64);

    tinexus::serviced::InstallHandler installer;
    installer.configure_paths(apps_dir, desktop_dir, pub_key, cache_file);

    // Path normalization must match for both "demo.app" and "demo.app.txapp"
    const auto p_stem = installer.resolve_app_paths("demo.app");
    const auto p_suff = installer.resolve_app_paths("demo.app.txapp");
    assert(p_stem.bin_path == apps_dir + "/demo.app.txapp");
    assert(p_stem.sig_path == apps_dir + "/demo.app.txapp.sig");
    assert(p_stem.desktop_path == desktop_dir + "/tinexus-demo.app.desktop");
    assert(p_suff.bin_path == p_stem.bin_path);
    assert(p_suff.sig_path == p_stem.sig_path);
    assert(p_suff.desktop_path == p_stem.desktop_path);

    const int fd = ::open(payload_path.c_str(), O_RDONLY | O_CLOEXEC);
    assert(fd >= 0);
    assert(installer.handle_install_request("demo.app", fd, sig));
    assert(fs::exists(p_stem.bin_path));
    assert(fs::exists(p_stem.sig_path));

    {
        std::ofstream d(p_stem.desktop_path);
        d << "[Desktop Entry]\nName=Demo\n";
    }

    assert(installer.handle_uninstall_request("demo.app.txapp"));
    assert(!fs::exists(p_stem.bin_path));
    assert(!fs::exists(p_stem.sig_path));
    assert(!fs::exists(p_stem.desktop_path));

    fs::remove_all(sandbox);
    std::cout << "[PASS] test_txapp_install_uninstall_symmetry\n";
}

int main() {
    tinexus::log::set_component_name("unit_test_serviced");
    tinexus::log::info("Running unit test suite for tinexus-serviced...");

    test_daemon_status_strings();
    test_dep_graph_topological_sort();
    test_cycle_detection();
    test_event_journal();
    test_restart_allowlist();
    test_txapp_install_uninstall_symmetry();

    tinexus::log::info("All serviced unit tests passed successfully!");
    return 0;
}
