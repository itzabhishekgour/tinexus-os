// SPDX-License-Identifier: GPL-2.0-or-later
#include "SettingsBridge.hpp"
#include "controllers/DisplayController.hpp"

#include <ipcd/protocol/display_protocol.hpp>
#include <ipcd/protocol/header.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QStringList>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace {

int fail(const std::string& msg) {
    std::fprintf(stderr, "FAIL: %s\n", msg.c_str());
    return 1;
}

bool writeTextFile(const QString& path, const QByteArray& content) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(content) == content.size();
}

QString readTextFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll());
}

int parseDisplayScaleIdx(const QString& toml) {
    const auto lines = toml.split('\n');
    for (const auto& raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("display_scale_idx"))) {
            const qsizetype eq = line.indexOf('=');
            if (eq > 0) {
                bool ok = false;
                const int v = line.mid(eq + 1).trimmed().toInt(&ok);
                if (ok) return v;
            }
        }
    }
    return -1;
}

} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) return fail("failed to create temp dir");

    const QString cfgBase = tmpDir.path() + QStringLiteral("/config");
    const QString runBase = tmpDir.path() + QStringLiteral("/run");
    const QString cfgDir = cfgBase + QStringLiteral("/tinexus");
    const QString runDir = runBase + QStringLiteral("/tinexus");
    QDir().mkpath(cfgDir);
    QDir().mkpath(runDir);

    qputenv("XDG_CONFIG_HOME", cfgBase.toUtf8());
    qputenv("XDG_RUNTIME_DIR", runBase.toUtf8());
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/tinexus-test-bus");

    const QString settingsPath = cfgDir + QStringLiteral("/settings.toml");
    const QString outputsPath = runDir + QStringLiteral("/outputs");

    const QByteArray initialOutputs =
        "output|eDP-1|1920x1080|120015|1|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Test|Panel|S1\n"
        "projection|0\n";
    if (!writeTextFile(outputsPath, initialOutputs)) return fail("failed to write outputs");

    // Seed disagreeing settings.toml (scale 1.5 = idx 2) while compositor telemetry reports 1.0 (idx 0).
    const QByteArray disagreeingSettings =
        "version = 1\n"
        "theme_mode = \"Light\"\n"
        "display_scale_idx = 2\n"
        "resolution = \"1920x1080\"\n"
        "refresh_mhz = 120015\n"
        "\n[display]\n"
        "scale = 1.5\n"
        "resolution = \"1920x1080\"\n";
    if (!writeTextFile(settingsPath, disagreeingSettings)) return fail("failed to write settings.toml");

    QGuiApplication app(argc, argv);

    {
        tinexus::settings_ui::SettingsBridge bridge;
        auto* disp = bridge.findChild<tinexus::settings_ui::DisplayController*>();
        if (!disp) return fail("DisplayController child not found");

        // Test 1: Startup load must NOT overwrite live telemetry scale (1.0) with stale settings.toml (1.5).
        if (bridge.displayScaleIndex() != 0) {
            return fail("startup loaded stale settings.toml scale (" +
                        std::to_string(bridge.displayScaleIndex()) +
                        ") instead of live outputs scale (0)");
        }

        // Test 2: Changing scale in UI (preview before Keep) must NOT emit settingModified("display_scale_idx")
        // and must NOT persist display_scale_idx = 2 into settings.toml even if saveConfig() runs!
        QStringList modifiedKeys;
        QObject::connect(disp, &tinexus::settings_ui::DisplayController::settingModified,
                         &app, [&](const QString& key, const QVariant&) {
            modifiedKeys.push_back(key);
        });
        bridge.setDisplayScaleIndex(2);
        if (bridge.displayScaleIndex() != 2) {
            return fail("preview displayScaleIndex did not update in UI");
        }
        if (modifiedKeys.contains(QStringLiteral("display_scale_idx"))) {
            return fail("setDisplayScaleIndex() emitted settingModified('display_scale_idx') before Keep!");
        }
        bridge.saveConfig();
        const int savedBeforeKeep = parseDisplayScaleIdx(readTextFile(settingsPath));
        if (savedBeforeKeep != 0) {
            return fail("saveConfig() persisted unconfirmed scale idx=" +
                        std::to_string(savedBeforeKeep) + " before Keep (expected 0)");
        }

        // Test 3: Revert / timeout (compositor returns scale=1.0 with no revert_pending) leaves zero trace.
        if (!writeTextFile(outputsPath, initialOutputs)) return fail("failed to rewrite outputs");
        disp->refreshHardware();
        if (bridge.displayScaleIndex() != 0) {
            return fail("after revert telemetry, displayScaleIndex=" +
                        std::to_string(bridge.displayScaleIndex()) + " (expected 0)");
        }
        bridge.saveConfig();
        const int savedAfterRevert = parseDisplayScaleIdx(readTextFile(settingsPath));
        if (savedAfterRevert != 0) {
            return fail("after revert, settings.toml display_scale_idx=" +
                        std::to_string(savedAfterRevert) + " (expected 0)");
        }

        // Test 4: After compositor confirms kept scale=1.5, telemetry updates committed scale to 2.
        const QByteArray keptOutputs =
            "output|eDP-1|1920x1080|120015|1.5|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Test|Panel|S1\n"
            "projection|0\n";
        if (!writeTextFile(outputsPath, keptOutputs)) return fail("failed to write kept outputs");
        disp->refreshHardware();
        if (bridge.displayScaleIndex() != 2) {
            return fail("after kept telemetry 1.5, displayScaleIndex=" +
                        std::to_string(bridge.displayScaleIndex()) + " (expected 2)");
        }
        bridge.saveConfig();
        const int savedAfterKeep = parseDisplayScaleIdx(readTextFile(settingsPath));
        if (savedAfterKeep != 2) {
            return fail("after kept telemetry 1.5, settings.toml display_scale_idx=" +
                        std::to_string(savedAfterKeep) + " (expected 2)");
        }

        // Test 5: keepDisplayChanges() must NOT show "saved" before compositor reports DISPLAY_CONFIG_RESULT,
        // must show the error on ok=0 (without updating committedScaleIndex), and only show "saved" on ok=1.
        const QString ipcPath = runDir + QStringLiteral("/ipc.sock");
        ::unlink(ipcPath.toUtf8().constData());
        const int srvFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (srvFd < 0) return fail("failed to create mock ipc socket");
        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strncpy(addr.sun_path, ipcPath.toUtf8().constData(), sizeof(addr.sun_path) - 1);
        if (::bind(srvFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(srvFd, 4) != 0) {
            ::close(srvFd);
            return fail("failed to bind/listen mock ipc socket");
        }

        struct ToastRecord { QString msg; bool isErr; };
        std::vector<ToastRecord> toasts;
        QObject::connect(disp, &tinexus::settings_ui::DisplayController::toastRequested,
                         &app, [&](const QString& msg, bool isErr) {
            toasts.push_back({msg, isErr});
        });

        auto pumpEvents = [&](int ms) {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < ms) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                ::usleep(2000);
            }
        };

        auto acceptClient = [&]() -> int {
            for (int i = 0; i < 50; ++i) {
                const int c = ::accept4(srvFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (c >= 0) return c;
                pumpEvents(5);
            }
            return -1;
        };

        auto sendResult = [&](int clientFd, bool ok, const char* msg) {
            using namespace tinexus::ipcd::protocol;
            struct {
                Header hdr;
                DisplayConfigResultPayload pld;
            } __attribute__((packed)) pkt{};
            pkt.hdr.magic = TINEXUS_IPC_MAGIC;
            pkt.hdr.version = TINEXUS_IPC_VERSION_1;
            pkt.hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::DISPLAY_CONFIG_RESULT);
            pkt.hdr.payload_len = sizeof(pkt.pld);
            pkt.pld.ok = ok ? 1 : 0;
            pkt.pld.pending_confirmation = ok ? 0 : 1;
            pkt.pld.revert_seconds_remaining = ok ? 0 : 12;
            pkt.pld.reverted = 0;
            std::strncpy(pkt.pld.message, msg, sizeof(pkt.pld.message) - 1);
            const ssize_t n = ::send(clientFd, &pkt, sizeof(pkt), MSG_NOSIGNAL);
            (void)n;
            pumpEvents(80);
        };

        // Preview 200% (idx=3) while committed is still 150% (idx=2).
        // Mirror compositor behavior: outputs file reflects live preview 2.0 with revert_pending.
        const QByteArray preview200Outputs =
            "output|eDP-1|1920x1080|120015|2|0|0|1920x1080@120015|1920x1080@120015|1|0|0|0|1||Test|Panel|S1\n"
            "projection|0\n"
            "revert_pending|15\n";
        if (!writeTextFile(outputsPath, preview200Outputs)) {
            ::close(srvFd);
            return fail("failed to write preview outputs");
        }
        bridge.setDisplayScaleIndex(3);
        const int clientFd = acceptClient();
        if (clientFd < 0) {
            ::close(srvFd);
            return fail("DisplayController did not connect to mock ipc.sock");
        }
        toasts.clear();

        disp->keepDisplayChanges();
        pumpEvents(40);
        for (const auto& t : toasts) {
            if (!t.isErr && t.msg.contains(QStringLiteral("saved"), Qt::CaseInsensitive)) {
                ::close(clientFd);
                ::close(srvFd);
                return fail("keepDisplayChanges() showed 'saved' BEFORE compositor reported DISPLAY_CONFIG_RESULT!");
            }
        }
        if (disp->committedScaleIndex() != 2) {
            ::close(clientFd);
            ::close(srvFd);
            return fail("keepDisplayChanges() updated committedScaleIndex BEFORE compositor confirmed!");
        }

        // Now compositor reports save failure (ok=0).
        sendResult(clientFd, false, "Display settings were not saved: rename failed (errno=21)");
        bool sawErrorToast = false;
        for (const auto& t : toasts) {
            if (!t.isErr && t.msg.contains(QStringLiteral("saved"), Qt::CaseInsensitive)) {
                ::close(clientFd);
                ::close(srvFd);
                return fail("keepDisplayChanges() showed 'saved' after ok=0 failure!");
            }
            if (t.isErr && t.msg.contains(QStringLiteral("errno=21"))) {
                sawErrorToast = true;
            }
        }
        if (!sawErrorToast) {
            ::close(clientFd);
            ::close(srvFd);
            return fail("keepDisplayChanges() did not show compositor error toast on ok=0!");
        }
        if (disp->committedScaleIndex() != 2) {
            ::close(clientFd);
            ::close(srvFd);
            return fail("committedScaleIndex changed despite ok=0 failure!");
        }

        // Now retry Keep and have compositor report success (ok=1).
        toasts.clear();
        disp->keepDisplayChanges();
        pumpEvents(40);
        if (!toasts.empty()) {
            ::close(clientFd);
            ::close(srvFd);
            return fail("retry keepDisplayChanges() emitted toast before DISPLAY_CONFIG_RESULT!");
        }
        sendResult(clientFd, true, "Display settings saved");
        bool sawSavedToast = false;
        for (const auto& t : toasts) {
            if (!t.isErr && t.msg.contains(QStringLiteral("saved"), Qt::CaseInsensitive)) {
                sawSavedToast = true;
            }
        }
        if (!sawSavedToast || disp->committedScaleIndex() != 3) {
            ::close(clientFd);
            ::close(srvFd);
            return fail("keepDisplayChanges() did not emit 'saved' and commit scale after ok=1!");
        }
        ::close(clientFd);
        ::close(srvFd);
    }

    std::printf("PASS: test_display_scale_persistence\n");
    return 0;
}
