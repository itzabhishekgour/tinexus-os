// SPDX-License-Identifier: GPL-2.0-or-later
#include <common/GpuInfoCache.hpp>
#include <ui_helpers/AsyncGpuProbe.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

using namespace tinexus::hardware;
using tinexus::common::ui::AsyncGpuProbe;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

void write_file(const std::string& path, const std::string& content, mode_t mode = 0644) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
    out.close();
    ::chmod(path.c_str(), mode);
}

void create_fake_drm(const std::string& base_drm, int card_count) {
    std::filesystem::create_directories(base_drm);
    for (int i = 0; i < card_count; ++i) {
        const std::string card = base_drm + "/card" + std::to_string(i);
        std::filesystem::create_directories(card);
        // Connector dirs must not be counted as extra GPUs.
        std::filesystem::create_directories(card + "-eDP-1");
    }
}

AsyncGpuProbe::Config make_cfg(const std::string& root,
                               const std::string& helper_bin,
                               int drm_count,
                               int timeout_ms = 2000) {
    const std::string drm_dir = root + "/drm";
    create_fake_drm(drm_dir, drm_count);
    const std::string boot_id_file = root + "/boot_id";
    write_file(boot_id_file, "boot-uuid-1234\n");

    AsyncGpuProbe::Config cfg;
    cfg.cachePath = root + "/gpu_info.cache";
    cfg.runtimeGpuPath = root + "/runtime_gpu";
    cfg.legacyGpuPath = root + "/legacy_gpu";
    cfg.baseDrm = drm_dir;
    cfg.bootIdPath = boot_id_file;
    cfg.rendererKey = "OpenGL ES 2 (wlroots test)";
    cfg.useBinaryOverride = true;
    cfg.helperBinaryOverride = helper_bin;
    cfg.timeoutMs = timeout_ms;
    return cfg;
}

QString run_probe_and_wait(AsyncGpuProbe& probe, const AsyncGpuProbe::Config& cfg, int max_wait_ms = 3000) {
    QEventLoop loop;
    QString result;
    bool got = false;
    const bool started = probe.startAsync(cfg, [&](const QString& val) {
        result = val;
        got = true;
        loop.quit();
    });
    if (started && !got) {
        QTimer guard;
        guard.setSingleShot(true);
        QObject::connect(&guard, &QTimer::timeout, &loop, &QEventLoop::quit);
        guard.start(max_wait_ms);
        loop.exec();
    }
    check(got, "async probe callback fired");
    return result;
}

void test_label_validation() {
    check(is_valid_gpu_label("Vendor GPU A / Vendor GPU B"), "multi-GPU label valid");
    check(!is_valid_gpu_label(""), "empty label invalid");
    check(!is_valid_gpu_label("Unknown"), "Unknown rejected");
    check(!is_valid_gpu_label("Unknown GPU"), "Unknown GPU rejected");
    check(!is_valid_gpu_label("Hardware GPU"), "Hardware GPU rejected");
    check(!is_valid_gpu_label("Detecting\xe2\x80\xa6"), "Detecting ellipsis rejected");
    check(!is_valid_gpu_label("GPU\nInjected"), "newline rejected");
    check(!is_valid_gpu_label(std::string(600, 'A')), "oversized label rejected");
    check(!is_valid_gpu_label("{\"component\":\"x\",\"message\":\"log\"}"), "JSON log line rejected");
    check(extract_gpu_label_from_output(
              "{\"component\":\"probe\",\"level\":\"INFO\",\"message\":\"hi\"}\n"
              "Example GPU A / Example GPU B\n") == "Example GPU A / Example GPU B",
          "JSON log lines skipped when extracting GPU label");
}

void test_cache_present_and_staleness() {
    QTemporaryDir tmp;
    assert(tmp.isValid());
    const std::string root = tmp.path().toStdString();
    auto cfg = make_cfg(root, "", 2);

    GpuCacheEntry entry;
    entry.gpus = "Example GPU 1 / Example GPU 2";
    entry.drm_count = 2;
    entry.boot_id = "boot-uuid-1234";
    entry.renderer = cfg.rendererKey;
    check(write_gpu_cache_file(cfg.cachePath, entry), "write_gpu_cache_file succeeds");

    struct stat st{};
    check(::stat(cfg.cachePath.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600,
          "cache file created with 0600 mode");

    check(AsyncGpuProbe::tryReadFreshCache(cfg) == QStringLiteral("Example GPU 1 / Example GPU 2"),
          "fresh multi-GPU cache returned immediately");

    // Stale boot_id must miss
    write_file(cfg.bootIdPath, "boot-uuid-9999\n");
    check(AsyncGpuProbe::tryReadFreshCache(cfg).isEmpty(), "stale boot_id invalidates cache");
    write_file(cfg.bootIdPath, "boot-uuid-1234\n");

    // Stale drm_count must miss
    auto cfg3 = cfg;
    cfg3.baseDrm = root + "/drm3";
    create_fake_drm(cfg3.baseDrm, 3);
    check(AsyncGpuProbe::tryReadFreshCache(cfg3).isEmpty(), "changed drm_count invalidates cache");

    // Stale renderer must miss
    auto cfgR = cfg;
    cfgR.rendererKey = "Vulkan (wlroots test)";
    check(AsyncGpuProbe::tryReadFreshCache(cfgR).isEmpty(), "changed renderer invalidates cache");

    // Single-GPU compositor runtime cache fast-path
    auto cfg1 = make_cfg(root + "/single", "", 1);
    std::filesystem::create_directories(root + "/single");
    cfg1 = make_cfg(root + "/single", "", 1);
    write_file(cfg1.runtimeGpuPath, "Single Integrated GPU\n");
    check(AsyncGpuProbe::tryReadFreshCache(cfg1) == QStringLiteral("Single Integrated GPU"),
          "single-GPU compositor cache fast-path works");

    // Pixman fast-path
    auto cfgPix = cfg;
    cfgPix.rendererKey = "Pixman Software Rasterizer (wlroots test)";
    check(AsyncGpuProbe::tryReadFreshCache(cfgPix) == QStringLiteral("Pixman Software Rasterizer"),
          "pixman fast-path avoids probing");
}

void test_cache_corrupt_and_symlink() {
    QTemporaryDir tmp;
    assert(tmp.isValid());
    const std::string root = tmp.path().toStdString();

    const std::string fake_helper = root + "/fake_probe.sh";
    write_file(fake_helper, "#!/bin/sh\necho 'Repaired GPU A / Repaired GPU B'\n", 0755);
    auto cfg = make_cfg(root, fake_helper, 2);

    // Garbage content
    write_file(cfg.cachePath, "not a valid cache\ngarbage=1\n");
    check(!read_gpu_cache_file(cfg.cachePath).has_value(), "garbage cache rejected");
    check(AsyncGpuProbe::tryReadFreshCache(cfg).isEmpty(), "garbage cache triggers miss");

    // Bad version
    write_file(cfg.cachePath, "version=99\ndrm_count=2\nboot_id=boot-uuid-1234\nrenderer=x\ngpus=Foo\n");
    check(!read_gpu_cache_file(cfg.cachePath).has_value(), "unsupported version rejected");

    // Symlink rejected
    const std::string target = root + "/real_target";
    write_file(target, "version=1\ndrm_count=2\nboot_id=boot-uuid-1234\nrenderer=" + cfg.rendererKey + "\ngpus=Symlink GPU\n");
    std::filesystem::remove(cfg.cachePath);
    std::filesystem::create_symlink(target, cfg.cachePath);
    check(!read_gpu_cache_file(cfg.cachePath).has_value(), "symlink cache rejected");
    std::filesystem::remove(cfg.cachePath);

    // Async probe repairs corrupt cache via helper
    write_file(cfg.cachePath, "corrupt");
    AsyncGpuProbe probe;
    const QString out = run_probe_and_wait(probe, cfg);
    check(out == QStringLiteral("Repaired GPU A / Repaired GPU B"), "helper output returned on corrupt cache");
    check(AsyncGpuProbe::tryReadFreshCache(cfg) == QStringLiteral("Repaired GPU A / Repaired GPU B"),
          "repaired cache persisted and fresh");
}

void test_cache_missing_and_helper_behavior() {
    QTemporaryDir tmp;
    assert(tmp.isValid());
    const std::string root = tmp.path().toStdString();

    // 1. Missing cache + working helper
    const std::string ok_dir = root + "/ok";
    std::filesystem::create_directories(ok_dir);
    const std::string ok_helper = ok_dir + "/ok_probe.sh";
    write_file(ok_helper, "#!/bin/sh\necho 'Probed Primary / Probed Secondary'\n", 0755);
    auto ok_cfg = make_cfg(ok_dir, ok_helper, 2);
    check(AsyncGpuProbe::tryReadFreshCache(ok_cfg).isEmpty(), "missing cache returns empty");
    {
        AsyncGpuProbe probe;
        const QString out = run_probe_and_wait(probe, ok_cfg);
        check(out == QStringLiteral("Probed Primary / Probed Secondary"), "missing cache spawns helper");
        check(AsyncGpuProbe::tryReadFreshCache(ok_cfg) == out, "missing cache populated after helper");
    }

    // 2. Helper missing with fallback
    const std::string miss_dir = root + "/miss";
    std::filesystem::create_directories(miss_dir);
    auto miss_cfg = make_cfg(miss_dir, "", 2);
    write_file(miss_cfg.runtimeGpuPath, "Fallback Compositor GPU\n");
    {
        AsyncGpuProbe probe;
        const QString out = run_probe_and_wait(probe, miss_cfg);
        check(out == QStringLiteral("Fallback Compositor GPU"), "missing helper uses compositor fallback");
    }

    // 3. Helper missing with no fallback -> Unknown
    const std::string none_dir = root + "/none";
    std::filesystem::create_directories(none_dir);
    auto none_cfg = make_cfg(none_dir, "", 2);
    {
        AsyncGpuProbe probe;
        const QString out = run_probe_and_wait(probe, none_cfg);
        check(out == QStringLiteral("Unknown"), "missing helper without fallback yields Unknown");
    }

    // 4. Hanging helper -> killed cleanly by timeout, falls back without blocking
    const std::string hang_dir = root + "/hang";
    std::filesystem::create_directories(hang_dir);
    const std::string hang_helper = hang_dir + "/hang_probe.sh";
    write_file(hang_helper, "#!/bin/sh\nsleep 10\necho 'Too Late'\n", 0755);
    auto hang_cfg = make_cfg(hang_dir, hang_helper, 2, 200);
    write_file(hang_cfg.runtimeGpuPath, "Timeout Fallback GPU\n");
    {
        QElapsedTimer elapsed;
        elapsed.start();
        AsyncGpuProbe probe;
        const QString out = run_probe_and_wait(probe, hang_cfg, 2000);
        check(out == QStringLiteral("Timeout Fallback GPU"), "hanging helper falls back cleanly");
        check(elapsed.elapsed() < 1500, "hanging helper timed out promptly");
        check(!probe.isRunning(), "hanging helper terminated after timeout");
    }
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    test_label_validation();
    test_cache_present_and_staleness();
    test_cache_corrupt_and_symlink();
    test_cache_missing_and_helper_behavior();

    if (g_failures > 0) {
        std::cerr << g_failures << " GPU cache test(s) FAILED.\n";
        return 1;
    }
    std::cout << "All GPU info cache & async probe tests PASSED.\n";
    return 0;
}
