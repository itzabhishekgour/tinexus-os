// SPDX-License-Identifier: GPL-2.0-or-later
#include "monitor/gpu_parser.hpp"
#include <filesystem>
#include <fstream>
#include <algorithm>

namespace fs = std::filesystem;

namespace tinexus::monitor {

GpuMetrics GpuParser::parse_gpu(const std::string& base_drm) {
    GpuMetrics gpu;
    gpu.vendor = "Integrated DRM";
    gpu.device_name = "DRM Scanout Graphics";
    gpu.driver = "modesetting";
    gpu.telemetry_status = "Direct Scanout (DRM KMS)";
    gpu.busy_percent = -1.0f;

    std::error_code ec;
    if (!fs::exists(base_drm, ec)) {
        return gpu;
    }

    bool found_any_card = false;
    GpuMetrics fallback_gpu = gpu;

    for (const auto& entry : fs::directory_iterator(base_drm, ec)) {
        std::string filename = entry.path().filename().string();
        // Look for card0, card1 (skip connector subdirectories card0-eDP-1, etc.)
        if (filename.rfind("card", 0) == 0 && filename.find('-') == std::string::npos) {
            fs::path vendor_file = entry.path() / "device" / "vendor";
            std::string vendor_hex;
            if (fs::exists(vendor_file, ec)) {
                std::ifstream vf(vendor_file);
                vf >> vendor_hex;
                std::transform(vendor_hex.begin(), vendor_hex.end(), vendor_hex.begin(), ::tolower);
            }

            GpuMetrics cand;
            cand.busy_percent = -1.0f;

            if (vendor_hex.find("0x1002") != std::string::npos) {
                cand.vendor = "AMD";
                cand.driver = "amdgpu";
                cand.device_name = "Radeon Graphics";
                fs::path busy_file = entry.path() / "device" / "gpu_busy_percent";
                if (fs::exists(busy_file, ec)) {
                    std::ifstream bf(busy_file);
                    int busy = 0;
                    if (bf >> busy) {
                        cand.busy_percent = static_cast<float>(std::clamp(busy, 0, 100));
                        cand.telemetry_status = "Utilization: " + std::to_string(busy) + "% (amdgpu sysfs)";
                    }
                } else {
                    cand.telemetry_status = "amdgpu DRM KMS";
                }
            } else if (vendor_hex.find("0x8086") != std::string::npos) {
                cand.vendor = "Intel";
                cand.driver = "i915 / Xe";
                cand.device_name = "Intel Graphics";
                fs::path cur_freq = entry.path() / "gt_act_freq_mhz";
                fs::path min_freq = entry.path() / "gt_min_freq_mhz";
                fs::path max_freq = entry.path() / "gt_max_freq_mhz";
                if (fs::exists(cur_freq, ec) && fs::exists(max_freq, ec)) {
                    std::ifstream cf(cur_freq);
                    std::ifstream mf(max_freq);
                    int cur = 0, max = 0, min = 0;
                    if (fs::exists(min_freq, ec)) {
                        std::ifstream min_f(min_freq);
                        min_f >> min;
                    }
                    if ((cf >> cur) && (mf >> max) && max > min) {
                        float load = (static_cast<float>(cur - min) / static_cast<float>(max - min)) * 100.0f;
                        cand.busy_percent = std::clamp(load, 0.0f, 100.0f);
                        cand.telemetry_status = "Freq Scaling: " + std::to_string(cur) + " MHz (Min " + std::to_string(min) + ", Max " + std::to_string(max) + " MHz)";
                    } else if ((cf >> cur) && (mf >> max) && max > 0) {
                        cand.busy_percent = (static_cast<float>(cur) / static_cast<float>(max)) * 100.0f;
                        cand.telemetry_status = "Clock: " + std::to_string(cur) + " / " + std::to_string(max) + " MHz";
                    }
                } else {
                    cand.telemetry_status = "i915 Direct DRM Scanout";
                }
            } else if (vendor_hex.find("0x10de") != std::string::npos) {
                cand.vendor = "NVIDIA";
                cand.driver = "nouveau / nvidia";
                cand.device_name = "GeForce Graphics";
                cand.telemetry_status = "Telemetry requires proprietary NVML driver";
            } else if (vendor_hex.find("0x1af4") != std::string::npos) {
                cand.vendor = "VirtIO";
                cand.driver = "virtio_gpu";
                cand.device_name = "VirtIO Paravirtual GPU";
                cand.telemetry_status = "Virtual DRM Scanout";
            } else if (vendor_hex.find("0x1234") != std::string::npos) {
                cand.vendor = "QEMU";
                cand.driver = "bochs-drm";
                cand.device_name = "QEMU Standard VGA";
                cand.telemetry_status = "Virtual DRM Scanout";
            } else if (vendor_hex.find("0x15ad") != std::string::npos) {
                cand.vendor = "VMware";
                cand.driver = "vmwgfx";
                cand.device_name = "SVGA II Adapter";
                cand.telemetry_status = "Virtual DRM Scanout";
            } else {
                cand = gpu;
            }

            if (cand.busy_percent >= 0.0f) {
                return cand; // Prefer card exposing live hardware telemetry
            }
            if (!found_any_card) {
                fallback_gpu = cand;
                found_any_card = true;
            }
        }
    }

    return found_any_card ? fallback_gpu : gpu;
}

} // namespace tinexus::monitor
