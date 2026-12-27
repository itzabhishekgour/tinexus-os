// SPDX-License-Identifier: GPL-2.0-or-later
#include "common/GraphicsProbe.hpp"
#include <cstdlib>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#define TEST_CHECK(expr)                                                     \
    do {                                                                     \
        if (!(expr)) {                                                       \
            std::cerr << "Test check failed (" << __FILE__ << ":"           \
                      << __LINE__ << "): " << #expr << "\n";                 \
            std::abort();                                                    \
        }                                                                    \
    } while (false)

namespace fs = std::filesystem;
using namespace tinexus::hardware;

namespace {

struct TempDirGuard {
    fs::path path;
    explicit TempDirGuard(std::string name) {
        path = fs::temp_directory_path() / ("tx_test_probe_" + name + "_" + std::to_string(::getpid()));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDirGuard() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_file(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p);
    ofs << content;
}

} // namespace

void test_mock_intel_gpu_detection() {
    std::cout << "[TEST 1] Testing Intel i915 GPU enumeration..." << std::endl;
    TempDirGuard mock("intel_only");

    // Setup mock Intel card0
    write_file(mock.path / "card0" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card0-eDP-1" / "status", "connected\n");

    // Create mock driver directory and symlink
    fs::path drivers_dir = mock.path / "drivers" / "i915";
    fs::create_directories(drivers_dir);
    fs::create_directories(mock.path / "card0" / "device");
    std::error_code ec;
    fs::create_symlink(drivers_dir, mock.path / "card0" / "device" / "driver", ec);

    auto gpus = GraphicsProbe::enumerate_gpus(mock.path.string());
    TEST_CHECK(gpus.size() == 1);
    TEST_CHECK(gpus[0].is_intel == true);
    TEST_CHECK(gpus[0].is_nvidia == false);
    TEST_CHECK(gpus[0].card_name == "card0");
    TEST_CHECK(gpus[0].card_path == "/dev/dri/card0");
    TEST_CHECK(gpus[0].display_connected == true);
    TEST_CHECK(gpus[0].connector_name == "eDP-1");
    TEST_CHECK(gpus[0].driver_name == "i915");

    std::cout << "  -> PASSED: Intel i915 properly detected and parsed." << std::endl;
}

void test_mock_hybrid_nvidia_first_selection() {
    std::cout << "[TEST 2] Testing hybrid dual-GPU where NVIDIA is card0 and Intel is card1..." << std::endl;
    TempDirGuard mock("hybrid_nvidia_first");

    // Mock NVIDIA as card0
    write_file(mock.path / "card0" / "device" / "vendor", "0x10de\n");
    fs::path nouveau_dir = mock.path / "drivers" / "nouveau";
    fs::create_directories(nouveau_dir);
    std::error_code ec;
    fs::create_symlink(nouveau_dir, mock.path / "card0" / "device" / "driver", ec);

    // Mock Intel as card1 with internal display eDP-1 connected
    write_file(mock.path / "card1" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card1-eDP-1" / "status", "connected\n");
    fs::path i915_dir = mock.path / "drivers" / "i915";
    fs::create_directories(i915_dir);
    fs::create_symlink(i915_dir, mock.path / "card1" / "device" / "driver", ec);

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto gpus = GraphicsProbe::enumerate_gpus(mock.path.string(), mock_dri);
    TEST_CHECK(gpus.size() == 2);

    // Verify ordering and identities
    bool found_intel = false;
    bool found_nvidia = false;
    for (const auto& g : gpus) {
        if (g.card_name == "card0") {
            TEST_CHECK(g.is_nvidia == true);
            TEST_CHECK(g.is_intel == false);
            found_nvidia = true;
        } else if (g.card_name == "card1") {
            TEST_CHECK(g.is_intel == true);
            TEST_CHECK(g.is_nvidia == false);
            TEST_CHECK(g.display_connected == true);
            TEST_CHECK(g.connector_name == "eDP-1");
            found_intel = true;
        }
    }
    TEST_CHECK(found_intel && found_nvidia);

    // Evaluate against isolated non-existent dev_dri so host GPUs are never probed
    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.device.card_name == "card1");
    TEST_CHECK(res.device.card_path == mock_dri + "/card1");
    TEST_CHECK(res.decision == RendererDecision::Pixman);
    TEST_CHECK(res.selected_renderer == "pixman");
    TEST_CHECK(res.selected_card_node.empty()); // MUST be empty on probe fail!
    TEST_CHECK(res.hardware_available == false);

    std::cout << "  -> PASSED: NVIDIA card0 ignored, Intel card1 evaluated, graceful fallback executed." << std::endl;
}

void test_mock_pure_nvidia_selection() {
    std::cout << "[TEST 3] Testing pure NVIDIA system (no Intel iGPU) with connected display..." << std::endl;
    TempDirGuard mock("pure_nvidia");

    // Pure NVIDIA system: card98 is NVIDIA with active HDMI-A-1 display
    write_file(mock.path / "card98" / "device" / "vendor", "0x10de\n");
    write_file(mock.path / "card98-HDMI-A-1" / "status", "connected\n");
    fs::path nouveau_dir = mock.path / "drivers" / "nouveau";
    fs::create_directories(nouveau_dir);
    std::error_code ec;
    fs::create_symlink(nouveau_dir, mock.path / "card98" / "device" / "driver", ec);

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.device.card_name == "card98");
    TEST_CHECK(res.device.is_nvidia == true);
    TEST_CHECK(res.device.display_connected == true);
    // Since mock /dev/dri/card98 does not exist, probe safely fails without crashing:
    TEST_CHECK(res.hardware_available == false);
    TEST_CHECK(!res.reason.empty());

    std::cout << "  -> PASSED: Pure NVIDIA GPU with active display evaluated as candidate (not blindly skipped)." << std::endl;
}

void test_mock_disconnected_display_fallback() {
    std::cout << "[TEST 4] Testing GPU without connected display fallback..." << std::endl;
    TempDirGuard mock("no_display");

    write_file(mock.path / "card0" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card0-HDMI-A-1" / "status", "disconnected\n");

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.decision == RendererDecision::Pixman);
    TEST_CHECK(res.selected_renderer == "pixman");
    TEST_CHECK(res.selected_card_node.empty());
    TEST_CHECK(res.hardware_available == false);
    TEST_CHECK(res.reason.find("no active connected display") != std::string::npos);

    std::cout << "  -> PASSED: Disconnected display cleanly triggers fallback." << std::endl;
}

void test_mock_missing_drm_sysfs() {
    std::cout << "[TEST 5] Testing completely missing /sys/class/drm directory..." << std::endl;
    auto res = GraphicsProbe::evaluate("/tmp/tinexus_nonexistent_drm_path_9999");
    TEST_CHECK(res.decision == RendererDecision::Pixman);
    TEST_CHECK(res.selected_renderer == "pixman");
    TEST_CHECK(res.selected_card_node.empty());
    TEST_CHECK(res.hardware_available == false);

    std::cout << "  -> PASSED: Missing DRM directory cleanly degrades without crashing." << std::endl;
}

void test_mock_missing_card_node_safety() {
    std::cout << "[TEST 6] Testing missing card node safety guard (headless / container edge case)..." << std::endl;
    TempDirGuard mock("missing_card");

    // Mock GPU detected in sysfs with connected display, but card_path doesn't exist in /dev/dri
    write_file(mock.path / "card99" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card99-eDP-1" / "status", "connected\n");

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.hardware_available == false);
    TEST_CHECK(res.selected_card_node.empty());
    TEST_CHECK(res.reason.find("Primary DRM card node does not exist") != std::string::npos);

    std::cout << "  -> PASSED: Missing card node safely handled without crash." << std::endl;
}

void test_probe_egl_gbm_invalid_node() {
    std::cout << "[TEST 7] Testing probe_egl_gbm() on invalid node..." << std::endl;
    std::string ver, err;
    bool ok = GraphicsProbe::probe_egl_gbm("/dev/null", ver, err);
    TEST_CHECK(!ok);
    TEST_CHECK(!err.empty());

    bool ok_empty = GraphicsProbe::probe_egl_gbm("", ver, err);
    TEST_CHECK(!ok_empty);

    std::cout << "  -> PASSED: probe_egl_gbm() fails safely with error string on invalid node." << std::endl;
}

void test_edp_primary_and_multigpu_selection() {
    std::cout << "[TEST 8] Testing eDP primary selection + multi-GPU ordering + Pixman single-device..." << std::endl;
    TempDirGuard mock("edp_plus_hdmi");

    // card0 = NVIDIA with HDMI-A-1 connected; card1 = Intel with both HDMI-A-2 and eDP-1 connected
    write_file(mock.path / "card0" / "device" / "vendor", "0x10de\n");
    write_file(mock.path / "card0-HDMI-A-1" / "status", "connected\n");
    fs::path nouveau_dir = mock.path / "drivers" / "nouveau";
    fs::create_directories(nouveau_dir);
    std::error_code ec;
    fs::create_symlink(nouveau_dir, mock.path / "card0" / "device" / "driver", ec);

    write_file(mock.path / "card1" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card1-HDMI-A-2" / "status", "connected\n");
    write_file(mock.path / "card1-eDP-1" / "status", "connected\n");
    fs::path i915_dir = mock.path / "drivers" / "i915";
    fs::create_directories(i915_dir);
    fs::create_symlink(i915_dir, mock.path / "card1" / "device" / "driver", ec);

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto devices = GraphicsProbe::enumerate_gpus(mock.path.string(), mock_dri);
    TEST_CHECK(devices.size() == 2);
    TEST_CHECK(devices[0].card_name == "card0");
    TEST_CHECK(devices[1].card_name == "card1");
    TEST_CHECK(devices[1].has_edp == true);
    TEST_CHECK(devices[1].connector_name == "eDP-1");

    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.device.card_name == "card1");
    TEST_CHECK(res.decision == RendererDecision::Pixman);
    // In Pixman mode, drm_devices_env must NEVER contain multiple colon-separated cards
    TEST_CHECK(res.drm_devices_env.find(':') == std::string::npos);

    // Verify multi-GPU list when GLES2 is active vs single-device when Pixman is active
    const std::string gl_list = GraphicsProbe::select_drm_devices(devices, res.device, true, false);
    TEST_CHECK(gl_list == mock_dri + "/card1:" + mock_dri + "/card0");
    const std::string pixman_list = GraphicsProbe::select_drm_devices(devices, res.device, false, false);
    TEST_CHECK(pixman_list == mock_dri + "/card1");

    std::cout << "  -> PASSED: eDP GPU picked primary, GLES2 builds card1:card0, Pixman keeps single device." << std::endl;
}

void test_connected_output_fallback_without_edp() {
    std::cout << "[TEST 9] Testing non-eDP connected GPU selection..." << std::endl;
    TempDirGuard mock("no_edp_connected");

    // card0 = Intel (disconnected), card1 = NVIDIA (DP-1 connected)
    write_file(mock.path / "card0" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card0-HDMI-A-1" / "status", "disconnected\n");
    write_file(mock.path / "card1" / "device" / "vendor", "0x10de\n");
    write_file(mock.path / "card1-DP-1" / "status", "connected\n");

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.device.card_name == "card1");
    TEST_CHECK(res.device.display_connected == true);
    TEST_CHECK(res.device.has_edp == false);

    std::cout << "  -> PASSED: Connected DP GPU chosen when no eDP exists." << std::endl;
}

void test_exclude_non_real_drm_devices() {
    std::cout << "[TEST 10] Testing exclusion of simpledrm/vgem non-real DRM devices..." << std::endl;
    TempDirGuard mock("simpledrm_filter");

    // card0 = simpledrm (no PCI vendor, simple-framebuffer driver, claims eDP-1)
    write_file(mock.path / "card0-eDP-1" / "status", "connected\n");
    fs::path simple_drv = mock.path / "drivers" / "simple-framebuffer";
    fs::create_directories(simple_drv);
    fs::create_directories(mock.path / "card0" / "device");
    std::error_code ec;
    fs::create_symlink(simple_drv, mock.path / "card0" / "device" / "driver", ec);

    // card1 = vgem (virtual GEM, no connectors)
    fs::path vgem_drv = mock.path / "drivers" / "vgem";
    fs::create_directories(vgem_drv);
    fs::create_directories(mock.path / "card1" / "device");
    fs::create_symlink(vgem_drv, mock.path / "card1" / "device" / "driver", ec);

    // card2 = real Intel GPU with eDP-1
    write_file(mock.path / "card2" / "device" / "vendor", "0x8086\n");
    write_file(mock.path / "card2-eDP-1" / "status", "connected\n");
    fs::path i915_dir = mock.path / "drivers" / "i915";
    fs::create_directories(i915_dir);
    fs::create_symlink(i915_dir, mock.path / "card2" / "device" / "driver", ec);

    const std::string mock_dri = (mock.path / "dev_dri").string();
    auto devices = GraphicsProbe::enumerate_gpus(mock.path.string(), mock_dri);
    TEST_CHECK(devices.size() == 1);
    TEST_CHECK(devices[0].card_name == "card2");

    auto res = GraphicsProbe::evaluate(mock.path.string(), mock_dri);
    TEST_CHECK(res.device.card_name == "card2");
    TEST_CHECK(GraphicsProbe::select_drm_devices(devices, res.device, true, false) == mock_dri + "/card2");

    std::cout << "  -> PASSED: simpledrm and vgem excluded cleanly." << std::endl;
}

int main() {
    std::cout << "==================================================" << std::endl;
    std::cout << "  Tinexus GraphicsProbe Test & Failure-Injection   " << std::endl;
    std::cout << "==================================================" << std::endl;

    test_mock_intel_gpu_detection();
    test_mock_hybrid_nvidia_first_selection();
    test_mock_pure_nvidia_selection();
    test_mock_disconnected_display_fallback();
    test_mock_missing_drm_sysfs();
    test_mock_missing_card_node_safety();
    test_probe_egl_gbm_invalid_node();
    test_edp_primary_and_multigpu_selection();
    test_connected_output_fallback_without_edp();
    test_exclude_non_real_drm_devices();

    std::cout << "==================================================" << std::endl;
    std::cout << "  ALL GRAPHICS PROBE TESTS PASSED (100% OK)       " << std::endl;
    std::cout << "==================================================" << std::endl;
    return 0;
}
