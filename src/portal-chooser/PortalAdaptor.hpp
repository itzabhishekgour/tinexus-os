// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "FileChooserBridge.hpp"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <utility>

namespace tinexus::chooser {

class PortalRequestObject : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    explicit PortalRequestObject(std::function<void()> onClose, QObject* parent = nullptr)
        : QObject(parent), m_onClose(std::move(onClose)) {}

public slots:
    void Close() {
        if (m_onClose) m_onClose();
    }

private:
    std::function<void()> m_onClose;
};

class FileChooserPortalService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")

public:
    explicit FileChooserPortalService(FileChooserBridge* bridge, QObject* parent = nullptr);
    ~FileChooserPortalService() override;

    bool registerOnBus(const QDBusConnection& bus);
    void setFallbackOnly(bool enabled) noexcept { m_fallbackOnly = enabled; }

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

signals:
    void showWindowRequested();
    void hideWindowRequested();

private:
    static QList<ChooserFilter> parsePortalFilters(const QVariantMap& options, int& outActiveIdx);
    static QString extractFolder(const QVariantMap& options);
    void beginRequest(const QDBusObjectPath& handle, const QDBusMessage& message);
    void finishRequest(uint responseCode, const QVariantMap& results);
    bool forwardToGtkPortal(const QString& method,
                            const QDBusObjectPath& handle,
                            const QString& app_id,
                            const QString& parent_window,
                            const QString& title,
                            const QVariantMap& options,
                            const QDBusMessage& message);

    FileChooserBridge* m_bridge{nullptr};
    QDBusConnection m_bus{QDBusConnection::sessionBus()};
    bool m_busy{false};
    bool m_fallbackOnly{false};
    QDBusMessage m_pendingReplyMsg;
    QDBusObjectPath m_activeHandle;
    PortalRequestObject* m_requestObj{nullptr};
};

} // namespace tinexus::chooser
