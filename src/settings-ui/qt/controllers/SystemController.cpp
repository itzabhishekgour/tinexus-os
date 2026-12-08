// SPDX-License-Identifier: GPL-2.0-or-later
#include "SystemController.hpp"
#include <common/DBusNames.hpp>
#include <common/RuntimePaths.hpp>
#include <common/dbus_power.hpp>
#include <common/logger.hpp>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <sys/reboot.h>
#include <linux/reboot.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

namespace tinexus::settings_ui {

namespace {

bool set_dbus_power_profile(const char* mode) {
    struct Target {
        const char* svc;
        const char* path;
        const char* iface;
    };
    const Target targets[] = {
        {"net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
        {"org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles", "org.freedesktop.UPower.PowerProfiles"},
    };
    for (const auto& t : targets) {
        QDBusInterface props(QString::fromLatin1(t.svc),
                             QString::fromLatin1(t.path),
                             QStringLiteral("org.freedesktop.DBus.Properties"),
                             QDBusConnection::systemBus());
        if (!props.isValid()) continue;
        QDBusMessage reply = props.call(QStringLiteral("Set"),
                                        QString::fromLatin1(t.iface),
                                        QStringLiteral("ActiveProfile"),
                                        QVariant::fromValue(QDBusVariant(QString::fromLatin1(mode))));
        if (reply.type() != QDBusMessage::ErrorMessage) {
            return true;
        }
    }

    // Fallback to tinexus-serviced Supervisor D-Bus power helper (system then session bus)
    for (const QDBusConnection& bus : {QDBusConnection::systemBus(), QDBusConnection::sessionBus()}) {
        if (!bus.isConnected()) continue;
        QDBusInterface sup(tinexus::common::dbus::qservice::Supervisor(),
                           tinexus::common::dbus::qpath::Supervisor(),
                           tinexus::common::dbus::qinterface::Supervisor(),
                           bus);
        if (!sup.isValid()) continue;
        QDBusMessage reply = sup.call(QStringLiteral("SetPowerProfile"), QString::fromLatin1(mode));
        if (reply.type() != QDBusMessage::ErrorMessage && !reply.arguments().isEmpty() &&
            reply.arguments().at(0).toBool()) {
            return true;
        }
    }
    return false;
}

bool apply_cpu_governor_fallback(int index) {
    // 0 = Power Saver, 1 = Balanced, 2 = Performance
    const char* gov_candidates[3][3] = {
        {"powersave", "conservative", nullptr},
        {"schedutil", "ondemand", "powersave"},
        {"performance", "schedutil", nullptr}
    };
    const char* epp_modes[] = {"power", "balance_performance", "performance"};

    bool any_written = false;
    std::error_code ec;
    if (!fs::exists("/sys/devices/system/cpu", ec)) return false;

    for (const auto& entry : fs::directory_iterator("/sys/devices/system/cpu", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("cpu", 0) != 0 || name.size() < 4 || !std::isdigit(static_cast<unsigned char>(name[3]))) {
            continue;
        }
        const fs::path cpufreq = entry.path() / "cpufreq";
        if (!fs::exists(cpufreq, ec)) continue;

        std::string avail;
        {
            std::ifstream af(cpufreq / "scaling_available_governors");
            if (af.is_open()) std::getline(af, avail);
        }
        for (int c = 0; gov_candidates[index][c] != nullptr; ++c) {
            const std::string cand = gov_candidates[index][c];
            if (!avail.empty() && avail.find(cand) == std::string::npos) continue;
            std::ofstream gf(cpufreq / "scaling_governor");
            if (gf.is_open()) {
                gf << cand << "\n";
                gf.flush();
                if (!gf.fail()) any_written = true;
                break;
            }
        }
        std::ofstream epf(cpufreq / "energy_performance_preference");
        if (epf.is_open()) {
            epf << epp_modes[index] << "\n";
            epf.flush();
            if (!epf.fail()) any_written = true;
        }
    }
    return any_written;
}

} // namespace

SystemController::SystemController(QObject* parent)
    : QObject(parent)
{
    if (auto bus = QDBusConnection::sessionBus(); bus.isConnected()) {
        bus.connect(
            tinexus::common::dbus::qservice::Clipboard(),
            tinexus::common::dbus::qpath::Clipboard(),
            tinexus::common::dbus::qinterface::Clipboard(),
            QStringLiteral("HistoryChanged"),
            this,
            SLOT(onClipboardHistoryChanged(int)));
    }
    refreshPowerStatus();
    refreshClipboardStatus();
}

void SystemController::refreshPowerStatus() {
    QPointer<SystemController> self(this);
    std::thread([self]() {
        int profileIdx = 1;
        bool resolved = false;
        if (fs::exists("/usr/bin/powerprofilesctl")) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/powerprofilesctl"), {QStringLiteral("get")});
            if (p.waitForFinished(1200) && p.exitCode() == 0) {
                QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                if (out == QStringLiteral("power-saver")) profileIdx = 0;
                else if (out == QStringLiteral("performance")) profileIdx = 2;
                else profileIdx = 1;
                resolved = true;
            }
        }
        if (!resolved) {
            std::ifstream pp("/sys/firmware/acpi/platform_profile");
            if (pp.is_open()) {
                std::string mode;
                pp >> mode;
                if (mode == "low-power" || mode == "quiet") profileIdx = 0;
                else if (mode == "performance") profileIdx = 2;
                else profileIdx = 1;
                resolved = true;
            }
        }
        if (!resolved) {
            std::ifstream gov("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
            if (gov.is_open()) {
                std::string g;
                gov >> g;
                if (g == "powersave" || g == "conservative") profileIdx = 0;
                else if (g == "performance") profileIdx = 2;
                else profileIdx = 1;
            }
        }

        bool hasBat = false;
        int pct = 100;
        bool onBat = false;
        QString stateStr = QStringLiteral("AC Power");

        // 1. Try UPower D-Bus DisplayDevice first
        QDBusInterface upower(QStringLiteral("org.freedesktop.UPower"),
                              QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                              QStringLiteral("org.freedesktop.DBus.Properties"),
                              QDBusConnection::systemBus());
        if (upower.isValid()) {
            QDBusReply<QDBusVariant> present = upower.call(QStringLiteral("Get"),
                                                           QStringLiteral("org.freedesktop.UPower.Device"),
                                                           QStringLiteral("IsPresent"));
            if (present.isValid() && present.value().variant().toBool()) {
                QDBusReply<QDBusVariant> typeR = upower.call(QStringLiteral("Get"),
                                                             QStringLiteral("org.freedesktop.UPower.Device"),
                                                             QStringLiteral("Type"));
                if (!typeR.isValid() || typeR.value().variant().toUInt() == 2) {
                    hasBat = true;
                    QDBusReply<QDBusVariant> pctR = upower.call(QStringLiteral("Get"),
                                                                QStringLiteral("org.freedesktop.UPower.Device"),
                                                                QStringLiteral("Percentage"));
                    if (pctR.isValid()) pct = std::clamp(static_cast<int>(pctR.value().variant().toDouble() + 0.5), 0, 100);
                    QDBusReply<QDBusVariant> stR = upower.call(QStringLiteral("Get"),
                                                               QStringLiteral("org.freedesktop.UPower.Device"),
                                                               QStringLiteral("State"));
                    const uint st = stR.isValid() ? stR.value().variant().toUInt() : 0;
                    if (st == 1) { stateStr = QStringLiteral("Charging"); onBat = false; }
                    else if (st == 2) { stateStr = QStringLiteral("Discharging"); onBat = true; }
                    else if (st == 4) { stateStr = QStringLiteral("Fully Charged"); onBat = false; }
                    else { stateStr = QStringLiteral("Connected to Power"); }
                }
            }
        }

        // 2. Fallback to /sys/class/power_supply/*
        if (!hasBat && fs::exists("/sys/class/power_supply")) {
            try {
                for (const auto& e : fs::directory_iterator("/sys/class/power_supply")) {
                    std::ifstream tf(e.path() / "type");
                    std::string ptype;
                    if (!(tf >> ptype) || ptype != "Battery") continue;
                    hasBat = true;
                    std::ifstream cf(e.path() / "capacity");
                    if (cf.is_open()) {
                        int v = 100;
                        if (cf >> v) pct = std::clamp(v, 0, 100);
                    }
                    std::ifstream sf(e.path() / "status");
                    std::string st;
                    if (std::getline(sf, st)) {
                        while (!st.empty() && (st.back() == '\n' || st.back() == '\r')) st.pop_back();
                        if (!st.empty()) {
                            stateStr = QString::fromStdString(st);
                            onBat = (st == "Discharging");
                        }
                    }
                    break;
                }
            } catch (...) {}
        }

        if (!self) return;
        QMetaObject::invokeMethod(self, [self, profileIdx, hasBat, pct, stateStr, onBat]() {
            if (!self) return;
            if (!self->m_profileLoadedFromConfig) {
                self->m_powerProfileIndex = profileIdx;
                emit self->powerProfileIndexChanged();
            }
            self->m_hasBattery = hasBat;
            self->m_batteryPercent = pct;
            self->m_batteryState = stateStr;
            self->m_onBattery = onBat;
            emit self->batteryStatusChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

void SystemController::setScreenTimeoutMin(int min) {
    min = std::clamp(min, 1, 60);
    if (m_screenTimeoutMin != min) {
        m_screenTimeoutMin = min;
        emit screenTimeoutMinChanged();
        emit settingModified(QStringLiteral("screen_timeout_min"), min);
    }
}

void SystemController::setSleepAfterMin(int min) {
    min = std::clamp(min, 5, 120);
    if (m_sleepAfterMin != min) {
        m_sleepAfterMin = min;
        emit sleepAfterMinChanged();
        emit settingModified(QStringLiteral("sleep_after_min"), min);
    }
}

void SystemController::applyLoadedPowerProfile(int index) {
    index = std::clamp(index, 0, 2);
    m_profileLoadedFromConfig = true;
    const bool changed = (m_powerProfileIndex != index);
    m_powerProfileIndex = index;
    if (changed) emit powerProfileIndexChanged();

    const char* sys_modes[] = {"low-power", "balanced", "performance"};
    const char* ctl_modes[] = {"power-saver", "balanced", "performance"};
    QPointer<SystemController> self(this);
    std::thread([index, sys_modes, ctl_modes]() {
        bool ok = set_dbus_power_profile(ctl_modes[index]);
        if (!ok && fs::exists("/usr/bin/powerprofilesctl")) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/powerprofilesctl"),
                    {QStringLiteral("set"), QString::fromLatin1(ctl_modes[index])});
            if (p.waitForFinished(2500) && p.exitCode() == 0) {
                ok = true;
            }
        }
        if (!ok) {
            std::ofstream pp("/sys/firmware/acpi/platform_profile");
            if (pp.is_open()) {
                pp << sys_modes[index] << "\n";
                pp.flush();
                if (!pp.fail()) ok = true;
            }
        }
        if (!ok) {
            (void)apply_cpu_governor_fallback(index);
        }
    }).detach();
}

void SystemController::setPowerProfileIndex(int index) {
    index = std::clamp(index, 0, 2);
    m_profileLoadedFromConfig = true;
    if (m_powerProfileIndex == index) return;

    m_powerProfileIndex = index;
    emit powerProfileIndexChanged();
    emit settingModified(QStringLiteral("power_profile_idx"), index);

    const char* profiles[] = {"Power Saver", "Balanced", "Performance"};
    const char* sys_modes[] = {"low-power", "balanced", "performance"};
    const char* ctl_modes[] = {"power-saver", "balanced", "performance"};

    QPointer<SystemController> self(this);
    const QString label = QString::fromLatin1(profiles[index]);
    const QString ctl = QString::fromLatin1(ctl_modes[index]);
    const QString sysMode = QString::fromLatin1(sys_modes[index]);
    std::thread([self, index, label, ctl, sysMode]() {
        QString backendUsed;
        if (set_dbus_power_profile(ctl.toLatin1().constData())) {
            backendUsed = QStringLiteral("PowerProfiles");
        } else if (fs::exists("/usr/bin/powerprofilesctl")) {
            QProcess p;
            p.start(QStringLiteral("/usr/bin/powerprofilesctl"), {QStringLiteral("set"), ctl});
            if (p.waitForFinished(2500) && p.exitCode() == 0) {
                backendUsed = QStringLiteral("powerprofilesctl");
            }
        }
        if (backendUsed.isEmpty()) {
            std::ofstream pp("/sys/firmware/acpi/platform_profile");
            if (pp.is_open()) {
                pp << sysMode.toStdString() << "\n";
                pp.flush();
                if (!pp.fail()) backendUsed = QStringLiteral("platform_profile");
            }
        }
        if (backendUsed.isEmpty() && apply_cpu_governor_fallback(index)) {
            backendUsed = QStringLiteral("cpufreq");
        }

        // Only treat missing kernel power knobs on virtual/unsupported CPUs as informational saved preference
        const bool hasAnyKernelControl =
            fs::exists("/sys/firmware/acpi/platform_profile") ||
            fs::exists("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");

        if (!self) return;
        QMetaObject::invokeMethod(self, [self, label, backendUsed, hasAnyKernelControl]() {
            if (!self) return;
            if (!backendUsed.isEmpty()) {
                emit self->toastRequested(
                    QStringLiteral("Energy mode set to %1 (%2)").arg(label, backendUsed), false);
            } else if (!hasAnyKernelControl) {
                emit self->toastRequested(
                    QStringLiteral("Energy mode set to %1").arg(label), false);
            } else {
                emit self->toastRequested(
                    QStringLiteral("Saved Energy mode (%1); kernel profile requires elevated permissions").arg(label),
                    true);
            }
        }, Qt::QueuedConnection);
    }).detach();
}

void SystemController::setBatteryPctMode(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (m_batteryPctMode != mode) {
        m_batteryPctMode = mode;
        emit batteryPctModeChanged();
        emit settingModified(QStringLiteral("battery_pct_mode"), mode);
        const char* names[] = {"Off", "Inside Battery", "Outside Battery"};
        emit toastRequested(QStringLiteral("Top bar battery display: %1").arg(QString::fromLatin1(names[mode])), false);
    }
}

void SystemController::setBatteryPctModeSilent(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (m_batteryPctMode != mode) {
        m_batteryPctMode = mode;
        emit batteryPctModeChanged();
    }
}

void SystemController::setLockOnSleep(bool enabled) {
    if (m_lockOnSleep != enabled) {
        m_lockOnSleep = enabled;
        emit lockOnSleepChanged();
        emit settingModified(QStringLiteral("lock_on_sleep"), enabled);
    }
}

void SystemController::setPamAuth(bool enabled) {
    if (m_pamAuth != enabled) {
        m_pamAuth = enabled;
        emit pamAuthChanged();
        emit settingModified(QStringLiteral("pam_auth"), enabled);
    }
}

void SystemController::setClipboardHistorySize(int size) {
    size = std::clamp(size, 10, 200);
    if (m_clipboardHistorySize != size) {
        m_clipboardHistorySize = size;
        emit clipboardHistorySizeChanged();
        emit settingModified(QStringLiteral("clipboard_history_size"), size);
    }
}

void SystemController::onClipboardHistoryChanged(int count) {
    const int normalized = std::max(0, count);
    if (m_clipboardHistoryCount != normalized) {
        m_clipboardHistoryCount = normalized;
        emit clipboardHistoryCountChanged();
    }
}

void SystemController::refreshClipboardStatus() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Clipboard(),
        tinexus::common::dbus::qpath::Clipboard(),
        tinexus::common::dbus::qinterface::Clipboard(),
        QStringLiteral("GetCount"));
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        QDBusPendingReply<int> reply(*watcher);
        if (reply.isValid()) {
            onClipboardHistoryChanged(reply.value());
        }
    });
}

void SystemController::clearClipboardHistory() {
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->clear();
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(
        tinexus::common::dbus::qservice::Clipboard(),
        tinexus::common::dbus::qpath::Clipboard(),
        tinexus::common::dbus::qinterface::Clipboard(),
        QStringLiteral("ClearHistory"));
    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
            watcher->deleteLater();
            if (watcher->isError()) {
                emit toastRequested(QStringLiteral("Clipboard daemon unavailable"), true);
                return;
            }
            onClipboardHistoryChanged(0);
            emit toastRequested(QStringLiteral("Clipboard history cleared"), false);
        });
    } else {
        emit toastRequested(QStringLiteral("Clipboard history cleared"), false);
    }
}

void SystemController::sessionLock() {
    if (!tinexus::common::RuntimePaths::request_compositor_lock()) {
        log::warn("[Settings] Failed to request lock via compositor FIFO.");
    }
}

void SystemController::sessionSuspend() {
    if (tinexus::common::dbus_power::is_lock_on_sleep_enabled()) {
        if (!tinexus::common::RuntimePaths::request_compositor_lock()) {
            log::warn("[Settings] Failed to request pre-sleep lock via compositor FIFO.");
        }
        QThread::msleep(200);
    }
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage r = login1.call(QStringLiteral("Suspend"), false);
        if (r.type() != QDBusMessage::ErrorMessage) return;
    }
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("suspend")});
}

void SystemController::sessionReboot() {
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage r = login1.call(QStringLiteral("Reboot"), false);
        if (r.type() != QDBusMessage::ErrorMessage) return;
    }
    if (!QProcess::startDetached(QStringLiteral("sudo"), {QStringLiteral("/bin/systemctl"), QStringLiteral("reboot")})) {
        sync();
        ::reboot(RB_AUTOBOOT);
    }
}

void SystemController::sessionShutdown() {
    QDBusInterface login1(QStringLiteral("org.freedesktop.login1"),
                          QStringLiteral("/org/freedesktop/login1"),
                          QStringLiteral("org.freedesktop.login1.Manager"),
                          QDBusConnection::systemBus());
    if (login1.isValid()) {
        QDBusMessage r = login1.call(QStringLiteral("PowerOff"), false);
        if (r.type() != QDBusMessage::ErrorMessage) return;
    }
    if (!QProcess::startDetached(QStringLiteral("sudo"), {QStringLiteral("/bin/systemctl"), QStringLiteral("poweroff")})) {
        sync();
        ::reboot(RB_POWER_OFF);
    }
}

} // namespace tinexus::settings_ui
