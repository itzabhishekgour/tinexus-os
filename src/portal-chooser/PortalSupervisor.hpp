// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <utility>

namespace tinexus::chooser {

class SupervisorRequestObject : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    explicit SupervisorRequestObject(std::function<void()> onClose, QObject* parent = nullptr)
        : QObject(parent), m_onClose(std::move(onClose)) {}

public slots:
    void Close() {
        if (m_onClose) m_onClose();
    }

private:
    std::function<void()> m_onClose;
};

// Lightweight non-GUI supervisor implementing org.freedesktop.impl.portal.FileChooser.
// Never links or loads QtGui/QtQuick/QML itself; spawns tinexus-chooser-ui as a child
// process and transparently proxies the request to org.freedesktop.impl.portal.desktop.gtk
// if the child fails to start, hangs before showing its window, or crashes at any time.
class PortalSupervisor : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")

public:
    explicit PortalSupervisor(QObject* parent = nullptr);
    ~PortalSupervisor() override;

    bool registerOnBus(const QDBusConnection& bus);

public slots:
    uint OpenFile(const QDBusObjectPath& handle,
                  const QString& app_id,
                  const QString& parent_window,
                  const QString& title,
                  const QVariantMap& options,
                  const QDBusMessage& message,
                  QVariantMap& results);

    uint SaveFile(const QDBusObjectPath& handle,
                  const QString& app_id,
                  const QString& parent_window,
                  const QString& title,
                  const QVariantMap& options,
                  const QDBusMessage& message,
                  QVariantMap& results);

    uint SaveFiles(const QDBusObjectPath& handle,
                   const QString& app_id,
                   const QString& parent_window,
                   const QString& title,
                   const QVariantMap& options,
                   const QDBusMessage& message,
                   QVariantMap& results);

private:
    struct ActiveRequest {
        QString method;
        QDBusObjectPath handle;
        QString appId;
        QString parentWindow;
        QString title;
        QVariantMap options;
        QDBusMessage dbusMessage;
        bool active{false};
        bool windowShown{false};
        bool finished{false};
        bool proxied{false};
        bool closingByCaller{false};
    };

    static QString findChooserUiBinary();
    static int readyTimeoutMs();
    static QString extractFolder(const QVariantMap& options);
    static QString serializePortalFiltersJson(const QVariantMap& options, int& outActiveIdx);

    void startRequest(const QString& method,
                      const QDBusObjectPath& handle,
                      const QString& app_id,
                      const QString& parent_window,
                      const QString& title,
                      const QVariantMap& options,
                      const QDBusMessage& message,
                      const QStringList& childArgs);
    void onChildReadyReadStdout();
    void onChildFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onChildErrorOccurred(QProcess::ProcessError error);
    void onReadyTimeout();
    void proxyToGtk(const QString& reason);
    void finishWithReply(uint responseCode, const QVariantMap& results);
    void cleanupRequestObject();

    QDBusConnection m_bus{QDBusConnection::sessionBus()};
    ActiveRequest m_req;
    QProcess* m_child{nullptr};
    QByteArray m_stdoutBuf;
    QTimer m_readyTimer;
    SupervisorRequestObject* m_requestObj{nullptr};
};

} // namespace tinexus::chooser
