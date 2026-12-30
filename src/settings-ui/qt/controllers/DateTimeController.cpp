// SPDX-License-Identifier: GPL-2.0-or-later
#include "DateTimeController.hpp"

#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QTimeZone>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusError>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>

#include <algorithm>

namespace tinexus::settings_ui {

namespace {
constexpr auto kTimedateService = "org.freedesktop.timedate1";
constexpr auto kTimedatePath = "/org/freedesktop/timedate1";
constexpr auto kTimedateIface = "org.freedesktop.timedate1";

constexpr auto kTimesyncService = "org.freedesktop.timesync1";
constexpr auto kTimesyncPath = "/org/freedesktop/timesync1";
constexpr auto kTimesyncIface = "org.freedesktop.timesync1.Manager";

constexpr auto kSystemdService = "org.freedesktop.systemd1";
constexpr auto kSystemdPath = "/org/freedesktop/systemd1";
constexpr auto kSystemdManagerIface = "org.freedesktop.systemd1.Manager";

constexpr auto kPropsIface = "org.freedesktop.DBus.Properties";
constexpr auto kSyncFlagPath = "/run/systemd/timesync/synchronized";

// NetworkManager NMState constants (NM_STATE_CONNECTED_GLOBAL = 70, LOCAL = 50, SITE = 60)
constexpr uint32_t kNmStateConnectedSite = 60;
constexpr uint32_t kNmStateConnectedGlobal = 70;
constexpr uint32_t kNmConnectivityFull = 4;

constexpr auto kChronycPath = "/usr/bin/chronyc";

struct ChronyTracking {
    bool available{false}; // true if chronyc responded with exit code 0
    bool synced{false};
    QString refName;
    QDateTime refTimeUtc;
};

bool isChronyInstalled() {
    return QFile::exists(QString::fromLatin1(kChronycPath));
}

ChronyTracking queryChronyTracking() {
    ChronyTracking res;
    if (!isChronyInstalled()) {
        return res;
    }

    QProcess proc;
    proc.start(QString::fromLatin1(kChronycPath), {QStringLiteral("-c"), QStringLiteral("tracking")});
    if (!proc.waitForFinished(1000) || proc.exitCode() != 0) {
        return res;
    }

    const QString line = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    const QStringList fields = line.split(QLatin1Char(','));
    if (fields.size() < 14) {
        return res;
    }

    res.available = true;
    const QString refId = fields[0].trimmed();
    const QString refName = fields[1].trimmed();
    const QString refTimeStr = fields[3].trimmed();
    const QString leapStatus = fields[13].trimmed();

    bool okEpoch = false;
    const double epochSec = refTimeStr.toDouble(&okEpoch);
    const bool validRef = !refId.isEmpty() && refId != QStringLiteral("00000000");
    const bool leapSynced = leapStatus != QStringLiteral("Not synchronised") &&
                            !leapStatus.isEmpty();

    if (okEpoch && epochSec > 0.0) {
        res.refTimeUtc = QDateTime::fromMSecsSinceEpoch(
            static_cast<qint64>(epochSec * 1000.0), QTimeZone::utc());
    }

    if (validRef && leapSynced && res.refTimeUtc.isValid()) {
        res.synced = true;
        res.refName = refName;
    }
    return res;
}

QString friendlyDbusError(const QDBusError& err, const QString& fallback) {
    const QString name = err.name();
    if (name.contains(QStringLiteral("AccessDenied")) ||
        name.contains(QStringLiteral("Authorization")) ||
        err.message().contains(QStringLiteral("dismissed"), Qt::CaseInsensitive) ||
        err.message().contains(QStringLiteral("cancelled"), Qt::CaseInsensitive) ||
        err.message().contains(QStringLiteral("not authorized"), Qt::CaseInsensitive)) {
        return QStringLiteral("Authentication was cancelled or denied.");
    }
    if (!err.message().isEmpty()) {
        return err.message();
    }
    return fallback;
}
} // namespace

DateTimeController::DateTimeController(QObject* parent)
    : QObject(parent)
{
    m_timezone = QString::fromUtf8(QTimeZone::systemTimeZoneId());
    if (m_timezone.isEmpty()) {
        m_timezone = QStringLiteral("Etc/UTC");
    }

    updateLiveClock();
    loadTimezones();
    refresh();

    m_clockTimer.setInterval(1000);
    connect(&m_clockTimer, &QTimer::timeout, this, &DateTimeController::updateLiveClock);
    m_clockTimer.start();

    m_syncPollTimer.setInterval(1000);
    connect(&m_syncPollTimer, &QTimer::timeout, this, &DateTimeController::pollSyncProgress);
}

QString DateTimeController::formatUtcOffset(const QString& tzId) const {
    const QTimeZone tz(tzId.toUtf8());
    const QTimeZone effectiveTz = tz.isValid() ? tz : QTimeZone::systemTimeZone();
    const int offsetSec = effectiveTz.offsetFromUtc(QDateTime::currentDateTimeUtc());
    const QChar sign = offsetSec >= 0 ? QLatin1Char('+') : QLatin1Char('-');
    const int absSec = std::abs(offsetSec);
    const int hours = absSec / 3600;
    const int mins = (absSec % 3600) / 60;
    return QStringLiteral("UTC%1%2:%3")
        .arg(sign)
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(mins, 2, 10, QLatin1Char('0'));
}

QString DateTimeController::formatSyncTimestamp(const QDateTime& utcDt, bool use24h) {
    if (!utcDt.isValid()) {
        return QStringLiteral("Not yet synced");
    }
    const QDateTime localDt = utcDt.toLocalTime();
    const QString fmt = use24h
        ? QStringLiteral("MMM d, yyyy HH:mm:ss")
        : QStringLiteral("MMM d, yyyy h:mm:ss AP");
    return localDt.toString(fmt);
}

QString DateTimeController::readLastSyncFromFlagFile(bool use24h) {
    const QFileInfo fi(QString::fromLatin1(kSyncFlagPath));
    if (!fi.exists()) {
        return QStringLiteral("Not yet synced");
    }
    return formatSyncTimestamp(fi.lastModified().toUTC(), use24h);
}

void DateTimeController::updateLiveClock() {
    if (m_renderTestLocked) return;

    QDateTime now = QDateTime::currentDateTimeUtc();
    const QTimeZone tz(m_timezone.toUtf8());
    if (tz.isValid()) {
        now = now.toTimeZone(tz);
    } else {
        now = QDateTime::currentDateTime();
    }

    const QString timeFmt = m_clock24h
        ? QStringLiteral("HH:mm:ss")
        : QStringLiteral("h:mm:ss AP");
    const QString previewFmt = m_clock24h
        ? QStringLiteral("HH:mm")
        : QStringLiteral("h:mm AP");

    m_currentTime = now.toString(timeFmt);
    m_currentDate = now.toString(QStringLiteral("dddd, MMMM d, yyyy"));
    m_timeFormatPreview = now.toString(previewFmt);
    m_timezoneOffset = formatUtcOffset(m_timezone);

    m_manualYear = now.date().year();
    m_manualMonth = now.date().month();
    m_manualDay = now.date().day();
    m_manualHour = now.time().hour();
    m_manualMinute = now.time().minute();

    emit clockTicked();
}

void DateTimeController::refresh() {
    if (m_renderTestLocked) return;
    refreshTimedateProperties();
    refreshTimesyncProperties();
    updateLiveClock();
}

void DateTimeController::refreshTimedateProperties() {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) return;

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kTimedateService),
        QString::fromLatin1(kTimedatePath),
        QString::fromLatin1(kPropsIface),
        QStringLiteral("GetAll"));
    msg << QString::fromLatin1(kTimedateIface);

    const QDBusReply<QVariantMap> reply = bus.call(msg, QDBus::Block, 2000);
    if (!reply.isValid()) {
        return;
    }

    const QVariantMap props = reply.value();
    bool changed = false;

    const QString tz = props.value(QStringLiteral("Timezone")).toString();
    if (!tz.isEmpty() && tz != m_timezone) {
        m_timezone = tz;
        changed = true;
    }
    if (props.contains(QStringLiteral("CanNTP"))) {
        const bool v = props.value(QStringLiteral("CanNTP")).toBool();
        if (v != m_canNtp) { m_canNtp = v; changed = true; }
    }
    if (props.contains(QStringLiteral("NTP"))) {
        const bool v = props.value(QStringLiteral("NTP")).toBool();
        if (v != m_automaticTime) { m_automaticTime = v; changed = true; }
    }
    if (props.contains(QStringLiteral("NTPSynchronized"))) {
        const bool v = props.value(QStringLiteral("NTPSynchronized")).toBool();
        if (v != m_ntpSynchronized) { m_ntpSynchronized = v; changed = true; }
    }
    if (props.contains(QStringLiteral("LocalRTC"))) {
        const bool v = props.value(QStringLiteral("LocalRTC")).toBool();
        if (v != m_localRtc) { m_localRtc = v; changed = true; }
    }

    // With chrony running without `rtcsync`, kernel STA_UNSYNC intentionally stays set
    // to prevent Linux 11-minute RTC writeback, so timedate1 NTPSynchronized stays false.
    // Query chrony directly as the source of truth when installed.
    if (isChronyInstalled()) {
        const ChronyTracking ct = queryChronyTracking();
        if (ct.synced != m_ntpSynchronized) {
            m_ntpSynchronized = ct.synced;
            changed = true;
        }
        const QDateTime nextUtc = ct.synced ? ct.refTimeUtc : QDateTime();
        const QString nextLastSync = nextUtc.isValid()
            ? formatSyncTimestamp(nextUtc, m_clock24h)
            : QStringLiteral("Not yet synced");
        const QString nextServer = ct.synced ? ct.refName : QString();
        if (nextUtc != m_lastSyncUtc || nextLastSync != m_lastSyncText || nextServer != m_syncServerName) {
            m_lastSyncUtc = nextUtc;
            m_lastSyncText = nextLastSync;
            m_syncServerName = nextServer;
            emit syncStateChanged();
        }
    }

    if (changed) {
        emit stateChanged();
    }
}

void DateTimeController::refreshTimesyncProperties() {
    if (isChronyInstalled()) {
        // Already refreshed from chronyc -c tracking in refreshTimedateProperties().
        return;
    }

    QString nextLastSync = readLastSyncFromFlagFile(m_clock24h);
    QString nextServer = m_syncServerName;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QString::fromLatin1(kTimesyncService),
            QString::fromLatin1(kTimesyncPath),
            QString::fromLatin1(kPropsIface),
            QStringLiteral("Get"));
        msg << QString::fromLatin1(kTimesyncIface) << QStringLiteral("ServerName");

        const QDBusReply<QDBusVariant> reply = bus.call(msg, QDBus::Block, 1500);
        if (reply.isValid()) {
            nextServer = reply.value().variant().toString().trimmed();
        }
    }

    if (nextLastSync != m_lastSyncText || nextServer != m_syncServerName) {
        m_lastSyncText = nextLastSync;
        m_syncServerName = nextServer;
        emit syncStateChanged();
    }
}

void DateTimeController::loadTimezones() {
    QStringList zones;
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QString::fromLatin1(kTimedateService),
            QString::fromLatin1(kTimedatePath),
            QString::fromLatin1(kTimedateIface),
            QStringLiteral("ListTimezones"));
        const QDBusReply<QStringList> reply = bus.call(msg, QDBus::Block, 2000);
        if (reply.isValid()) {
            zones = reply.value();
        }
    }

    if (zones.isEmpty()) {
        // Read directly from Qt's IANA database when timedate1 is unreachable
        const QList<QByteArray> ids = QTimeZone::availableTimeZoneIds();
        zones.reserve(ids.size());
        for (const QByteArray& id : ids) {
            zones.append(QString::fromUtf8(id));
        }
    }

    zones.removeDuplicates();
    zones.sort(Qt::CaseInsensitive);
    m_allTimezones = std::move(zones);
    rebuildFilteredTimezones();
}

void DateTimeController::rebuildFilteredTimezones() {
    const QString needle = m_timezoneSearch.trimmed();
    QVariantList out;
    out.reserve(std::min<qsizetype>(m_allTimezones.size(), 120));

    for (const QString& tzId : m_allTimezones) {
        QString label = tzId;
        label.replace(QLatin1Char('_'), QLatin1Char(' '));
        const QString offset = formatUtcOffset(tzId);
        if (!needle.isEmpty() &&
            !tzId.contains(needle, Qt::CaseInsensitive) &&
            !label.contains(needle, Qt::CaseInsensitive) &&
            !offset.contains(needle, Qt::CaseInsensitive)) {
            continue;
        }
        QVariantMap row;
        row.insert(QStringLiteral("id"), tzId);
        row.insert(QStringLiteral("label"), label);
        row.insert(QStringLiteral("offset"), offset);
        row.insert(QStringLiteral("active"), tzId == m_timezone);
        out.append(row);
        if (out.size() >= 120) break;
    }

    m_filteredTimezones = std::move(out);
    emit timezoneFilterChanged();
}

void DateTimeController::setTimezoneSearch(const QString& query) {
    if (m_timezoneSearch == query) return;
    m_timezoneSearch = query;
    rebuildFilteredTimezones();
}

void DateTimeController::setClock24h(bool enabled) {
    if (m_clock24h == enabled) return;
    m_clock24h = enabled;
    emit clock24hChanged();
    emit settingModified(QStringLiteral("clock_24h"), enabled);
    if (!m_renderTestLocked) {
        m_lastSyncText = isChronyInstalled()
            ? formatSyncTimestamp(m_lastSyncUtc, m_clock24h)
            : readLastSyncFromFlagFile(m_clock24h);
        emit syncStateChanged();
        updateLiveClock();
    }
}

void DateTimeController::setClock24hSilent(bool enabled) {
    if (m_clock24h == enabled) return;
    m_clock24h = enabled;
    emit clock24hChanged();
    if (!m_renderTestLocked) {
        m_lastSyncText = isChronyInstalled()
            ? formatSyncTimestamp(m_lastSyncUtc, m_clock24h)
            : readLastSyncFromFlagFile(m_clock24h);
        emit syncStateChanged();
        updateLiveClock();
    }
}

void DateTimeController::setLocalRtc(bool localRtc) {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        emit toastRequested(QStringLiteral("System D-Bus is unavailable."), true);
        emit stateChanged();
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kTimedateService),
        QString::fromLatin1(kTimedatePath),
        QString::fromLatin1(kTimedateIface),
        QStringLiteral("SetLocalRTC"));
    msg.setInteractiveAuthorizationAllowed(true);
    // local_rtc, fix_system=false (do not jump system clock unexpectedly), interactive=true (polkit)
    msg << localRtc << false << true;

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, localRtc](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<> reply = *w;
        w->deleteLater();
        if (reply.isError()) {
            const QString err = friendlyDbusError(reply.error(),
                QStringLiteral("Failed to update hardware clock (RTC) mode."));
            m_syncError = err;
            emit syncStateChanged();
            emit toastRequested(err, true);
            refreshTimedateProperties();
            emit stateChanged();
            return;
        }
        m_localRtc = localRtc;
        emit stateChanged();
        refresh();
        emit toastRequested(localRtc
            ? QStringLiteral("Hardware clock set to Local Time.")
            : QStringLiteral("Hardware clock set to UTC."), false);
    });
}

void DateTimeController::setAutomaticTime(bool enabled) {
    if (m_ntpCallInFlight) {
        return;
    }
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        emit toastRequested(QStringLiteral("System D-Bus is unavailable."), true);
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kTimedateService),
        QString::fromLatin1(kTimedatePath),
        QString::fromLatin1(kTimedateIface),
        QStringLiteral("SetNTP"));
    msg.setInteractiveAuthorizationAllowed(true);
    msg << enabled << true; // use_ntp, interactive (polkit)

    m_ntpCallInFlight = true;
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, enabled](QDBusPendingCallWatcher* w) {
        m_ntpCallInFlight = false;
        const QDBusPendingReply<> reply = *w;
        w->deleteLater();
        if (reply.isError()) {
            const QString err = friendlyDbusError(reply.error(),
                QStringLiteral("Failed to update automatic time setting."));
            m_syncError = err;
            emit syncStateChanged();
            emit toastRequested(err, true);
            refreshTimedateProperties();
            emit stateChanged();
            return;
        }
        m_automaticTime = enabled;
        if (!enabled) {
            m_syncError.clear();
            emit syncStateChanged();
        }
        emit stateChanged();
        refresh();
        emit toastRequested(enabled
            ? QStringLiteral("Automatic time synchronization enabled.")
            : QStringLiteral("Automatic time disabled. You can set date and time manually."), false);
    });
}

void DateTimeController::setManualDateTime(int year, int month, int day, int hour, int minute, int second) {
    if (m_automaticTime) {
        emit toastRequested(QStringLiteral("Turn off automatic time before setting the clock manually."), true);
        return;
    }

    const QDate date(year, month, day);
    const QTime time(hour, minute, second);
    if (!date.isValid() || !time.isValid()) {
        emit toastRequested(QStringLiteral("Please enter a valid date and time."), true);
        return;
    }

    const QTimeZone tz(m_timezone.toUtf8());
    const QDateTime target(date, time, tz.isValid() ? tz : QTimeZone::systemTimeZone());
    const qint64 usecUtc = target.toMSecsSinceEpoch() * 1000LL;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        emit toastRequested(QStringLiteral("System D-Bus is unavailable."), true);
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kTimedateService),
        QString::fromLatin1(kTimedatePath),
        QString::fromLatin1(kTimedateIface),
        QStringLiteral("SetTime"));
    msg.setInteractiveAuthorizationAllowed(true);
    msg << usecUtc << false << true; // usec_utc, relative=false, interactive=true

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<> reply = *w;
        w->deleteLater();
        if (reply.isError()) {
            const QString err = friendlyDbusError(reply.error(),
                QStringLiteral("Failed to set date and time."));
            emit toastRequested(err, true);
            return;
        }
        refresh();
        emit toastRequested(QStringLiteral("Date and time updated."), false);
    });
}

void DateTimeController::setTimezone(const QString& tz) {
    const QString clean = tz.trimmed();
    if (clean.isEmpty()) return;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        emit toastRequested(QStringLiteral("System D-Bus is unavailable."), true);
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kTimedateService),
        QString::fromLatin1(kTimedatePath),
        QString::fromLatin1(kTimedateIface),
        QStringLiteral("SetTimezone"));
    msg.setInteractiveAuthorizationAllowed(true);
    msg << clean << true; // timezone, interactive=true

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, clean](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<> reply = *w;
        w->deleteLater();
        if (reply.isError()) {
            const QString err = friendlyDbusError(reply.error(),
                QStringLiteral("Failed to change time zone."));
            emit toastRequested(err, true);
            return;
        }
        m_timezone = clean;
        rebuildFilteredTimezones();
        emit stateChanged();
        refresh();
        emit toastRequested(QStringLiteral("Time zone updated to %1.").arg(clean), false);
    });
}

bool DateTimeController::isNetworkOnline(QString* reasonOut) const {
    if (reasonOut) reasonOut->clear();
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        if (reasonOut) *reasonOut = QStringLiteral("System D-Bus is unavailable.");
        return false;
    }

    QDBusMessage stateMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.NetworkManager"),
        QStringLiteral("/org/freedesktop/NetworkManager"),
        QString::fromLatin1(kPropsIface),
        QStringLiteral("Get"));
    stateMsg << QStringLiteral("org.freedesktop.NetworkManager") << QStringLiteral("State");
    const QDBusReply<QDBusVariant> stateReply = bus.call(stateMsg, QDBus::Block, 1000);
    if (!stateReply.isValid()) {
        // NetworkManager not running; let NTP daemon attempt directly rather than false-blocking.
        return true;
    }

    const uint32_t nmState = stateReply.value().variant().toUInt();
    if (nmState < kNmStateConnectedSite) {
        if (reasonOut) {
            *reasonOut = QStringLiteral("Offline — connect to a network to synchronize the clock.");
        }
        return false;
    }

    if (nmState < kNmStateConnectedGlobal) {
        QDBusMessage connMsg = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.NetworkManager"),
            QStringLiteral("/org/freedesktop/NetworkManager"),
            QString::fromLatin1(kPropsIface),
            QStringLiteral("Get"));
        connMsg << QStringLiteral("org.freedesktop.NetworkManager") << QStringLiteral("Connectivity");
        const QDBusReply<QDBusVariant> connReply = bus.call(connMsg, QDBus::Block, 1000);
        if (connReply.isValid() && connReply.value().variant().toUInt() < kNmConnectivityFull) {
            if (reasonOut) {
                *reasonOut = QStringLiteral("No internet access — cannot reach time server.");
            }
            return false;
        }
    }

    return true;
}

void DateTimeController::syncNow() {
    if (m_syncInProgress) return;

    if (!m_automaticTime) {
        m_syncError = QStringLiteral("Enable \"Set time automatically\" before synchronizing.");
        emit syncStateChanged();
        emit toastRequested(m_syncError, true);
        return;
    }

    QString offlineReason;
    if (!isNetworkOnline(&offlineReason)) {
        m_syncError = offlineReason;
        emit syncStateChanged();
        emit toastRequested(m_syncError, true);
        return;
    }

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        m_syncError = QStringLiteral("System D-Bus is unavailable.");
        emit syncStateChanged();
        emit toastRequested(m_syncError, true);
        return;
    }

    m_syncInProgress = true;
    m_syncError.clear();
    m_syncPollAttempts = 0;
    m_syncWasSyncedBefore = m_ntpSynchronized;
    m_syncStartRefTimeUtc = m_lastSyncUtc;
    emit syncStateChanged();

    // Restart active NTP service (chrony preferred when installed so RTC stays untouched;
    // chronyc makestep requires root, so RestartUnit uses interactive Polkit auth).
    const QString ntpUnit = isChronyInstalled()
        ? QStringLiteral("chrony.service")
        : QStringLiteral("systemd-timesyncd.service");
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString::fromLatin1(kSystemdService),
        QString::fromLatin1(kSystemdPath),
        QString::fromLatin1(kSystemdManagerIface),
        QStringLiteral("RestartUnit"));
    msg.setInteractiveAuthorizationAllowed(true);
    msg << ntpUnit << QStringLiteral("replace");

    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        const QDBusPendingReply<QDBusObjectPath> reply = *w;
        w->deleteLater();
        if (reply.isError()) {
            m_syncInProgress = false;
            m_syncError = friendlyDbusError(reply.error(),
                QStringLiteral("Could not restart time synchronization service (is chrony or systemd-timesyncd installed?)."));
            emit syncStateChanged();
            emit toastRequested(m_syncError, true);
            return;
        }
        m_syncPollTimer.start();
    });
}

void DateTimeController::pollSyncProgress() {
    ++m_syncPollAttempts;
    refreshTimedateProperties();
    refreshTimesyncProperties();

    const bool freshSync = m_ntpSynchronized && (
        !m_syncWasSyncedBefore ||
        (m_lastSyncUtc.isValid() && (!m_syncStartRefTimeUtc.isValid() || m_lastSyncUtc > m_syncStartRefTimeUtc))
    );
    if (freshSync) {
        m_syncPollTimer.stop();
        m_syncInProgress = false;
        m_syncError.clear();
        emit syncStateChanged();
        emit toastRequested(QStringLiteral("Clock synchronized successfully."), false);
        return;
    }

    if (m_syncPollAttempts >= 15) {
        m_syncPollTimer.stop();
        m_syncInProgress = false;
        m_syncError = QStringLiteral("Couldn't reach the time server before timing out. Please check your internet connection and try again.");
        emit syncStateChanged();
        emit toastRequested(m_syncError, true);
    }
}

void DateTimeController::applyRenderTestState(const QString& tz, bool autoTime, bool synced,
                                              const QString& lastSync, const QString& server,
                                              const QString& err, bool use24h, const QString& tzQuery) {
    m_renderTestLocked = true;
    m_clockTimer.stop();
    m_syncPollTimer.stop();

    m_timezone = tz;
    m_timezoneOffset = formatUtcOffset(tz);
    m_automaticTime = autoTime;
    m_ntpSynchronized = synced;
    m_localRtc = false;
    m_clock24h = use24h;
    m_syncInProgress = false;
    m_lastSyncText = lastSync;
    m_syncServerName = server;
    m_syncError = err;

    const QDateTime sample(QDate(2026, 12, 24), QTime(18, 5, 42), QTimeZone(tz.toUtf8()));
    const QDateTime eff = sample.isValid() ? sample : QDateTime(QDate(2026, 12, 24), QTime(18, 5, 42));
    m_currentTime = eff.toString(use24h ? QStringLiteral("HH:mm:ss") : QStringLiteral("h:mm:ss AP"));
    m_currentDate = eff.toString(QStringLiteral("dddd, MMMM d, yyyy"));
    m_timeFormatPreview = eff.toString(use24h ? QStringLiteral("HH:mm") : QStringLiteral("h:mm AP"));
    m_manualYear = eff.date().year();
    m_manualMonth = eff.date().month();
    m_manualDay = eff.date().day();
    m_manualHour = eff.time().hour();
    m_manualMinute = eff.time().minute();

    m_timezoneSearch = tzQuery;
    rebuildFilteredTimezones();
    emit stateChanged();
    emit clock24hChanged();
    emit syncStateChanged();
    emit clockTicked();
}

} // namespace tinexus::settings_ui
