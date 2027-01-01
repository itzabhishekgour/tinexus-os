// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <netdb.h>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

namespace tinexus::proxy {

inline constexpr const char* kManagedMarker = "# Managed by Tinexus Settings (tinexus-proxy-admin)";
inline constexpr const char* kDefaultUpdateHost = "apt.tinexus.in";

inline constexpr const char* kAptProxyPath = "/etc/apt/apt.conf.d/95-tinexus-proxy";
inline constexpr const char* kProfileProxyPath = "/etc/profile.d/95-tinexus-proxy.sh";
inline constexpr const char* kEnvironmentProxyPath = "/etc/environment.d/95-tinexus-proxy.conf";
inline constexpr const char* kStateProxyPath = "/etc/tinexus/proxy.conf";
inline constexpr const char* kTinexusSourcesPath = "/etc/apt/sources.list.d/tinexus.sources";

struct ProxyConfig {
    bool manual{false};
    std::string http_host;
    int http_port{0};
    std::string https_host;
    int https_port{0};
    std::vector<std::string> bypass;

    bool has_http() const { return !http_host.empty() && http_port > 0; }
    bool has_https() const { return !https_host.empty() && https_port > 0; }

    std::string bypass_csv() const {
        std::string out;
        for (size_t i = 0; i < bypass.size(); ++i) {
            if (i > 0) out += ',';
            out += bypass[i];
        }
        return out;
    }

    bool operator==(const ProxyConfig& o) const = default;
};

struct ManagedPaths {
    std::filesystem::path apt_conf{kAptProxyPath};
    std::filesystem::path profile_sh{kProfileProxyPath};
    std::filesystem::path env_conf{kEnvironmentProxyPath};
    std::filesystem::path state_conf{kStateProxyPath};

    std::vector<std::filesystem::path> all() const {
        return {apt_conf, profile_sh, env_conf, state_conf};
    }
};

struct ValidationResult {
    bool ok{false};
    std::string error;
    ProxyConfig config;
};

struct FileOpResult {
    bool ok{false};
    std::string error;
};

inline std::string trim_ascii(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
    return s.substr(b, e - b);
}

inline std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

inline bool has_control_or_unsafe_chars(const std::string& s) {
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7f) return true;
        if (c == '"' || c == '\'' || c == '\\' || c == '$' || c == '`' || c == ';' || c == '&' || c == '|') {
            return true;
        }
    }
    return false;
}

inline bool is_valid_ipv4(const std::string& s) {
    struct in_addr addr{};
    return ::inet_pton(AF_INET, s.c_str(), &addr) == 1;
}

inline bool is_valid_ipv6(const std::string& s) {
    struct in6_addr addr{};
    return ::inet_pton(AF_INET6, s.c_str(), &addr) == 1;
}

inline bool is_valid_rfc_hostname(const std::string& s) {
    if (s.empty() || s.size() > 253) return false;
    if (s.front() == '.' || s.back() == '.') return false;

    size_t start = 0;
    while (start < s.size()) {
        size_t dot = s.find('.', start);
        const size_t len = (dot == std::string::npos) ? (s.size() - start) : (dot - start);
        if (len == 0 || len > 63) return false;
        for (size_t i = 0; i < len; ++i) {
            const unsigned char c = static_cast<unsigned char>(s[start + i]);
            const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
            if (i == 0 || i + 1 == len) {
                if (!alnum) return false;
            } else {
                if (!alnum && c != '-') return false;
            }
        }
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return true;
}

// Validates an exact host or IPv4/IPv6 literal (optional outer [...] for IPv6 when allow_brackets=true).
// Rejects schemes, credentials (@), paths (/), CIDR (/prefix), wildcards (*), leading dots (.domain),
// whitespace, quotes, and control characters.
inline bool normalize_exact_host(const std::string& raw, bool allow_brackets, std::string& out_host, std::string& out_err) {
    std::string s = trim_ascii(raw);
    if (s.empty()) {
        out_err = "Host cannot be empty.";
        return false;
    }
    if (has_control_or_unsafe_chars(s)) {
        out_err = "Host contains invalid characters.";
        return false;
    }
    if (s.find("://") != std::string::npos) {
        out_err = "Enter only the host or IP address without http:// or https://.";
        return false;
    }
    if (s.find('@') != std::string::npos) {
        out_err = "Authenticated proxies (username/password) are not supported yet.";
        return false;
    }
    if (s.find('/') != std::string::npos) {
        out_err = "Paths and CIDR ranges (like /24) are not supported.";
        return false;
    }
    if (s.find('*') != std::string::npos) {
        out_err = "Wildcards (*) are not supported; enter exact hostnames or IP addresses.";
        return false;
    }
    if (s.front() == '.') {
        out_err = "Domain suffixes like .example.com are not supported; enter exact hostnames only.";
        return false;
    }
    if (s.find(' ') != std::string::npos || s.find('\t') != std::string::npos) {
        out_err = "Host cannot contain spaces.";
        return false;
    }

    if (s.front() == '[' || s.back() == ']') {
        if (!allow_brackets || s.size() < 3 || s.front() != '[' || s.back() != ']') {
            out_err = "Invalid bracketed IPv6 address.";
            return false;
        }
        s = s.substr(1, s.size() - 2);
        if (!is_valid_ipv6(s)) {
            out_err = "Invalid IPv6 address.";
            return false;
        }
        out_host = to_lower_ascii(s);
        return true;
    }

    if (s.find(':') != std::string::npos) {
        if (!is_valid_ipv6(s)) {
            out_err = "Enter a valid IPv6 address (put the port in the Port field).";
            return false;
        }
        out_host = to_lower_ascii(s);
        return true;
    }

    bool all_digits_and_dots = true;
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (!((c >= '0' && c <= '9') || c == '.')) {
            all_digits_and_dots = false;
            break;
        }
    }
    if (all_digits_and_dots) {
        if (!is_valid_ipv4(s)) {
            out_err = "Invalid IPv4 address.";
            return false;
        }
        out_host = s;
        return true;
    }

    if (!is_valid_rfc_hostname(s)) {
        out_err = "Invalid hostname. Use only exact hostnames (letters, digits, hyphens, dots) or IP addresses.";
        return false;
    }
    out_host = to_lower_ascii(s);
    return true;
}

inline bool parse_port(const std::string& raw, int& out_port, std::string& out_err) {
    std::string s = trim_ascii(raw);
    if (s.empty()) {
        out_err = "Port cannot be empty.";
        return false;
    }
    if (has_control_or_unsafe_chars(s) || s.size() > 5) {
        out_err = "Port must be a number between 1 and 65535.";
        return false;
    }
    int val = 0;
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < '0' || c > '9') {
            out_err = "Port must be a number between 1 and 65535.";
            return false;
        }
        val = val * 10 + (c - '0');
    }
    if (val < 1 || val > 65535) {
        out_err = "Port must be between 1 and 65535.";
        return false;
    }
    out_port = val;
    return true;
}

inline bool parse_bypass_csv(const std::string& raw, std::vector<std::string>& out_list, std::string& out_err) {
    out_list.clear();
    if (raw.find('\n') != std::string::npos || raw.find('\r') != std::string::npos || has_control_or_unsafe_chars(raw)) {
        out_err = "Bypass list contains invalid characters.";
        return false;
    }
    std::string trimmed = trim_ascii(raw);
    if (trimmed.empty()) return true;

    size_t start = 0;
    while (true) {
        size_t comma = trimmed.find(',', start);
        std::string tok = (comma == std::string::npos)
            ? trimmed.substr(start)
            : trimmed.substr(start, comma - start);
        tok = trim_ascii(tok);
        if (tok.empty()) {
            out_err = "Bypass list contains an empty entry (check extra commas).";
            return false;
        }
        std::string norm;
        std::string host_err;
        if (!normalize_exact_host(tok, false, norm, host_err)) {
            out_err = "Invalid bypass entry \"" + tok + "\": " + host_err;
            return false;
        }
        bool dup = false;
        for (const auto& existing : out_list) {
            if (existing == norm) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            if (out_list.size() >= 64) {
                out_err = "Bypass list supports at most 64 entries.";
                return false;
            }
            out_list.push_back(std::move(norm));
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return true;
}

inline ValidationResult validate_manual_inputs(const std::string& http_host_raw,
                                               const std::string& http_port_raw,
                                               const std::string& https_host_raw,
                                               const std::string& https_port_raw,
                                               const std::string& bypass_raw) {
    ValidationResult res;
    res.config.manual = true;

    const std::string hh = trim_ascii(http_host_raw);
    const std::string hp = trim_ascii(http_port_raw);
    const std::string sh = trim_ascii(https_host_raw);
    const std::string sp = trim_ascii(https_port_raw);

    if (hh.empty() != hp.empty()) {
        res.error = "Enter both HTTP host and HTTP port, or leave both empty.";
        return res;
    }
    if (sh.empty() != sp.empty()) {
        res.error = "Enter both HTTPS host and HTTPS port, or leave both empty.";
        return res;
    }
    if (hh.empty() && sh.empty()) {
        res.error = "Enter at least an HTTP or HTTPS proxy host and port.";
        return res;
    }

    if (!hh.empty()) {
        std::string err;
        if (!normalize_exact_host(hh, true, res.config.http_host, err)) {
            res.error = "HTTP proxy: " + err;
            return res;
        }
        if (!parse_port(hp, res.config.http_port, err)) {
            res.error = "HTTP proxy: " + err;
            return res;
        }
    }
    if (!sh.empty()) {
        std::string err;
        if (!normalize_exact_host(sh, true, res.config.https_host, err)) {
            res.error = "HTTPS proxy: " + err;
            return res;
        }
        if (!parse_port(sp, res.config.https_port, err)) {
            res.error = "HTTPS proxy: " + err;
            return res;
        }
    }

    std::string bypass_err;
    if (!parse_bypass_csv(bypass_raw, res.config.bypass, bypass_err)) {
        res.error = bypass_err;
        return res;
    }

    res.ok = true;
    return res;
}

inline std::string format_proxy_url(const std::string& host, int port) {
    if (host.empty() || port <= 0) return {};
    if (host.find(':') != std::string::npos) {
        return "http://[" + host + "]:" + std::to_string(port);
    }
    return "http://" + host + ":" + std::to_string(port);
}

inline constexpr const char* kAlwaysBypassHosts[] = {"localhost", "127.0.0.1", "::1"};

inline std::vector<std::string> effective_bypass_list(const ProxyConfig& cfg) {
    std::vector<std::string> out;
    out.reserve(3 + cfg.bypass.size());
    for (const char* req : kAlwaysBypassHosts) {
        out.emplace_back(req);
    }
    for (const auto& entry : cfg.bypass) {
        bool dup = false;
        for (const auto& existing : out) {
            if (existing == entry) {
                dup = true;
                break;
            }
        }
        if (!dup) out.push_back(entry);
    }
    return out;
}

inline std::string join_bypass_csv(const std::vector<std::string>& list) {
    std::string out;
    for (size_t i = 0; i < list.size(); ++i) {
        if (i > 0) out += ',';
        out += list[i];
    }
    return out;
}

inline std::string render_apt_conf(const ProxyConfig& cfg) {
    std::ostringstream out;
    out << kManagedMarker << "\n";
    if (cfg.has_http()) {
        out << "Acquire::http::Proxy \"" << format_proxy_url(cfg.http_host, cfg.http_port) << "\";\n";
    }
    if (cfg.has_https()) {
        out << "Acquire::https::Proxy \"" << format_proxy_url(cfg.https_host, cfg.https_port) << "\";\n";
    }
    for (const auto& entry : effective_bypass_list(cfg)) {
        if (entry.find(':') != std::string::npos) {
            // APT requires unbracketed, quoted IPv6 literals for per-host DIRECT rules.
            out << "Acquire::http::Proxy::\"" << entry << "\" \"DIRECT\";\n";
            out << "Acquire::https::Proxy::\"" << entry << "\" \"DIRECT\";\n";
        } else {
            out << "Acquire::http::Proxy::" << entry << " \"DIRECT\";\n";
            out << "Acquire::https::Proxy::" << entry << " \"DIRECT\";\n";
        }
    }
    return out.str();
}

inline std::string render_profile_sh(const ProxyConfig& cfg) {
    std::ostringstream out;
    out << kManagedMarker << "\n";
    if (cfg.has_http()) {
        const std::string u = format_proxy_url(cfg.http_host, cfg.http_port);
        out << "export http_proxy=\"" << u << "\"\n";
        out << "export HTTP_PROXY=\"" << u << "\"\n";
    }
    if (cfg.has_https()) {
        const std::string u = format_proxy_url(cfg.https_host, cfg.https_port);
        out << "export https_proxy=\"" << u << "\"\n";
        out << "export HTTPS_PROXY=\"" << u << "\"\n";
    }
    const std::string csv = join_bypass_csv(effective_bypass_list(cfg));
    out << "export no_proxy=\"" << csv << "\"\n";
    out << "export NO_PROXY=\"" << csv << "\"\n";
    return out.str();
}

inline std::string render_environment_conf(const ProxyConfig& cfg) {
    std::ostringstream out;
    out << kManagedMarker << "\n";
    if (cfg.has_http()) {
        const std::string u = format_proxy_url(cfg.http_host, cfg.http_port);
        out << "http_proxy=" << u << "\n";
        out << "HTTP_PROXY=" << u << "\n";
    }
    if (cfg.has_https()) {
        const std::string u = format_proxy_url(cfg.https_host, cfg.https_port);
        out << "https_proxy=" << u << "\n";
        out << "HTTPS_PROXY=" << u << "\n";
    }
    const std::string csv = join_bypass_csv(effective_bypass_list(cfg));
    out << "no_proxy=" << csv << "\n";
    out << "NO_PROXY=" << csv << "\n";
    return out.str();
}

inline std::string render_state_conf(const ProxyConfig& cfg) {
    std::ostringstream out;
    out << kManagedMarker << "\n";
    out << "MODE=" << (cfg.manual ? "manual" : "off") << "\n";
    out << "HTTP_HOST=" << cfg.http_host << "\n";
    out << "HTTP_PORT=" << (cfg.http_port > 0 ? std::to_string(cfg.http_port) : "") << "\n";
    out << "HTTPS_HOST=" << cfg.https_host << "\n";
    out << "HTTPS_PORT=" << (cfg.https_port > 0 ? std::to_string(cfg.https_port) : "") << "\n";
    out << "NO_PROXY=" << cfg.bypass_csv() << "\n";
    return out.str();
}

inline ProxyConfig load_state_conf(const std::filesystem::path& path = kStateProxyPath) {
    ProxyConfig cfg;
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        return cfg;
    }
    std::ifstream in(path);
    if (!in.is_open()) return cfg;

    std::string mode, hh, hp, sh, sp, np;
    std::string line;
    bool saw_marker = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == kManagedMarker) {
            saw_marker = true;
            continue;
        }
        if (line.empty() || line.front() == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_ascii(line.substr(0, eq));
        const std::string v = trim_ascii(line.substr(eq + 1));
        if (k == "MODE") mode = v;
        else if (k == "HTTP_HOST") hh = v;
        else if (k == "HTTP_PORT") hp = v;
        else if (k == "HTTPS_HOST") sh = v;
        else if (k == "HTTPS_PORT") sp = v;
        else if (k == "NO_PROXY") np = v;
    }
    if (!saw_marker || mode != "manual") return cfg;
    ValidationResult v = validate_manual_inputs(hh, hp, sh, sp, np);
    if (!v.ok) return cfg;
    return v.config;
}

inline std::string extract_host_from_uri(const std::string& uri_raw) {
    std::string u = trim_ascii(uri_raw);
    if (u.empty()) return {};
    const size_t scheme = u.find("://");
    if (scheme != std::string::npos) {
        u = u.substr(scheme + 3);
    }
    const size_t end = u.find_first_of("/?#");
    if (end != std::string::npos) {
        u = u.substr(0, end);
    }
    const size_t at = u.rfind('@');
    if (at != std::string::npos) {
        u = u.substr(at + 1);
    }
    if (u.empty()) return {};
    if (u.front() == '[') {
        const size_t close = u.find(']');
        if (close == std::string::npos) return {};
        u = u.substr(1, close - 1);
    } else {
        const size_t colon = u.find(':');
        if (colon != std::string::npos) {
            u = u.substr(0, colon);
        }
    }
    std::string norm;
    std::string err;
    if (!normalize_exact_host(u, false, norm, err)) return {};
    return norm;
}

inline std::string read_update_server_host(const std::filesystem::path& sources_path = kTinexusSourcesPath) {
    std::ifstream in(sources_path);
    if (!in.is_open()) return kDefaultUpdateHost;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim_ascii(line);
        if (t.rfind("URIs:", 0) == 0 || t.rfind("Uris:", 0) == 0) {
            std::string rest = trim_ascii(t.substr(5));
            const size_t sp = rest.find_first_of(" \t");
            if (sp != std::string::npos) rest = rest.substr(0, sp);
            const std::string host = extract_host_from_uri(rest);
            if (!host.empty()) return host;
        }
    }
    return kDefaultUpdateHost;
}

inline bool file_has_marker(const std::filesystem::path& path, bool& out_exists, bool& out_is_symlink, std::string& out_err) {
    out_exists = false;
    out_is_symlink = false;
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0) {
        if (errno == ENOENT) return false;
        out_err = "Failed to inspect " + path.string() + ": " + std::strerror(errno);
        return false;
    }
    out_exists = true;
    if (S_ISLNK(st.st_mode)) {
        out_is_symlink = true;
        out_err = "Refusing to modify symlink " + path.string();
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        out_err = "Refusing to modify non-regular file " + path.string();
        return false;
    }
    int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        out_err = "Failed to read " + path.string() + ": " + std::strerror(errno);
        return false;
    }
    std::string first_line;
    char buf[256];
    ssize_t n = ::read(fd, buf, sizeof(buf));
    ::close(fd);
    if (n > 0) {
        first_line.assign(buf, static_cast<size_t>(n));
        const size_t nl = first_line.find('\n');
        if (nl != std::string::npos) first_line.resize(nl);
        if (!first_line.empty() && first_line.back() == '\r') first_line.pop_back();
    }
    return first_line == kManagedMarker;
}

inline FileOpResult preflight_managed_path(const std::filesystem::path& path) {
    bool exists = false;
    bool is_symlink = false;
    std::string err;
    const bool marked = file_has_marker(path, exists, is_symlink, err);
    if (!err.empty()) return {false, err};
    if (exists && !marked) {
        return {false, "Refusing to touch unmanaged file (missing Tinexus marker): " + path.string()};
    }
    return {true, {}};
}

inline FileOpResult write_managed_file(const std::filesystem::path& path, const std::string& content) {
    const FileOpResult pre = preflight_managed_path(path);
    if (!pre.ok) return pre;

    std::error_code ec;
    const auto parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return {false, "Failed to create directory " + parent.string() + ": " + ec.message()};
        }
    }

    const std::string tmpl = path.string() + ".tinexus.XXXXXX";
    std::vector<char> tmpl_buf(tmpl.begin(), tmpl.end());
    tmpl_buf.push_back('\0');
    int fd = ::mkstemp(tmpl_buf.data());
    if (fd < 0) {
        return {false, "Failed to create temp file for " + path.string() + ": " + std::strerror(errno)};
    }
    const std::string tmp_path(tmpl_buf.data());

    auto cleanup_tmp = [&]() {
        if (fd >= 0) { ::close(fd); fd = -1; }
        ::unlink(tmp_path.c_str());
    };

    size_t off = 0;
    while (off < content.size()) {
        ssize_t n = ::write(fd, content.data() + off, content.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            cleanup_tmp();
            return {false, "Failed to write " + path.string() + ": " + std::strerror(e)};
        }
        off += static_cast<size_t>(n);
    }

    if (::fchmod(fd, 0644) != 0) {
        const int e = errno;
        cleanup_tmp();
        return {false, "Failed to chmod " + path.string() + ": " + std::strerror(e)};
    }
    if (::fsync(fd) != 0) {
        const int e = errno;
        cleanup_tmp();
        return {false, "Failed to fsync " + path.string() + ": " + std::strerror(e)};
    }
    if (::close(fd) != 0) {
        const int e = errno;
        fd = -1;
        ::unlink(tmp_path.c_str());
        return {false, "Failed to close " + path.string() + ": " + std::strerror(e)};
    }
    fd = -1;

    if (::rename(tmp_path.c_str(), path.c_str()) != 0) {
        const int e = errno;
        ::unlink(tmp_path.c_str());
        return {false, "Failed to rename into " + path.string() + ": " + std::strerror(e)};
    }
    return {true, {}};
}

inline FileOpResult remove_managed_file(const std::filesystem::path& path) {
    bool exists = false;
    bool is_symlink = false;
    std::string err;
    const bool marked = file_has_marker(path, exists, is_symlink, err);
    if (!err.empty()) return {false, err};
    if (!exists) return {true, {}};
    if (!marked) {
        return {false, "Refusing to delete unmanaged file (missing Tinexus marker): " + path.string()};
    }
    if (::unlink(path.c_str()) != 0 && errno != ENOENT) {
        return {false, "Failed to remove " + path.string() + ": " + std::strerror(errno)};
    }
    return {true, {}};
}

struct ManagedFileSnapshot {
    std::filesystem::path path;
    bool existed{false};
    std::string content;
};

inline FileOpResult snapshot_managed_file(const std::filesystem::path& path, ManagedFileSnapshot& out) {
    out.path = path;
    out.existed = false;
    out.content.clear();
    struct stat st{};
    if (::lstat(path.c_str(), &st) != 0) {
        if (errno == ENOENT) return {true, {}};
        return {false, "Cannot stat " + path.string() + ": " + std::strerror(errno)};
    }
    if (!S_ISREG(st.st_mode)) {
        return {false, "Refusing to snapshot non-regular file: " + path.string()};
    }
    int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return {false, "Cannot read " + path.string() + ": " + std::strerror(errno)};
    }
    out.existed = true;
    char buf[4096];
    ssize_t n = 0;
    while ((n = ::read(fd, buf, sizeof(buf))) > 0) {
        out.content.append(buf, static_cast<size_t>(n));
    }
    const int saved_errno = (n < 0) ? errno : 0;
    ::close(fd);
    if (saved_errno != 0) {
        return {false, "Failed reading " + path.string() + ": " + std::strerror(saved_errno)};
    }
    return {true, {}};
}

inline std::string rollback_managed_files(const std::vector<ManagedFileSnapshot>& modified) {
    std::string errs;
    for (auto it = modified.rbegin(); it != modified.rend(); ++it) {
        const FileOpResult rr = it->existed
            ? write_managed_file(it->path, it->content)
            : remove_managed_file(it->path);
        if (!rr.ok) {
            if (!errs.empty()) errs += "; ";
            errs += "rollback failed for " + it->path.string() + ": " + rr.error;
        }
    }
    return errs;
}

inline FileOpResult apply_manual_to_paths(const ProxyConfig& cfg, const ManagedPaths& paths) {
    // Preflight and snapshot all target files before writing any of them
    const std::array<std::pair<std::filesystem::path, std::string>, 4> targets = {{
        {paths.apt_conf, render_apt_conf(cfg)},
        {paths.profile_sh, render_profile_sh(cfg)},
        {paths.env_conf, render_environment_conf(cfg)},
        {paths.state_conf, render_state_conf(cfg)},
    }};
    std::vector<ManagedFileSnapshot> snapshots;
    snapshots.reserve(targets.size());
    for (const auto& [p, content] : targets) {
        (void)content;
        const FileOpResult pre = preflight_managed_path(p);
        if (!pre.ok) return pre;
        ManagedFileSnapshot snap;
        const FileOpResult sr = snapshot_managed_file(p, snap);
        if (!sr.ok) return sr;
        snapshots.push_back(std::move(snap));
    }

    std::vector<ManagedFileSnapshot> applied;
    applied.reserve(targets.size());
    for (size_t i = 0; i < targets.size(); ++i) {
        if (auto r = write_managed_file(targets[i].first, targets[i].second); !r.ok) {
            const std::string rb_err = rollback_managed_files(applied);
            if (!rb_err.empty()) {
                return {false, r.error + " (" + rb_err + ")"};
            }
            return r;
        }
        applied.push_back(std::move(snapshots[i]));
    }
    return {true, {}};
}

inline FileOpResult apply_off_to_paths(const ManagedPaths& paths) {
    // Preflight and snapshot all target files before deleting any of them
    const auto all_paths = paths.all();
    std::vector<ManagedFileSnapshot> snapshots;
    snapshots.reserve(all_paths.size());
    for (const auto& p : all_paths) {
        const FileOpResult pre = preflight_managed_path(p);
        if (!pre.ok) return pre;
        ManagedFileSnapshot snap;
        const FileOpResult sr = snapshot_managed_file(p, snap);
        if (!sr.ok) return sr;
        snapshots.push_back(std::move(snap));
    }

    std::vector<ManagedFileSnapshot> removed;
    removed.reserve(all_paths.size());
    for (size_t i = 0; i < all_paths.size(); ++i) {
        const FileOpResult r = remove_managed_file(all_paths[i]);
        if (!r.ok) {
            const std::string rb_err = rollback_managed_files(removed);
            if (!rb_err.empty()) {
                return {false, r.error + " (" + rb_err + ")"};
            }
            return r;
        }
        removed.push_back(std::move(snapshots[i]));
    }
    return {true, {}};
}

// Parses `busctl --system --json=short call org.freedesktop.PackageKit /org/freedesktop/PackageKit org.freedesktop.PackageKit GetTransactionList`
// Returns:  0 if idle (empty list), 1 if busy (at least one transaction path), -1 if unparseable.
inline int parse_packagekit_tx_list_json(const std::string& json) {
    const size_t data_pos = json.find("\"data\"");
    if (data_pos == std::string::npos) return -1;
    const size_t colon = json.find(':', data_pos + 6);
    if (colon == std::string::npos) return -1;
    const size_t outer_open = json.find('[', colon + 1);
    if (outer_open == std::string::npos) return -1;
    const size_t inner_open = json.find('[', outer_open + 1);
    if (inner_open == std::string::npos) return -1;
    const size_t inner_close = json.find(']', inner_open + 1);
    if (inner_close == std::string::npos) return -1;
    for (size_t i = inner_open + 1; i < inner_close; ++i) {
        const char c = json[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return 1; // Non-empty transaction array
        }
    }
    return 0;
}

enum class PackageKitRestartOutcome {
    NotRunning,
    Restarted,
    DeferredBusy,
    RestartFailed,
};

inline PackageKitRestartOutcome maybe_restart_packagekit(
    const std::function<bool()>& is_active_fn,
    const std::function<int()>& tx_list_state_fn,
    const std::function<bool()>& restart_fn,
    const std::function<void(int)>& sleep_ms_fn,
    int max_retries = 2,
    int wait_ms = 1000) {
    if (!is_active_fn()) return PackageKitRestartOutcome::NotRunning;

    for (int attempt = 0; attempt <= max_retries; ++attempt) {
        const int state = tx_list_state_fn();
        if (state == 0) {
            return restart_fn() ? PackageKitRestartOutcome::Restarted
                                : PackageKitRestartOutcome::RestartFailed;
        }
        if (attempt < max_retries) {
            sleep_ms_fn(wait_ms);
        }
    }
    return PackageKitRestartOutcome::DeferredBusy;
}

struct ProbeResult {
    bool ok{false};
    int http_status{0};
    std::string message;
};

namespace detail {

inline int connect_tcp_with_timeout(const std::string& host, int port, int timeout_ms, std::string& err) {
    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    const std::string port_str = std::to_string(port);
    struct addrinfo* res = nullptr;
    const int gai = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0) {
        err = "Could not resolve proxy host (" + std::string(::gai_strerror(gai)) + ")";
        return -1;
    }

    int last_errno = 0;
    for (struct addrinfo* rp = res; rp != nullptr; rp = rp->ai_next) {
        int fd = ::socket(rp->ai_family, rp->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, rp->ai_protocol);
        if (fd < 0) {
            last_errno = errno;
            continue;
        }
        const int rc = ::connect(fd, rp->ai_addr, rp->ai_addrlen);
        if (rc == 0) {
            ::freeaddrinfo(res);
            return fd;
        }
        if (errno != EINPROGRESS) {
            last_errno = errno;
            ::close(fd);
            continue;
        }
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLOUT;
        int pr = 0;
        do {
            pr = ::poll(&pfd, 1, timeout_ms);
        } while (pr < 0 && errno == EINTR);
        if (pr == 0) {
            last_errno = ETIMEDOUT;
            ::close(fd);
            continue;
        }
        if (pr < 0) {
            last_errno = errno;
            ::close(fd);
            continue;
        }
        int so_err = 0;
        socklen_t so_len = sizeof(so_err);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &so_len) == 0 && so_err == 0) {
            ::freeaddrinfo(res);
            return fd;
        }
        last_errno = (so_err != 0) ? so_err : errno;
        ::close(fd);
    }
    ::freeaddrinfo(res);
    if (last_errno == ETIMEDOUT) {
        err = "Connection timed out";
    } else if (last_errno == ECONNREFUSED) {
        err = "Connection refused";
    } else if (last_errno != 0) {
        err = std::strerror(last_errno);
    } else {
        err = "Could not connect to proxy";
    }
    return -1;
}

inline ProbeResult send_and_read_status(const std::string& proxy_host,
                                        int proxy_port,
                                        const std::string& request,
                                        const std::string& target_host,
                                        int timeout_ms) {
    std::string conn_err;
    const int fd = connect_tcp_with_timeout(proxy_host, proxy_port, timeout_ms, conn_err);
    if (fd < 0) {
        return {false, 0, conn_err};
    }

    size_t off = 0;
    while (off < request.size()) {
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLOUT;
        int pr = 0;
        do {
            pr = ::poll(&pfd, 1, timeout_ms);
        } while (pr < 0 && errno == EINTR);
        if (pr <= 0) {
            ::close(fd);
            return {false, 0, pr == 0 ? "Timed out sending request" : "Failed to send request"};
        }
        const ssize_t n = ::send(fd, request.data() + off, request.size() - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            const int e = errno;
            ::close(fd);
            return {false, 0, std::string("Send failed: ") + std::strerror(e)};
        }
        off += static_cast<size_t>(n);
    }

    std::string resp;
    resp.reserve(512);
    char buf[512];
    while (resp.find('\n') == std::string::npos && resp.size() < 4096) {
        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        int pr = 0;
        do {
            pr = ::poll(&pfd, 1, timeout_ms);
        } while (pr < 0 && errno == EINTR);
        if (pr <= 0) {
            ::close(fd);
            return {false, 0, pr == 0 ? "Timed out waiting for proxy response" : "Failed reading proxy response"};
        }
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            const int e = errno;
            ::close(fd);
            return {false, 0, std::string("Receive failed: ") + std::strerror(e)};
        }
        if (n == 0) break;
        resp.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);

    const size_t nl = resp.find('\n');
    std::string line = (nl == std::string::npos) ? resp : resp.substr(0, nl);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("HTTP/", 0) != 0) {
        return {false, 0, "Proxy returned an invalid response"};
    }
    const size_t sp = line.find(' ');
    if (sp == std::string::npos || sp + 3 >= line.size()) {
        return {false, 0, "Proxy returned a malformed status line"};
    }
    int code = 0;
    for (size_t i = 0; i < 3; ++i) {
        const unsigned char c = static_cast<unsigned char>(line[sp + 1 + i]);
        if (c < '0' || c > '9') return {false, 0, "Proxy returned an invalid status code"};
        code = code * 10 + (c - '0');
    }

    if (code >= 200 && code < 400) {
        return {true, code, "OK (" + std::to_string(code) + ")"};
    }
    if (code == 407) {
        return {false, code, "Auth required (407) — authenticated proxies are not supported yet"};
    }
    if (code == 403) {
        return {false, code, "Blocked by proxy (403) for " + target_host};
    }
    if (code >= 500) {
        return {false, code, "Proxy could not reach " + target_host + " (" + std::to_string(code) + ")"};
    }
    return {false, code, "Unexpected status (" + std::to_string(code) + ")"};
}

} // namespace detail

inline ProbeResult probe_http_proxy(const std::string& proxy_host,
                                    int proxy_port,
                                    const std::string& target_host,
                                    int target_port = 80,
                                    int timeout_ms = 5000) {
    const std::string host_hdr = (target_port == 80)
        ? target_host
        : (target_host + ":" + std::to_string(target_port));
    const std::string url = "http://" + host_hdr + "/";
    const std::string req = "GET " + url + " HTTP/1.1\r\n"
                            "Host: " + host_hdr + "\r\n"
                            "User-Agent: tinexus-proxy-test/1\r\n"
                            "Connection: close\r\n\r\n";
    return detail::send_and_read_status(proxy_host, proxy_port, req, target_host, timeout_ms);
}

inline ProbeResult probe_https_proxy(const std::string& proxy_host,
                                     int proxy_port,
                                     const std::string& target_host,
                                     int target_port = 443,
                                     int timeout_ms = 5000) {
    const std::string authority = target_host + ":" + std::to_string(target_port);
    const std::string req = "CONNECT " + authority + " HTTP/1.1\r\n"
                            "Host: " + authority + "\r\n"
                            "User-Agent: tinexus-proxy-test/1\r\n"
                            "Proxy-Connection: keep-alive\r\n\r\n";
    return detail::send_and_read_status(proxy_host, proxy_port, req, target_host, timeout_ms);
}

} // namespace tinexus::proxy
