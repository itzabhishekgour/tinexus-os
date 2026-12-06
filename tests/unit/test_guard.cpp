// SPDX-License-Identifier: GPL-2.0-or-later
#include "guard/crypto_validator.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

int main() {
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / ("tx_guard_test_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);

    const std::string priv_path = (tmp / "signing.key").string();
    const std::string pub_path = (tmp / "signing.pub").string();
    const std::string payload_path = (tmp / "payload.bin").string();
    const std::string sig_path = (tmp / "payload.bin.sig").string();

    // Ensure restrictive permissions even under permissive umask (0000)
    const mode_t prev_umask = ::umask(0000);
    const bool gen_ok = tinexus::guard::CryptoValidator::generate_keypair(priv_path, pub_path);
    ::umask(prev_umask);
    TEST_CHECK(gen_ok);

    struct stat st {};
    TEST_CHECK(::stat(priv_path.c_str(), &st) == 0);
    TEST_CHECK((st.st_mode & 0777) == 0600);

    {
        std::ofstream pf(payload_path, std::ios::binary);
        pf << "tinexus-signed-payload-v1";
    }
    TEST_CHECK(tinexus::guard::CryptoValidator::sign_payload(payload_path, priv_path, sig_path));
    TEST_CHECK(tinexus::guard::CryptoValidator::verify_signature(payload_path, sig_path, pub_path));

    {
        std::ofstream pf(payload_path, std::ios::binary | std::ios::app);
        pf << "tampered";
    }
    TEST_CHECK(!tinexus::guard::CryptoValidator::verify_signature(payload_path, sig_path, pub_path));

    fs::remove_all(tmp, ec);
    std::cout << "[PASS] unit_test_guard\n";
    return 0;
}
