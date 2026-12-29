// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVariantList>

namespace tinexus::settings_ui {

class DateTimeController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString currentTime READ currentTime NOTIFY clockTicked)
    Q_PROPERTY(QString currentDate READ currentDate NOTIFY clockTicked)
    Q_PROPERTY(QString timezone READ timezone NOTIFY stateChanged)
    Q_PROPERTY(QString timezoneOffset READ timezoneOffset NOTIFY clockTicked)
    Q_PROPERTY(bool canNtp READ canNtp NOTIFY stateChanged)
    Q_PROPERTY(bool automaticTime READ automaticTime WRITE setAutomaticTime NOTIFY stateChanged)
    Q_PROPERTY(bool ntpSynchronized READ ntpSynchronized NOTIFY stateChanged)
    Q_PROPERTY(bool localRtc READ localRtc WRITE setLocalRtc NOTIFY stateChanged)
    Q_PROPERTY(bool clock24h READ clock24h WRITE setClock24h NOTIFY clock24hChanged)
    Q_PROPERTY(bool syncInProgress READ syncInProgress NOTIFY syncStateChanged)
    Q_PROPERTY(QString lastSyncText READ lastSyncText NOTIFY syncStateChanged)
    Q_PROPERTY(QString syncServerName READ syncServerName NOTIFY syncStateChanged)
    Q_PROPERTY(QString syncError READ syncError NOTIFY syncStateChanged)
    Q_PROPERTY(QString timezoneSearch READ timezoneSearch WRITE setTimezoneSearch NOTIFY timezoneFilterChanged)
    Q_PROPERTY(QVariantList filteredTimezones READ filteredTimezones NOTIFY timezoneFilterChanged)
    Q_PROPERTY(QString timeFormatPreview READ timeFormatPreview NOTIFY clockTicked)
    Q_PROPERTY(int manualYear READ manualYear NOTIFY clockTicked)
    Q_PROPERTY(int manualMonth READ manualMonth NOTIFY clockTicked)
    Q_PROPERTY(int manualDay READ manualDay NOTIFY clockTicked)
    Q_PROPERTY(int manualHour READ manualHour NOTIFY clockTicked)
    Q_PROPERTY(int manualMinute READ manualMinute NOTIFY clockTicked)

public:
    explicit DateTimeController(QObject* parent = nullptr);
    ~DateTimeController() override = default;

    QString currentTime() const { return m_currentTime; }
    QString currentDate() const { return m_currentDate; }
    QString timezone() const { return m_timezone; }
    QString timezoneOffset() const { return m_timezoneOffset; }
    bool canNtp() const { return m_canNtp; }
    bool automaticTime() const { return m_automaticTime; }
    bool ntpSynchronized() const { return m_ntpSynchronized; }
    bool localRtc() const { return m_localRtc; }
    bool clock24h() const { return m_clock24h; }
    bool syncInProgress() const { return m_syncInProgress; }
    QString lastSyncText() const { return m_lastSyncText; }
    QString syncServerName() const { return m_syncServerName; }
    QString syncError() const { return m_syncError; }
    QString timezoneSearch() const { return m_timezoneSearch; }
    QVariantList filteredTimezones() const { return m_filteredTimezones; }
    QString timeFormatPreview() const { return m_timeFormatPreview; }
    int manualYear() const { return m_manualYear; }
    int manualMonth() const { return m_manualMonth; }
    int manualDay() const { return m_manualDay; }
    int manualHour() const { return m_manualHour; }
    int manualMinute() const { return m_manualMinute; }

public slots:
    void refresh();
    void setAutomaticTime(bool enabled);
    void setManualDateTime(int year, int month, int day, int hour, int minute, int second = 0);
    void setTimezone(const QString& tz);
    void setTimezoneSearch(const QString& query);
    void setClock24h(bool enabled);
    void setClock24hSilent(bool enabled);
    void setLocalRtc(bool localRtc);
    void syncNow();

    // State seeding used strictly by offscreen render tests (not exposed in UI)
    void applyRenderTestState(const QString& tz, bool autoTime, bool synced,
                              const QString& lastSync, const QString& server,
                              const QString& err, bool use24h, const QString& tzQuery);

signals:
    void clockTicked();
    void stateChanged();
    void clock24hChanged();
    void syncStateChanged();
    void timezoneFilterChanged();
    void toastRequested(const QString& message, bool isError);
    void settingModified(const QString& key, const QVariant& value);

private slots:
    void updateLiveClock();
    void pollSyncProgress();

private:
    void loadTimezones();
    void rebuildFilteredTimezones();
    void refreshTimedateProperties();
    void refreshTimesyncProperties();
    bool isNetworkOnline(QString* reasonOut) const;
    QString formatUtcOffset(const QString& tzId) const;
    static QString readLastSyncFromFlagFile(bool use24h);
    static QString formatSyncTimestamp(const QDateTime& utcDt, bool use24h);

    QTimer m_clockTimer;
    QTimer m_syncPollTimer;
    int m_syncPollAttempts{0};
    bool m_syncWasSyncedBefore{false};
    QDateTime m_syncStartRefTimeUtc;
    QDateTime m_lastSyncUtc;
    bool m_renderTestLocked{false};

    QString m_currentTime;
    QString m_currentDate;
    QString m_timeFormatPreview;
    QString m_timezone{QStringLiteral("Etc/UTC")};
    QString m_timezoneOffset{QStringLiteral("UTC+00:00")};
    bool m_canNtp{true};
    bool m_automaticTime{true};
    bool m_ntpSynchronized{false};
    bool m_ntpCallInFlight{false};
    bool m_localRtc{false};
    bool m_clock24h{false};
    bool m_syncInProgress{false};
    QString m_lastSyncText{QStringLiteral("Not yet synced")};
    QString m_syncServerName;
    QString m_syncError;
    QString m_timezoneSearch;
    QStringList m_allTimezones;
    QVariantList m_filteredTimezones;

    int m_manualYear{2026};
    int m_manualMonth{1};
    int m_manualDay{1};
    int m_manualHour{12};
    int m_manualMinute{0};
};

} // namespace tinexus::settings_ui
