// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_SERVICED_INSTALL_HANDLER_HPP
#define TINEXUS_SERVICED_INSTALL_HANDLER_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <mutex>
#include <atomic>

namespace tinexus::serviced {

class InstallHandler {
public:
    struct AppPaths {
        std::string app_stem;
        std::string bin_path;
        std::string sig_path;
        std::string desktop_path;
    };

    static InstallHandler& instance() noexcept {
        static InstallHandler handler;
        return handler;
    }

    InstallHandler() = default;
    ~InstallHandler() = default;

    /**
     * @brief Processes an incoming INSTALL_REQUEST
     * @param app_name The requested application name (e.g., "com.example.app" or "com.example.app.txapp")
     * @param payload_fd The file descriptor containing the application payload
     * @param signature_bytes The 64-byte Ed25519 signature
     * @return true if installation succeeds, false otherwise
     */
    bool handle_install_request(const std::string& app_name, int payload_fd, const std::vector<uint8_t>& signature_bytes);
    bool handle_uninstall_request(const std::string& app_name);

    AppPaths resolve_app_paths(const std::string& app_name) const;
    void configure_paths(std::string apps_dir,
                         std::string desktop_dir,
                         std::string pub_key_path,
                         std::string trust_cache_path);

private:
    bool is_valid_app_name(const std::string& name) const;
    bool copy_fd_to_path(int fd, const std::string& target_path) const;

    std::string m_apps_dir{"/opt/tinexus-apps"};
    std::string m_desktop_dir{"/usr/share/applications"};
    std::string m_pub_key_path{"/etc/tinexus/keys/root.pub"};
    std::string m_trust_cache_path{"/var/lib/tinexus/trust-overrides.conf"};
    std::atomic<int> m_active_installs{0};
    const int MAX_CONCURRENT_INSTALLS = 3;
};

} // namespace tinexus::serviced

#endif // TINEXUS_SERVICED_INSTALL_HANDLER_HPP
