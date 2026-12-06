// SPDX-License-Identifier: GPL-2.0-or-later
#include "searchd/providers/app_provider.hpp"
#include "indexer/ram_snapshot.hpp"
#include "common/logger.hpp"
#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <stdlib.h>
#include <unistd.h>

namespace tinexus::searchd {

namespace {

bool is_unquoted_reserved_char(char ch) noexcept {
    switch (ch) {
        case ';':
        case '|':
        case '&':
        case '`':
        case '$':
        case '<':
        case '>':
        case '(':
        case ')':
        case '\'':
        case '*':
        case '?':
        case '~':
        case '#':
            return true;
        default:
            return false;
    }
}

void close_inherited_fds() noexcept {
    DIR* dir = ::opendir("/proc/self/fd");
    if (dir != nullptr) {
        const int dir_fd = ::dirfd(dir);
        struct dirent* entry = nullptr;
        while ((entry = ::readdir(dir)) != nullptr) {
            char* endptr = nullptr;
            long fd_val = std::strtol(entry->d_name, &endptr, 10);
            if (endptr != entry->d_name && *endptr == '\0' && fd_val > 2 && fd_val != dir_fd) {
                ::close(static_cast<int>(fd_val));
            }
        }
        ::closedir(dir);
        return;
    }
    const long max_fd = ::sysconf(_SC_OPEN_MAX);
    const int limit = (max_fd > 3 && max_fd < 65536) ? static_cast<int>(max_fd) : 1024;
    for (int fd = 3; fd < limit; ++fd) {
        ::close(fd);
    }
}

} // namespace

bool AppProvider::canHandle(const std::string& query) const {
    return true;
}

static bool contains_icase(std::string_view text, std::string_view query) {
    if (query.empty()) return true;
    auto it = std::search(
        text.begin(), text.end(),
        query.begin(), query.end(),
        [](unsigned char ch1, unsigned char ch2) { return std::tolower(ch1) == std::tolower(ch2); }
    );
    return it != text.end();
}

std::vector<SearchResult> AppProvider::search(const std::string& query, size_t max_results) {
    std::vector<SearchResult> results;
    size_t candidate_cap = max_results * 5;

    tinexus::indexer::RamSnapshot::instance().for_matching_entries(query, [&results, &query, candidate_cap](const tinexus::indexer::DesktopEntry& entry) {
        if (results.size() >= candidate_cap) return;

        if (!contains_icase(entry.name, query) && 
            !contains_icase(entry.exec, query) && 
            !contains_icase(entry.desktop_id, query) &&
            !contains_icase(entry.generic_name, query)) {
            return;
        }

        SearchResult res;
        res.id = "app:" + entry.desktop_id;
        res.type = "app";
        res.priority = 1;
        res.icon = entry.icon.empty() ? "application-x-executable" : entry.icon;
        res.title = entry.name;
        res.subtitle = entry.generic_name.empty() ? entry.exec : entry.generic_name;
        res.action = entry.exec;
        res.provider_id = "apps";

        results.push_back(std::move(res));
    });

    struct BuiltinApp { const char* name; const char* exec; const char* desc; };
    BuiltinApp builtins[] = {
        {"Tinexus Terminal", "tinexus-terminal", "Default Wayland Terminal"},
        {"Foot Terminal", "foot", "Wayland Lightweight Terminal Emulator"},
        {"Tinexus Settings", "tinexus-settings-ui", "System Configuration"},
        {"Files", "tinexus-files", "File Manager"},
        {"Lock Screen", "tinexus-lock", "Lock the session"},
        {"Screenshot", "tinexus-screenshot", "Capture screen"}
    };
    for (const auto& b : builtins) {
        if (contains_icase(b.name, query) || contains_icase(b.exec, query) || contains_icase(b.desc, query)) {
            SearchResult res;
            res.id = std::string("builtin:") + b.exec;
            res.type = "app";
            res.priority = 2;
            res.icon = "application-x-executable";
            res.title = b.name;
            res.subtitle = b.desc;
            res.action = b.exec;
            res.provider_id = "apps";
            results.push_back(std::move(res));
        }
    }

    return results;
}

std::optional<std::vector<std::string>> AppProvider::parse_desktop_exec(
    std::string_view exec_line,
    const DesktopExecContext& ctx) {
    if (exec_line.empty()) {
        return std::nullopt;
    }

    for (char raw_ch : exec_line) {
        const auto uch = static_cast<unsigned char>(raw_ch);
        if (uch == '\0' || uch == '\n' || uch == '\r' || (uch < 0x20 && uch != '\t') || uch == 0x7F) {
            return std::nullopt;
        }
    }

    // Pass 1: Tokenize per Desktop Entry Specification (spaces/tabs outside quotes, double quotes, backslash escapes).
    struct RawToken {
        std::string text;
        bool was_quoted{false};
    };
    std::vector<RawToken> raw_tokens;

    size_t i = 0;
    const size_t n = exec_line.size();
    while (i < n) {
        while (i < n && (exec_line[i] == ' ' || exec_line[i] == '\t')) {
            ++i;
        }
        if (i >= n) break;

        RawToken tok;
        bool in_quotes = false;
        while (i < n) {
            const char ch = exec_line[i];
            if (!in_quotes && (ch == ' ' || ch == '\t')) {
                break;
            }
            if (ch == '"') {
                in_quotes = !in_quotes;
                tok.was_quoted = true;
                ++i;
                continue;
            }
            if (in_quotes) {
                if (ch == '\\') {
                    if (i + 1 >= n) {
                        return std::nullopt;
                    }
                    const char next = exec_line[i + 1];
                    if (next == '"' || next == '`' || next == '$' || next == '\\') {
                        tok.text.push_back(next);
                        i += 2;
                        continue;
                    }
                    // Preserve other backslashes literally if needed (e.g. second pass) or reject malformed control
                    tok.text.push_back(next);
                    i += 2;
                    continue;
                }
                if (ch == '$' || ch == '`') {
                    // Per Desktop Entry spec, '$' and '`' inside double quotes must be escaped.
                    return std::nullopt;
                }
                tok.text.push_back(ch);
                ++i;
            } else {
                if (is_unquoted_reserved_char(ch)) {
                    return std::nullopt;
                }
                if (ch == '\\') {
                    if (i + 1 >= n) {
                        return std::nullopt;
                    }
                    tok.text.push_back(exec_line[i + 1]);
                    i += 2;
                    continue;
                }
                tok.text.push_back(ch);
                ++i;
            }
        }
        if (in_quotes) {
            return std::nullopt;
        }
        raw_tokens.push_back(std::move(tok));
    }

    if (raw_tokens.empty()) {
        return std::nullopt;
    }

    // Pass 2: Expand Desktop Entry field codes (%f, %F, %u, %U, %i, %c, %k, deprecated codes, and %%).
    std::vector<std::string> argv;
    argv.reserve(raw_tokens.size() + ctx.files.size() + ctx.urls.size());

    for (size_t idx = 0; idx < raw_tokens.size(); ++idx) {
        const auto& tok = raw_tokens[idx];
        // Executable name (argv[0]) must not contain field codes other than literal %%.
        if (tok.text == "%F" || tok.text == "%U") {
            if (idx == 0) return std::nullopt;
            const auto& items = (tok.text == "%F") ? ctx.files : ctx.urls;
            for (const auto& item : items) {
                if (!item.empty()) {
                    argv.push_back(item);
                }
            }
            continue;
        }
        if (tok.text == "%f" || tok.text == "%u") {
            if (idx == 0) return std::nullopt;
            const auto& items = (tok.text == "%f") ? ctx.files : ctx.urls;
            if (!items.empty() && !items.front().empty()) {
                argv.push_back(items.front());
            }
            continue;
        }
        if (tok.text == "%i") {
            if (idx == 0) return std::nullopt;
            if (!ctx.icon.empty()) {
                argv.emplace_back("--icon");
                argv.push_back(ctx.icon);
            }
            continue;
        }
        if (tok.text == "%c") {
            if (idx == 0) return std::nullopt;
            if (!ctx.name.empty()) {
                argv.push_back(ctx.name);
            }
            continue;
        }
        if (tok.text == "%k") {
            if (idx == 0) return std::nullopt;
            if (!ctx.desktop_file.empty()) {
                argv.push_back(ctx.desktop_file);
            }
            continue;
        }
        if (tok.text == "%d" || tok.text == "%D" || tok.text == "%n" ||
            tok.text == "%N" || tok.text == "%v" || tok.text == "%m") {
            if (idx == 0) return std::nullopt;
            continue;
        }

        std::string expanded;
        expanded.reserve(tok.text.size());
        bool has_field_code = false;
        for (size_t j = 0; j < tok.text.size(); ++j) {
            if (tok.text[j] == '%') {
                if (j + 1 >= tok.text.size()) {
                    return std::nullopt;
                }
                const char code = tok.text[j + 1];
                if (code == '%') {
                    expanded.push_back('%');
                    ++j;
                    continue;
                }
                has_field_code = true;
                if (idx == 0) {
                    return std::nullopt;
                }
                switch (code) {
                    case 'f':
                        if (!ctx.files.empty()) expanded += ctx.files.front();
                        break;
                    case 'u':
                        if (!ctx.urls.empty()) expanded += ctx.urls.front();
                        break;
                    case 'c':
                        expanded += ctx.name;
                        break;
                    case 'k':
                        expanded += ctx.desktop_file;
                        break;
                    case 'F':
                    case 'U':
                    case 'i':
                        // Per Desktop Entry spec, %F, %U, and %i must only appear as separate arguments.
                        return std::nullopt;
                    case 'd':
                    case 'D':
                    case 'n':
                    case 'N':
                    case 'v':
                    case 'm':
                        break;
                    default:
                        return std::nullopt;
                }
                ++j;
            } else {
                expanded.push_back(tok.text[j]);
            }
        }

        if (expanded.empty() && !tok.was_quoted && has_field_code) {
            continue;
        }
        if (idx == 0 && expanded.empty()) {
            return std::nullopt;
        }
        argv.push_back(std::move(expanded));
    }

    if (argv.empty() || argv[0].empty()) {
        return std::nullopt;
    }
    return argv;
}

ActivationResult AppProvider::activate(const SearchResult& result) {
    log::info("Launching application: {} ({})", result.title, result.action);

    DesktopExecContext ctx;
    ctx.icon = result.icon;
    ctx.name = result.title;

    auto argv_opt = parse_desktop_exec(result.action, ctx);
    if (!argv_opt.has_value() || argv_opt->empty()) {
        log::warn("Refused invalid/unsafe application Exec string: '{}'", result.action);
        return {ActivationStatus::Failed, "Invalid or unsafe Exec command", -1};
    }

    std::vector<std::string> argv_storage = std::move(*argv_opt);
    std::vector<char*> c_argv;
    c_argv.reserve(argv_storage.size() + 1);
    for (auto& arg : argv_storage) {
        c_argv.push_back(arg.data());
    }
    c_argv.push_back(nullptr);

    pid_t pid = ::fork();
    if (pid == 0) {
        ::setsid();
        close_inherited_fds();
        ::execvp(c_argv[0], c_argv.data());
        _exit(127);
    } else if (pid > 0) {
        return {ActivationStatus::Success, "Application launched", pid};
    }

    return {ActivationStatus::Failed, "Failed to fork process", -1};
}

} // namespace tinexus::searchd
