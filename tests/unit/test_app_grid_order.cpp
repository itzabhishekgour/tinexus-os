// SPDX-License-Identifier: Apache-2.0
#include <common/AppGridOrderStore.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, \
                         #expr);                                                    \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

int main() {
    using namespace tinexus::common::appgrid;
    namespace fs = std::filesystem;

    const fs::path tmp_dir =
        fs::temp_directory_path() / ("tinexus_test_appgrid_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir, ec);
    const fs::path order_path = tmp_dir / "app-grid-order.toml";

    // 1. Serialize + atomic save + load round-trip (with spaces, '&', quotes).
    AppGridOrder saved;
    saved.root_order = {"files.desktop", "browser.desktop", "settings.desktop",
                        "folder:Utilities", "folder:System & Admin"};
    saved.folder_orders["Utilities"] = {"calc.desktop", "editor.desktop", "notes.desktop"};
    saved.folder_orders["System & Admin"] = {"monitor.desktop", "about.desktop"};

    std::string err;
    CHECK(save_order_atomic(order_path, saved, &err));
    CHECK(fs::exists(order_path));

    AppGridOrder loaded;
    CHECK(load_order(order_path, loaded));
    CHECK(loaded.root_order == saved.root_order);
    CHECK(loaded.folder_orders.at("Utilities") == saved.folder_orders.at("Utilities"));
    CHECK(loaded.folder_orders.at("System & Admin") == saved.folder_orders.at("System & Admin"));

    // 2. Simulating missing/uninstalled app: skip on render, keep in saved order,
    //    then reinstall -> returns to exact original slot & folder.
    auto render_visible = [](const AppGridOrder& ord,
                             const std::vector<std::string>& installed) {
        std::vector<std::string> out;
        auto is_installed = [&](const std::string& id) {
            return std::find(installed.begin(), installed.end(), id) != installed.end();
        };
        for (const auto& key : ord.root_order) {
            if (key.starts_with("folder:")) {
                const std::string title = key.substr(7);
                auto it = ord.folder_orders.find(title);
                if (it == ord.folder_orders.end()) continue;
                std::string grp;
                for (const auto& id : it->second) {
                    if (is_installed(id)) {
                        if (!grp.empty()) grp += ",";
                        grp += id;
                    }
                }
                if (!grp.empty()) out.push_back("folder:" + title + "[" + grp + "]");
            } else if (is_installed(key)) {
                out.push_back(key);
            }
        }
        return out;
    };

    const auto without_browser_and_editor =
        render_visible(loaded, {"files.desktop", "settings.desktop",
                                "calc.desktop", "notes.desktop",
                                "monitor.desktop", "about.desktop"});
    CHECK((without_browser_and_editor == std::vector<std::string>{
        "files.desktop",
        "settings.desktop",
        "folder:Utilities[calc.desktop,notes.desktop]",
        "folder:System & Admin[monitor.desktop,about.desktop]"
    }));

    // Reinstall after simulated reboot (reload from disk).
    AppGridOrder reloaded;
    CHECK(load_order(order_path, reloaded));
    CHECK(find_saved_folder_for_app(reloaded, "editor.desktop") == "Utilities");
    const auto restored =
        render_visible(reloaded, {"files.desktop", "browser.desktop", "settings.desktop",
                                  "calc.desktop", "editor.desktop", "notes.desktop",
                                  "monitor.desktop", "about.desktop"});
    CHECK((restored == std::vector<std::string>{
        "files.desktop",
        "browser.desktop",
        "settings.desktop",
        "folder:Utilities[calc.desktop,editor.desktop,notes.desktop]",
        "folder:System & Admin[monitor.desktop,about.desktop]"
    }));

    // 3. Malformed TOML fails gracefully.
    AppGridOrder bad;
    CHECK(!parse_toml("not valid toml\nroot = [\"unterminated", bad));
    CHECK(!parse_toml("version = 1\n", bad));

    // 4. Duplicate entries deduplicated on parse.
    AppGridOrder dedup;
    CHECK(parse_toml("version = 1\nroot = [\"a.desktop\", \"b.desktop\", \"a.desktop\"]\n", dedup));
    CHECK((dedup.root_order == std::vector<std::string>{"a.desktop", "b.desktop"}));

    fs::remove_all(tmp_dir, ec);
    std::printf("PASS: test_app_grid_order\n");
    return 0;
}
