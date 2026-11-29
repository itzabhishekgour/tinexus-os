#include "common/SplashRenderer.hpp"
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;
using namespace tinexus::common::splash;

namespace {

void write_le16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void write_le32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void write_file_bytes(const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

void write_file_text(const fs::path& p, const std::string& text) {
    std::ofstream f(p);
    f << text;
}

std::vector<uint8_t> make_8bpp_bmp(int w, int h) {
    const uint32_t palette_bytes = 256u * 4u;
    const uint32_t data_offset = 14u + 40u + palette_bytes;
    const uint32_t row_stride = static_cast<uint32_t>((w + 3) & ~3);
    const uint32_t file_size = data_offset + row_stride * static_cast<uint32_t>(h);

    std::vector<uint8_t> bmp(file_size, 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    write_le32(bmp, 2, file_size);
    write_le32(bmp, 10, data_offset);
    write_le32(bmp, 14, 40u);
    write_le32(bmp, 18, static_cast<uint32_t>(w));
    write_le32(bmp, 22, static_cast<uint32_t>(h)); // bottom-up
    write_le16(bmp, 26, 1u);
    write_le16(bmp, 28, 8u);
    write_le32(bmp, 30, 0u); // BI_RGB

    // Palette index 1 -> pure red (BGRX: 0, 0, 255, 0)
    // Palette index 2 -> pure blue (BGRX: 255, 0, 0, 0)
    const size_t pal = 54u;
    bmp[pal + 1u * 4u + 2u] = 255u;
    bmp[pal + 2u * 4u + 0u] = 255u;

    // Row 0 in bottom-up BMP = bottom scanline (y = h - 1): fill index 2 (blue)
    // Top scanline (row h - 1 in BMP, y = 0): fill index 1 (red)
    for (int x = 0; x < w; ++x) {
        bmp[data_offset + static_cast<size_t>(x)] = 2u;
        bmp[data_offset + static_cast<size_t>(h - 1) * row_stride + static_cast<size_t>(x)] = 1u;
    }
    return bmp;
}

std::vector<uint8_t> make_24bpp_bmp(int w, int h) {
    const uint32_t data_offset = 54u;
    const uint32_t row_stride = static_cast<uint32_t>((w * 3 + 3) & ~3);
    std::vector<uint8_t> bmp(data_offset + row_stride * static_cast<uint32_t>(h), 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    write_le32(bmp, 2, static_cast<uint32_t>(bmp.size()));
    write_le32(bmp, 10, data_offset);
    write_le32(bmp, 14, 40u);
    write_le32(bmp, 18, static_cast<uint32_t>(w));
    // Negative height -> top-down BMP
    write_le32(bmp, 22, static_cast<uint32_t>(-h));
    write_le16(bmp, 26, 1u);
    write_le16(bmp, 28, 24u);
    // Top-left pixel (BGR): green (0, 200, 10)
    bmp[data_offset + 0] = 0;
    bmp[data_offset + 1] = 200;
    bmp[data_offset + 2] = 10;
    return bmp;
}

std::vector<uint8_t> make_32bpp_bgrx_bmp(int w, int h) {
    const uint32_t data_offset = 54u;
    const uint32_t row_stride = static_cast<uint32_t>(w) * 4u;
    std::vector<uint8_t> bmp(data_offset + row_stride * static_cast<uint32_t>(h), 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    write_le32(bmp, 2, static_cast<uint32_t>(bmp.size()));
    write_le32(bmp, 10, data_offset);
    write_le32(bmp, 14, 40u);
    write_le32(bmp, 18, static_cast<uint32_t>(w));
    write_le32(bmp, 22, static_cast<uint32_t>(-h));
    write_le16(bmp, 26, 1u);
    write_le16(bmp, 28, 32u);
    // 32bpp with all alpha == 0 (BGRX OEM BMP) -> must normalize alpha to 255
    for (int i = 0; i < w * h; ++i) {
        bmp[data_offset + i * 4 + 0] = 40;  // B
        bmp[data_offset + i * 4 + 1] = 120; // G
        bmp[data_offset + i * 4 + 2] = 240; // R
        bmp[data_offset + i * 4 + 3] = 0;   // X (zero alpha)
    }
    return bmp;
}

void test_bgrt_8bpp_and_status_zero() {
    const fs::path dir = fs::temp_directory_path() / "tinexus_test_bgrt_8";
    fs::remove_all(dir);
    fs::create_directories(dir);

    write_file_text(dir / "type", "0\n");
    write_file_text(dir / "status", "0\n"); // GRUB modeset often clears bit 0
    write_file_text(dir / "xoffset", "120\n");
    write_file_text(dir / "yoffset", "80\n");
    write_file_bytes(dir / "image", make_8bpp_bmp(4, 2));

    const BgrtImage img = load_acpi_bgrt(dir.string());
    assert(img.valid);
    assert(img.width == 4 && img.height == 2);
    assert(img.xoffset == 120 && img.yoffset == 80);
    // y=0 pixel must be red (255,0,0,255)
    assert(img.rgba[0] == 255 && img.rgba[1] == 0 && img.rgba[2] == 0 && img.rgba[3] == 255);
    // y=1 pixel must be blue (0,0,255,255)
    const size_t r1 = 4u * 4u;
    assert(img.rgba[r1 + 0] == 0 && img.rgba[r1 + 1] == 0 && img.rgba[r1 + 2] == 255 && img.rgba[r1 + 3] == 255);

    fs::remove_all(dir);
    std::cout << "[PASS] test_bgrt_8bpp_and_status_zero\n";
}

void test_bgrt_24bpp_and_32bpp_bgrx() {
    const fs::path dir = fs::temp_directory_path() / "tinexus_test_bgrt_24_32";
    fs::remove_all(dir);
    fs::create_directories(dir);

    write_file_text(dir / "type", "0\n");
    write_file_text(dir / "status", "1\n");
    write_file_text(dir / "xoffset", "50\n");
    write_file_text(dir / "yoffset", "60\n");
    write_file_bytes(dir / "image", make_24bpp_bmp(3, 2));

    BgrtImage img24 = load_acpi_bgrt(dir.string());
    assert(img24.valid);
    assert(img24.rgba[0] == 10 && img24.rgba[1] == 200 && img24.rgba[2] == 0 && img24.rgba[3] == 255);

    write_file_bytes(dir / "image", make_32bpp_bgrx_bmp(3, 2));
    BgrtImage img32 = load_acpi_bgrt(dir.string());
    assert(img32.valid);
    assert(img32.rgba[0] == 240 && img32.rgba[1] == 120 && img32.rgba[2] == 40 && img32.rgba[3] == 255);

    fs::remove_all(dir);
    std::cout << "[PASS] test_bgrt_24bpp_and_32bpp_bgrx\n";
}

void test_render_fullscreen_splash_curtain() {
    BgrtImage bgrt;
    bgrt.valid = true;
    bgrt.xoffset = 10;
    bgrt.yoffset = 20;
    bgrt.width = 4;
    bgrt.height = 4;
    bgrt.rgba.assign(4 * 4 * 4, 255);

    const std::vector<uint8_t> logo_rgba(32 * 32 * 4, 200);
    const auto argb = render_fullscreen_splash_argb(640, 480, logo_rgba.data(), 32, 32, bgrt);
    assert(argb.size() == 640u * 480u);
    assert(argb[20 * 640 + 10] == 0xFFFFFFFFu); // BGRT pixel composited cleanly
    assert(argb[0] == 0xFF000000u);           // Obsidian black outer canvas

    std::cout << "[PASS] test_render_fullscreen_splash_curtain\n";
}

} // namespace

int main() {
    test_bgrt_8bpp_and_status_zero();
    test_bgrt_24bpp_and_32bpp_bgrx();
    test_render_fullscreen_splash_curtain();
    std::cout << "ALL SPLASH RENDERER TESTS PASSED.\n";
    return 0;
}
