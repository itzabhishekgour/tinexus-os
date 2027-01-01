// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef TINEXUS_COMP_DISPLAY_CONFIG_STORE_HPP
#define TINEXUS_COMP_DISPLAY_CONFIG_STORE_HPP

#include "ipcd/protocol/display_protocol.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tinexus::comp {

struct MirrorLetterboxRect {
    int32_t x{0};
    int32_t y{0};
    int32_t width{0};
    int32_t height{0};
};

struct OutputProfileEntry {
    std::string id;          // Stable EDID identity ("make|model|serial") or connector fallback
    std::string connector;   // Connector name (e.g. "eDP-1", "HDMI-A-1", "DP-2")
    bool enabled{true};
    bool primary{false};
    int32_t x{0};
    int32_t y{0};
    int32_t width{0};
    int32_t height{0};
    int32_t refresh_mhz{0};
    float scale{1.0f};
    uint8_t transform{0};    // wl_output_transform (0=normal, 1=90, 2=180, 3=270, 4..7=flipped)
    bool vrr{false};
    std::string mirror_of;   // Connector or stable ID being mirrored (empty if not mirroring)
};

struct DisplayLayoutProfile {
    std::string profile_key; // Sorted canonical key of connected display IDs
    uint8_t projection_mode{static_cast<uint8_t>(tinexus::ipcd::protocol::DisplayProjectionMode::Extend)};
    std::vector<OutputProfileEntry> entries;
};

struct LegacyDisplaySettings {
    bool present{false};
    int32_t width{0};
    int32_t height{0};
    int32_t refresh_mhz{0};
    float scale{1.0f};
    bool has_vrr{false};
    bool vrr_enabled{false};
};

class DisplayConfigStore {
public:
    static std::string default_config_path();
    static std::string default_legacy_settings_path();

    static std::string make_stable_id(const std::string& make,
                                      const std::string& model,
                                      const std::string& serial,
                                      const std::string& connector);
    static std::string make_profile_key(std::vector<std::string> ids);

    // Keeps source aspect ratio centered inside destination with black letterbox bars.
    static MirrorLetterboxRect compute_mirror_letterbox(int32_t src_w, int32_t src_h,
                                                        int32_t dst_w, int32_t dst_h) noexcept;

    // Enforces: at least one entry enabled, and exactly one enabled entry marked primary.
    static void ensure_safe_layout(std::vector<OutputProfileEntry>& entries) noexcept;

    // Enforces non-overlapping logical boxes among enabled, non-mirrored entries in Extend mode.
    // Anchors the primary output (or first enabled output) and snaps any overlapping output to the
    // nearest non-overlapping adjacent edge. Returns true if any entry position was adjusted.
    static bool resolve_non_overlapping_extend_layout(std::vector<OutputProfileEntry>& entries) noexcept;

    // Normalizes projection_mode to the canonical DisplayProjectionMode (0=Extend, 1=Mirror, 2=Single),
    // migrating legacy value 3 (BuiltInOnly) to Single with the built-in/primary entry enabled, and
    // ensuring at least one output remains enabled.
    static void normalize_profile_projection(DisplayLayoutProfile& profile) noexcept;

    static LegacyDisplaySettings load_legacy_settings(const std::string& settings_path);
    static int nearest_scale_index(float scale) noexcept;
    // Heals disagreeing scale keys inside settings.toml atomically.
    // Returns true if the file was rewritten; sets error_out (non-empty) only on I/O failure.
    static bool sync_legacy_scale_in_settings(const std::string& settings_path,
                                              float canonical_scale,
                                              std::string* error_out = nullptr);

    bool load(const std::string& path = {});
    bool save_atomic(const std::string& path = {}, std::string* error_out = nullptr) const;

    [[nodiscard]] const DisplayLayoutProfile* find_profile(const std::string& profile_key) const noexcept;
    // Returns true when a newly attached output matches a saved profile with
    // enabled=false AND at least one other connected output is already enabled.
    [[nodiscard]] bool should_start_output_disabled(
        const std::string& new_id,
        const std::string& new_connector,
        const std::vector<OutputProfileEntry>& existing_outputs) const noexcept;
    [[nodiscard]] std::optional<float> find_output_scale(
        const std::string& id,
        const std::string& connector,
        const std::vector<std::string>& connected_ids = {}) const noexcept;
    [[nodiscard]] const OutputProfileEntry* find_output_entry(
        const std::string& id,
        const std::string& connector,
        const std::vector<std::string>& connected_ids = {}) const noexcept;
    void upsert_profile(DisplayLayoutProfile profile);
    [[nodiscard]] bool empty() const noexcept { return m_profiles.empty(); }
    [[nodiscard]] size_t profile_count() const noexcept { return m_profiles.size(); }

    // Migrates legacy settings.toml into an initial profile when displays.toml has no match.
    DisplayLayoutProfile build_migrated_profile(const std::string& profile_key,
                                                const std::vector<OutputProfileEntry>& current_outputs,
                                                const LegacyDisplaySettings& legacy) const;

private:
    std::vector<DisplayLayoutProfile> m_profiles;
};

} // namespace tinexus::comp

#endif // TINEXUS_COMP_DISPLAY_CONFIG_STORE_HPP
