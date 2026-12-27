// SPDX-License-Identifier: GPL-2.0-or-later
#include "PortalSupervisor.hpp"

#include <common/logger.hpp>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <algorithm>
#include <cstdlib>

namespace tinexus::chooser {

namespace {
constexpr uint kPortalResponseSuccess = 0;
constexpr uint kPortalResponseCancelled = 1;
constexpr uint kPortalResponseOther = 2;
constexpr int kDefaultReadyTimeoutMs = 8000;
} // namespace

PortalSupervisor::PortalSupervisor(QObject* parent)
    : QObject(parent)
{
    m_readyTimer.setSingleShot(true);
    connect(&m_readyTimer, &QTimer::timeout, this, &PortalSupervisor::onReadyTimeout);
}

PortalSupervisor::~PortalSupervisor() {
    m_readyTimer.stop();
    if (m_child) {
        m_child->disconnect(this);
        if (m_child->state() != QProcess::NotRunning) {
            m_child->kill();
            m_child->waitForFinished(1000);
        }
        delete m_child;
        m_child = nullptr;
    }
    cleanupRequestObject();
}

bool PortalSupervisor::registerOnBus(const QDBusConnection& bus) {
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

QString PortalSupervisor::findChooserUiBinary() {
    if (qEnvironmentVariableIsSet("TINEXUS_CHOOSER_UI_BIN")) {
        return QString::fromUtf8(qgetenv("TINEXUS_CHOOSER_UI_BIN"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + QStringLiteral("/tinexus-chooser-ui"),
        appDir + QStringLiteral("/../libexec/tinexus-chooser-ui"),
        QStringLiteral("/usr/libexec/tinexus-chooser-ui"),
        QStringLiteral("/usr/bin/tinexus-chooser-ui")
    };
    for (const QString& c : candidates) {
        if (QFileInfo::exists(c) && QFileInfo(c).isExecutable()) {
            return c;
        }
    }
    return {};
}

int PortalSupervisor::readyTimeoutMs() {
    if (qEnvironmentVariableIsSet("TINEXUS_CHOOSER_READY_TIMEOUT_MS")) {
        bool ok = false;
        const int v = qEnvironmentVariableIntValue("TINEXUS_CHOOSER_READY_TIMEOUT_MS", &ok);
        if (ok) return std::clamp(v, 200, 15000);
    }
    return kDefaultReadyTimeoutMs;
}

QString PortalSupervisor::extractFolder(const QVariantMap& options) {
    const QByteArray raw = options.value(QStringLiteral("current_folder")).toByteArray();
    if (!raw.isEmpty()) {
        QByteArray cleaned = raw;
        while (!cleaned.isEmpty() && cleaned.back() == '\0') cleaned.chop(1);
        const QString p = QString::fromLocal8Bit(cleaned);
        if (QDir(p).exists()) return p;
    }
    return QDir::homePath();
}

QString PortalSupervisor::serializePortalFiltersJson(const QVariantMap& options, int& outActiveIdx) {
    outActiveIdx = 0;
    QJsonArray arr;
    if (options.contains(QStringLiteral("filters"))) {
        const QDBusArgument arg = options.value(QStringLiteral("filters")).value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::ArrayType) {
            arg.beginArray();
            while (!arg.atEnd()) {
                QString label;
                QJsonArray pats;
                arg.beginStructure();
                arg >> label;
                arg.beginArray();
                while (!arg.atEnd()) {
                    uint kind = 0;
                    QString pat;
                    arg.beginStructure();
                    arg >> kind >> pat;
                    arg.endStructure();
                    if (!pat.trimmed().isEmpty()) pats.append(pat.trimmed());
                }
                arg.endArray();
                arg.endStructure();
                if (!pats.isEmpty()) {
                    QJsonObject obj;
                    obj.insert(QStringLiteral("label"), label);
                    obj.insert(QStringLiteral("patterns"), pats);
                    arr.append(obj);
                }
            }
            arg.endArray();
        }
    }
    if (options.contains(QStringLiteral("current_filter"))) {
        const QDBusArgument curArg = options.value(QStringLiteral("current_filter")).value<QDBusArgument>();
        if (curArg.currentType() == QDBusArgument::StructureType) {
            QString curLabel;
            curArg.beginStructure();
            curArg >> curLabel;
            curArg.endStructure();
            for (int i = 0; i < arr.size(); ++i) {
                if (arr.at(i).toObject().value(QStringLiteral("label")).toString() == curLabel) {
                    outActiveIdx = i;
                    break;
                }
            }
        }
    }
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void PortalSupervisor::cleanupRequestObject() {
    if (m_requestObj && !m_req.handle.path().isEmpty()) {
        m_bus.unregisterObject(m_req.handle.path());
    }
    if (m_requestObj) {
        m_requestObj->deleteLater();
        m_requestObj = nullptr;
    }
}

void PortalSupervisor::startRequest(const QString& method,
                                    const QDBusObjectPath& handle,
                                    const QString& app_id,
                                    const QString& parent_window,
                                    const QString& title,
                                    const QVariantMap& options,
                                    const QDBusMessage& message,
                                    const QStringList& childArgs) {
    m_req = ActiveRequest{};
    m_req.method = method;
    m_req.handle = handle;
    m_req.appId = app_id;
    m_req.parentWindow = parent_window;
    m_req.title = title;
    m_req.options = options;
    m_req.dbusMessage = message;
    m_req.dbusMessage.setDelayedReply(true);
    m_req.active = true;
    m_stdoutBuf.clear();

    if (!handle.path().isEmpty()) {
        m_requestObj = new SupervisorRequestObject([this]() {
            if (!m_req.active || m_req.finished) return;
            m_req.closingByCaller = true;
            if (m_req.proxied) {
                QDBusMessage closeMsg = QDBusMessage::createMethodCall(
                    QStringLiteral("org.freedesktop.impl.portal.desktop.gtk"),
                    m_req.handle.path(),
                    QStringLiteral("org.freedesktop.impl.portal.Request"),
                    QStringLiteral("Close"));
                m_bus.send(closeMsg);
                return;
            }
            m_readyTimer.stop();
            if (m_child && m_child->state() != QProcess::NotRunning) {
                m_child->terminate();
                if (!m_child->waitForFinished(500)) {
                    m_child->kill();
                }
            }
            finishWithReply(kPortalResponseCancelled, {});
        });
        m_bus.registerObject(handle.path(), m_requestObj, QDBusConnection::ExportAllSlots);
    }

    const QString uiBin = findChooserUiBinary();
    if (uiBin.isEmpty() || !QFileInfo::exists(uiBin)) {
        proxyToGtk(QStringLiteral("tinexus-chooser-ui binary missing"));
        return;
    }

    if (m_child) {
        m_child->disconnect(this);
        m_child->deleteLater();
        m_child = nullptr;
    }

    m_child = new QProcess(this);
    m_child->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_child, &QProcess::readyReadStandardOutput, this, &PortalSupervisor::onChildReadyReadStdout);
    connect(m_child, &QProcess::finished, this, &PortalSupervisor::onChildFinished);
    connect(m_child, &QProcess::errorOccurred, this, &PortalSupervisor::onChildErrorOccurred);

    m_readyTimer.start(readyTimeoutMs());
    tinexus::log::info("[tinexus-portal-chooser] {} app_id='{}' parent_window='{}' modal={} -> launching {}",
                       method.toStdString(),
                       app_id.toStdString(),
                       parent_window.toStdString(),
                       options.value(QStringLiteral("modal"), true).toBool(),
                       uiBin.toStdString());
    m_child->start(uiBin, childArgs);
}

void PortalSupervisor::onChildReadyReadStdout() {
    if (!m_child || !m_req.active || m_req.finished || m_req.proxied) return;
    m_stdoutBuf.append(m_child->readAllStandardOutput());
    while (true) {
        const qsizetype nl = m_stdoutBuf.indexOf('\n');
        if (nl < 0) break;
        const QByteArray line = m_stdoutBuf.left(nl).trimmed();
        m_stdoutBuf.remove(0, nl + 1);
        if (line.isEmpty()) continue;

        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) continue;
        const QJsonObject obj = doc.object();
        const QString ev = obj.value(QStringLiteral("event")).toString();

        if (ev == QStringLiteral("window_shown")) {
            m_req.windowShown = true;
            m_readyTimer.stop();
            tinexus::log::info("[tinexus-portal-chooser] child UI window shown");
        } else if (ev == QStringLiteral("accepted")) {
            m_readyTimer.stop();
            QStringList uris;
            const QJsonArray paths = obj.value(QStringLiteral("paths")).toArray();
            for (const QJsonValue& v : paths) {
                const QString p = v.toString();
                if (!p.isEmpty()) uris.append(QUrl::fromLocalFile(p).toString());
            }
            QVariantMap res;
            res.insert(QStringLiteral("uris"), uris);
            finishWithReply(kPortalResponseSuccess, res);
            return;
        } else if (ev == QStringLiteral("cancelled")) {
            m_readyTimer.stop();
            finishWithReply(kPortalResponseCancelled, {});
            return;
        }
    }
}

void PortalSupervisor::onChildErrorOccurred(QProcess::ProcessError error) {
    if (!m_req.active || m_req.finished || m_req.proxied || m_req.closingByCaller) return;
    if (error == QProcess::FailedToStart) {
        m_readyTimer.stop();
        proxyToGtk(QStringLiteral("child UI failed to start"));
    }
}

void PortalSupervisor::onChildFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    // Drain any final JSON line flushed right before exit
    onChildReadyReadStdout();
    if (!m_req.active || m_req.finished || m_req.proxied || m_req.closingByCaller) {
        if (m_child) {
            m_child->deleteLater();
            m_child = nullptr;
        }
        return;
    }
    m_readyTimer.stop();
    const QString reason = (exitStatus == QProcess::CrashExit)
        ? (m_req.windowShown ? QStringLiteral("child UI crashed after window opened")
                             : QStringLiteral("child UI crashed on start"))
        : QStringLiteral("child UI exited unexpectedly (code %1)").arg(exitCode);
    proxyToGtk(reason);
}

void PortalSupervisor::onReadyTimeout() {
    if (!m_req.active || m_req.finished || m_req.proxied || m_req.windowShown || m_req.closingByCaller) return;
    if (m_child && m_child->state() != QProcess::NotRunning) {
        m_child->disconnect(this);
        m_child->kill();
        m_child->waitForFinished(500);
        m_child->deleteLater();
        m_child = nullptr;
    }
    proxyToGtk(QStringLiteral("child UI timed out before showing window"));
}

void PortalSupervisor::proxyToGtk(const QString& reason) {
    if (!m_req.active || m_req.finished || m_req.proxied) return;
    m_req.proxied = true;
    m_readyTimer.stop();
    if (m_child) {
        m_child->disconnect(this);
        if (m_child->state() != QProcess::NotRunning) {
            m_child->kill();
            m_child->waitForFinished(500);
        }
        m_child->deleteLater();
        m_child = nullptr;
    }
    tinexus::log::warn("[tinexus-portal-chooser] {}; proxying {} to org.freedesktop.impl.portal.desktop.gtk",
                       reason.toStdString(), m_req.method.toStdString());

    QDBusMessage fwd = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.impl.portal.desktop.gtk"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.impl.portal.FileChooser"),
        m_req.method);
    fwd << m_req.handle << m_req.appId << m_req.parentWindow << m_req.title << m_req.options;

    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(fwd), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        const QDBusMessage resp = w->reply();
        if (resp.type() == QDBusMessage::ReplyMessage && resp.arguments().size() >= 2) {
            const uint code = resp.arguments().at(0).toUInt();
            QVariantMap res = resp.arguments().at(1).toMap();
            if (resp.arguments().at(1).canConvert<QDBusArgument>()) {
                const auto arg = resp.arguments().at(1).value<QDBusArgument>();
                res.clear();
                arg >> res;
            }
            finishWithReply(code, res);
        } else {
            finishWithReply(kPortalResponseOther, {});
        }
    });
}

void PortalSupervisor::finishWithReply(uint responseCode, const QVariantMap& results) {
    if (!m_req.active || m_req.finished) return;
    m_req.finished = true;
    m_req.active = false;
    m_readyTimer.stop();

    const QDBusMessage orig = m_req.dbusMessage;
    cleanupRequestObject();
    if (m_child) {
        m_child->disconnect(this);
        if (m_child->state() != QProcess::NotRunning && !m_child->waitForFinished(300)) {
            m_child->kill();
            m_child->waitForFinished(500);
        }
        m_child->deleteLater();
        m_child = nullptr;
    }

    QDBusMessage reply = orig.createReply();
    reply << responseCode << results;
    m_bus.send(reply);
}

uint PortalSupervisor::OpenFile(const QDBusObjectPath& handle,
                                const QString& app_id,
                                const QString& parent_window,
                                const QString& title,
                                const QVariantMap& options,
                                const QDBusMessage& message,
                                QVariantMap& results) {
    Q_UNUSED(results);
    if (m_req.active) return kPortalResponseOther;

    const bool directory = options.value(QStringLiteral("directory"), false).toBool();
    const bool multiple = options.value(QStringLiteral("multiple"), false).toBool();
    const QString acceptLabel = options.value(QStringLiteral("accept_label")).toString();
    const QString folder = extractFolder(options);
    int activeIdx = 0;
    const QString filtersJson = serializePortalFiltersJson(options, activeIdx);

    QStringList args = {
        QStringLiteral("--portal-ipc"),
        QStringLiteral("--mode"), directory ? QStringLiteral("folder")
                                            : (multiple ? QStringLiteral("multi") : QStringLiteral("open")),
        QStringLiteral("--title"), title,
        QStringLiteral("--dir"), folder,
        QStringLiteral("--filters-json"), filtersJson,
        QStringLiteral("--active-filter"), QString::number(activeIdx),
        QStringLiteral("--modal"), options.value(QStringLiteral("modal"), true).toBool() ? QStringLiteral("1") : QStringLiteral("0")
    };
    if (!parent_window.isEmpty()) args << QStringLiteral("--parent-window") << parent_window;
    if (!acceptLabel.isEmpty()) args << QStringLiteral("--accept-label") << acceptLabel;

    startRequest(QStringLiteral("OpenFile"), handle, app_id, parent_window, title, options, message, args);
    return kPortalResponseCancelled;
}

uint PortalSupervisor::SaveFile(const QDBusObjectPath& handle,
                                const QString& app_id,
                                const QString& parent_window,
                                const QString& title,
                                const QVariantMap& options,
                                const QDBusMessage& message,
                                QVariantMap& results) {
    Q_UNUSED(results);
    if (m_req.active) return kPortalResponseOther;

    const QString acceptLabel = options.value(QStringLiteral("accept_label")).toString();
    const QString folder = extractFolder(options);
    const QString name = options.value(QStringLiteral("current_name")).toString();
    QString currentFileRaw = QString::fromLocal8Bit(options.value(QStringLiteral("current_file")).toByteArray());
    currentFileRaw.remove(QLatin1Char('\0'));
    QString suggested = folder;
    if (!currentFileRaw.isEmpty()) suggested = currentFileRaw;
    else if (!name.isEmpty()) suggested = QDir(folder).filePath(name);

    int activeIdx = 0;
    const QString filtersJson = serializePortalFiltersJson(options, activeIdx);

    QStringList args = {
        QStringLiteral("--portal-ipc"),
        QStringLiteral("--mode"), QStringLiteral("save"),
        QStringLiteral("--title"), title,
        QStringLiteral("--dir"), suggested,
        QStringLiteral("--filters-json"), filtersJson,
        QStringLiteral("--active-filter"), QString::number(activeIdx),
        QStringLiteral("--modal"), options.value(QStringLiteral("modal"), true).toBool() ? QStringLiteral("1") : QStringLiteral("0")
    };
    if (!parent_window.isEmpty()) args << QStringLiteral("--parent-window") << parent_window;
    if (!acceptLabel.isEmpty()) args << QStringLiteral("--accept-label") << acceptLabel;

    startRequest(QStringLiteral("SaveFile"), handle, app_id, parent_window, title, options, message, args);
    return kPortalResponseCancelled;
}

uint PortalSupervisor::SaveFiles(const QDBusObjectPath& handle,
                                 const QString& app_id,
                                 const QString& parent_window,
                                 const QString& title,
                                 const QVariantMap& options,
                                 const QDBusMessage& message,
                                 QVariantMap& results) {
    Q_UNUSED(results);
    if (m_req.active) return kPortalResponseOther;

    const QString folder = extractFolder(options);
    QStringList args = {
        QStringLiteral("--portal-ipc"),
        QStringLiteral("--mode"), QStringLiteral("folder"),
        QStringLiteral("--title"), title.isEmpty() ? QStringLiteral("Save Files To Folder") : title,
        QStringLiteral("--dir"), folder,
        QStringLiteral("--modal"), options.value(QStringLiteral("modal"), true).toBool() ? QStringLiteral("1") : QStringLiteral("0")
    };
    if (!parent_window.isEmpty()) args << QStringLiteral("--parent-window") << parent_window;

    startRequest(QStringLiteral("SaveFiles"), handle, app_id, parent_window, title, options, message, args);
    return kPortalResponseCancelled;
}

} // namespace tinexus::chooser

#include "moc_PortalSupervisor.cpp"
