# Tinexus Shell — Performance Engineering

> **Document:** 08_PERFORMANCE.md  
> **Version:** 1.0.0  
> **Status:** FROZEN  
> **Classification:** Public — Open Source  
> **Depends on:** 02_REQUIREMENTS.md, 03_SYSTEM_ARCHITECTURE.md

---

## Table of Contents

1. [Performance Philosophy](#1-performance-philosophy)
2. [Reference Hardware](#2-reference-hardware)
3. [Target Frame Rate and Frame Budget](#3-target-frame-rate-and-frame-budget)
4. [Boot Time Targets](#4-boot-time-targets)
5. [Memory Budget](#5-memory-budget)
6. [CPU Budget](#6-cpu-budget)
7. [GPU Budget](#7-gpu-budget)
8. [Search Latency Targets](#8-search-latency-targets)
9. [Animation Performance Budget](#9-animation-performance-budget)
10. [Application Launch Targets](#10-application-launch-targets)
11. [Performance Optimization Strategy](#11-performance-optimization-strategy)
12. [Frame Timing Architecture](#12-frame-timing-architecture)
13. [Memory Optimization Techniques](#13-memory-optimization-techniques)
14. [Rendering Optimization](#14-rendering-optimization)
15. [Performance Measurement Infrastructure](#15-performance-measurement-infrastructure)
16. [Performance Regression Policy](#16-performance-regression-policy)
17. [Benchmarks and Tooling](#17-benchmarks-and-tooling)

---

## 1. Performance Philosophy

> "Performance is a feature. Latency is disrespect."

Tinexus Shell treats every millisecond as a design decision. The performance targets in this document are not aspirational — they are hard requirements that block release.

### 1.1 The Performance Hierarchy

When there is a conflict between features and performance, performance wins. In priority order:

1. **Frame rate never drops below 60fps** — Above everything else
2. **Launcher opens in ≤100ms** — Primary user interaction
3. **No memory leaks** — Long-running stability
4. **Search results in ≤50ms** — Productivity
5. **Boot time ≤3s** — First impression
6. **Feature richness** — Always last

### 1.2 What "60fps Butter Smooth" Actually Means

A 60Hz display refreshes every **16.67 milliseconds**. For Tinexus Shell to feel "butter smooth":
- The compositor must produce a frame **every 16.67ms** without exception
- **Jank** is defined as: any frame that takes longer than 16.67ms to render
- **Target jank rate:** < 0.01% of frames (1 in 10,000)
- **Hard limit jank rate:** < 0.1% of frames (1 in 1,000)

---

## 2. Reference Hardware

### 2.1 Target Hardware Tiers

All performance targets are defined relative to these hardware tiers:

| Tier | CPU | GPU | RAM | Disk |
|---|---|---|---|---|
| **T1 (High-end)** | 8-core desktop/workstation CPU (x86_64) | Dedicated GPU (Vulkan/GLES2) | 16GB+ | NVMe SSD |
| **T2 (Mid-range)** | 6-core mobile/desktop CPU | Integrated GPU (Mesa DRM/KMS) | 8GB | SATA SSD |
| **T3 (Low-end)** | 4-core CPU | Basic integrated GPU | 4GB | SATA SSD |
| **T4 (Minimum)** | Dual/quad-core low-power CPU | Software fallback / Basic GLES2 | 2GB | eMMC / Flash |

### 2.2 Performance Target Matrix

All targets below are for **T2 hardware** (mid-range integrated GPU + SSD). T1 hardware is expected to exceed all targets.

| Metric | T2 Target | T3 Target | T4 Target (Best effort) |
|---|---|---|---|
| Compositor FPS (60Hz display) | 60fps | 60fps | 60fps |
| Compositor FPS (120Hz display) | 120fps | 60fps (capped) | 60fps (capped) |
| Launcher open time | 80ms | 100ms | 150ms |
| Search latency (first result) | 30ms | 50ms | 80ms |
| Session boot time | 2.0s | 2.5s | 4.0s |
| Idle RAM (all daemons) | ≤150MB | ≤150MB | ≤120MB |
| App launch (terminal) | 150ms | 300ms | 500ms |

---

## 3. Target Frame Rate and Frame Budget

### 3.1 Frame Budget Breakdown (60Hz = 16.67ms)

```
┌─────────────────────────────────────────────────────────────────┐
│                  COMPOSITOR FRAME BUDGET: 16.67ms               │
├─────────────────────────────────────────────────────────────────┤
│                                                                 │
│  Input processing (libinput events)         0.2ms  ███          │
│  Damage accumulation (dirty rect scan)      0.5ms  ████████     │
│  Scene graph traversal                      0.5ms  ████████     │
│  GPU command recording                      2.0ms  ████████████ │
│  GPU execution (parallel with next frame)   8.0ms  — (async)   │
│  Buffer swap + DRM page flip submission     1.0ms  ████████████ │
│  Frame callback dispatch to clients         0.5ms  ████████     │
│  Safety margin                              3.97ms ████████████ │
│                                                                 │
│  Total CPU time per frame:  ≤8.7ms                             │
│  Total GPU time per frame:  ≤14.67ms (pipelined)              │
└─────────────────────────────────────────────────────────────────┘
```

### 3.2 Frame Budget Breakdown (120Hz = 8.33ms)

```
┌─────────────────────────────────────────────────────────────────┐
│                  COMPOSITOR FRAME BUDGET: 8.33ms                │
├─────────────────────────────────────────────────────────────────┤
│  Input processing                           0.1ms               │
│  Damage accumulation                        0.3ms               │
│  Scene graph traversal                      0.3ms               │
│  GPU command recording                      1.5ms               │
│  GPU execution (async, pipelined)           6.0ms               │
│  Buffer swap + page flip                    0.5ms               │
│  Safety margin                              1.63ms              │
│                                                                 │
│  Total CPU time per frame:  ≤4.7ms                             │
└─────────────────────────────────────────────────────────────────┘
```

### 3.3 VRR (Variable Refresh Rate) Support (Planned)

Adaptive VRR (Variable Refresh Rate via DRM adaptive sync) is scoped as an enhancement for supported displays:
- Frame rate adapts dynamically to content updates while preserving battery on idle desktops.
- Minimum VRR threshold remains safely bounded (40 Hz minimum before falling back to fixed mode).

---

## 4. Boot Time Targets

### 4.1 Session Start Timeline

```
0ms       SDDM Wayland hands off session via tinexus-session-start (PAM auth complete)
0ms       tinexus-serviced & tinexus-comp initialize session

    |-- tinexus-settings: start + ready             target: 100ms
    |-- tinexus-comp: Wayland socket up (wayland-0) target: 500ms
    |-- tinexus-wallpaper: connected + rendering    target: +200ms (wallpaper visible)
    |-- tinexus-notifications & tinexus-clipd       target: +100ms (parallel)
    |-- tinexus-searchd (+ tinexus_indexer)         target: +300ms (background index)
    |-- tinexus-shell, tinexus-dock, launcher       target: +350ms (LayerShellQt ready)

~1500ms   ALL CORE SHELL SERVICES READY

[Alt+Space works immediately once launcher surface finishes initialization]
```

### 4.2 Startup Optimization Strategies

**Compositor fast start:**
- `wlroots-0.19` initializes DRM backend using saved configuration cleanly
- Wallpaper maps directly over Wayland SHM without Qt runtime initialization

**Shell & Launcher fast start:**
- QML surfaces (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`) stay pre-warmed as persistent layer-shell surfaces (`LauncherWindow.qml` toggles visibility instantaneously)
- Search index lives in memory inside `tinexus-searchd` via `tinexus_indexer` (`ram_snapshot.cpp`)

---

## 5. Memory Budget

### 5.1 Per-Component Memory Targets

| Component | Idle Target | Hard Limit | Active Peak |
|---|---|---|---|
| `tinexus-comp` | 45MB | 80MB | 120MB |
| `tinexus-serviced` / `tinexus-session` | 8MB | 20MB | 25MB |
| `tinexus-searchd` | 15MB | 30MB | 45MB |
| `tinexus-settings` / `notifications` / `clipd` | 20MB combined | 50MB | 65MB |
| `tinexus-wallpaper` | 20MB | 40MB | 60MB |
| `tinexus-launcher` (hidden) | 35MB | 60MB | 100MB (open+search) |
| `tinexus-shell` / `tinexus-dock` | 60MB combined | 110MB | 140MB |
| **Total Core + Shell** | **~203MB** | **~390MB** | -- |

### 5.2 Qt/QML Memory Footprint

Qt6 shared libraries are loaded into all Qt-based processes. They are **shared** (mapped from disk), so each subsequent Qt process adds minimal additional physical RAM.

| Library | Size on Disk | Resident (first process) | Resident (shared) |
|---|---|---|---|
| libQt6Core.so | ~8MB | ~8MB | ~0MB |
| libQt6Quick.so | ~6MB | ~6MB | ~0MB |
| libQt6Qml.so | ~5MB | ~5MB | ~0MB |
| Total Qt shared | ~40MB | ~40MB | ~0MB |

**Memory Budget Note:** The 148MB idle target for all Tinexus Shell daemons is exclusive of shared library memory (which is accounted for as system overhead).

### 5.3 GPU Memory Budget

| Asset | VRAM Budget |
|---|---|
| Wallpaper texture (4K, 2 monitors) | 32MB × 2 = 64MB |
| App icon texture atlas | 32MB |
| Launcher QML scene graph | 16MB |
| Notification surfaces | 4MB |
| Compositor framebuffers (triple-buffered, 4K) | 48MB × 3 = 144MB |
| **Total GPU Budget** | **~260MB** |

This is acceptable even for integrated GPUs sharing system RAM (e.g., AMD 780M with 512MB–2GB dynamic VRAM allocation).

---

## 6. CPU Budget

### 6.1 Idle CPU Targets

At idle (no user interaction, desktop showing wallpaper), Tinexus Shell daemons collectively use:

| Time Period | CPU Target | CPU Hard Limit |
|---|---|---|
| Idle (1-minute average) | < 0.5% | 2% |
| Idle (10-second burst) | < 2% | 5% |
| During launcher close/open | < 15% | 25% |
| During workspace switch | < 20% | 30% |
| During window drag | < 10% | 20% |

### 6.2 CPU Scheduling

The compositor render thread should receive a real-time priority:

```
tinexus-comp render thread: SCHED_FIFO, priority 1
(or SCHED_OTHER with nice -5 if RT is unavailable)

Reason: Ensures vblank deadline is met even under system load
Requires: CAP_SYS_NICE capability (granted by logind, not SUID)
```

All other threads use default scheduling (SCHED_OTHER, nice 0).

---

## 7. GPU Budget

### 7.1 GPU Utilization Targets

| Scenario | GPU Util Target | GPU Util Limit |
|---|---|---|
| Idle desktop | < 1% | 5% |
| Window drag | < 15% | 30% |
| Launcher animation | < 20% | 40% |
| Workspace switch | < 30% | 50% |
| Fullscreen video | Constrained by app | — |

### 7.2 Rendering Architecture for Low GPU Usage

**Damage tracking** is the most important GPU optimization:

```
Without damage tracking:
  Every frame: Render ALL windows → GPU usage always high

With damage tracking:
  Every frame:
    1. Collect damage regions from all surfaces
    2. If no damage → no rendering (display unchanged)
    3. If damage → render ONLY damaged rectangles
    
Result: Idle desktop → 0 GPU work (no damage = no render)
        Moving mouse → tiny damage region from cursor
        Typing in terminal → small damage region (terminal text area only)
        Full-screen animation → full frame damage (max GPU usage)
```

wlroots provides built-in damage tracking (`damage_tracker.cpp`). The Tinexus compositor must never disable it.

---

## 8. Search Latency Targets (`tinexus-searchd`)

### 8.1 Search Latency Budget

```
User keystroke in tinexus-launcher
    | 0ms
LauncherBridge debounces & dispatches query to tinexus-searchd
    | <= 2ms
Provider fan-out in tinexus-searchd:
    AppProvider (tinexus_indexer RAM snapshot):  <= 20ms
    SystemProvider:                              <=  1ms
    CalculatorProvider:                          <=  2ms
    |
RankingPipeline (trigram + prefix + recency):    <=  5ms
    |
QML render update (LauncherWindow.qml):          <=  8ms (one frame)

Target: <= 50ms from keystroke to ranked results visible
```

### 8.2 Search Cache Strategy

`tinexus_indexer` parses `.desktop` files into an in-memory snapshot owned by `tinexus-searchd`, eliminating blocking disk scans during interactive typing.

### 8.3 Debouncing

Search is debounced to avoid unnecessary computation on rapid typing:

```
User types "f" → wait 50ms → if no further input → search("f")
User types "fi" within 50ms → reset timer → wait 50ms → search("fi")  
User types "fir" within 50ms → reset timer → wait 50ms → search("fir")

Debounce delay: 50ms (configurable: 20ms–200ms)
Effect: Reduces search invocations by 80%+ during normal typing
```

---

## 9. Animation Performance Budget

### 9.1 Animation Frame Budget

All Tinexus Shell animations must complete within the standard frame budget (16.67ms at 60Hz). Animations have additional constraints:

```
Animation frame budget allocation:
  QML scene graph update:    ≤  3ms
  QML animation state calc:  ≤  1ms
  QML rendering (GPU submit):≤  4ms
  Total QML:                 ≤  8ms (leaving 8.67ms for compositor)
```

### 9.2 Animation Quality Tiers

| Device | Animation Mode | Detail |
|---|---|---|
| T1/T2 (dedicated GPU) | Full | All animations, blur, stagger |
| T2 (integrated GPU) | Full (auto) | Monitor GPU frame time; reduce if needed |
| T3 (older integrated GPU) | Reduced | Shorter durations, no stagger |
| T4 (minimal/software) | Minimal | No blur, instant transitions |

Auto-detection: If any of the last 60 frames exceeded 16ms, step down one tier. If 300 consecutive frames are under 14ms, step up one tier.

### 9.3 QML Performance Rules

1. **No JavaScript in render-critical paths** — Use property bindings and C++ models
2. **Avoid `anchors` in list delegates** — Use `x`, `y`, `width`, `height` directly (5× faster)
3. **Use `ListView` not `Repeater+Column`** — ListView has virtualization (only renders visible items)
4. **Icon loading is async** — Never load icons synchronously in delegates
5. **`layer.enabled: true` for animating surfaces** — Allows GPU-accelerated transform animations
6. **Clip only when necessary** — `clip: true` forces an offscreen pass

---

## 10. Application Launch Targets

### 10.1 App Launch Latency Breakdown

```
From Enter key in launcher to app window visible:

0ms     Enter pressed
1ms     Launcher closes (surface hidden)
5ms     LauncherController::activate() called
5ms     App entry fetched from index
8ms     execvp() called in child process
8ms     fork() overhead: ~2ms
10ms    Child process starts
~50ms   App runtime initialization (depends on app)
~100ms  Wayland xdg-surface commit (first frame)
~100ms  Compositor maps window
~110ms  Window appears on screen

Total: ~110ms for native terminal (`tinexus-terminal`)
       ~1200ms for full web browser cold start
```

### 10.2 App Launch Optimization

**Preloading (v1.1):** The most recently used apps are preloaded in the background (fork+exec to `--preload` mode if app supports it).

**Launch indicator:** Within 100ms of pressing Enter, the launcher shows a brief "launching" animation, then closes. The user knows something is happening.

---

## 11. Performance Optimization Strategy

### 11.1 Measure First, Optimize Second

> "Premature optimization is the root of all evil." — Donald Knuth

Tinexus Shell's performance optimization process:

1. **Establish baselines** — Run all performance benchmarks on reference hardware and record
2. **Identify bottlenecks** — Use profiling tools (perf, hotspot, Qt Creator profiler)
3. **Optimize the worst offender** — Fix the single largest bottleneck
4. **Measure again** — Verify improvement, check for regressions elsewhere
5. **Repeat** until all targets are met

### 11.2 Optimization Hierarchy

Apply optimizations in this order:

```
Level 1: Algorithm optimization (O(n²) → O(n log n))
          → Biggest gains, no hardware dependency
          → Example: switch from linear search to trigram index

Level 2: Data structure optimization (cache-friendly layout)
          → Cache misses are expensive (~100ns each)
          → Example: struct-of-arrays vs array-of-structs for search results

Level 3: Thread model optimization (parallelism)
          → Use multiple CPU cores for independent work
          → Example: parallel provider fan-out in search

Level 4: I/O optimization (async I/O, prefetch)
          → Avoid blocking on disk/network
          → Example: async icon loading in launcher

Level 5: GPU optimization (damage tracking, batching)
          → Reduce GPU draw calls and overdraw
          → Example: damage tracking already described

Level 6: Compiler optimization (-O2, -O3, LTO, PGO)
          → Last resort, modest gains
          → Profile-guided optimization for hot paths in indexer
```

---

## 12. Frame Timing Architecture

### 12.1 The vblank Event Loop

```mermaid
sequenceDiagram
    participant DRM as DRM/KMS
    participant Comp as Compositor Render Thread
    participant WL as Wayland Clients

    loop Every 16.67ms (60Hz)
        DRM->>Comp: vblank interrupt
        Comp->>Comp: Collect damage from all surfaces
        alt Damage detected
            Comp->>Comp: Render damaged regions (GPU)
            Comp->>DRM: Submit frame (DRM page flip)
            DRM-->>WL: wl_surface.frame callbacks
            WL-->>Comp: New surface commits (next frame)
        else No damage
            Note over Comp: Skip render (save GPU)
            DRM-->>WL: wl_surface.frame callbacks
        end
    end
```

### 12.2 Frame Callback Discipline

Wayland clients must:
1. Request a `wl_surface.frame` callback before each commit
2. Wait for the callback before drawing the next frame
3. This ensures clients are in sync with the compositor's vblank

Tinexus Shell launcher and notification surfaces follow this protocol exactly — they never render frames faster than the display refresh rate.

### 12.3 Adaptive Frame Scheduling

For battery-powered devices:
- When the display is idle (no damage for 100ms), compositor drops to 1fps poll
- When damage is detected, compositor resumes normal vblank scheduling
- Power savings: up to 60% GPU power reduction at idle

---

## 13. Memory Optimization Techniques

### 13.1 Arena Allocation for Search Results

The search manager allocates many small `SearchResult` objects on every keystroke. Using a custom arena allocator:

```cpp
// Arena allocator for search results (reset each search cycle)
class SearchArena {
    static constexpr size_t BLOCK_SIZE = 64 * 1024;  // 64KB blocks
    std::vector<std::unique_ptr<char[]>> m_blocks;
    size_t m_offset = 0;
    
public:
    template<typename T>
    T* allocate() {
        // Bump-pointer allocation — O(1) alloc, O(1) free
        // Reset entire arena after each search cycle
        // Zero system call overhead vs. malloc/free for small objects
    }
    
    void reset() { m_offset = 0; }  // Free everything in O(1)
};
```

### 13.2 String Interning for App IDs

App IDs (e.g., `"org.mozilla.firefox"`) appear many times in the search index. String interning ensures only one copy exists per unique string:

```cpp
class StringInterner {
    std::unordered_set<std::string> m_pool;
public:
    const std::string* intern(std::string s) {
        return &*m_pool.insert(std::move(s)).first;
    }
};
```

### 13.3 Icon Cache with LRU Eviction

```
Icon cache:
  - Maximum entries: 1000 icons
  - Maximum size: 64MB (GPU VRAM resident)
  - Eviction policy: LRU (Least Recently Used)
  - Entry lifetime: session-scoped
  - Hit rate target: > 95% (icons for common apps stay loaded)
```

---

## 14. Rendering Optimization

### 14.1 Compositor Dual-Kawase Backdrop Blur

`JellyFluid.qml` panels (`tinexus-shell`, `tinexus-dock`, `tinexus-launcher`) request hardware-accelerated Dual-Kawase blur (`blurAmount >= 22px`) via `WaylandBlurHelper` and the `org-kde-kwin-blur` Wayland protocol handled inside `src/comp/surface/blur_manager.cpp`. This keeps backdrop blur inside the GPU compositor pass without requiring per-frame screencopy readbacks to clients.

### 14.2 QML Layer Optimization

For animated QML items:
```qml
Item {
    id: launcherCard
    // Enable GPU layer for this item during animation
    layer.enabled: openAnimation.running || closeAnimation.running
    layer.effect: FastBlur { radius: Theme.effects.blurRadius }
    // Disabling layer after animation = GPU memory freed
}
```

### 14.3 Texture Atlas for Icons

Instead of individual textures per icon, the launcher uses a **texture atlas**:

```
Atlas layout (2048×2048, RGBA8):
  Row 0: [32×32 icons for apps A-Z...]
  Row 1: [32×32 icons continued...]
  
Benefits:
  - Single GPU texture bind for entire icon row
  - No texture switching between result items (batch draw)
  - 10× fewer GPU state changes vs. individual textures
```

---

## 15. Performance Measurement Infrastructure

### 15.1 Compositor & Service Diagnostics

`tools/tinexus-comp-inspector/` and structured journal metrics expose frame cadence, damage statistics, and live client tracking.

### 15.2 Active Benchmark Tools (`tools/`)

| Benchmark Binary / Source | Measures | Target |
|---|---|---|
| `tools/tinexus-search-bench.cpp` | Ranking pipeline & trigram query throughput | `<= 5ms` ranking / `<= 50ms` P95 |
| `tools/bench_launcher_open.cpp` | Launcher activation & surface ready latency | `<= 80ms` P95 |

### 15.3 Regression Discipline

Performance regressions > 10% measured on reference benchmarks must be investigated before merging frame-critical or search-critical changes.

---

## 16. Performance Regression Policy

### 16.1 Regression Severity Levels

| Severity | Definition | Action |
|---|---|---|
| **CRITICAL** | Any metric exceeds hard limit | Block merge immediately |
| **HIGH** | Any metric regresses by > 20% from baseline | Block merge, requires architect review |
| **MEDIUM** | Any metric regresses by 10–20% | Flag in PR, requires explanation |
| **LOW** | Any metric regresses by < 10% | Logged, no block |

### 16.2 Baseline Management

```
Performance baselines stored in: tests/performance/baselines/
  ├── T2_reference_baseline.json   # Mid-range hardware (CI machine)
  ├── {date}_release_baseline.json # Per-release snapshots
  └── README.md                    # Instructions for updating baselines
```

Baselines are updated only when a deliberate performance improvement is made and approved by the performance engineer.

---

## 17. Benchmarks and Tooling

### 17.1 Recommended Profiling Tools

| Tool | Use Case | How to Use |
|---|---|---|
| `perf record` + `hotspot` | CPU profiling, hotspot identification | `perf record -g ./tinexus-comp` |
| `gpuvis` | GPU frame timeline | Trace GPU events |
| `sysprof` | System-wide profiling | Standalone system stack sampler |
| `heaptrack` | Memory heap profiling | `heaptrack ./tinexus-launcher` |
| `valgrind --tool=massif` | Memory usage over time | For memory budgeting |
| QML Profiler | QML animation frame profiling | Best for QML performance |
| `tinexus-comp-inspector` | Compositor surface & protocol state | `tools/tinexus-comp-inspector/` |

### 17.2 Compositor Frame Profiling

Inspect frame cadence and compositor health with `tinexus-comp-inspector` and journal logs:

```bash
./build/debug/bin/tinexus-comp-inspector
```

### 17.3 Search Benchmark Profiling

```bash
./build/debug/bin/tinexus-search-bench
```

---

*Document End: 08_PERFORMANCE.md*  
*Next: 09_BUILD_SYSTEM.md*
