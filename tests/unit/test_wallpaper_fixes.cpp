// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/AppearanceUtils.hpp>
#include <wallpaper/wallpaper_provider.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

#define CHECK_TRUE(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "FAILED: " #cond " at line " << __LINE__ << "\n"; \
            return 1;                                                        \
        }                                                                    \
    } while (0)

namespace {
// Minimal uncompressed 24-bit BMP writer (no Qt dependency)
bool writeBmp(const fs::path& path, uint32_t w, uint32_t h, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t rowStride = ((w * 3U) + 3U) & ~3U;
    const uint32_t imgSize = rowStride * h;
    const uint32_t fileSize = 54U + imgSize;
    std::vector<uint8_t> buf(fileSize, 0);
    buf[0] = 'B'; buf[1] = 'M';
    auto put32 = [&](size_t off, uint32_t v) {
        buf[off + 0] = static_cast<uint8_t>(v & 0xFF);
        buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
        buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
    };
    put32(2, fileSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, w);
    put32(22, h);
    buf[26] = 1; buf[28] = 24;
    put32(34, imgSize);
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* row = buf.data() + 54 + y * rowStride;
        for (uint32_t x = 0; x < w; ++x) {
            row[x * 3 + 0] = b;
            row[x * 3 + 1] = g;
            row[x * 3 + 2] = r;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return out.good();
}

// Writes a minimal PNG header claiming absurd dimensions (rejected by stbi_info before decode)
bool writeHugeHeaderPng(const fs::path& path, uint32_t w, uint32_t h) {
    auto be32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
        v.push_back(static_cast<uint8_t>(x & 0xFF));
    };
    std::vector<uint8_t> data = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    be32(data, 13);
    data.push_back('I'); data.push_back('H'); data.push_back('D'); data.push_back('R');
    be32(data, w);
    be32(data, h);
    data.push_back(8); data.push_back(6); data.push_back(0); data.push_back(0); data.push_back(0);
    be32(data, 0); // dummy CRC (stbi_info only reads header fields)
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return out.good();
}
} // namespace

int main() {
    const fs::path tmp = fs::temp_directory_path() / ("tinexus_wp_test_" + std::to_string(::getpid()));
    fs::remove_all(tmp);
    fs::create_directories(tmp / "tinexus");
    ::setenv("XDG_CONFIG_HOME", tmp.c_str(), 1);

    // 1. TOML escaping and round-trip including quotes, backslashes, and '#' inside filename
    const std::string trickyPath = "/tmp/my \"wall\" #1\\img.png";
    const std::string escaped = tinexus::common::toml_escape(trickyPath);
    CHECK_TRUE(escaped == "/tmp/my \\\"wall\\\" #1\\\\img.png");
    CHECK_TRUE(tinexus::common::detail::unquote_toml("\"" + escaped + "\"") == trickyPath);

    {
        std::ofstream cfg(tmp / "tinexus" / "settings.toml", std::ios::trunc);
        cfg << "theme_mode = \"Dark\"\n";
        cfg << "wallpaper_path = \"" << escaped << "\"\n";
        cfg << "wallpaper_mode = \"fit\"\n";
    }
    const auto st = tinexus::common::load_appearance_settings();
    CHECK_TRUE(st.wallpaper_path == trickyPath);
    CHECK_TRUE(st.wallpaper_mode == "fit");
    CHECK_TRUE(tinexus::common::wallpaper_mode_index(st.wallpaper_mode) == 1);
    CHECK_TRUE(tinexus::common::normalize_wallpaper_mode("CENTRE") == "center");
    CHECK_TRUE(tinexus::common::wallpaper_mode_index("tile") == 3);
    CHECK_TRUE(tinexus::common::wallpaper_mode_index("stretch") == 4);

    // 2. Fit mode produces opaque black letterbox bars (alpha == 0xFF)
    const fs::path portrait = tmp / "portrait.bmp";
    CHECK_TRUE(writeBmp(portrait, 40, 80, 200, 40, 40));

    tinexus::wallpaper::ImageProvider provider;
    CHECK_TRUE(provider.load(portrait.string()));
    const auto fitBuf = provider.render_buffer(200, 100, tinexus::wallpaper::FitMode::Fit);
    CHECK_TRUE(fitBuf.pixels.size() == 200U * 100U);
    CHECK_TRUE(fitBuf.pixels[0] == 0xFF000000U);              // left pillarbox bar is opaque black
    CHECK_TRUE(fitBuf.pixels[199] == 0xFF000000U);            // right pillarbox bar is opaque black
    CHECK_TRUE((fitBuf.pixels[50 * 200 + 100] >> 24) == 0xFF); // center pixel is opaque image

    // 3. Center mode also has opaque black bars
    const auto centerBuf = provider.render_buffer(200, 200, tinexus::wallpaper::FitMode::Center);
    CHECK_TRUE(centerBuf.pixels[0] == 0xFF000000U);

    // 4. Deleted file is NOT served from cache
    const fs::path tempWall = tmp / "ephemeral.bmp";
    CHECK_TRUE(writeBmp(tempWall, 32, 32, 10, 180, 90));
    CHECK_TRUE(provider.load(tempWall.string()));
    fs::remove(tempWall);
    CHECK_TRUE(!provider.load(tempWall.string()));

    // 5. Modified file invalidates cache (different color/size)
    const fs::path modWall = tmp / "mutable.bmp";
    CHECK_TRUE(writeBmp(modWall, 16, 16, 255, 0, 0));
    CHECK_TRUE(provider.load(modWall.string()));
    auto firstBuf = provider.render_buffer(16, 16, tinexus::wallpaper::FitMode::Fill);
    CHECK_TRUE(((firstBuf.pixels[0] >> 16) & 0xFF) > 200);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK_TRUE(writeBmp(modWall, 24, 24, 0, 0, 255));
    CHECK_TRUE(provider.load(modWall.string()));
    auto secondBuf = provider.render_buffer(16, 16, tinexus::wallpaper::FitMode::Fill);
    CHECK_TRUE((secondBuf.pixels[0] & 0xFF) > 200);

    // 6. Corrupt file rejected cleanly
    const fs::path corrupt = tmp / "corrupt.png";
    {
        std::ofstream bad(corrupt, std::ios::binary | std::ios::trunc);
        bad << "\x89PNG\r\n\x1a\nBAD";
    }
    CHECK_TRUE(!provider.load(corrupt.string()));

    // 7. Oversized dimensions rejected pre-decode without allocating huge buffer
    const fs::path huge = tmp / "huge_claim.png";
    CHECK_TRUE(writeHugeHeaderPng(huge, 20000, 20000));
    CHECK_TRUE(!provider.load(huge.string()));

    fs::remove_all(tmp);
    std::cout << "WALLPAPER_FIXES_TESTS_PASSED=1\n";
    return 0;
}
