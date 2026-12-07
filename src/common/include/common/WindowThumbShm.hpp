// SPDX-License-Identifier: Apache-2.0
#pragma once

// ============================================================================
// WindowThumbShm.hpp — Lock-Free Seqlock POSIX SHM Window Thumbnail Channel
// ============================================================================
// Shared by tinexus-comp (producer) and tinexus-shell (consumer) to transfer
// downscaled ARGB8888 window preview frames for AppGridOverview & Alt+Tab HUD
// without socket serialization overhead or disk I/O.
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

inline constexpr uint32_t kWindowThumbMagic = 0x54585448u; // "TXTH"
inline constexpr uint32_t kWindowThumbVersion = 1u;
inline constexpr uint32_t kMaxThumbSlots = 24u;
inline constexpr uint32_t kMaxThumbW = 480u;
inline constexpr uint32_t kMaxThumbH = 300u;
inline constexpr uint32_t kMaxThumbPixelBytes = kMaxThumbW * kMaxThumbH * 4u;

struct alignas(64) WindowThumbSlot {
    std::atomic<uint64_t> seq{0}; // even = stable, odd = writer updating
    uint64_t window_id{0};
    uint32_t revision{0};
    uint16_t width{0};
    uint16_t height{0};
    uint32_t stride{0};
    uint32_t reserved{0};
    uint8_t pixels[kMaxThumbPixelBytes];
};

struct WindowThumbShmHeader {
    uint32_t magic{kWindowThumbMagic};
    uint32_t version{kWindowThumbVersion};
    uint32_t slot_count{kMaxThumbSlots};
    uint32_t reserved{0};
    WindowThumbSlot entries[kMaxThumbSlots];
};

inline std::string make_window_thumb_shm_name(pid_t pid) {
    return "/tinexus-winthumbs-" + std::to_string(static_cast<long>(pid));
}

class WindowThumbShmWriter {
public:
    WindowThumbShmWriter() = default;
    ~WindowThumbShmWriter() { close(); }

    WindowThumbShmWriter(const WindowThumbShmWriter&) = delete;
    WindowThumbShmWriter& operator=(const WindowThumbShmWriter&) = delete;

    bool init(const std::string& shm_name) noexcept {
        close();
        if (shm_name.empty() || shm_name[0] != '/') {
            return false;
        }
        int fd = ::shm_open(shm_name.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0600);
        if (fd < 0) {
            return false;
        }
        const size_t total_size = sizeof(WindowThumbShmHeader);
        if (::ftruncate(fd, static_cast<off_t>(total_size)) != 0) {
            ::close(fd);
            ::shm_unlink(shm_name.c_str());
            return false;
        }
        void* addr = ::mmap(nullptr, total_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        ::close(fd);
        if (addr == MAP_FAILED) {
            ::shm_unlink(shm_name.c_str());
            return false;
        }
        m_name = shm_name;
        m_hdr = static_cast<WindowThumbShmHeader*>(addr);
        m_hdr->magic = kWindowThumbMagic;
        m_hdr->version = kWindowThumbVersion;
        m_hdr->slot_count = kMaxThumbSlots;
        m_hdr->reserved = 0;
        for (uint32_t i = 0; i < kMaxThumbSlots; ++i) {
            m_hdr->entries[i].seq.store(0, std::memory_order_relaxed);
            m_hdr->entries[i].window_id = 0;
            m_hdr->entries[i].revision = 0;
            m_hdr->entries[i].width = 0;
            m_hdr->entries[i].height = 0;
            m_hdr->entries[i].stride = 0;
            m_hdr->entries[i].reserved = 0;
        }
        std::atomic_thread_fence(std::memory_order_release);
        return true;
    }

    void close() noexcept {
        if (m_hdr) {
            ::munmap(m_hdr, sizeof(WindowThumbShmHeader));
            m_hdr = nullptr;
        }
        if (!m_name.empty()) {
            ::shm_unlink(m_name.c_str());
            m_name.clear();
        }
    }

    [[nodiscard]] bool is_open() const noexcept { return m_hdr != nullptr; }
    [[nodiscard]] const std::string& shm_name() const noexcept { return m_name; }

    bool write_slot(uint32_t slot_idx,
                    uint64_t window_id,
                    uint32_t revision,
                    uint16_t width,
                    uint16_t height,
                    uint32_t src_stride,
                    const uint8_t* src_pixels) noexcept {
        if (!m_hdr || slot_idx >= kMaxThumbSlots || !src_pixels ||
            width == 0 || height == 0 ||
            width > kMaxThumbW || height > kMaxThumbH) {
            return false;
        }
        const uint32_t dst_stride = static_cast<uint32_t>(width) * 4u;
        if (src_stride < dst_stride) {
            return false;
        }
        WindowThumbSlot& slot = m_hdr->entries[slot_idx];
        const uint64_t cur = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store((cur & ~1ull) + 1ull, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_acq_rel);

        slot.window_id = window_id;
        slot.revision = revision;
        slot.width = width;
        slot.height = height;
        slot.stride = dst_stride;
        for (uint16_t y = 0; y < height; ++y) {
            std::memcpy(slot.pixels + static_cast<size_t>(y) * dst_stride,
                        src_pixels + static_cast<size_t>(y) * src_stride,
                        dst_stride);
        }

        std::atomic_thread_fence(std::memory_order_release);
        slot.seq.store((cur & ~1ull) + 2ull, std::memory_order_release);
        return true;
    }

    void clear_slot(uint32_t slot_idx) noexcept {
        if (!m_hdr || slot_idx >= kMaxThumbSlots) return;
        WindowThumbSlot& slot = m_hdr->entries[slot_idx];
        const uint64_t cur = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store((cur & ~1ull) + 1ull, std::memory_order_release);
        slot.window_id = 0;
        slot.revision = 0;
        slot.width = 0;
        slot.height = 0;
        slot.stride = 0;
        slot.seq.store((cur & ~1ull) + 2ull, std::memory_order_release);
    }

private:
    std::string m_name;
    WindowThumbShmHeader* m_hdr{nullptr};
};

class WindowThumbShmReader {
public:
    WindowThumbShmReader() = default;
    ~WindowThumbShmReader() { close(); }

    WindowThumbShmReader(const WindowThumbShmReader&) = delete;
    WindowThumbShmReader& operator=(const WindowThumbShmReader&) = delete;

    bool open(const std::string& shm_name) noexcept {
        if (shm_name.empty() || shm_name[0] != '/') {
            return false;
        }
        if (m_hdr && m_name == shm_name) {
            return true;
        }
        close();
        int fd = ::shm_open(shm_name.c_str(), O_RDONLY, 0600);
        if (fd < 0) {
            return false;
        }
        struct stat st{};
        if (::fstat(fd, &st) != 0 ||
            static_cast<size_t>(st.st_size) < sizeof(WindowThumbShmHeader)) {
            ::close(fd);
            return false;
        }
        void* addr = ::mmap(nullptr, sizeof(WindowThumbShmHeader), PROT_READ, MAP_SHARED, fd, 0);
        ::close(fd);
        if (addr == MAP_FAILED) {
            return false;
        }
        const auto* hdr = static_cast<const WindowThumbShmHeader*>(addr);
        if (hdr->magic != kWindowThumbMagic ||
            hdr->version != kWindowThumbVersion ||
            hdr->slot_count != kMaxThumbSlots) {
            ::munmap(addr, sizeof(WindowThumbShmHeader));
            return false;
        }
        m_name = shm_name;
        m_hdr = hdr;
        return true;
    }

    void close() noexcept {
        if (m_hdr) {
            ::munmap(const_cast<WindowThumbShmHeader*>(m_hdr), sizeof(WindowThumbShmHeader));
            m_hdr = nullptr;
        }
        m_name.clear();
    }

    [[nodiscard]] bool is_open() const noexcept { return m_hdr != nullptr; }

    bool read_window(uint64_t window_id,
                     uint16_t& out_w,
                     uint16_t& out_h,
                     uint32_t& out_rev,
                     std::vector<uint8_t>& out_pixels) const noexcept {
        if (!m_hdr || window_id == 0) return false;
        if (m_hdr->magic != kWindowThumbMagic || m_hdr->version != kWindowThumbVersion) {
            return false;
        }
        for (uint32_t i = 0; i < kMaxThumbSlots; ++i) {
            const WindowThumbSlot& slot = m_hdr->entries[i];
            for (int attempt = 0; attempt < 3; ++attempt) {
                const uint64_t s1 = slot.seq.load(std::memory_order_acquire);
                if (s1 & 1ull) {
                    continue;
                }
                const uint64_t wid = slot.window_id;
                if (wid != window_id) {
                    break;
                }
                const uint16_t w = slot.width;
                const uint16_t h = slot.height;
                const uint32_t stride = slot.stride;
                const uint32_t rev = slot.revision;
                if (w == 0 || h == 0 || w > kMaxThumbW || h > kMaxThumbH ||
                    stride < static_cast<uint32_t>(w) * 4u ||
                    static_cast<size_t>(h) * stride > kMaxThumbPixelBytes) {
                    break;
                }
                out_pixels.resize(static_cast<size_t>(h) * stride);
                std::memcpy(out_pixels.data(), slot.pixels, out_pixels.size());
                std::atomic_thread_fence(std::memory_order_acquire);
                const uint64_t s2 = slot.seq.load(std::memory_order_acquire);
                if (s1 == s2 && !(s2 & 1ull)) {
                    out_w = w;
                    out_h = h;
                    out_rev = rev;
                    return true;
                }
            }
        }
        return false;
    }

private:
    std::string m_name;
    const WindowThumbShmHeader* m_hdr{nullptr};
};

} // namespace tinexus::common::shm
