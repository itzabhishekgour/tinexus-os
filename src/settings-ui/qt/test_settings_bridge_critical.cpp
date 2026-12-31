// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsBridge.hpp"
#include "controllers/AsyncUiDispatch.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

using tinexus::settings_ui::SettingsBridge;

namespace {

int fail(const char* msg) {
    std::cerr << "FAIL: " << msg << "\n";
    return 1;
}

int failDetail(const QString& msg) {
    std::cerr << "FAIL: " << msg.toStdString() << "\n";
    return 1;
}

// Parse TOML file strictly by section name ("root", "personalization", "wallpaper", "dock").
QMap<QString, QMap<QString, QString>> parseTomlBySection(const QString& path) {
    QMap<QString, QMap<QString, QString>> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    QString section = QStringLiteral("root");
    const QString text = QString::fromUtf8(f.readAll());
    for (const QString& rawLine : text.split(QLatin1Char('\n'))) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            section = line.mid(1, line.size() - 2).trimmed();
            continue;
        }
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq > 0) {
            const QString key = line.left(eq).trimmed();
            const QString val = line.mid(eq + 1).trimmed();
            out[section][key] = val;
        }
    }
    return out;
}

int runTomlScopingTest(const QString& configPath) {
    // Seed a legacy broken settings.toml where root keys were written under [wallpaper]
    const QByteArray legacyToml =
        "# legacy broken settings.toml\n"
        "accent_index = 4\n"
        "font_size_idx = 2\n"
        "wallpaper_path = \"/tmp/dummy-wall.png\"\n"
        "wallpaper_mode = \"fit\"\n"
        "\n[personalization]\n"
        "wallpaper_path = \"/tmp/dummy-wall.png\"\n"
        "\n[wallpaper]\n"
        "path = \"/tmp/dummy-wall.png\"\n"
        "mode = \"fit\"\n"
        "theme_mode = \"Light\"\n"
        "theme = \"light\"\n"
        "display_scale_idx = 2\n"
        "night_light = true\n"
        "night_light_temp = 3500\n"
        "screen_timeout_min = 7\n"
        "sleep_after_min = 25\n"
        "battery_pct_mode = 2\n"
        "clock_24h = true\n"
        "alttab_style = \"stage\"\n"
        "reduced_motion = true\n"
        "num_lock_startup = \"on\"\n"
        "disable_while_typing = false\n"
        "lock_on_sleep = false\n"
        "clipboard_history_size = 123\n"
        "\n[dock]\n"
        "dock_icon_size = 54\n"
        "dock_auto_hide = true\n";
    {
        QFile f(configPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail("cannot seed legacy settings.toml");
        f.write(legacyToml);
    }

    SettingsBridge bridge;
    // 1. Existing broken file MUST still load every user setting with zero loss
    if (bridge.accentIndex() != 4) return fail("accent_index lost");
    if (bridge.fontSizeIndex() != 2) return fail("font_size_idx lost");
    if (bridge.themeMode() != QStringLiteral("Light")) return failDetail("theme_mode lost: " + bridge.themeMode());
    if (bridge.displayScaleIndex() != 2) return fail("display_scale_idx lost");
    if (!bridge.nightLight()) return fail("night_light lost");
    if (bridge.nightLightTemp() != 3500) return fail("night_light_temp lost");
    if (bridge.screenTimeoutMin() != 7) return fail("screen_timeout_min lost");
    if (bridge.sleepAfterMin() != 25) return fail("sleep_after_min lost");
    if (bridge.batteryPctMode() != 2) return fail("battery_pct_mode lost");
    if (!bridge.clock24h()) return fail("clock_24h lost");
    if (bridge.alttabStyle() != QStringLiteral("stage")) return fail("alttab_style lost");
    if (!bridge.reducedMotion()) return fail("reduced_motion lost");
    if (bridge.numLockStartup() != QStringLiteral("on")) return fail("num_lock_startup lost");
    if (bridge.disableWhileTyping()) return fail("disable_while_typing lost");
    if (bridge.lockOnSleep()) return fail("lock_on_sleep lost");
    if (bridge.clipboardHistorySize() != 123) return fail("clipboard_history_size lost");
    if (bridge.dockIconSize() != 54) return fail("dock_icon_size lost");
    if (!bridge.dockAutoHide()) return fail("dock_auto_hide lost");

    // 2. Trigger saveConfig() via a harmless toggle
    bridge.setClock24h(false);

    // 3. Re-parse strictly by TOML section
    const auto sections = parseTomlBySection(configPath);
    const QStringList requiredRootKeys = {
        QStringLiteral("accent_index"),
        QStringLiteral("font_size_idx"),
        QStringLiteral("theme_mode"),
        QStringLiteral("theme"),
        QStringLiteral("display_scale_idx"),
        QStringLiteral("night_light"),
        QStringLiteral("night_light_temp"),
        QStringLiteral("vrr_enabled"),
        QStringLiteral("ask_to_join"),
        QStringLiteral("screen_timeout_min"),
        QStringLiteral("sleep_after_min"),
        QStringLiteral("power_profile_idx"),
        QStringLiteral("battery_pct_mode"),
        QStringLiteral("clock_24h"),
        QStringLiteral("alttab_style"),
        QStringLiteral("reduced_motion"),
        QStringLiteral("num_lock_startup"),
        QStringLiteral("disable_while_typing"),
        QStringLiteral("lock_on_sleep"),
        QStringLiteral("pam_auth"),
        QStringLiteral("clipboard_history_size"),
        QStringLiteral("guard_enabled"),
        QStringLiteral("sandbox_enabled"),
    };
    const auto& rootSec = sections[QStringLiteral("root")];
    const auto& wallSec = sections[QStringLiteral("wallpaper")];
    for (const QString& k : requiredRootKeys) {
        if (!rootSec.contains(k)) {
            return failDetail(QStringLiteral("root key '%1' missing from [root] section (found in [wallpaper]=%2)")
                                  .arg(k, wallSec.contains(k) ? QStringLiteral("true") : QStringLiteral("false")));
        }
        if (wallSec.contains(k)) {
            return failDetail(QStringLiteral("root key '%1' leaked into [wallpaper] section").arg(k));
        }
    }
    if (!wallSec.contains(QStringLiteral("path")) || !wallSec.contains(QStringLiteral("mode"))) {
        return fail("[wallpaper] missing path/mode");
    }
    std::cout << "PASS: toml-scoping (all " << requiredRootKeys.size() << " root keys in [root], legacy broken file loaded cleanly)\n";
    return 0;
}

int runLoadNoRewriteTest(const QString& configPath) {
    const QByteArray initialToml =
        "# sentinel_keep = 1\n"
        "accent_index = 4\n"
        "font_size_idx = 2\n"
        "theme_mode = \"Light\"\n"
        "display_scale_idx = 2\n"
        "night_light = true\n"
        "night_light_temp = 3700\n"
        "screen_timeout_min = 7\n"
        "sleep_after_min = 25\n"
        "clipboard_history_size = 123\n"
        "lock_on_sleep = false\n"
        "clock_24h = true\n";
    {
        QFile f(configPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail("cannot seed initial settings.toml");
        f.write(initialToml);
    }

    SettingsBridge bridge;
    // 1. File MUST be byte-for-byte untouched during SettingsBridge construction/loadConfig()
    QFile after(configPath);
    if (!after.open(QIODevice::ReadOnly)) return fail("cannot re-read settings.toml");
    const QByteArray afterBytes = after.readAll();
    if (afterBytes != initialToml) {
        return fail("loadConfig() rewrote settings.toml mid-read (sentinel/bytes changed)");
    }
    // 2. Startup MUST NOT trigger a 15s display revert confirmation
    if (bridge.displayRevertSeconds() != 0) {
        return fail("loadConfig() triggered displayRevertSeconds != 0 on startup");
    }
    // 3. Every value MUST still be loaded correctly
    if (bridge.accentIndex() != 4) return fail("accent_index mismatch");
    if (bridge.displayScaleIndex() != 2) return fail("display_scale_idx mismatch");
    if (!bridge.nightLight()) return fail("night_light mismatch");
    if (bridge.nightLightTemp() != 3700) return fail("night_light_temp mismatch");
    if (bridge.screenTimeoutMin() != 7) return fail("screen_timeout_min mismatch");
    if (bridge.sleepAfterMin() != 25) return fail("sleep_after_min mismatch");
    if (bridge.clipboardHistorySize() != 123) return fail("clipboard_history_size mismatch");
    if (bridge.lockOnSleep()) return fail("lock_on_sleep mismatch");
    if (!bridge.clock24h()) return fail("clock_24h mismatch");

    std::cout << "PASS: load-no-rewrite (settings.toml byte-identical after load, displayConfirmPending=false, all values loaded)\n";
    return 0;
}

int runAsyncSafetyTest() {
    // 1. Concurrent teardown stress on AsyncUiDispatch (no UAF/crash)
    for (int iter = 0; iter < 50; ++iter) {
        auto* obj = new QObject();
        auto dispatch = std::make_shared<tinexus::settings_ui::AsyncUiDispatch>(obj);
        std::atomic<int> hits{0};
        std::vector<std::thread> workers;
        for (int t = 0; t < 4; ++t) {
            workers.emplace_back([dispatch, &hits]() {
                for (int i = 0; i < 50; ++i) {
                    dispatch->post<QObject>([&hits](QObject*) { hits.fetch_add(1, std::memory_order_relaxed); });
                }
            });
        }
        std::this_thread::yield();
        dispatch->invalidate();
        delete obj;
        for (auto& w : workers) w.join();
        QCoreApplication::processEvents();
    }

    // 2. Verify none of the 6 background-worker controllers dereference QPointer on std::thread
    const QStringList controllers = {
        QStringLiteral("AboutController.cpp"),
        QStringLiteral("SystemController.cpp"),
        QStringLiteral("BluetoothController.cpp"),
        QStringLiteral("NetworkController.cpp"),
        QStringLiteral("AudioController.cpp"),
        QStringLiteral("UsersController.cpp"),
    };
    const QString base = QStringLiteral(TINEXUS_SRC_DIR "/src/settings-ui/qt/controllers/");
    for (const QString& name : controllers) {
        QFile f(base + name);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return failDetail(QStringLiteral("cannot open controller: %1").arg(base + name));
        }
        const QString text = QString::fromUtf8(f.readAll());
        if (text.contains(QStringLiteral("std::thread([self")) ||
            text.contains(QStringLiteral("self->m_updatesAvailable"))) {
            return failDetail(QStringLiteral("%1 still captures/dereferences QPointer on std::thread").arg(name));
        }
        if (text.contains(QStringLiteral("QPointer<"))) {
            // Ensure remaining QPointer usage (if any) is strictly single-threaded QDBusPendingCallWatcher
            if (text.contains(QStringLiteral("std::thread")) && text.contains(QStringLiteral("if (!self) return;"))) {
                // Allowed only if no std::thread uses self
                for (const QString& line : text.split(QLatin1Char('\n'))) {
                    if (line.contains(QStringLiteral("std::thread")) && line.contains(QStringLiteral("self"))) {
                        return failDetail(QStringLiteral("%1 passes QPointer into std::thread: %2").arg(name, line.trimmed()));
                    }
                }
            }
        }
    }

    // 3. Rapid SettingsBridge create/destroy with async polls in flight
    for (int i = 0; i < 5; ++i) {
        auto* bridge = new SettingsBridge();
        delete bridge;
    }
    QCoreApplication::processEvents();
    std::cout << "PASS: async-safety (AsyncUiDispatch 50x4 stress OK, 0 worker-thread QPointer captures, 5 rapid SettingsBridge teardowns OK)\n";
    return 0;
}

int runProxyTestStateTest() {
    SettingsBridge bridge;
    int stateChangedCount = 0;
    QObject::connect(&bridge, &SettingsBridge::proxyStateChanged, [&]() {
        ++stateChangedCount;
    });

    // 1. Clicking Test Connection in Manual mode MUST NOT emit proxyStateChanged()
    //    (otherwise NetworkPage resets draftMode/inputs back to saved config "off").
    bridge.testProxyConnection(
        QStringLiteral("manual"),
        QStringLiteral("127.0.0.1"),
        QStringLiteral("1"),
        QString(),
        QString(),
        QString());
    if (stateChangedCount != 0) {
        return failDetail(QStringLiteral("testProxyConnection emitted proxyStateChanged %1 time(s)").arg(stateChangedCount));
    }
    if (bridge.proxyTestResult().isEmpty()) {
        return fail("expected in-progress test result message");
    }

    // 2. Clearing while in-flight must clear immediately AND prevent the stale thread result from appearing.
    bridge.clearProxyTestResult();
    if (!bridge.proxyTestResult().isEmpty() || bridge.proxyTestOk() || !bridge.proxyValidationError().isEmpty()) {
        return fail("clearProxyTestResult did not clear state immediately");
    }
    for (int i = 0; i < 40; ++i) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    if (!bridge.proxyTestResult().isEmpty() || bridge.proxyTesting()) {
        return failDetail(QStringLiteral("stale in-flight test result leaked after clear: %1").arg(bridge.proxyTestResult()));
    }

    // 3. Invalid input populates validation/test error, then clearProxyTestResult removes both.
    bridge.testProxyConnection(
        QStringLiteral("manual"),
        QStringLiteral("http://bad"),
        QStringLiteral("3128"),
        QString(),
        QString(),
        QString());
    if (bridge.proxyValidationError().isEmpty() || bridge.proxyTestResult().isEmpty()) {
        return fail("expected validation/test error for invalid host");
    }
    if (stateChangedCount != 0) {
        return fail("invalid testProxyConnection emitted proxyStateChanged");
    }
    bridge.clearProxyTestResult();
    if (!bridge.proxyValidationError().isEmpty() || !bridge.proxyTestResult().isEmpty()) {
        return fail("clearProxyTestResult failed to clear validation/test error");
    }

    // 4. In Off mode, testProxyConnection leaves test result empty (no old result shown).
    bridge.testProxyConnection(
        QStringLiteral("off"),
        QString(),
        QString(),
        QString(),
        QString(),
        QString());
    if (!bridge.proxyTestResult().isEmpty()) {
        return fail("Off mode should not produce a proxy test result");
    }

    std::cout << "PASS: proxy-test-state (0 proxyStateChanged on Test, immediate+in-flight clear OK, Off mode empty)\n";
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmpHome;
    if (!tmpHome.isValid()) return fail("cannot create temp dir");
    const QString cfgDir = tmpHome.path() + QStringLiteral("/.config/tinexus");
    QDir().mkpath(cfgDir);
    const QString cfgHome = tmpHome.path() + QStringLiteral("/.config");
    qputenv("HOME", tmpHome.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfgHome.toUtf8());

    QGuiApplication app(argc, argv);
    const QString mode = (argc > 1) ? QString::fromUtf8(argv[1]) : QStringLiteral("toml-scoping");
    const QString cfgPath = cfgDir + QStringLiteral("/settings.toml");
    if (mode == QStringLiteral("toml-scoping")) return runTomlScopingTest(cfgPath);
    if (mode == QStringLiteral("load-no-rewrite")) return runLoadNoRewriteTest(cfgPath);
    if (mode == QStringLiteral("async-safety")) return runAsyncSafetyTest();
    if (mode == QStringLiteral("proxy-test-state")) return runProxyTestStateTest();
    return fail("unknown mode");
}
