// SPDX-License-Identifier: GPL-2.0-or-later
#include "PrivacyController.hpp"
#include <guard/crypto_validator.hpp>
#include <QVariantMap>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>
#include <fcntl.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace tinexus::settings_ui {

namespace {
constexpr const char* kTrustOverridesPath = "/var/lib/tinexus/trust-overrides.conf";
constexpr const char* kRootPubKeyPath     = "/etc/tinexus/keys/root.pub";
constexpr const char* kAppsDir            = "/opt/tinexus-apps";

std::vector<std::string> read_trusted_hashes() {
    std::vector<std::string> out;
    std::ifstream file(kTrustOverridesPath);
    if (!file.is_open()) return out;
    std::string line;
    while (std::getline(file, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty() && std::find(out.begin(), out.end(), line) == out.end()) {
            out.push_back(line);
        }
    }
    return out;
}

bool write_trusted_hashes_atomic(const std::vector<std::string>& hashes) {
    try {
        std::error_code ec;
        fs::create_directories(fs::path(kTrustOverridesPath).parent_path(), ec);
        const std::string tmpPath = std::string(kTrustOverridesPath) + ".tmp";
        {
            std::ofstream out(tmpPath, std::ios::trunc);
            if (!out.is_open()) return false;
            for (const auto& h : hashes) {
                out << h << "\n";
            }
            out.flush();
            if (out.fail()) return false;
        }
        const int fd = ::open(tmpPath.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            ::fsync(fd);
            ::close(fd);
        }
        fs::rename(tmpPath, kTrustOverridesPath, ec);
        return !ec;
    } catch (...) {
        return false;
    }
}

std::vector<uint8_t> read_sig(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}
} // namespace

PrivacyController::PrivacyController(QObject* parent)
    : QObject(parent)
{
    rescanApps();
}

void PrivacyController::rescanApps() {
    m_unverifiedApps.clear();
    m_auditedAppsCount = 0;

    std::error_code ec;
    m_rootKeyPresent = fs::exists(kRootPubKeyPath, ec);
    const auto trustedHashes = read_trusted_hashes();
    m_trustedOverridesCount = static_cast<int>(trustedHashes.size());

    try {
        if (fs::exists(kAppsDir, ec)) {
            for (const auto& entry : fs::directory_iterator(kAppsDir, ec)) {
                if (!entry.is_regular_file()) continue;
                const std::string path_str = entry.path().string();
                if (path_str.ends_with(".sig")) continue;

                const int fd = ::open(path_str.c_str(), O_RDONLY | O_CLOEXEC);
                if (fd < 0) continue;

                ++m_auditedAppsCount;
                const std::string hash = tinexus::guard::CryptoValidator::compute_sha256_fd(fd);
                const bool is_trusted =
                    (std::find(trustedHashes.begin(), trustedHashes.end(), hash) != trustedHashes.end());

                if (!is_trusted) {
                    const std::string sig_path = path_str + ".sig";
                    const auto sig_bytes = read_sig(sig_path);
                    bool sig_valid = false;
                    if (!sig_bytes.empty() && m_rootKeyPresent) {
                        sig_valid = tinexus::guard::CryptoValidator::verify_signature_fd(
                            fd, sig_bytes, kRootPubKeyPath);
                    }

                    if (!sig_valid) {
                        QVariantMap map;
                        map[QStringLiteral("name")] = QString::fromStdString(entry.path().filename().string());
                        map[QStringLiteral("path")] = QString::fromStdString(path_str);
                        map[QStringLiteral("hash")] = QString::fromStdString(hash);
                        map[QStringLiteral("reason")] = sig_bytes.empty()
                            ? QStringLiteral("No cryptographic signature found")
                            : QStringLiteral("Signature does not match system root authority");
                        m_unverifiedApps.append(map);
                    }
                }
                ::close(fd);
            }
        }
    } catch (...) {}

    emit unverifiedAppsChanged();
}

void PrivacyController::trustApp(const QString& hash) {
    const std::string h = hash.trimmed().toStdString();
    if (h.empty()) return;

    auto hashes = read_trusted_hashes();
    if (std::find(hashes.begin(), hashes.end(), h) == hashes.end()) {
        hashes.push_back(h);
    }
    if (!write_trusted_hashes_atomic(hashes)) {
        emit toastRequested(QStringLiteral("Failed to write trust override (requires elevated permissions)"), true);
        return;
    }
    rescanApps();
    emit toastRequested(QStringLiteral("Application binary hash trusted and allowed"), false);
}

void PrivacyController::clearTrustedOverrides() {
    std::error_code ec;
    if (fs::exists(kTrustOverridesPath, ec) && !write_trusted_hashes_atomic({})) {
        emit toastRequested(QStringLiteral("Could not clear trust overrides (requires elevated permissions)"), true);
        return;
    }
    rescanApps();
    emit toastRequested(QStringLiteral("Manual trust overrides cleared"), false);
}

void PrivacyController::setGuardEnabled(bool enabled) {
    if (m_guardEnabled != enabled) {
        m_guardEnabled = enabled;
        emit securityPolicyChanged();
        emit settingModified(QStringLiteral("guard_enabled"), enabled);
    }
}

void PrivacyController::setSandboxEnabled(bool enabled) {
    if (m_sandboxEnabled != enabled) {
        m_sandboxEnabled = enabled;
        emit securityPolicyChanged();
        emit settingModified(QStringLiteral("sandbox_enabled"), enabled);
    }
}

} // namespace tinexus::settings_ui
