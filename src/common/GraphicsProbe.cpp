// SPDX-License-Identifier: Apache-2.0
#include "common/GraphicsProbe.hpp"
#include "common/DisplayUtils.hpp"
#include "common/logger.hpp"

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <vector>
#include <string>
#include <cstring>
#include <cerrno>

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <xf86drm.h>
#include <xf86drmMode.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

namespace fs = std::filesystem;

namespace tinexus::hardware {

namespace {
thread_local std::string tl_last_gl_renderer;

void capture_active_gl_renderer() {
    using GlGetStringFn = const unsigned char* (*)(unsigned int);
    constexpr unsigned int kGlRenderer = 0x1F01;
    tl_last_gl_renderer.clear();
    auto gl_get_string = reinterpret_cast<GlGetStringFn>(eglGetProcAddress("glGetString"));
    if (gl_get_string) {
        if (const unsigned char* raw = gl_get_string(kGlRenderer)) {
            tl_last_gl_renderer = DisplayUtils::sanitize_gpu_name(reinterpret_cast<const char*>(raw));
            log::info("[GraphicsProbe] Queried GL_RENDERER='{}' -> '{}'",
                      reinterpret_cast<const char*>(raw), tl_last_gl_renderer);
        }
    }
}
} // namespace

namespace {

// RAII wrappers guaranteeing zero resource leaks under any probe exit path
struct ScopedFd {
    int fd{-1};
    explicit ScopedFd(int f) noexcept : fd(f) {}
    ~ScopedFd() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;
};

struct ScopedGbm {
    struct gbm_device* gbm{nullptr};
    explicit ScopedGbm(struct gbm_device* g) noexcept : gbm(g) {}
    ~ScopedGbm() {
        if (gbm != nullptr) {
            gbm_device_destroy(gbm);
        }
    }
    ScopedGbm(const ScopedGbm&) = delete;
    ScopedGbm& operator=(const ScopedGbm&) = delete;
};

struct ScopedEglDisplay {
    EGLDisplay display{EGL_NO_DISPLAY};
    bool initialized{false};
    explicit ScopedEglDisplay(EGLDisplay d) noexcept : display(d) {}
    ~ScopedEglDisplay() {
        if (display != EGL_NO_DISPLAY && initialized) {
            eglTerminate(display);
        }
    }
    ScopedEglDisplay(const ScopedEglDisplay&) = delete;
    ScopedEglDisplay& operator=(const ScopedEglDisplay&) = delete;
};

struct ScopedEglContext {
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLContext context{EGL_NO_CONTEXT};
    ScopedEglContext(EGLDisplay d, EGLContext c) noexcept : display(d), context(c) {}
    ~ScopedEglContext() {
        if (display != EGL_NO_DISPLAY && context != EGL_NO_CONTEXT) {
            eglDestroyContext(display, context);
        }
    }
    ScopedEglContext(const ScopedEglContext&) = delete;
    ScopedEglContext& operator=(const ScopedEglContext&) = delete;
};

std::string read_trimmed_file(const fs::path& p) {
    if (!fs::exists(p)) return {};
    std::ifstream ifs(p);
    std::string line;
    if (std::getline(ifs, line)) {
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        return line;
    }
    return {};
}

std::string lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool is_edp_connector(const std::string& connector_name) {
    const std::string lower = lower_copy(connector_name);
    return lower == "edp" || lower.rfind("edp-", 0) == 0;
}

bool is_non_real_drm_device(const std::string& driver_name,
                            const std::string& device_target_name,
                            const std::string& vendor_id) {
    const std::string drv = lower_copy(driver_name);
    const std::string dev = lower_copy(device_target_name);
    if (drv == "simpledrm" || drv == "simple-framebuffer" ||
        drv == "efifb" || drv == "vesafb" || drv == "ofdrm" || drv == "vgem") {
        return true;
    }
    if (vendor_id.empty() &&
        (dev.rfind("simple-framebuffer", 0) == 0 || dev.rfind("vgem", 0) == 0 ||
         dev.rfind("efi-framebuffer", 0) == 0 || dev.rfind("vesa-framebuffer", 0) == 0)) {
        return true;
    }
    return false;
}

int parse_card_index(const std::string& card_name) {
    if (card_name.rfind("card", 0) != 0 || card_name.size() <= 4) {
        return -1;
    }
    int val = 0;
    for (size_t i = 4; i < card_name.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(card_name[i]);
        if (!std::isdigit(c)) return -1;
        val = val * 10 + (card_name[i] - '0');
    }
    return val;
}

} // namespace

std::vector<GpuDeviceInfo> GraphicsProbe::enumerate_gpus(const std::string& base_drm,
                                                         const std::string& dev_dri_dir) {
    std::vector<GpuDeviceInfo> devices;

    if (!fs::exists(base_drm)) {
        return devices;
    }

    const fs::path dri_root = dev_dri_dir.empty() ? fs::path("/dev/dri") : fs::path(dev_dri_dir);
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(base_drm, ec)) {
        if (ec) break;
        std::string filename = entry.path().filename().string();

        // Match card nodes (e.g. card0, card1) and ignore connector dirs (card0-eDP-1, etc.)
        if (filename.rfind("card", 0) == 0 && filename.find('-') == std::string::npos) {
            GpuDeviceInfo info;
            info.card_name = filename;
            info.card_path = (dri_root / filename).string();

            // 1. Read PCI Vendor ID
            fs::path vendor_path = entry.path() / "device" / "vendor";
            std::string vendor = lower_copy(read_trimmed_file(vendor_path));
            info.vendor_id = vendor;

            if (vendor.find("0x8086") != std::string::npos) {
                info.is_intel = true;
            } else if (vendor.find("0x10de") != std::string::npos) {
                info.is_nvidia = true;
            } else if (vendor.find("0x1002") != std::string::npos) {
                info.is_amd = true;
            }

            // 2. Read Kernel Driver Name & device symlink target
            std::string device_target_name;
            fs::path dev_link = entry.path() / "device";
            if (fs::is_symlink(dev_link, ec)) {
                fs::path dev_target = fs::read_symlink(dev_link, ec);
                if (!ec) {
                    device_target_name = dev_target.filename().string();
                }
            }
            ec.clear();

            fs::path driver_link = entry.path() / "device" / "driver";
            if (fs::exists(driver_link, ec)) {
                fs::path target = fs::read_symlink(driver_link, ec);
                if (!ec) {
                    info.driver_name = target.filename().string();
                }
            }
            ec.clear();

            if (is_non_real_drm_device(info.driver_name, device_target_name, info.vendor_id)) {
                log::info("[graphics] Excluding non-real DRM device: {} (driver='{}', device='{}')",
                          info.card_path, info.driver_name, device_target_name);
                continue;
            }

            // 3. Discover Associated Render Node (/sys/class/drm/cardX/device/drm/renderD*)
            fs::path drm_subsystem = entry.path() / "device" / "drm";
            if (fs::exists(drm_subsystem, ec)) {
                for (const auto& drm_entry : fs::directory_iterator(drm_subsystem, ec)) {
                    std::string dname = drm_entry.path().filename().string();
                    if (dname.rfind("renderD", 0) == 0) {
                        info.render_path = (dri_root / dname).string();
                        break;
                    }
                }
            }
            ec.clear();

            // If not found in device/drm, check if standard render node exists
            if (info.render_path.empty()) {
                if (fs::exists(dri_root, ec)) {
                    for (const auto& dev_entry : fs::directory_iterator(dri_root, ec)) {
                        std::string dname = dev_entry.path().filename().string();
                        if (dname.rfind("renderD", 0) == 0) {
                            info.render_path = dev_entry.path().string();
                            break;
                        }
                    }
                }
            }
            ec.clear();

            // 4. Scan ALL Display Connectors on this Card (preferring eDP if present)
            for (const auto& conn_entry : fs::directory_iterator(base_drm, ec)) {
                std::string cname = conn_entry.path().filename().string();
                if (cname.rfind(filename + "-", 0) == 0) {
                    fs::path status_file = conn_entry.path() / "status";
                    std::string status = read_trimmed_file(status_file);
                    if (status == "connected") {
                        info.display_connected = true;
                        auto dash_pos = cname.find('-');
                        if (dash_pos != std::string::npos) {
                            const std::string conn = cname.substr(dash_pos + 1);
                            if (is_edp_connector(conn)) {
                                info.has_edp = true;
                                info.connector_name = conn;
                            } else if (info.connector_name.empty()) {
                                info.connector_name = conn;
                            }
                        }
                    }
                }
            }
            ec.clear();

            devices.push_back(std::move(info));
        }
    }

    std::sort(devices.begin(), devices.end(), [](const GpuDeviceInfo& a, const GpuDeviceInfo& b) {
        const int ia = parse_card_index(a.card_name);
        const int ib = parse_card_index(b.card_name);
        if (ia >= 0 && ib >= 0 && ia != ib) return ia < ib;
        return a.card_name < b.card_name;
    });

    return devices;
}

bool GraphicsProbe::probe_egl_gbm(const std::string& node_path, std::string& out_egl_version, std::string& out_error) {
    if (node_path.empty()) {
        out_error = "DRM device node path is empty";
        return false;
    }

    // Stage 1: Open DRM node (MUST be primary card node /dev/dri/cardX for GBM scanout)
    int fd = ::open(node_path.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        out_error = "Failed to open DRM node '" + node_path + "': " + std::strerror(errno);
        return false;
    }
    ScopedFd scoped_fd(fd);

    // Stage 2: Validate DRM driver via libdrm ioctl
    drmVersionPtr ver = drmGetVersion(fd);
    if (!ver) {
        out_error = "drmGetVersion failed on node '" + node_path + "'";
        return false;
    }
    std::string drv_name = (ver->name != nullptr) ? ver->name : "";
    drmFreeVersion(ver);

    if (drv_name.empty()) {
        out_error = "DRM driver name is empty on '" + node_path + "'";
        return false;
    }
    log::info("[graphics] DRM kernel driver identified on '{}': {}", node_path, drv_name);

    // Stage 3: Instantiate GBM device
    struct gbm_device* gbm = gbm_create_device(fd);
    if (!gbm) {
        out_error = "gbm_create_device failed on node '" + node_path + "'";
        return false;
    }
    ScopedGbm scoped_gbm(gbm);

    // Stage 4: Obtain EGL platform display using GBM
    EGLDisplay egl_display = EGL_NO_DISPLAY;
#if defined(EGL_PLATFORM_GBM_KHR)
    egl_display = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, nullptr);
#endif
    if (egl_display == EGL_NO_DISPLAY) {
        egl_display = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(gbm));
    }

    if (egl_display == EGL_NO_DISPLAY) {
        out_error = "eglGetPlatformDisplay failed for GBM device on '" + node_path + "'";
        return false;
    }
    ScopedEglDisplay scoped_egl(egl_display);

    // Stage 5: Initialize EGL display
    EGLint major = 0;
    EGLint minor = 0;
    if (!eglInitialize(egl_display, &major, &minor)) {
        EGLint err = eglGetError();
        std::ostringstream ss;
        ss << "eglInitialize failed on EGLDisplay for '" << node_path << "' (eglError: 0x" << std::hex << err << ")";
        out_error = ss.str();
        return false;
    }
    scoped_egl.initialized = true;
    out_egl_version = std::to_string(major) + "." + std::to_string(minor);

    // Stage 6: Test EGL OpenGL ES API binding
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        out_error = "eglBindAPI(EGL_OPENGL_ES_API) failed";
        return false;
    }

    // Stage 7: Probe GLES2 frame buffer config
    const EGLint config_attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_NONE
    };

    EGLConfig config = nullptr;
    EGLint num_configs = 0;
    if (!eglChooseConfig(egl_display, config_attribs, &config, 1, &num_configs) || num_configs < 1) {
        EGLint err = eglGetError();
        std::ostringstream ss;
        ss << "eglChooseConfig found no matching GLES2 8888 configs on '" << node_path << "' (eglError: 0x" << std::hex << err << ")";
        out_error = ss.str();
        return false;
    }

    // Stage 8: Verify GLES2 context creation
    const EGLint context_attribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };

    EGLContext context = eglCreateContext(egl_display, config, EGL_NO_CONTEXT, context_attribs);
    if (context == EGL_NO_CONTEXT) {
        EGLint err = eglGetError();
        std::ostringstream ss;
        ss << "eglCreateContext failed to allocate GLES2 context on '" << node_path << "' (eglError: 0x" << std::hex << err << ")";
        out_error = ss.str();
        return false;
    }
    ScopedEglContext scoped_ctx(egl_display, context);
    EGLDisplay prev_dpy = eglGetCurrentDisplay();
    EGLSurface prev_draw = eglGetCurrentSurface(EGL_DRAW);
    EGLSurface prev_read = eglGetCurrentSurface(EGL_READ);
    EGLContext prev_ctx = eglGetCurrentContext();
    if (eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
        capture_active_gl_renderer();
        if (prev_dpy != EGL_NO_DISPLAY && prev_ctx != EGL_NO_CONTEXT) {
            eglMakeCurrent(prev_dpy, prev_draw, prev_read, prev_ctx);
        } else {
            eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
    } else {
        log::info("[GraphicsProbe] Surfaceless eglMakeCurrent unavailable on '{}'; using fallback GPU label.", node_path);
    }

    return true;
}

bool GraphicsProbe::probe_egl_gbm(const std::string& node_path, std::string& out_egl_version, std::string& out_gpu_name, std::string& out_error) {
    tl_last_gl_renderer.clear();
    if (!probe_egl_gbm(node_path, out_egl_version, out_error)) {
        return false;
    }

    if (!tl_last_gl_renderer.empty() && tl_last_gl_renderer != "Hardware GPU") {
        out_gpu_name = tl_last_gl_renderer;
        return true;
    }

    // Fallback: reading device marketing name from sysfs
    try {
        fs::path p(node_path);
        std::string fname = p.filename().string();
        fs::path dev_path = fs::path("/sys/class/drm") / fname / "device";
        std::string vendor = read_trimmed_file(dev_path / "vendor");
        std::string device = read_trimmed_file(dev_path / "device");
        if (vendor == "0x8086") {
            out_gpu_name = "Intel\xC2\xAE Integrated Graphics";
        } else if (vendor == "0x1002") {
            out_gpu_name = "AMD Radeon\xE2\x84\xA2 Graphics";
        } else if (vendor == "0x10de") {
            out_gpu_name = "NVIDIA GeForce GPU";
        } else {
            out_gpu_name = "Hardware GPU (" + fname + ")";
        }
    } catch (...) {
        out_gpu_name = "Hardware GPU";
    }

    return true;
}

std::string GraphicsProbe::select_drm_devices(const std::vector<GpuDeviceInfo>& devices,
                                            const GpuDeviceInfo& primary,
                                            bool multi_gpu,
                                            bool require_existing_nodes) {
    std::error_code ec;
    if (primary.card_path.empty()) {
        return {};
    }
    if (require_existing_nodes && !fs::exists(primary.card_path, ec)) {
        return {};
    }

    std::string env_list = primary.card_path;
    if (!multi_gpu) {
        return env_list;
    }

    std::vector<std::string> seen;
    seen.push_back(primary.card_path);
    for (const auto& dev : devices) {
        if (dev.card_path.empty()) continue;
        if (std::find(seen.begin(), seen.end(), dev.card_path) != seen.end()) continue;
        if (require_existing_nodes && !fs::exists(dev.card_path, ec)) continue;
        seen.push_back(dev.card_path);
        env_list += ":";
        env_list += dev.card_path;
    }
    return env_list;
}

GraphicsProbeResult GraphicsProbe::evaluate(const std::string& base_drm,
                                             const std::string& dev_dri_dir) {
    GraphicsProbeResult result;
    result.decision = RendererDecision::Pixman;
    result.selected_renderer = "pixman";
    result.selected_card_node = ""; // Left unset by default
    result.drm_devices_env = "";
    result.hardware_available = false;

    // 1. Enumerate GPUs (already excluding non-real DRM devices like simpledrm)
    auto devices = enumerate_gpus(base_drm, dev_dri_dir);
    if (devices.empty()) {
        result.reason = "No DRM graphics cards detected in " + base_drm;
        return result;
    }

    // 2. Universal Candidate Selection
    const GpuDeviceInfo* candidate = nullptr;

    // Priority 1: GPU driving an internal eDP panel (prefer iGPU if multiple somehow report eDP)
    for (const auto& dev : devices) {
        if (dev.has_edp && (dev.is_intel || dev.is_amd)) {
            candidate = &dev;
            break;
        }
    }
    if (!candidate) {
        for (const auto& dev : devices) {
            if (dev.has_edp) {
                candidate = &dev;
                break;
            }
        }
    }

    // Priority 2: Without eDP, a GPU with any connected display output (prefer iGPU first)
    if (!candidate) {
        for (const auto& dev : devices) {
            if (dev.display_connected && (dev.is_intel || dev.is_amd)) {
                candidate = &dev;
                break;
            }
        }
        if (!candidate) {
            for (const auto& dev : devices) {
                if (dev.display_connected) {
                    candidate = &dev;
                    break;
                }
            }
        }
    }

    // Priority 3: Fall back to first iGPU or first detected GPU
    if (!candidate) {
        for (const auto& dev : devices) {
            if (dev.is_intel || dev.is_amd) {
                candidate = &dev;
                break;
            }
        }
        if (!candidate) {
            candidate = &devices.front();
        }
    }

    // Log secondary GPUs that will be appended after the primary card in GLES2 multi-GPU mode
    for (const auto& dev : devices) {
        if (&dev != candidate) {
            log::info("[graphics] Detected secondary GPU: {} (Vendor: {}, Driver: {}, Connected: {})",
                      dev.card_path, dev.vendor_id, dev.driver_name,
                      dev.display_connected ? dev.connector_name : "none");
        }
    }

    result.device = *candidate;
    log::info("[graphics] Evaluated primary candidate GPU: {} (Vendor: {}, Driver: {}, Connected Display: {})",
              candidate->card_path, candidate->vendor_id, candidate->driver_name,
              candidate->display_connected ? candidate->connector_name : "none");

    // 3. Verify connected display status
    if (!candidate->display_connected) {
        result.drm_devices_env = select_drm_devices(devices, *candidate, /*multi_gpu=*/false, /*require_existing_nodes=*/true);
        result.reason = candidate->card_name + " has no active connected display connector";
        return result;
    }

    // 4. Determine KMS Card Node to probe (CRITICAL: ALWAYS probe card_path, NEVER render_path)
    std::string probe_node = candidate->card_path;
    if (probe_node.empty() || !fs::exists(probe_node)) {
        result.reason = "Primary DRM card node does not exist: " + probe_node;
        return result;
    }

    // 5. Execute conservative capability check on primary KMS card node
    log::info("[graphics] Hardware renderer capability probe started on {}", probe_node);
    std::string egl_ver;
    std::string gpu_name;
    std::string probe_err;
    bool probe_ok = probe_egl_gbm(probe_node, egl_ver, gpu_name, probe_err);

    if (!probe_ok) {
        result.drm_devices_env = select_drm_devices(devices, *candidate, /*multi_gpu=*/false, /*require_existing_nodes=*/true);
        result.reason = probe_err;
        return result;
    }

    // 6. Capability probe succeeded! Include secondary real DRM cards after primary for external outputs/hotplug.
    result.decision = RendererDecision::HardwareGles2;
    result.selected_renderer = "gles2";
    result.selected_card_node = candidate->card_path;
    result.drm_devices_env = select_drm_devices(devices, *candidate, /*multi_gpu=*/true, /*require_existing_nodes=*/true);
    result.egl_version = egl_ver;
    result.gpu_name = gpu_name.empty() ? (candidate->is_intel ? "Intel Iris Xe / UHD Graphics" : (candidate->is_amd ? "AMD Radeon Graphics" : "Hardware GPU")) : gpu_name;
    result.hardware_available = true;
    result.reason = candidate->card_name + " GLES2 hardware acceleration verified (EGL " + egl_ver + ")";

    return result;
}

} // namespace tinexus::hardware
