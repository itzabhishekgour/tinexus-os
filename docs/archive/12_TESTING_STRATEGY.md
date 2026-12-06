# Tinexus Platform — Testing & Quality Assurance Strategy

> **Document:** `12_TESTING_STRATEGY.md`  
> **Version:** 2.0.0  
> **Status:** `[CURRENT]`  
> **Classification:** Public -- Open Source  
> **Depends on:** `02_REQUIREMENTS.md`, `09_BUILD_SYSTEM.md`

---

## Table of Contents

1. [Testing Philosophy](#1-testing-philosophy)
2. [Multi-Tier Verification Pyramid](#2-multi-tier-verification-pyramid)
3. [Unit Testing (`tests/unit/` via CTest)](#3-unit-testing-testsunit-via-ctest)
4. [Integration & Headless Wayland Testing (`tests/integration/`, `tests/smoke/`)](#4-integration--headless-wayland-testing)
5. [UI & Qt 6 Layer-Shell Testing (`tests/tier1_gate/`, Offscreen QML)](#5-ui--qt-6-layer-shell-testing)
6. [Performance Benchmarks (`tools/tinexus-search-bench.cpp`, `bench_launcher_open.cpp`)](#6-performance-benchmarks)
7. [Live ISO & Hardware E2E Suites (`tools/`)](#7-live-iso--hardware-e2e-suites)
8. [Memory Sanitizer & Static Analysis Gates](#8-memory-sanitizer--static-analysis-gates)
9. [Wayland Protocol Conformance](#9-wayland-protocol-conformance)
10. [CI Automation & Quality Gates](#10-ci-automation--quality-gates)

---

## 1. Testing Philosophy

Untested code is broken code. Tinexus validates logic with fast C++20 assertions in `tests/unit/`, headless `wlroots` integration harnesses in `tests/integration/`, `QT_QPA_PLATFORM=offscreen` UI render checks, and live QEMU boot E2E verification (`tools/test_live_e2e.py`).

---

## 2. Multi-Tier Verification Pyramid

- **Level 1 (`tests/unit/`):** Pure C++20 unit test targets (`unit_test_common`, `unit_test_searchd`, `unit_test_serviced`, `unit_test_clipd`, `unit_test_calc`, `unit_test_animation_manager`, `unit_test_comp`, `unit_test_sdk`, `unit_test_wifi_contracts`).
- **Level 2 (`tests/integration/`, `tests/smoke/`):** Headless Wayland server/client lifecycle, session manager, damage tracker, and input hotplug tests.
- **Level 3 (`tests/tier1_gate/`, `tests/qt6_popup_test/`):** `LayerShellQt` surface placement and offscreen Qt 6 / QML rendering checks.
- **Level 4 (`tools/`):** Search & launcher latency microbenchmarks + full QEMU boot matrix & ISO runtime regression suites.

---

## 3. Unit Testing (`tests/unit/` via CTest)

- Pure C++20 assertion suites (zero external test framework lock-in) registered with CMake `CTest`.
- Targets run in seconds via `ctest --test-dir build/ci --output-on-failure -R "unit_test_|test_"`.

---

## 4. Integration & Headless Wayland Testing

- Headless compositor integration tests execute via `wlroots` headless backend (`WLR_BACKENDS=headless`) inside `tests/integration/` and `tests/smoke/`.

---

## 5. UI & Qt 6 Layer-Shell Testing

- Component render binaries (`test-shell-render`, `test-dock-render`, `test-launcher-render`, `test-settings-render`) verify QML scene loading and token bindings headlessly under `QT_QPA_PLATFORM=offscreen`.
- `tests/tier1_gate/` and `tests/qt6_popup_test/` verify layer-shell exclusive zones and Wayland popup geometry.

---

## 6. Performance Benchmarks

Standalone C++20 benchmarks under `tools/`:
- `tools/tinexus-search-bench.cpp` (ranking pipeline latency)
- `tools/bench_launcher_open.cpp` (launcher activation time)

---

## 7. Live ISO & Hardware E2E Suites

End-to-end validation scripts under `tools/` (`test_live_e2e.py`, `run_full_platform_regression.sh`, `test_session_lock_security.sh`, `test_audio_e2e.cpp`) boot the full ISO in QEMU and test audio, networking, Wayland windows, SDDM login, and lock-screen isolation.

---

## 8. Memory Sanitizer & Static Analysis Gates

- Enable `-DTINEXUS_ENABLE_SANITIZERS=ON` (ASan + UBSan) via `--preset ci`.
- Enforce `.clang-format` formatting and `.clang-tidy` checks cleanly.

---

## 9. Wayland Protocol Conformance

Automated tests under `tools/test_wayland_globals.c` and `tests/integration/` verify `zwlr_layer_shell_v1`, `ext-session-lock-v1`, `wlr-foreign-toplevel-management-v1`, and custom `tinexus-*-v1` protocol dispatch.

---

## 10. CI Automation & Quality Gates

`.github/workflows/ci.yml` executes clean Ninja configuration, unit test compilation, core daemon compilation, and `ctest` execution on every push and pull request.

---

*Document End: 12_TESTING_STRATEGY.md*
