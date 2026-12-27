// SPDX-License-Identifier: GPL-2.0-or-later
#include "PortalAdaptor.hpp"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <utility>

namespace tinexus::chooser {

namespace {
constexpr uint kPortalResponseSuccess = 0;
constexpr uint kPortalResponseCancelled = 1;
constexpr uint kPortalResponseOther = 2;
} // namespace

FileChooserPortalService::FileChooserPortalService(FileChooserBridge* bridge, QObject* parent)
    : QObject(parent)
    , m_bridge(bridge)
{
    connect(m_bridge, &FileChooserBridge::accepted, this, [this](const QStringList& paths) {
        if (!m_busy) return;
        QStringList uris;
        uris.reserve(paths.size());
        for (const QString& p : paths) {
            uris.append(QUrl::fromLocalFile(p).toString());
        }
        QVariantMap res;
        res.insert(QStringLiteral("uris"), uris);
        finishRequest(kPortalResponseSuccess, res);
    });

    connect(m_bridge, &FileChooserBridge::cancelled, this, [this]() {
        if (!m_busy) return;
        finishRequest(kPortalResponseCancelled, {});
    });
}

FileChooserPortalService::~FileChooserPortalService() {
    if (m_requestObj && !m_activeHandle.path().isEmpty()) {
        m_bus.unregisterObject(m_activeHandle.path());
    }
    delete m_requestObj;
}

bool FileChooserPortalService::registerOnBus(const QDBusConnection& bus) {
    m_bus = bus;
    if (!m_bus.isConnected()) return false;
    if (!m_bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.tinexus"))) {
        return false;
    }
    return m_bus.registerObject(
        QStringLiteral("/org/freedesktop/portal/desktop"),
        this,
        QDBusConnection::ExportAllSlots);
}

QList<ChooserFilter> FileChooserPortalService::parsePortalFilters(const QVariantMap& options, int& outActiveIdx) {
    outActiveIdx = 0;
    QList<ChooserFilter> out;
    if (!options.contains(QStringLiteral("filters"))) return out;

    const QDBusArgument arg = options.value(QStringLiteral("filters")).value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::ArrayType) return out;

    arg.beginArray();
    while (!arg.atEnd()) {
        ChooserFilter f;
        arg.beginStructure();
        arg >> f.label;
        arg.beginArray();
        while (!arg.atEnd()) {
            uint kind = 0;
            QString pattern;
            arg.beginStructure();
            arg >> kind >> pattern;
            arg.endStructure();
            if (!pattern.trimmed().isEmpty()) {
                f.patterns.append(pattern.trimmed());
            }
        }
        arg.endArray();
        arg.endStructure();
        if (!f.patterns.isEmpty()) out.append(f);
    }
    arg.endArray();

    if (options.contains(QStringLiteral("current_filter"))) {
        const QDBusArgument curArg = options.value(QStringLiteral("current_filter")).value<QDBusArgument>();
        if (curArg.currentType() == QDBusArgument::StructureType) {
            QString curLabel;
            curArg.beginStructure();
            curArg >> curLabel;
            curArg.endStructure();
            for (int i = 0; i < out.size(); ++i) {
                if (out.at(i).label == curLabel) {
                    outActiveIdx = i;
                    break;
                }
            }
        }
    }
    return out;
}

QString FileChooserPortalService::extractFolder(const QVariantMap& options) {
    const QByteArray raw = options.value(QStringLiteral("current_folder")).toByteArray();
    if (!raw.isEmpty()) {
        QByteArray cleaned = raw;
        while (!cleaned.isEmpty() && cleaned.back() == '\0') cleaned.chop(1);
        const QString p = QString::fromLocal8Bit(cleaned);
        if (QDir(p).exists()) return p;
    }
    return QDir::homePath();
}

void FileChooserPortalService::beginRequest(const QDBusObjectPath& handle, const QDBusMessage& message) {
    m_busy = true;
    m_pendingReplyMsg = message;
    m_pendingReplyMsg.setDelayedReply(true);
    m_activeHandle = handle;

    if (!handle.path().isEmpty()) {
        m_requestObj = new PortalRequestObject([this]() {
            if (m_busy) finishRequest(kPortalResponseCancelled, {});
        });
        m_bus.registerObject(handle.path(), m_requestObj, QDBusConnection::ExportAllSlots);
    }
    emit showWindowRequested();
}

void FileChooserPortalService::finishRequest(uint responseCode, const QVariantMap& results) {
    emit hideWindowRequested();
    if (!m_activeHandle.path().isEmpty()) {
        m_bus.unregisterObject(m_activeHandle.path());
        m_activeHandle = QDBusObjectPath();
    }
    if (m_requestObj) {
        m_requestObj->deleteLater();
        m_requestObj = nullptr;
    }
    m_busy = false;
    QDBusMessage reply = m_pendingReplyMsg.createReply();
    reply << responseCode << results;
    m_bus.send(reply);
}

bool FileChooserPortalService::forwardToGtkPortal(const QString& method,
                                                  const QDBusObjectPath& handle,
                                                  const QString& app_id,
                                                  const QString& parent_window,
                                                  const QString& title,
                                                  const QVariantMap& options,
                                                  const QDBusMessage& message) {
    QDBusMessage fwd = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.impl.portal.desktop.gtk"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
        method);
    fwd << handle << app_id << parent_window << title << options;
    message.setDelayedReply(true);
    const QDBusMessage origMsg = message;
    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(fwd), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, origMsg](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        const QDBusMessage resp = w->reply();
        if (resp.type() == QDBusMessage::ReplyMessage) {
            QDBusMessage out = origMsg.createReply();
            out.setArguments(resp.arguments());
            m_bus.send(out);
        } else {
            QDBusMessage out = origMsg.createReply();
            out << kPortalResponseOther << QVariantMap{};
            m_bus.send(out);
        }
    });
    return true;
}

uint FileChooserPortalService::OpenFile(const QDBusObjectPath& handle,
                                        const QString& app_id,
                                        const QString& parent_window,
                                        const QString& title,
                                        const QVariantMap& options,
                                        const QDBusMessage& message,
                                        QVariantMap& results) {
    Q_UNUSED(results);
    if (m_fallbackOnly || !m_bridge) {
        forwardToGtkPortal(QStringLiteral("OpenFile"), handle, app_id, parent_window, title, options, message);
        return kPortalResponseCancelled;
    }
    if (m_busy) return kPortalResponseOther;

    const bool directory = options.value(QStringLiteral("directory"), false).toBool();
    const bool multiple = options.value(QStringLiteral("multiple"), false).toBool();
    const QString acceptLabel = options.value(QStringLiteral("accept_label")).toString();
    const QString folder = extractFolder(options);

    if (directory) {
        m_bridge->configureFolder(title, folder);
    } else {
        m_bridge->configureOpen(title, folder, QString(), multiple);
        int activeIdx = 0;
        const auto parsed = parsePortalFilters(options, activeIdx);
        if (!parsed.isEmpty()) m_bridge->setRawFilters(parsed, activeIdx);
    }
    if (!acceptLabel.isEmpty()) m_bridge->setAcceptLabel(acceptLabel);

    beginRequest(handle, message);
    return kPortalResponseCancelled; // Ignored because setDelayedReply(true)
}

uint FileChooserPortalService::SaveFile(const QDBusObjectPath& handle,
                                        const QString& app_id,
                                        const QString& parent_window,
                                        const QString& title,
                                        const QVariantMap& options,
                                        const QDBusMessage& message,
                                        QVariantMap& results) {
    Q_UNUSED(results);
    if (m_fallbackOnly || !m_bridge) {
        forwardToGtkPortal(QStringLiteral("SaveFile"), handle, app_id, parent_window, title, options, message);
        return kPortalResponseCancelled;
    }
    if (m_busy) return kPortalResponseOther;

    const QString acceptLabel = options.value(QStringLiteral("accept_label")).toString();
    const QString folder = extractFolder(options);
    const QString name = options.value(QStringLiteral("current_name")).toString();
    const QString currentFileRaw = QString::fromLocal8Bit(options.value(QStringLiteral("current_file")).toByteArray());
    QString suggested = folder;
    if (!currentFileRaw.isEmpty()) {
        QString cleaned = currentFileRaw;
        cleaned.remove(QLatin1Char('\0'));
        if (!cleaned.isEmpty()) suggested = cleaned;
    } else if (!name.isEmpty()) {
        suggested = QDir(folder).filePath(name);
    }

    m_bridge->configureSave(title, suggested, QString());
    int activeIdx = 0;
    const auto parsed = parsePortalFilters(options, activeIdx);
    if (!parsed.isEmpty()) m_bridge->setRawFilters(parsed, activeIdx);
    if (!acceptLabel.isEmpty()) m_bridge->setAcceptLabel(acceptLabel);

    beginRequest(handle, message);
    return kPortalResponseCancelled;
}

uint FileChooserPortalService::SaveFiles(const QDBusObjectPath& handle,
                                         const QString& app_id,
                                         const QString& parent_window,
                                         const QString& title,
                                         const QVariantMap& options,
                                         const QDBusMessage& message,
                                         QVariantMap& results) {
    Q_UNUSED(results);
    if (m_fallbackOnly || !m_bridge) {
        forwardToGtkPortal(QStringLiteral("SaveFiles"), handle, app_id, parent_window, title, options, message);
        return kPortalResponseCancelled;
    }
    if (m_busy) return kPortalResponseOther;

    const QString folder = extractFolder(options);
    m_bridge->configureFolder(title.isEmpty() ? QStringLiteral("Save Files To Folder") : title, folder);
    beginRequest(handle, message);
    return kPortalResponseCancelled;
}

} // namespace tinexus::chooser

#include "moc_PortalAdaptor.cpp"
