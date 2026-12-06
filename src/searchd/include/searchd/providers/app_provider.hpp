// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SEARCH_APP_PROVIDER_HPP
#define TINEXUS_SEARCH_APP_PROVIDER_HPP

#include "searchd/provider.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tinexus::searchd {

struct DesktopExecContext {
    std::vector<std::string> files;
    std::vector<std::string> urls;
    std::string icon;
    std::string name;
    std::string desktop_file;
};

class AppProvider : public ISearchProvider {
public:
    AppProvider() = default;

    std::string id() const override { return "apps"; }
    std::string displayName() const override { return "Applications"; }
    std::string iconName() const override { return "system-run"; }
    int priority() const override { return 1; }

    bool canHandle(const std::string& query) const override;
    std::vector<SearchResult> search(const std::string& query, size_t max_results) override;
    ActivationResult activate(const SearchResult& result) override;

    [[nodiscard]] static std::optional<std::vector<std::string>> parse_desktop_exec(
        std::string_view exec_line,
        const DesktopExecContext& ctx = {});
};

} // namespace tinexus::searchd

#endif // TINEXUS_SEARCH_APP_PROVIDER_HPP
