// SPDX-License-Identifier: GPL-2.0-or-later
#include <iostream>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
#include "common/logger.hpp"
#include "common/DesktopEntryFilter.hpp"
#include "indexer/desktop_entry.hpp"
#include "indexer/ram_snapshot.hpp"
#include "searchd/normalizer.hpp"
#include "searchd/intent_detector.hpp"
#include "searchd/ranking_stage.hpp"
#include "searchd/providers/app_provider.hpp"
#include "searchd/providers/calculator_provider.hpp"
#include "searchd/providers/system_provider.hpp"
#include "searchd/provider_manager.hpp"
#include "searchd/session.hpp"

void test_desktop_parser_sanitize() {
    std::string raw_exec = "firefox %u %F --new-window";
    std::string sanitized = tinexus::indexer::DesktopParser::sanitize_exec(raw_exec);
    assert(sanitized == "firefox   --new-window" || sanitized == "firefox --new-window");
    std::cout << "[PASS] test_desktop_parser_sanitize\n";
}

void test_desktop_parser_filtering_and_blocklist() {
    namespace fs = std::filesystem;
    using tinexus::indexer::DesktopParser;

    const fs::path tmp_dir = fs::temp_directory_path() / ("tx_desktop_filter_test_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir, ec);

    auto write_desktop = [&](const std::string& filename, const std::string& body) -> fs::path {
        const fs::path p = tmp_dir / filename;
        std::ofstream ofs(p);
        ofs << body;
        return p;
    };

    // Valid visible Tinexus application (trimmed keys/values, OnlyShowIn matches Tinexus)
    const fs::path valid = write_desktop("sample-app.desktop",
        "[Desktop Entry]\n"
        "Type = Application \n"
        "Name = Sample Viewer\n"
        "Exec = /bin/true %U\n"
        "TryExec = /bin/true\n"
        "OnlyShowIn = GNOME; Tinexus ;\n"
        "NoDisplay = false\n"
        "Hidden = false\n");
    auto parsed_valid = DesktopParser::parse_file(valid);
    assert(parsed_valid.has_value());
    assert(parsed_valid->name == "Sample Viewer");
    assert(parsed_valid->exec == "/bin/true");

    // Whitespace-padded NoDisplay=true and Hidden=1 must be hidden
    assert(!DesktopParser::parse_file(write_desktop("nodisp.desktop",
        "[Desktop Entry]\nType=Application\nName=HiddenByNoDisplay\nExec=/bin/true\nNoDisplay = true \n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("hidden.desktop",
        "[Desktop Entry]\nType=Application\nName=HiddenByFlag\nExec=/bin/true\nHidden = 1\n")).has_value());

    // OnlyShowIn / NotShowIn / Type / TryExec enforcement
    assert(!DesktopParser::parse_file(write_desktop("other-de.desktop",
        "[Desktop Entry]\nType=Application\nName=KDEOnly\nExec=/bin/true\nOnlyShowIn=KDE;\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("not-tinexus.desktop",
        "[Desktop Entry]\nType=Application\nName=NotTinexus\nExec=/bin/true\nNotShowIn=Tinexus;\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("link.desktop",
        "[Desktop Entry]\nType=Link\nName=Docs\nExec=/bin/true\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("bad-tryexec.desktop",
        "[Desktop Entry]\nType=Application\nName=MissingBin\nExec=/bin/true\nTryExec=/nonexistent/tx_missing_bin\n")).has_value());

    // Blocklisted IDs and Exec binaries (e.g. restintray, tinexus-dock, platform services)
    assert(!DesktopParser::parse_file(write_desktop("restintray.desktop",
        "[Desktop Entry]\nType=Application\nName=RestInTray\nExec=/bin/true\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("tinexus-dock.desktop",
        "[Desktop Entry]\nType=Application\nName=Dock\nExec=/bin/true\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("custom-alias.desktop",
        "[Desktop Entry]\nType=Application\nName=Custom Tray\nExec=/usr/bin/tinexus-dock --tray\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("custom-polkit.desktop",
        "[Desktop Entry]\nType=Application\nName=Auth Agent\nExec=tinexus-polkit-agent\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("custom-name.desktop",
        "[Desktop Entry]\nType=Application\nName=restintray\nExec=/bin/true\n")).has_value());
    assert(!DesktopParser::parse_file(write_desktop("io.tinexus.shell.Dock.desktop",
        "[Desktop Entry]\nType=Application\nName=Dock Reverse DNS\nExec=/bin/true\n")).has_value());

    fs::remove_all(tmp_dir, ec);
    std::cout << "[PASS] test_desktop_parser_filtering_and_blocklist\n";
}

void test_query_normalizer() {
    auto norm = tinexus::searchd::QueryNormalizer::instance().normalize("  calc: 15 * 4  ");
    assert(norm.has_prefix == true);
    assert(norm.prefix_tag == "calc");
    assert(norm.clean_query == "15 * 4");

    auto alias_norm = tinexus::searchd::QueryNormalizer::instance().normalize("calc");
    assert(alias_norm.expanded_query == "calculator");

    auto browser_norm = tinexus::searchd::QueryNormalizer::instance().normalize("browser");
    assert(browser_norm.expanded_query == "web browser");
    std::cout << "[PASS] test_query_normalizer\n";
}

void test_intent_detector() {
    auto norm = tinexus::searchd::QueryNormalizer::instance().normalize("2 + 2");
    auto intent = tinexus::searchd::IntentDetector::instance().classify(norm);
    assert(intent.primary == tinexus::searchd::PrimaryIntent::Calculator);
    assert(intent.confidences["calc"] > 0.9f);
    std::cout << "[PASS] test_intent_detector\n";
}

void test_calculator_provider() {
    auto val = tinexus::searchd::CalculatorProvider::evaluate("15 * 4");
    assert(val.has_value());
    assert(std::abs(*val - 60.0) < 0.0001);

    auto val_div = tinexus::searchd::CalculatorProvider::evaluate("100 / 4");
    assert(val_div.has_value());
    assert(std::abs(*val_div - 25.0) < 0.0001);

    std::cout << "[PASS] test_calculator_provider\n";
}

void test_trigram_ranking() {
    float score1 = tinexus::searchd::RankingPipeline::calculate_trigram_score("firefox", "firefox web browser");
    assert(score1 > 0.4f);

    int lev = tinexus::searchd::RankingPipeline::calculate_levenshtein_distance("chrome", "chrom");
    assert(lev == 1);
    std::cout << "[PASS] test_trigram_ranking\n";
}

void test_search_pipeline() {
    tinexus::searchd::ProviderManager manager;
    manager.register_provider(std::make_shared<tinexus::searchd::CalculatorProvider>());
    manager.register_provider(std::make_shared<tinexus::searchd::SystemProvider>());

    tinexus::searchd::SearchSession session("sys: lock");
    auto norm = tinexus::searchd::QueryNormalizer::instance().normalize("sys: lock");
    auto results = manager.execute_search(norm, 6, session);

    assert(!results.empty());
    assert(results[0].title == "Lock Screen");

    session.complete();
    assert(session.total_latency_us() < 50000); // Must be < 50ms in test environment
    std::cout << "[PASS] test_search_pipeline\n";
}

void test_app_provider_exec_parser_and_activate() {
    using tinexus::searchd::AppProvider;
    using tinexus::searchd::DesktopExecContext;
    using tinexus::searchd::SearchResult;
    using tinexus::searchd::ActivationStatus;

    // 1. Valid quoted Exec= and Desktop Entry field codes (%f, %F, %u, %U, %i, %c, %k, %%)
    DesktopExecContext ctx;
    ctx.files = {"/home/user/My File.txt", "/tmp/second.txt"};
    ctx.urls = {"https://example.org/a?x=1", "https://example.org/b"};
    ctx.icon = "app-icon";
    ctx.name = "Example App";
    ctx.desktop_file = "/usr/share/applications/example.desktop";

    auto parsed = AppProvider::parse_desktop_exec(
        "\"/opt/My App/bin/app\" --title=\"Hello \\\"World\\\" 100%%\" %i %c %k %F --end",
        ctx);
    assert(parsed.has_value());
    assert((*parsed)[0] == "/opt/My App/bin/app");
    assert((*parsed)[1] == "--title=Hello \"World\" 100%");
    assert((*parsed)[2] == "--icon");
    assert((*parsed)[3] == "app-icon");
    assert((*parsed)[4] == "Example App");
    assert((*parsed)[5] == "/usr/share/applications/example.desktop");
    assert((*parsed)[6] == "/home/user/My File.txt");
    assert((*parsed)[7] == "/tmp/second.txt");
    assert((*parsed)[8] == "--end");

    // Inline %u and single-item %f with empty context omit standalone tokens cleanly
    auto no_files = AppProvider::parse_desktop_exec("viewer %f %U --flag");
    assert(no_files.has_value());
    assert(no_files->size() == 2);
    assert((*no_files)[0] == "viewer");
    assert((*no_files)[1] == "--flag");

    // Deprecated codes (%d %D %n %N %v %m) skipped cleanly
    auto deprecated = AppProvider::parse_desktop_exec("editor %d %D %n %N %v %m file.txt");
    assert(deprecated.has_value());
    assert(deprecated->size() == 2);
    assert((*deprecated)[1] == "file.txt");

    // 2. Malicious Exec/Action values must be rejected (no shell evaluation)
    const char* bad_execs[] = {
        "",
        "   ",
        "app; rm -rf /",
        "app | nc attacker 4444",
        "app $(id)",
        "app `id`",
        "app \"$(id)\"",
        "app \"`id`\"",
        "\"unterminated quote",
        "app trailing\\",
        "app\n/bin/sh",
        "app --arg\r\nfoo",
        "app %Z",
        "app --url=%U"
    };
    AppProvider provider;
    for (const char* bad : bad_execs) {
        assert(!AppProvider::parse_desktop_exec(bad).has_value());
        SearchResult sr;
        sr.title = "Malicious";
        sr.action = bad;
        auto act = provider.activate(sr);
        assert(act.status == ActivationStatus::Failed);
        assert(act.pid == -1);
    }

    // 3. Real direct execvp activation on harmless binary (/bin/true)
    SearchResult good;
    good.title = "True";
    good.action = "/bin/true %U";
    auto act_ok = provider.activate(good);
    assert(act_ok.status == ActivationStatus::Success);
    assert(act_ok.pid > 0);
    int st = 0;
    assert(::waitpid(act_ok.pid, &st, 0) == act_ok.pid);
    assert(WIFEXITED(st) && WEXITSTATUS(st) == 0);

    std::cout << "[PASS] test_app_provider_exec_parser_and_activate\n";
}

int main() {
    tinexus::log::set_component_name("unit_test_searchd");
    tinexus::log::info("Running unit test suite for tinexus-searchd and indexer...");

    test_desktop_parser_sanitize();
    test_desktop_parser_filtering_and_blocklist();
    test_query_normalizer();
    test_intent_detector();
    test_calculator_provider();
    test_trigram_ranking();
    test_search_pipeline();
    test_app_provider_exec_parser_and_activate();

    tinexus::log::info("All searchd unit tests passed successfully!");
    return 0;
}
