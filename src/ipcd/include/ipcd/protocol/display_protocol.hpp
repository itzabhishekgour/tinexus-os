// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>

namespace tinexus::ipcd::protocol {

enum class DisplayMessageType : uint16_t {
    DISPLAY_SET_CONFIG       = 0x0070, // settings-ui -> comp: apply mode/scale/VRR/night-light
    WORKSPACE_STATE_CHANGED  = 0x0071, // comp -> shell: active Space / Fullscreen Space telemetry
    WORKSPACE_SWITCH_REQUEST = 0x0072, // shell -> comp: switch to workspace_id
    ALTTAB_STATE_CHANGED     = 0x0073, // comp -> shell: Alt+Tab HUD entries & active selection
    LAUNCHER_BLUR_REGION     = 0x0074, // launcher -> comp: dynamic rounded pill blur geometry
    SHORTCUTS_RELOAD         = 0x0075, // settings-ui -> comp: reload ~/.config/tinexus/shortcuts.toml
    SHORTCUTS_INHIBIT        = 0x0076, // settings-ui -> comp: temporarily bypass global grabs while recording
    SETTINGS_RELOAD          = 0x0077, // settings/ui -> comp: reload idle/power/display settings
    POWER_DIALOG_REQUEST     = 0x0078, // comp -> shell: open PowerConfirmationDialog on empty-desktop Alt+F4
    APP_LAUNCH_STARTED       = 0x0079, // dock/launcher -> comp: show busy launch cursor until map or timeout
    FOCUSED_WINDOW_CHANGED   = 0x007A, // comp -> shell: active app_id + window title telemetry
    ALTTAB_SELECT_INDEX        = 0x007B, // shell -> comp: hover/click selection in Alt+Tab HUD
    CLIPBOARD_HISTORY_TOGGLE   = 0x007C, // comp -> shell: toggle Super+V clipboard history popover
    WORKSPACE_WINDOWS_STATE    = 0x007D, // comp -> shell: scaled workspace window preview telemetry
    MOVE_WINDOW_TO_WORKSPACE   = 0x007E, // shell -> comp: move window_id to workspace_id
    WORKSPACE_SNAPSHOT_REQUEST = 0x007F, // shell -> comp: request fresh workspace/window telemetry
    APP_GRID_TOGGLE            = 0x0080, // comp -> shell: single Super tap toggles AppGridOverview
    SHELL_BLUR_STATE           = 0x0081, // shell -> comp: AppGrid backdrop blur opacity (0.0..1.0)
    APP_GRID_GESTURE_ACTION    = 0x0082, // comp -> shell: 3-finger gesture open/close/carousel step
    DISPLAY_SET_PROJECTION     = 0x0083, // settings-ui -> comp: apply Extend/Mirror/External/BuiltIn projection
    CLIPBOARD_PASTE_REQUEST    = 0x0084, // shell -> comp: restore target focus and synthesize Ctrl+V after history select
    WINDOW_THUMB_SHM_INFO      = 0x0085, // comp -> shell: POSIX SHM name for live window preview thumbnails
    CLOSE_WINDOW_REQUEST       = 0x0086, // shell -> comp: graceful close for window_id (drag-to-trash)
    ALTTAB_THUMB_REVS          = 0x0087, // comp -> shell: compact thumbnail revision updates while HUD is open
    LOCK_KEY_STATE_CHANGED     = 0x0088, // comp -> shell: Caps/Num/Scroll Lock LED state & numpad hint
    PREVIEW_SLOTS_SHM_INFO     = 0x0089, // shell -> comp: lock-free SHM live preview slot table name
    PREVIEW_MODE_STATE         = 0x008A, // comp -> shell: runtime live GPU vs SHM fallback state
    PREVIEW_CLIENT_ACK         = 0x008B, // shell -> comp: confirms shell switched to matching preview mode
    WORKSPACE_SPACES_LIST      = 0x008C, // comp -> shell: ordered Desktop + Fullscreen Space metadata
    DISPLAY_LAYOUT_APPLY       = 0x008D, // settings-ui -> comp: transactional multi-output layout apply (15s revert)
    DISPLAY_CONFIG_RESULT      = 0x008E, // comp -> settings-ui: commit result + auto-revert countdown state
    DISPLAY_KEEP_CHANGES       = 0x008F, // settings-ui -> comp: confirm layout and persist displays.toml
    DISPLAY_REVERT_CHANGES     = 0x0090, // settings-ui -> comp: immediately revert pending display layout
    DISPLAY_IDENTIFY_REQ       = 0x0091, // settings-ui -> comp: show output number overlays on all screens
    DISPLAY_IDENTIFY_STATE     = 0x0092, // comp -> shell: broadcast output identify badges
    SHELL_BLUR_REGION          = 0x0093, // client -> comp: per-namespace exact rounded blur rect list
    SHELL_CLIENT_DISCONNECTED  = 0x0094, // ipcd -> comp: shell/inhibitor client disconnected; reset owned state
    FOCUS_WINDOW_REQUEST       = 0x0095, // shell -> comp: switch workspace, unminimize, and focus window_id
    POWER_ACTION_REQUEST       = 0x0096, // launcher/session -> shell: shared graceful power action entry point
    APP_LAUNCH_ON_WORKSPACE    = 0x0097, // shell -> comp: route matching newly mapped window to target workspace

    DISPLAY_MSG_FIRST          = DISPLAY_SET_CONFIG,
    DISPLAY_MSG_LAST           = APP_LAUNCH_ON_WORKSPACE,
};

[[nodiscard]] constexpr bool is_routed_display_message(uint16_t msg_type) noexcept {
    return msg_type >= static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_FIRST) &&
           msg_type <= static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_LAST);
}

static_assert(static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_FIRST) <=
              static_cast<uint16_t>(DisplayMessageType::DISPLAY_MSG_LAST),
              "DisplayMessageType routing range inverted");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::LOCK_KEY_STATE_CHANGED)),
              "LOCK_KEY_STATE_CHANGED must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::PREVIEW_SLOTS_SHM_INFO)),
              "PREVIEW_SLOTS_SHM_INFO must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::PREVIEW_MODE_STATE)),
              "PREVIEW_MODE_STATE must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::PREVIEW_CLIENT_ACK)),
              "PREVIEW_CLIENT_ACK must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::WORKSPACE_SPACES_LIST)),
              "WORKSPACE_SPACES_LIST must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_SET_PROJECTION)),
              "DISPLAY_SET_PROJECTION must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_LAYOUT_APPLY)),
              "DISPLAY_LAYOUT_APPLY must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_CONFIG_RESULT)),
              "DISPLAY_CONFIG_RESULT must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_KEEP_CHANGES)),
              "DISPLAY_KEEP_CHANGES must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_REVERT_CHANGES)),
              "DISPLAY_REVERT_CHANGES must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_IDENTIFY_REQ)),
              "DISPLAY_IDENTIFY_REQ must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::DISPLAY_IDENTIFY_STATE)),
              "DISPLAY_IDENTIFY_STATE must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::SHELL_BLUR_REGION)),
              "SHELL_BLUR_REGION must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::SHELL_CLIENT_DISCONNECTED)),
              "SHELL_CLIENT_DISCONNECTED must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::FOCUS_WINDOW_REQUEST)),
              "FOCUS_WINDOW_REQUEST must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::POWER_ACTION_REQUEST)),
              "POWER_ACTION_REQUEST must be inside ipcd routed display range");
static_assert(is_routed_display_message(static_cast<uint16_t>(DisplayMessageType::APP_LAUNCH_ON_WORKSPACE)),
              "APP_LAUNCH_ON_WORKSPACE must be inside ipcd routed display range");

struct __attribute__((packed)) ShellClientDisconnectedPayload {
    uint32_t owner_fd;
    uint32_t owner_pid;
    uint8_t  was_shell_owner;
    uint8_t  was_shortcuts_inhibitor;
    uint8_t  reserved[2];
};

static_assert(sizeof(ShellClientDisconnectedPayload) == 12, "ShellClientDisconnectedPayload size mismatch");

inline constexpr uint32_t kMaxBlurRegionRects = 24u;

struct __attribute__((packed)) BlurRegionRectPayload {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    float   corner_radius;
    float   opacity;
};

static_assert(sizeof(BlurRegionRectPayload) == 24, "BlurRegionRectPayload size mismatch");

struct __attribute__((packed)) SurfaceBlurRegionPayload {
    char                  wl_namespace[32];
    uint8_t               visible;
    uint8_t               count;
    uint16_t              reserved;
    BlurRegionRectPayload rects[kMaxBlurRegionRects];
};

static_assert(sizeof(SurfaceBlurRegionPayload) == 36 + kMaxBlurRegionRects * sizeof(BlurRegionRectPayload),
              "SurfaceBlurRegionPayload size mismatch");

inline constexpr uint32_t kMaxDisplayLayoutOutputs = 8u;

struct __attribute__((packed)) DisplayLayoutEntryPayload {
    char     connector[32];
    char     mirror_of[32];
    int32_t  x;
    int32_t  y;
    int32_t  width;
    int32_t  height;
    int32_t  refresh_mhz;
    float    scale;
    uint8_t  enabled;
    uint8_t  primary;
    uint8_t  transform; // wl_output_transform 0..7
    uint8_t  vrr;
};

static_assert(sizeof(DisplayLayoutEntryPayload) == 92, "DisplayLayoutEntryPayload size mismatch");

struct __attribute__((packed)) DisplayLayoutApplyPayload {
    uint8_t  projection_mode; // DisplayProjectionMode: 0=Extend, 1=Mirror, 2=Single
    uint8_t  count;
    uint8_t  require_confirm; // 1 = start 15s compositor-owned auto-revert timer
    uint8_t  reserved;
    DisplayLayoutEntryPayload entries[kMaxDisplayLayoutOutputs];
};

static_assert(sizeof(DisplayLayoutApplyPayload) == 4 + kMaxDisplayLayoutOutputs * sizeof(DisplayLayoutEntryPayload),
              "DisplayLayoutApplyPayload size mismatch");

struct __attribute__((packed)) DisplayConfigResultPayload {
    uint8_t  ok;
    uint8_t  pending_confirmation;
    uint8_t  revert_seconds_remaining;
    uint8_t  reverted;
    char     message[124];
};

static_assert(sizeof(DisplayConfigResultPayload) == 128, "DisplayConfigResultPayload size mismatch");

struct __attribute__((packed)) DisplayIdentifyEntry {
    char     connector[32];
    int32_t  x;
    int32_t  y;
    int32_t  width;
    int32_t  height;
    uint8_t  index;
    uint8_t  primary;
    uint8_t  reserved[2];
};

static_assert(sizeof(DisplayIdentifyEntry) == 52, "DisplayIdentifyEntry size mismatch");

struct __attribute__((packed)) DisplayIdentifyStatePayload {
    uint8_t  visible;
    uint8_t  count;
    uint8_t  reserved[2];
    DisplayIdentifyEntry entries[kMaxDisplayLayoutOutputs];
};

static_assert(sizeof(DisplayIdentifyStatePayload) == 4 + kMaxDisplayLayoutOutputs * sizeof(DisplayIdentifyEntry),
              "DisplayIdentifyStatePayload size mismatch");

inline constexpr uint32_t kMaxSpaceListEntries = 20u;

struct __attribute__((packed)) SpaceListEntry {
    uint32_t space_id;
    uint32_t restore_workspace_id; // 0 for Desktop, base Desktop ID for Fullscreen
    uint64_t owner_window_id;      // 0 for Desktop, owning window_id for Fullscreen
    uint8_t  kind;                 // 0 = Desktop, 1 = Fullscreen
    uint8_t  is_active;
    uint8_t  reserved[2];
    char     label[48];            // "Desktop N" or owning app name
};

static_assert(sizeof(SpaceListEntry) == 68, "SpaceListEntry size mismatch");

struct __attribute__((packed)) WorkspaceSpacesPayload {
    uint32_t active_id;
    uint32_t desktop_count;
    uint32_t total_count;
    SpaceListEntry entries[kMaxSpaceListEntries];
};

static_assert(sizeof(WorkspaceSpacesPayload) == 12 + kMaxSpaceListEntries * sizeof(SpaceListEntry),
              "WorkspaceSpacesPayload size mismatch");

struct __attribute__((packed)) PreviewAckPayload {
    uint8_t  live_gpu_active;
    uint8_t  reserved[3];
    uint32_t session_id;
};

static_assert(sizeof(PreviewAckPayload) == 8, "PreviewAckPayload size mismatch");

struct __attribute__((packed)) PreviewSlotsShmInfoPayload {
    char     shm_name[64];
    uint32_t slot_count;
    uint32_t flags;
};

static_assert(sizeof(PreviewSlotsShmInfoPayload) == 72, "PreviewSlotsShmInfoPayload size mismatch");

struct __attribute__((packed)) PreviewModePayload {
    uint8_t live_gpu_active;
    uint8_t reserved[3];
};

static_assert(sizeof(PreviewModePayload) == 4, "PreviewModePayload size mismatch");

struct __attribute__((packed)) LockKeyStatePayload {
    uint8_t caps_on;
    uint8_t num_on;
    uint8_t scroll_on;
    uint8_t has_numpad;
};

static_assert(sizeof(LockKeyStatePayload) == 4, "LockKeyStatePayload size mismatch");

struct __attribute__((packed)) WindowThumbShmInfoPayload {
    char     shm_name[64];
    uint32_t slot_count;
    uint32_t reserved;
};

static_assert(sizeof(WindowThumbShmInfoPayload) == 72, "WindowThumbShmInfoPayload size mismatch");

struct __attribute__((packed)) AltTabSelectPayload {
    uint8_t index;
    uint8_t commit;
    uint8_t reserved[2];
};

static_assert(sizeof(AltTabSelectPayload) == 4, "AltTabSelectPayload size mismatch");

struct __attribute__((packed)) FocusedWindowPayload {
    char     app_id[64];
    char     title[128];
    uint8_t  is_focused;
    uint8_t  is_fullscreen;
    uint8_t  reserved[2];
};

static_assert(sizeof(FocusedWindowPayload) == 196, "FocusedWindowPayload size mismatch");

struct __attribute__((packed)) AppLaunchStartedPayload {
    char app_id[128];
};

static_assert(sizeof(AppLaunchStartedPayload) == 128, "AppLaunchStartedPayload size mismatch");

struct __attribute__((packed)) AppLaunchOnWorkspacePayload {
    char     app_id[128];
    uint32_t target_workspace_id;
};

static_assert(sizeof(AppLaunchOnWorkspacePayload) == 132, "AppLaunchOnWorkspacePayload size mismatch");

struct __attribute__((packed)) ShortcutInhibitPayload {
    uint8_t inhibited;
    uint8_t reserved[3];
};

static_assert(sizeof(ShortcutInhibitPayload) == 4, "ShortcutInhibitPayload size mismatch");

struct __attribute__((packed)) LauncherBlurRegionPayload {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    float   corner_radius;
    uint8_t visible;
    uint8_t reserved[3];
};

static_assert(sizeof(LauncherBlurRegionPayload) == 24, "LauncherBlurRegionPayload size mismatch");

inline constexpr uint32_t kMaxAltTabEntries = 32u;

struct __attribute__((packed)) AltTabEntryPayload {
    uint64_t window_id;
    uint32_t thumb_rev;
    char app_id[48];
    char title[64];
};

static_assert(sizeof(AltTabEntryPayload) == 124, "AltTabEntryPayload size mismatch");

struct __attribute__((packed)) AltTabStatePayload {
    uint8_t visible;
    uint8_t count;
    uint8_t active_index;
    uint8_t total_count; // total eligible windows (may exceed kMaxAltTabEntries)
    AltTabEntryPayload entries[kMaxAltTabEntries];
};

static_assert(sizeof(AltTabStatePayload) == 3972, "AltTabStatePayload size mismatch");

struct __attribute__((packed)) AltTabThumbRevEntry {
    uint64_t window_id;
    uint32_t thumb_rev;
};

static_assert(sizeof(AltTabThumbRevEntry) == 12, "AltTabThumbRevEntry size mismatch");

struct __attribute__((packed)) AltTabThumbRevsPayload {
    uint8_t count;
    uint8_t reserved[3];
    AltTabThumbRevEntry entries[kMaxAltTabEntries];
};

static_assert(sizeof(AltTabThumbRevsPayload) == 388, "AltTabThumbRevsPayload size mismatch");

struct __attribute__((packed)) WorkspaceStatePayload {
    uint32_t active_id;
    uint32_t active_slot;      // 1-based visual slot index across ordered Spaces
    uint32_t desktop_count;    // number of desktop Spaces (default 9)
    uint32_t fullscreen_count; // number of active dedicated Fullscreen Spaces
    uint32_t active_spaces;    // count of Spaces with windows or currently active
    uint8_t  is_fullscreen;    // 1 if active Space is a Dedicated Fullscreen Space
    uint8_t  is_transitioning; // 1 while spring slide or swipe gesture is active
    uint8_t  reserved[2];
    char     label[64];        // e.g. "Desktop 1" or "Firefox"
};

static_assert(sizeof(WorkspaceStatePayload) == 88, "WorkspaceStatePayload size mismatch");

struct __attribute__((packed)) WorkspaceSwitchPayload {
    uint32_t workspace_id;
};

static_assert(sizeof(WorkspaceSwitchPayload) == 4, "WorkspaceSwitchPayload size mismatch");

inline constexpr uint8_t kWsWinFlagMaximized = 1u << 0;
inline constexpr uint8_t kWsWinFlagHasSsd    = 1u << 1;

struct __attribute__((packed)) WorkspaceWindowEntry {
    uint64_t window_id;
    uint32_t workspace_id;
    int32_t  x;
    int32_t  y;
    int32_t  width;
    int32_t  height;
    uint32_t thumb_rev;
    uint8_t  is_focused;
    uint8_t  is_minimized;
    uint8_t  is_fullscreen;
    uint8_t  reserved; // bitmask of kWsWinFlag*
    char     app_id[48];
    char     title[64];
};

static_assert(sizeof(WorkspaceWindowEntry) == 148, "WorkspaceWindowEntry size mismatch");

struct __attribute__((packed)) WorkspaceWindowsPayload {
    uint32_t active_workspace_id;
    int32_t  output_width;
    int32_t  output_height;
    uint16_t count;
    uint16_t reserved;
    WorkspaceWindowEntry entries[24];
};

static_assert(sizeof(WorkspaceWindowsPayload) == 16 + 24 * 148, "WorkspaceWindowsPayload size mismatch");

struct __attribute__((packed)) MoveWindowWorkspacePayload {
    uint64_t window_id;
    uint32_t target_workspace_id;
};

static_assert(sizeof(MoveWindowWorkspacePayload) == 12, "MoveWindowWorkspacePayload size mismatch");

enum DisplayApplyFlags : uint8_t {
    DISPLAY_FLAG_MODE        = 1 << 0,
    DISPLAY_FLAG_SCALE       = 1 << 1,
    DISPLAY_FLAG_VRR         = 1 << 2,
    DISPLAY_FLAG_NIGHT_LIGHT = 1 << 3,
};

struct __attribute__((packed)) DisplayApplyPayload {
    char     connector[64];
    int32_t  width;
    int32_t  height;
    int32_t  refresh_mhz;
    float    scale;
    uint8_t  vrr_enabled;
    uint8_t  night_light;
    uint8_t  flags;
    uint8_t  reserved;
    uint16_t night_light_temp;
};

static_assert(sizeof(DisplayApplyPayload) == 86, "DisplayApplyPayload size mismatch");

enum class DisplayProjectionMode : uint8_t {
    Extend = 0,
    Mirror = 1,
    Single = 2, // Exactly one display enabled (chosen by entry.enabled / preferred_external)
};

// Legacy projection value written by pre-KI-066 builds for "BuiltInOnly".
inline constexpr uint8_t kLegacyProjectionBuiltInOnly = 3;

[[nodiscard]] inline DisplayProjectionMode normalize_projection_mode_value(
    uint8_t raw_mode,
    bool* was_legacy_builtin = nullptr) noexcept {
    if (was_legacy_builtin) {
        *was_legacy_builtin = (raw_mode == kLegacyProjectionBuiltInOnly);
    }
    switch (raw_mode) {
        case static_cast<uint8_t>(DisplayProjectionMode::Extend):
            return DisplayProjectionMode::Extend;
        case static_cast<uint8_t>(DisplayProjectionMode::Mirror):
            return DisplayProjectionMode::Mirror;
        case static_cast<uint8_t>(DisplayProjectionMode::Single):
            return DisplayProjectionMode::Single;
        case kLegacyProjectionBuiltInOnly:
            return DisplayProjectionMode::Single;
        default:
            return DisplayProjectionMode::Extend;
    }
}

struct __attribute__((packed)) DisplayProjectionPayload {
    uint8_t mode;
    uint8_t reserved[3];
    char    preferred_external[64];
};

static_assert(sizeof(DisplayProjectionPayload) == 68, "DisplayProjectionPayload size mismatch");

struct __attribute__((packed)) ShellBlurStatePayload {
    float   opacity;
    uint8_t app_grid_active;
    uint8_t reserved[3];
};

static_assert(sizeof(ShellBlurStatePayload) == 8, "ShellBlurStatePayload size mismatch");

enum class AppGridGestureAction : uint8_t {
    Open     = 1,
    Close    = 2,
    PrevCard = 3,
    NextCard = 4,
};

struct __attribute__((packed)) AppGridGesturePayload {
    uint8_t action;
    uint8_t reserved[3];
};

static_assert(sizeof(AppGridGesturePayload) == 4, "AppGridGesturePayload size mismatch");

struct __attribute__((packed)) CloseWindowPayload {
    uint64_t window_id;
};

static_assert(sizeof(CloseWindowPayload) == 8, "CloseWindowPayload size mismatch");

struct __attribute__((packed)) PowerActionRequestPayload {
    char    action[16];     // "reboot", "shutdown", "logout", "sleep"
    uint8_t skip_confirm;   // 1 when already confirmed (Launcher) or system event (logind)
    uint8_t reserved[3];
};

static_assert(sizeof(PowerActionRequestPayload) == 20, "PowerActionRequestPayload size mismatch");

} // namespace tinexus::ipcd::protocol
