// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// WindowPreviewShm.hpp — Lock-Free Seqlock SHM Live Preview Slot Channel
// ============================================================================
// Written by tinexus-shell right inside QQuickWindow::afterSynchronizing (zero
// drift against QML animations, including Overview zoom/carousel and Alt+Tab
// Live Grid / Jelly Stage scale+slide+overlap) and read by tinexus-comp inside
// TinexusOutput::frame() to composite live window surface textures directly
// onto the output framebuffer with SDF rounded corners & exact z-order.
// ============================================================================

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace tinexus::common::shm {

inline constexpr uint32_t kPreviewSlotsMagic = 0x54585056u; // "TXPV"
inline constexpr uint32_t kPreviewSlotsVersion = 2u;
inline constexpr uint32_t kMaxPreviewSlots = 48u;

enum PreviewSlotFlags : uint32_t {
    kPreviewSlotNone       = 0u,
    kPreviewSlotAspectCrop = 1u << 0,
    kPreviewSlotAspectFit  = 1u << 1,
    kPreviewSlotFocused    = 1u << 2,
    kPreviewSlotHighRate   = 1u << 3, // Centered/selected preview gets full refresh rate
    kPreviewSlotOverview   = 1u << 4,
    kPreviewSlotAltTab     = 1u << 5,
    kPreviewSlotSquareTop  = 1u << 6, // Square top corners (flush seam under card titlebar)
};

struct PreviewSlotEntry {
    uint64_t window_id{0};
    float    x{0.0f};
    float    y{0.0f};
    float    w{0.0f};
    float    h{0.0f};
    float    clip_x{0.0f};
    float    clip_y{0.0f};
    float    clip_w{0.0f};
    float    clip_h{0.0f};
    float    corner_radius{0.0f};
    float    opacity{1.0f};
    int32_t  z_order{0};
    uint32_t flags{0};
};

struct alignas(64) WindowPreviewShmHeader {
    uint32_t magic{kPreviewSlotsMagic};
    uint32_t version{kPreviewSlotsVersion};
    std::atomic<uint64_t> seq{0}; // even = stable, odd = writer updating
    uint32_t slot_count{0};
    uint32_t active{0};
    uint64_t surface_pid{0};
    float    scene_w{0.0f};
    float    scene_h{0.0f};
    PreviewSlotEntry entries[kMaxPreviewSlots];
};

inline std::string make_window_preview_shm_name(pid_t pid) {
    return "/tinexus-winpreviews-" + std::to_string(static_cast<long>(pid));
}

class WindowPreviewShmWriter {
public:
    WindowPreviewShmWriter() = default;
    ~WindowPreviewShmWriter() { close(); }

    WindowPreviewShmWriter(const WindowPreviewShmWriter&) = delete;
    WindowPreviewShmWriter& operator=(const WindowPreviewShmWriter&) = delete;

    bool init(const std::string& shm_name) noexcept {
        close();
        if (shm_name.empty() || shm_name[0] != '/') return false;
        int fd = ::shm_open(shm_name.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0600);
        if (fd < 0) return false;
        const size_t total = sizeof(WindowPreviewShmHeader);
        if (::ftruncate(fd, static_cast<off_t>(total)) != 0) {
            ::close(fd);
            ::shm_unlink(shm_name.c_str());
            return false;
        }
        void* addr = ::mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (addr == MAP_FAILED) {
            ::shm_unlink(shm_name.c_str());
            return false;
        }
        m_name = shm_name;
        m_hdr = static_cast<WindowPreviewShmHeader*>(addr);
        m_hdr->magic = kPreviewSlotsMagic;
        m_hdr->version = kPreviewSlotsVersion;
        m_hdr->seq.store(0, std::memory_order_relaxed);
        m_hdr->slot_count = 0;
        m_hdr->active = 0;
        m_hdr->surface_pid = static_cast<uint64_t>(::getpid());
        m_hdr->scene_w = 0.0f;
        m_hdr->scene_h = 0.0f;
        for (uint32_t i = 0; i < kMaxPreviewSlots; ++i) {
            m_hdr->entries[i] = PreviewSlotEntry{};
        }
        std::atomic_thread_fence(std::memory_order_release);
        return true;
    }

    void close() noexcept {
        if (m_hdr) {
            ::munmap(m_hdr, sizeof(WindowPreviewShmHeader));
            m_hdr = nullptr;
        }
        if (!m_name.empty()) {
            ::shm_unlink(m_name.c_str());
            m_name.clear();
        }
    }

    [[nodiscard]] bool is_open() const noexcept { return m_hdr != nullptr; }
    [[nodiscard]] const std::string& shm_name() const noexcept { return m_name; }

    void publish(const PreviewSlotEntry* entries, uint32_t count, bool active,
                 float scene_w = 0.0f, float scene_h = 0.0f) noexcept {
        if (!m_hdr) return;
        const uint32_t clamped = std::min(count, kMaxPreviewSlots);
        const uint64_t cur = m_hdr->seq.load(std::memory_order_relaxed);
        m_hdr->seq.store((cur & ~1ull) + 1ull, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_acq_rel);

        m_hdr->active = (active && clamped > 0) ? 1u : 0u;
        m_hdr->slot_count = clamped;
        m_hdr->scene_w = scene_w;
        m_hdr->scene_h = scene_h;
        if (clamped > 0 && entries) {
            std::memcpy(m_hdr->entries, entries, static_cast<size_t>(clamped) * sizeof(PreviewSlotEntry));
        }

        std::atomic_thread_fence(std::memory_order_release);
        m_hdr->seq.store((cur & ~1ull) + 2ull, std::memory_order_release);
    }

private:
    std::string m_name;
    WindowPreviewShmHeader* m_hdr{nullptr};
};

class WindowPreviewShmReader {
public:
    WindowPreviewShmReader() = default;
    ~WindowPreviewShmReader() { close(); }

    WindowPreviewShmReader(const WindowPreviewShmReader&) = delete;
    WindowPreviewShmReader& operator=(const WindowPreviewShmReader&) = delete;

    bool open(const std::string& shm_name) noexcept {
        if (shm_name.empty() || shm_name[0] != '/') return false;
        if (m_hdr && m_name == shm_name) return true;
        close();
        int fd = ::shm_open(shm_name.c_str(), O_RDONLY, 0600);
        if (fd < 0) return false;
        struct stat st{};
        if (::fstat(fd, &st) != 0 ||
            static_cast<size_t>(st.st_size) < sizeof(WindowPreviewShmHeader)) {
            ::close(fd);
            return false;
        }
        void* addr = ::mmap(nullptr, sizeof(WindowPreviewShmHeader), PROT_READ, MAP_SHARED, fd, 0);
        ::close(fd);
        if (addr == MAP_FAILED) return false;
        const auto* hdr = static_cast<const WindowPreviewShmHeader*>(addr);
        if (hdr->magic != kPreviewSlotsMagic || hdr->version != kPreviewSlotsVersion) {
            ::munmap(addr, sizeof(WindowPreviewShmHeader));
            return false;
        }
        m_name = shm_name;
        m_hdr = hdr;
        return true;
    }

    void close() noexcept {
        if (m_hdr) {
            ::munmap(const_cast<WindowPreviewShmHeader*>(m_hdr), sizeof(WindowPreviewShmHeader));
            m_hdr = nullptr;
        }
        m_name.clear();
    }

    [[nodiscard]] bool is_open() const noexcept { return m_hdr != nullptr; }
    [[nodiscard]] const std::string& shm_name() const noexcept { return m_name; }
    [[nodiscard]] uint64_t surface_pid() const noexcept { return m_hdr ? m_hdr->surface_pid : 0; }

    bool read_snapshot(std::vector<PreviewSlotEntry>& out_slots, bool& out_active,
                       float* out_scene_w = nullptr, float* out_scene_h = nullptr) const noexcept {
        out_slots.clear();
        out_active = false;
        if (out_scene_w) *out_scene_w = 0.0f;
        if (out_scene_h) *out_scene_h = 0.0f;
        if (!m_hdr) return false;
        if (m_hdr->magic != kPreviewSlotsMagic || m_hdr->version != kPreviewSlotsVersion) {
            return false;
        }
        for (int attempt = 0; attempt < 4; ++attempt) {
            const uint64_t s1 = m_hdr->seq.load(std::memory_order_acquire);
            if (s1 & 1ull) continue;
            const bool active = (m_hdr->active != 0);
            const uint32_t count = std::min(m_hdr->slot_count, kMaxPreviewSlots);
            const float sw = m_hdr->scene_w;
            const float sh = m_hdr->scene_h;
            out_slots.resize(count);
            if (count > 0) {
                std::memcpy(out_slots.data(), m_hdr->entries,
                            static_cast<size_t>(count) * sizeof(PreviewSlotEntry));
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint64_t s2 = m_hdr->seq.load(std::memory_order_acquire);
            if (s1 == s2 && !(s2 & 1ull)) {
                out_active = active && count > 0;
                if (out_scene_w) *out_scene_w = sw;
                if (out_scene_h) *out_scene_h = sh;
                return true;
            }
        }
        out_slots.clear();
        return false;
    }

private:
    std::string m_name;
    const WindowPreviewShmHeader* m_hdr{nullptr};
};

} // namespace tinexus::common::shm
