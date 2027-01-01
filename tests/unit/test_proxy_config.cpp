// SPDX-License-Identifier: GPL-2.0-or-later
#include "settings-ui/ProxyConfig.hpp"

#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace tinexus::proxy;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

std::string read_file_str(const fs::path& p) {
    std::ifstream in(p);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_raw_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << content;
}

void test_validation() {
    // Valid cases
    auto ok1 = validate_manual_inputs("proxy.campus.edu", "3128", "proxy.campus.edu", "3128", "localhost, 127.0.0.1, ::1, localhost");
    check(ok1.ok, "valid host/port/bypass accepted");
    check(ok1.config.http_host == "proxy.campus.edu" && ok1.config.http_port == 3128, "http parsed");
    check(ok1.config.https_host == "proxy.campus.edu" && ok1.config.https_port == 3128, "https parsed");
    check(ok1.config.bypass.size() == 3, "bypass deduplicated");
    check(ok1.config.bypass_csv() == "localhost,127.0.0.1,::1", "bypass csv canonical");

    auto ok2 = validate_manual_inputs("10.0.0.1", "8080", "", "", "");
    check(ok2.ok && ok2.config.has_http() && !ok2.config.has_https(), "http-only accepted");

    auto ok3 = validate_manual_inputs("", "", "[::1]", "3128", "");
    check(ok3.ok && ok3.config.https_host == "::1" && format_proxy_url(ok3.config.https_host, 3128) == "http://[::1]:3128", "bracketed ipv6 accepted & formatted");

    // Rejections
    check(!validate_manual_inputs("http://proxy.example.org", "3128", "", "", "").ok, "reject scheme");
    check(!validate_manual_inputs("user:pass@proxy.example.org", "3128", "", "", "").ok, "reject credentials");
    check(!validate_manual_inputs("proxy.example.org\nAcquire::http::Proxy \"evil\";", "3128", "", "", "").ok, "reject newline injection in host");
    check(!validate_manual_inputs("proxy.example.org\";evil", "3128", "", "", "").ok, "reject quote injection in host");
    check(!validate_manual_inputs("proxy.example.org$(id)", "3128", "", "", "").ok, "reject shell sub in host");
    check(!validate_manual_inputs("proxy.example.org", "0", "", "", "").ok, "reject port 0");
    check(!validate_manual_inputs("proxy.example.org", "65536", "", "", "").ok, "reject port 65536");
    check(!validate_manual_inputs("proxy.example.org", "3128a", "", "", "").ok, "reject non-numeric port");
    check(!validate_manual_inputs("proxy.example.org", "", "", "", "").ok, "reject missing port");
    check(!validate_manual_inputs("", "3128", "", "", "").ok, "reject missing host");
    check(!validate_manual_inputs("", "", "", "", "").ok, "reject both empty");
    check(!validate_manual_inputs("999.1.1.1", "3128", "", "", "").ok, "reject invalid ipv4");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", ".example.org").ok, "reject .domain suffix");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", "*.example.org").ok, "reject wildcard");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", "10.0.0.0/8").ok, "reject CIDR");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", "localhost\nEVIL=1").ok, "reject newline in bypass");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", "localhost,,127.0.0.1").ok, "reject empty bypass token");
    check(!validate_manual_inputs("proxy.example.org", "3128", "", "", "a.example.org/path").ok, "reject path in bypass");
}

void test_render_and_sources() {
    auto v = validate_manual_inputs("PROXY.Example.Org", "3128", "::1", "8443", "localhost, 10.0.0.5, ::1");
    check(v.ok, "render fixture valid");
    const std::string apt = render_apt_conf(v.config);
    check(apt.rfind(kManagedMarker, 0) == 0, "apt starts with marker");
    check(apt.find("Acquire::http::Proxy \"http://proxy.example.org:3128\";") != std::string::npos, "apt http proxy line");
    check(apt.find("Acquire::https::Proxy \"http://[::1]:8443\";") != std::string::npos, "apt https ipv6 proxy line");
    check(apt.find("Acquire::http::Proxy::localhost \"DIRECT\";") != std::string::npos, "apt http direct bypass");
    check(apt.find("Acquire::https::Proxy::\"::1\" \"DIRECT\";") != std::string::npos, "apt https ipv6 direct bypass (unbracketed quoted)");

    const std::string prof = render_profile_sh(v.config);
    check(prof.rfind(kManagedMarker, 0) == 0, "profile starts with marker");
    check(prof.find("export http_proxy=\"http://proxy.example.org:3128\"") != std::string::npos, "profile http_proxy");
    check(prof.find("export NO_PROXY=\"localhost,127.0.0.1,::1,10.0.0.5\"") != std::string::npos, "profile NO_PROXY includes mandatory defaults without duplicates");

    const std::string env = render_environment_conf(v.config);
    check(env.rfind(kManagedMarker, 0) == 0, "environment starts with marker");
    check(env.find("https_proxy=http://[::1]:8443") != std::string::npos, "environment https_proxy");
    check(env.find("no_proxy=localhost,127.0.0.1,::1,10.0.0.5") != std::string::npos, "environment no_proxy includes mandatory defaults without duplicates");

    // Empty bypass list must still always bypass localhost, 127.0.0.1, and ::1 in apt, profile, and environment
    auto ve = validate_manual_inputs("proxy.example.org", "3128", "proxy.example.org", "3128", "");
    check(ve.ok && ve.config.bypass.empty(), "empty bypass config valid");
    const std::string apt_empty = render_apt_conf(ve.config);
    check(apt_empty.find("Acquire::http::Proxy::localhost \"DIRECT\";") != std::string::npos, "empty bypass apt http localhost DIRECT");
    check(apt_empty.find("Acquire::https::Proxy::localhost \"DIRECT\";") != std::string::npos, "empty bypass apt https localhost DIRECT");
    check(apt_empty.find("Acquire::http::Proxy::127.0.0.1 \"DIRECT\";") != std::string::npos, "empty bypass apt http 127.0.0.1 DIRECT");
    check(apt_empty.find("Acquire::https::Proxy::127.0.0.1 \"DIRECT\";") != std::string::npos, "empty bypass apt https 127.0.0.1 DIRECT");
    check(apt_empty.find("Acquire::http::Proxy::\"::1\" \"DIRECT\";") != std::string::npos, "empty bypass apt http ::1 DIRECT");
    check(apt_empty.find("Acquire::https::Proxy::\"::1\" \"DIRECT\";") != std::string::npos, "empty bypass apt https ::1 DIRECT");
    const std::string prof_empty = render_profile_sh(ve.config);
    check(prof_empty.find("export no_proxy=\"localhost,127.0.0.1,::1\"") != std::string::npos, "empty bypass profile no_proxy");
    check(prof_empty.find("export NO_PROXY=\"localhost,127.0.0.1,::1\"") != std::string::npos, "empty bypass profile NO_PROXY");
    const std::string env_empty = render_environment_conf(ve.config);
    check(env_empty.find("no_proxy=localhost,127.0.0.1,::1") != std::string::npos, "empty bypass env no_proxy");
    check(env_empty.find("NO_PROXY=localhost,127.0.0.1,::1") != std::string::npos, "empty bypass env NO_PROXY");
    const std::string state_empty = render_state_conf(ve.config);
    check(state_empty.find("NO_PROXY=\n") != std::string::npos, "state conf preserves empty user bypass list");

    // Sources URI parsing
    fs::path tmp = fs::temp_directory_path() / ("tinexus-proxy-src-" + std::to_string(::getpid()));
    fs::create_directories(tmp);
    fs::path src = tmp / "tinexus.sources";
    write_raw_file(src, "Types: deb\nURIs: https://updates.example.org/repo/\nSuites: stable\n");
    check(read_update_server_host(src) == "updates.example.org", "parsed URIs host");
    check(read_update_server_host(tmp / "missing.sources") == kDefaultUpdateHost, "fallback host when missing");
    fs::remove_all(tmp);
}

void test_marker_guards() {
    fs::path tmp = fs::temp_directory_path() / ("tinexus-proxy-test-" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    ManagedPaths paths{
        tmp / "apt/95-tinexus-proxy",
        tmp / "profile/95-tinexus-proxy.sh",
        tmp / "env/95-tinexus-proxy.conf",
        tmp / "etc/proxy.conf",
    };

    auto v = validate_manual_inputs("proxy.example.org", "3128", "proxy.example.org", "3128", "localhost,127.0.0.1");
    check(v.ok, "marker test config valid");

    // 1. Refuse manual apply if ANY target lacks marker (and do not touch earlier files!)
    const std::string admin_content = "Acquire::http::Proxy \"http://admin-owned:8888\";\n";
    write_raw_file(paths.env_conf, admin_content);
    auto r1 = apply_manual_to_paths(v.config, paths);
    check(!r1.ok, "manual apply refuses unmanaged file without marker");
    check(!fs::exists(paths.apt_conf), "preflight prevented partial write to apt_conf");
    check(!fs::exists(paths.profile_sh), "preflight prevented partial write to profile_sh");
    check(read_file_str(paths.env_conf) == admin_content, "unmanaged file content untouched");

    // 2. Refuse off if ANY target lacks marker
    auto r2 = apply_off_to_paths(paths);
    check(!r2.ok, "off refuses to delete unmanaged file without marker");
    check(fs::exists(paths.env_conf), "unmanaged file still exists");
    fs::remove(paths.env_conf);

    // 3. Refuse symlink target
    fs::path victim = tmp / "victim.txt";
    write_raw_file(victim, std::string(kManagedMarker) + "\nKEEP\n");
    fs::create_directories(paths.apt_conf.parent_path());
    fs::create_symlink(victim, paths.apt_conf);
    auto r3 = apply_manual_to_paths(v.config, paths);
    check(!r3.ok, "manual apply refuses symlink");
    auto r4 = apply_off_to_paths(paths);
    check(!r4.ok, "off refuses symlink");
    check(fs::exists(victim), "symlink victim untouched");
    fs::remove(paths.apt_conf);

    // 4. Clean manual apply -> state reload -> mode 0644 -> clean off delete
    auto r5 = apply_manual_to_paths(v.config, paths);
    check(r5.ok, "clean manual apply succeeds");
    struct stat st{};
    check(::stat(paths.apt_conf.c_str(), &st) == 0 && (st.st_mode & 0777) == 0644, "file mode is 0644");
    auto loaded = load_state_conf(paths.state_conf);
    check(loaded == v.config, "state conf round-trip matches");

    auto r6 = apply_off_to_paths(paths);
    check(r6.ok, "clean off succeeds");
    for (const auto& p : paths.all()) {
        check(!fs::exists(p), "off removed managed file: " + p.string());
    }

    // 5. KI-086: mid-apply write failure (read-only parent dir on env_conf) must roll back earlier writes.
    // Test both fresh apply (new files removed) and overwrite (previous files restored verbatim).
    fs::create_directories(paths.env_conf.parent_path());
    if (::geteuid() != 0) {
        // 5a. Fresh apply rollback
        ::chmod(paths.env_conf.parent_path().c_str(), 0555);
        auto r7 = apply_manual_to_paths(v.config, paths);
        ::chmod(paths.env_conf.parent_path().c_str(), 0755);
        check(!r7.ok, "manual apply fails when env_conf dir is read-only");
        check(!fs::exists(paths.apt_conf), "KI-086 rollback removed partial apt_conf");
        check(!fs::exists(paths.profile_sh), "KI-086 rollback removed partial profile_sh");
        check(!fs::exists(paths.state_conf), "KI-086 state_conf untouched after rollback");

        // 5b. Overwrite rollback restores prior managed contents verbatim
        auto prev_v = validate_manual_inputs("old.example.org", "8080", "", "", "localhost");
        check(prev_v.ok, "previous config valid");
        check(apply_manual_to_paths(prev_v.config, paths).ok, "seed previous proxy config");
        const std::string prev_apt = read_file_str(paths.apt_conf);
        const std::string prev_prof = read_file_str(paths.profile_sh);
        const std::string prev_env = read_file_str(paths.env_conf);
        const std::string prev_state = read_file_str(paths.state_conf);

        ::chmod(paths.env_conf.parent_path().c_str(), 0555);
        auto r8 = apply_manual_to_paths(v.config, paths);
        ::chmod(paths.env_conf.parent_path().c_str(), 0755);
        check(!r8.ok, "overwrite apply fails when env_conf dir is read-only");
        check(read_file_str(paths.apt_conf) == prev_apt, "KI-086 rollback restored previous apt_conf");
        check(read_file_str(paths.profile_sh) == prev_prof, "KI-086 rollback restored previous profile_sh");
        check(read_file_str(paths.env_conf) == prev_env, "KI-086 env_conf preserved");
        check(read_file_str(paths.state_conf) == prev_state, "KI-086 state_conf preserved");
    }

    fs::remove_all(tmp);
}

void test_packagekit_deferral() {
    check(parse_packagekit_tx_list_json(R"({"type":"ao","data":[[]]})") == 0, "pk idle parsed as 0");
    check(parse_packagekit_tx_list_json(R"({"type":"ao","data":[["/42_abcd"]]})") == 1, "pk busy parsed as 1");
    check(parse_packagekit_tx_list_json("garbage") == -1, "pk garbage parsed as -1");

    // Busy transaction list -> MUST NOT restart
    int restarts = 0;
    int sleeps = 0;
    auto out1 = maybe_restart_packagekit(
        []() { return true; },
        []() { return 1; },
        [&]() { ++restarts; return true; },
        [&](int) { ++sleeps; },
        2, 10);
    check(out1 == PackageKitRestartOutcome::DeferredBusy, "busy pk defers restart");
    check(restarts == 0, "busy pk NEVER restarts service");
    check(sleeps == 2, "busy pk waited before deferring");

    // Busy once then idle -> restarts once
    restarts = 0;
    int call = 0;
    auto out2 = maybe_restart_packagekit(
        []() { return true; },
        [&]() { return (++call == 1) ? 1 : 0; },
        [&]() { ++restarts; return true; },
        [](int) {},
        2, 10);
    check(out2 == PackageKitRestartOutcome::Restarted, "busy->idle restarts");
    check(restarts == 1, "restarted exactly once");

    // Inactive -> does not restart
    restarts = 0;
    auto out3 = maybe_restart_packagekit(
        []() { return false; },
        []() { return 0; },
        [&]() { ++restarts; return true; },
        [](int) {});
    check(out3 == PackageKitRestartOutcome::NotRunning, "inactive pk skipped");
    check(restarts == 0, "inactive pk not restarted");

    // Unparseable busctl output -> conservative defer, 0 restarts
    restarts = 0;
    auto out4 = maybe_restart_packagekit(
        []() { return true; },
        []() { return -1; },
        [&]() { ++restarts; return true; },
        [](int) {},
        1, 1);
    check(out4 == PackageKitRestartOutcome::DeferredBusy, "unparseable pk defers conservatively");
    check(restarts == 0, "unparseable pk never restarts");
}

void test_loopback_proxy_probe() {
    int srv = ::socket(AF_INET, SOCK_STREAM, 0);
    check(srv >= 0, "loopback socket created");
    int opt = 1;
    ::setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    check(::bind(srv, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0, "loopback bind");
    socklen_t len = sizeof(addr);
    check(::getsockname(srv, reinterpret_cast<struct sockaddr*>(&addr), &len) == 0, "getsockname");
    const int port = ::ntohs(addr.sin_port);
    check(::listen(srv, 8) == 0, "listen");

    std::atomic<bool> stop{false};
    std::atomic<int> reply_mode{0}; // 0=200, 1=407
    std::thread th([&]() {
        while (!stop.load()) {
            struct pollfd pfd{srv, POLLIN, 0};
            if (::poll(&pfd, 1, 50) <= 0) continue;
            int c = ::accept(srv, nullptr, nullptr);
            if (c < 0) continue;
            char buf[1024];
            ssize_t n = ::recv(c, buf, sizeof(buf) - 1, 0);
            if (n > 0) {
                buf[n] = '\0';
                const std::string req(buf);
                std::string resp;
                if (reply_mode.load() == 1) {
                    resp = "HTTP/1.1 407 Proxy Authentication Required\r\nContent-Length: 0\r\n\r\n";
                } else if (req.rfind("CONNECT ", 0) == 0) {
                    resp = "HTTP/1.1 200 Connection Established\r\n\r\n";
                } else if (req.rfind("GET http://probe-target.test/", 0) == 0) {
                    resp = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK";
                } else {
                    resp = "HTTP/1.1 400 Bad Request\r\n\r\n";
                }
                ::send(c, resp.data(), resp.size(), MSG_NOSIGNAL);
            }
            ::close(c);
        }
    });

    auto r_http = probe_http_proxy("127.0.0.1", port, "probe-target.test", 80, 2000);
    check(r_http.ok && r_http.http_status == 200, "http probe 200 OK");

    auto r_https = probe_https_proxy("127.0.0.1", port, "probe-target.test", 443, 2000);
    check(r_https.ok && r_https.http_status == 200, "https CONNECT probe 200 OK");

    reply_mode.store(1);
    auto r_auth = probe_https_proxy("127.0.0.1", port, "probe-target.test", 443, 2000);
    check(!r_auth.ok && r_auth.http_status == 407 && r_auth.message.find("not supported") != std::string::npos, "407 reports auth unsupported");

    stop.store(true);
    th.join();
    ::close(srv);

    // Closed port -> connection refused error
    auto r_refused = probe_http_proxy("127.0.0.1", port, "probe-target.test", 80, 1000);
    check(!r_refused.ok && r_refused.message.find("refused") != std::string::npos, "closed port reports refused");
}

} // namespace

int main() {
    test_validation();
    test_render_and_sources();
    test_marker_guards();
    test_packagekit_deferral();
    test_loopback_proxy_probe();

    if (g_failures > 0) {
        std::cerr << g_failures << " test check(s) FAILED.\n";
        return 1;
    }
    std::cout << "All proxy config, marker, PackageKit deferral, and probe tests PASSED.\n";
    return 0;
}
