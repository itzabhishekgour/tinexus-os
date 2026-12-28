// SPDX-License-Identifier: GPL-2.0-or-later
#include "EditorBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QVariantMap>
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace tinexus::editor {

namespace {

bool looksBinaryBytes(const QByteArray& raw) {
    const qsizetype sampleLen = std::min<qsizetype>(raw.size(), 8192);
    if (sampleLen == 0) return false;
    qsizetype ctrlCount = 0;
    for (qsizetype i = 0; i < sampleLen; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw.at(i));
        if (c == 0) return true;
        if (c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\b') {
            ++ctrlCount;
        }
    }
    return (ctrlCount * 10 > sampleLen * 3); // >30% control chars
}

struct DecodedFile {
    QString lfText;
    TextEncoding encoding{TextEncoding::Utf8};
    LineEnding lineEnding{LineEnding::LF};
    bool isBinary{false};
};

DecodedFile decodeFileBytes(const QByteArray& raw) {
    DecodedFile out;

    // 1. Check BOMs first
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw.at(0)) == 0xEF &&
        static_cast<unsigned char>(raw.at(1)) == 0xBB &&
        static_cast<unsigned char>(raw.at(2)) == 0xBF) {
        out.encoding = TextEncoding::Utf8Bom;
        const QByteArray body = raw.mid(3);
        out.isBinary = looksBinaryBytes(body);
        QStringDecoder dec(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
        QString decoded = dec.decode(body);
        if (dec.hasError()) {
            out.encoding = TextEncoding::Latin1;
            decoded = QString::fromLatin1(body);
        }
        out.lineEnding = decoded.contains(QStringLiteral("\r\n")) ? LineEnding::CRLF : LineEnding::LF;
        decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        decoded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        out.lfText = decoded;
        return out;
    }

    if (raw.size() >= 2 &&
        static_cast<unsigned char>(raw.at(0)) == 0xFF &&
        static_cast<unsigned char>(raw.at(1)) == 0xFE) {
        out.encoding = TextEncoding::Utf16Le;
        QStringDecoder dec(QStringDecoder::Utf16LE);
        QString decoded = dec.decode(raw.mid(2));
        out.lineEnding = decoded.contains(QStringLiteral("\r\n")) ? LineEnding::CRLF : LineEnding::LF;
        decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        decoded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        out.lfText = decoded;
        return out;
    }

    if (raw.size() >= 2 &&
        static_cast<unsigned char>(raw.at(0)) == 0xFE &&
        static_cast<unsigned char>(raw.at(1)) == 0xFF) {
        out.encoding = TextEncoding::Utf16Be;
        QStringDecoder dec(QStringDecoder::Utf16BE);
        QString decoded = dec.decode(raw.mid(2));
        out.lineEnding = decoded.contains(QStringLiteral("\r\n")) ? LineEnding::CRLF : LineEnding::LF;
        decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        decoded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        out.lfText = decoded;
        return out;
    }

    // 2. Binary check
    if (looksBinaryBytes(raw)) {
        out.isBinary = true;
        out.encoding = TextEncoding::Latin1;
        out.lineEnding = LineEnding::LF;
        QString safe;
        safe.reserve(static_cast<qsizetype>(std::min<qsizetype>(raw.size(), 65536)));
        const qsizetype previewLen = std::min<qsizetype>(raw.size(), 65536);
        for (qsizetype i = 0; i < previewLen; ++i) {
            const unsigned char c = static_cast<unsigned char>(raw.at(i));
            if (c == '\t' || c == '\n' || (c >= 0x20 && c < 0x7F)) {
                safe.append(QLatin1Char(static_cast<char>(c)));
            } else if (c == '\r') {
                continue;
            } else {
                safe.append(QChar(0x00B7)); // middle dot placeholder
            }
        }
        if (raw.size() > previewLen) {
            safe.append(QStringLiteral("\n\n[... binary preview truncated ...]"));
        }
        out.lfText = safe;
        return out;
    }

    // 3. Strict UTF-8, lossless Latin-1 fallback
    QStringDecoder dec(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QString decoded = dec.decode(raw);
    if (!dec.hasError()) {
        out.encoding = TextEncoding::Utf8;
    } else {
        out.encoding = TextEncoding::Latin1;
        decoded = QString::fromLatin1(raw);
    }

    out.lineEnding = decoded.contains(QStringLiteral("\r\n")) ? LineEnding::CRLF : LineEnding::LF;
    decoded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    decoded.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    out.lfText = decoded;
    return out;
}

QString encodingName(TextEncoding enc) {
    switch (enc) {
        case TextEncoding::Utf8:    return QStringLiteral("UTF-8");
        case TextEncoding::Utf8Bom: return QStringLiteral("UTF-8 BOM");
        case TextEncoding::Utf16Le: return QStringLiteral("UTF-16 LE");
        case TextEncoding::Utf16Be: return QStringLiteral("UTF-16 BE");
        case TextEncoding::Latin1:  return QStringLiteral("Latin-1");
    }
    return QStringLiteral("UTF-8");
}

QString lineEndingName(LineEnding eol) {
    return (eol == LineEnding::CRLF) ? QStringLiteral("CRLF") : QStringLiteral("LF");
}

} // namespace

EditorBridge::EditorBridge(QObject* parent)
    : QObject(parent)
{
    loadThemeConfig();
    const QString cfgPath = QString::fromStdString(tinexus::common::settings_toml_path());
    if (QFileInfo::exists(cfgPath)) {
        m_settingsWatcher.addPath(cfgPath);
    }
    const QString cfgDir = QFileInfo(cfgPath).absolutePath();
    if (QDir(cfgDir).exists()) {
        m_settingsWatcher.addPath(cfgDir);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });

    connect(&m_fileWatcher, &QFileSystemWatcher::fileChanged,
            this, &EditorBridge::onWatchedFileChanged);

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const QString primarySvc = tinexus::common::dbus::qservice::Settings();
        const QString primaryPath = tinexus::common::dbus::qpath::Settings();
        const QString primaryIface = tinexus::common::dbus::qinterface::Settings();
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
        const QString legacySvc = tinexus::common::dbus::qservice::legacy::Settings();
        const QString legacyPath = tinexus::common::dbus::qpath::legacy::Settings();
        const QString legacyIface = tinexus::common::dbus::qinterface::legacy::Settings();
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
    }

    m_recoveryTimer.setSingleShot(true);
    m_recoveryTimer.setInterval(1200);
    connect(&m_recoveryTimer, &QTimer::timeout, this, &EditorBridge::flushRecoveryNow);

    m_pendingRecoveries = EditorRecoveryStore::loadStaleRecords(static_cast<qint64>(::getpid()));

    newTab();
}

void EditorBridge::loadThemeConfig() {
    const auto st = tinexus::common::load_appearance_settings();
    if (st.accent_index != m_accentIndex || st.dark_mode != m_darkMode) {
        m_accentIndex = st.accent_index;
        m_darkMode = st.dark_mode;
        emit themeChanged();
    }
}

void EditorBridge::setStatus(const QString& msg, bool isError) {
    m_statusMessage = msg;
    m_statusIsError = isError;
    emit statusMessageChanged();
}

QString EditorBridge::appVersion() const {
    QFile f(QStringLiteral("/etc/tinexus/release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("VERSION="))) {
                QString val = line.mid(8).trimmed();
                if (val.size() >= 2 && val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) {
                    val = val.mid(1, val.size() - 2);
                }
                if (!val.isEmpty()) return val;
            }
        }
    }
    return QStringLiteral("0.1.0");
}

QVariantList EditorBridge::whatsNewEntries() const {
    QStringList candidates;
    if (qEnvironmentVariableIsSet("TINEXUS_EDITOR_WHATS_NEW")) {
        candidates.append(qEnvironmentVariable("TINEXUS_EDITOR_WHATS_NEW"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates.append(appDir + QStringLiteral("/../share/tinexus/editor/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus/editor/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus-edit/whats-new.json"));
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
    candidates.append(appDir + QStringLiteral("/../src/editor/data/whats-new.json"));
    candidates.append(appDir + QStringLiteral("/../../src/editor/data/whats-new.json"));
    candidates.append(QStringLiteral("src/editor/data/whats-new.json"));
#endif
    for (const QString& path : candidates) {
        if (path.isEmpty() || !QFileInfo::exists(path)) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isArray()) continue;
        QVariantList out;
        for (const QJsonValue& v : doc.array()) {
            if (v.isObject()) out.append(v.toObject().toVariantMap());
        }
        return out;
    }
    return {};
}

QVariantList EditorBridge::tabs() const {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(m_tabs.size()));
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        const auto& t = m_tabs[static_cast<size_t>(i)];
        QVariantMap m;
        m[QStringLiteral("id")] = t.id;
        m[QStringLiteral("title")] = t.title;
        m[QStringLiteral("filePath")] = t.filePath;
        m[QStringLiteral("dirty")] = t.dirty;
        m[QStringLiteral("readOnly")] = t.readOnly;
        m[QStringLiteral("active")] = (i == m_activeTabIndex);
        out.append(m);
    }
    return out;
}

QString EditorBridge::activeTitle() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return QStringLiteral("Untitled");
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].title;
}

QString EditorBridge::activeFilePath() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return QString();
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].filePath;
}

QString EditorBridge::activeContent() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return QString();
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].content;
}

bool EditorBridge::activeDirty() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].dirty;
}

bool EditorBridge::activeReadOnly() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].readOnly;
}

bool EditorBridge::activeBinary() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].isBinary;
}

bool EditorBridge::activeExternalModified() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].externallyModified;
}

bool EditorBridge::activeExternalDeleted() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].externallyDeleted;
}

QString EditorBridge::activeEncodingLabel() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return QStringLiteral("UTF-8");
    }
    return encodingName(m_tabs[static_cast<size_t>(m_activeTabIndex)].encoding);
}

QString EditorBridge::activeLineEndingLabel() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return QStringLiteral("LF");
    }
    return lineEndingName(m_tabs[static_cast<size_t>(m_activeTabIndex)].lineEnding);
}

int EditorBridge::activeCursorPosition() const {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return 0;
    }
    return m_tabs[static_cast<size_t>(m_activeTabIndex)].cursorPosition;
}

void EditorBridge::setActiveCursorPosition(int pos) {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return;
    }
    m_tabs[static_cast<size_t>(m_activeTabIndex)].cursorPosition = std::max(0, pos);
}

void EditorBridge::setFontSize(int size) {
    const int clamped = std::clamp(size, 9, 32);
    if (clamped != m_fontSize) {
        m_fontSize = clamped;
        emit fontSizeChanged();
    }
}

int EditorBridge::findTabIndexById(int tabId) const {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i].id == tabId) return static_cast<int>(i);
    }
    return -1;
}

void EditorBridge::watchTabPath(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    if (!m_fileWatcher.files().contains(path)) {
        m_fileWatcher.addPath(path);
    }
}

void EditorBridge::unwatchUnusedPaths() {
    const QStringList watched = m_fileWatcher.files();
    for (const QString& wp : watched) {
        bool used = false;
        for (const auto& t : m_tabs) {
            if (t.filePath == wp) {
                used = true;
                break;
            }
        }
        if (!used) {
            m_fileWatcher.removePath(wp);
        }
    }
}

void EditorBridge::onWatchedFileChanged(const QString& path) {
    const QFileInfo fi(path);
    const bool exists = fi.exists();
    const qint64 mtime = exists ? fi.lastModified().toMSecsSinceEpoch() : 0;
    const qint64 sz = exists ? fi.size() : 0;

    bool changedAny = false;
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        auto& tab = m_tabs[i];
        if (tab.filePath != path) continue;
        if (!exists) {
            if (!tab.externallyDeleted) {
                tab.externallyDeleted = true;
                tab.externallyModified = false;
                changedAny = true;
                emit externalChangeDetected(static_cast<int>(i), tab.title, true);
            }
        } else if (mtime != tab.diskMtimeMs || sz != tab.diskSize) {
            if (!tab.externallyModified || tab.externallyDeleted) {
                tab.externallyModified = true;
                tab.externallyDeleted = false;
                changedAny = true;
                emit externalChangeDetected(static_cast<int>(i), tab.title, false);
            }
        }
    }

    if (exists && !m_fileWatcher.files().contains(path)) {
        m_fileWatcher.addPath(path);
    }
    if (changedAny) {
        emit tabsChanged();
    }
}

void EditorBridge::reloadActiveFile() {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) return;
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.filePath.isEmpty()) return;

    QFileInfo fi(tab.filePath);
    if (!fi.exists() || !fi.isFile()) {
        setStatus(QStringLiteral("Cannot reload: file no longer exists on disk."), true);
        return;
    }
    if (fi.size() > kMaxFileBytes) {
        setStatus(QStringLiteral("Cannot reload: file exceeds 16 MB limit."), true);
        return;
    }
    QFile f(tab.filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatus(QStringLiteral("Failed to reload: %1").arg(f.errorString()), true);
        return;
    }
    const DecodedFile dec = decodeFileBytes(f.readAll());
    tab.content = dec.lfText;
    tab.savedContent = dec.lfText;
    tab.encoding = dec.encoding;
    tab.lineEnding = dec.lineEnding;
    tab.isBinary = dec.isBinary;
    tab.readOnly = dec.isBinary;
    tab.dirty = false;
    tab.existsOnDisk = true;
    tab.externallyModified = false;
    tab.externallyDeleted = false;
    tab.diskMtimeMs = fi.lastModified().toMSecsSinceEpoch();
    tab.diskSize = fi.size();
    removeRecoveryForTab(tab);
    watchTabPath(tab.filePath);
    setStatus(QStringLiteral("Reloaded %1").arg(tab.title), false);
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
}

void EditorBridge::dismissExternalChange() {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) return;
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.externallyModified || tab.externallyDeleted) {
        const QFileInfo fi(tab.filePath);
        if (fi.exists()) {
            tab.diskMtimeMs = fi.lastModified().toMSecsSinceEpoch();
            tab.diskSize = fi.size();
        }
        tab.externallyModified = false;
        tab.externallyDeleted = false;
        emit tabsChanged();
    }
}

void EditorBridge::setActiveLineEnding(const QString& ending) {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) return;
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.readOnly) return;
    const LineEnding next = (ending.compare(QStringLiteral("CRLF"), Qt::CaseInsensitive) == 0)
                                ? LineEnding::CRLF
                                : LineEnding::LF;
    if (tab.lineEnding != next) {
        tab.lineEnding = next;
        tab.dirty = true;
        emit tabsChanged();
        emit activeTabChanged();
    }
}

int EditorBridge::newTab() {
    EditorTab t;
    t.id = m_nextTabId++;
    t.title = QStringLiteral("Untitled");
    m_tabs.push_back(std::move(t));
    m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
    return m_activeTabIndex;
}

bool EditorBridge::openFile(const QString& filePath) {
    if (filePath.trimmed().isEmpty()) return false;
    QFileInfo fi(filePath);
    const QString absPath = fi.absoluteFilePath();
    const QString canonPath = fi.exists() ? fi.canonicalFilePath() : absPath;

    // Reuse existing tab if already open (canonical path prevents symlink duplicates)
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        const auto& t = m_tabs[static_cast<size_t>(i)];
        if (t.filePath == absPath || (!canonPath.isEmpty() && t.canonicalPath == canonPath)) {
            switchTab(i);
            return true;
        }
    }

    DecodedFile decoded;
    bool existsOnDisk = fi.exists();
    qint64 mtimeMs = 0;
    qint64 diskSz = 0;

    if (existsOnDisk) {
        if (fi.isDir()) {
            setStatus(QStringLiteral("Cannot open a folder in Text Editor."), true);
            return false;
        }
        struct stat st{};
        const QByteArray native = QFile::encodeName(absPath);
        if (::stat(native.constData(), &st) != 0) {
            setStatus(QStringLiteral("Cannot access file: %1").arg(fi.fileName()), true);
            return false;
        }
        if (!S_ISREG(st.st_mode)) {
            setStatus(QStringLiteral("Cannot open special file (device, FIFO, or socket)."), true);
            return false;
        }
        if (st.st_size > kMaxFileBytes) {
            setStatus(QStringLiteral("File is too large (%1 MB). Maximum is 16 MB.")
                          .arg(double(st.st_size) / (1024.0 * 1024.0), 0, 'f', 1), true);
            return false;
        }
        QFile file(absPath);
        if (!file.open(QIODevice::ReadOnly)) {
            setStatus(QStringLiteral("Failed to open: %1").arg(file.errorString()), true);
            return false;
        }
        const QByteArray raw = file.readAll();
        decoded = decodeFileBytes(raw);
        mtimeMs = fi.lastModified().toMSecsSinceEpoch();
        diskSz = fi.size();
    } else if (!fi.dir().exists()) {
        setStatus(QStringLiteral("Parent folder does not exist: %1").arg(fi.dir().absolutePath()), true);
        return false;
    }

    EditorTab t;
    t.id = m_nextTabId++;
    t.title = fi.fileName().isEmpty() ? absPath : fi.fileName();
    t.filePath = absPath;
    t.canonicalPath = canonPath;
    t.content = decoded.lfText;
    t.savedContent = decoded.lfText;
    t.encoding = decoded.encoding;
    t.lineEnding = decoded.lineEnding;
    t.isBinary = decoded.isBinary;
    t.readOnly = decoded.isBinary;
    t.existsOnDisk = existsOnDisk;
    t.dirty = !existsOnDisk;
    t.diskMtimeMs = mtimeMs;
    t.diskSize = diskSz;

    // Replace untouched initial empty tab if applicable
    if (m_tabs.size() == 1 && !m_tabs[0].dirty && m_tabs[0].filePath.isEmpty() && m_tabs[0].content.isEmpty()) {
        m_tabs[0] = std::move(t);
        m_activeTabIndex = 0;
    } else {
        m_tabs.push_back(std::move(t));
        m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
    }

    if (existsOnDisk) {
        watchTabPath(absPath);
    }

    if (decoded.isBinary) {
        setStatus(QStringLiteral("Binary file opened read-only."), true);
    } else {
        setStatus(existsOnDisk ? QStringLiteral("Opened %1").arg(fi.fileName())
                               : QStringLiteral("New file: %1").arg(fi.fileName()), false);
    }
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
    return true;
}

QString EditorBridge::activeStartDir() const {
    if (!activeFilePath().isEmpty()) {
        return QFileInfo(activeFilePath()).absolutePath();
    }
    return QDir::homePath();
}

QString EditorBridge::activeSuggestedSavePath() const {
    if (!activeFilePath().isEmpty()) {
        return activeFilePath();
    }
    return QDir::homePath() + QStringLiteral("/untitled.txt");
}

void EditorBridge::enableQmlChooser(bool enabled) {
    m_useQmlChooser = enabled;
}

bool EditorBridge::completeSaveChooser(const QString& filePath) {
    const int tabId = m_pendingSaveTabId;
    m_pendingSaveTabId = -1;
    if (filePath.isEmpty()) return false;
    if (tabId >= 0) {
        const int idx = findTabIndexById(tabId);
        if (idx >= 0 && m_activeTabIndex != idx) {
            switchTab(idx);
        }
    }
    return saveCurrentAs(filePath);
}

bool EditorBridge::openFileWithFallback() {
    m_useQmlChooser = false;
    openFileDialog();
    return true;
}

bool EditorBridge::saveAsWithFallback() {
    m_useQmlChooser = false;
    saveAsDialog();
    return true;
}

void EditorBridge::openFileDialog() {
    if (m_useQmlChooser) {
        emit showOpenChooserRequested(activeStartDir());
        return;
    }
    const QString chosen = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Open File"),
        activeStartDir(),
        QStringLiteral("All Files (*);;Text & Code (*.txt *.md *.json *.toml *.yaml *.yml *.sh *.py *.cpp *.hpp *.c *.h *.qml)"));
    if (!chosen.isEmpty()) {
        openFile(chosen);
    }
}

QByteArray EditorBridge::encodeForSave(const QString& lfText, TextEncoding enc, LineEnding eol) {
    QString text = lfText;
    if (eol == LineEnding::CRLF) {
        text.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    }
    switch (enc) {
        case TextEncoding::Utf8:
            return text.toUtf8();
        case TextEncoding::Utf8Bom: {
            QByteArray out("\xEF\xBB\xBF", 3);
            out.append(text.toUtf8());
            return out;
        }
        case TextEncoding::Utf16Le: {
            QByteArray out("\xFF\xFE", 2);
            QStringEncoder enc16(QStringEncoder::Utf16LE);
            out.append(enc16.encode(text));
            return out;
        }
        case TextEncoding::Utf16Be: {
            QByteArray out("\xFE\xFF", 2);
            QStringEncoder enc16(QStringEncoder::Utf16BE);
            out.append(enc16.encode(text));
            return out;
        }
        case TextEncoding::Latin1:
            return text.toLatin1();
    }
    return text.toUtf8();
}

bool EditorBridge::writeFileAtomically(const QString& filePath, const QByteArray& bytes, QString& errOut) {
    QSaveFile out(filePath);
    if (!out.open(QIODevice::WriteOnly)) {
        errOut = out.errorString();
        return false;
    }
    if (out.write(bytes) != bytes.size()) {
        errOut = out.errorString();
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        errOut = out.errorString();
        return false;
    }
    return true;
}

bool EditorBridge::saveCurrent() {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    const int tabId = m_tabs[static_cast<size_t>(m_activeTabIndex)].id;
    if (m_tabs[static_cast<size_t>(m_activeTabIndex)].isBinary) {
        setStatus(QStringLiteral("Binary file is read-only. Use Save As to write a copy."), true);
        return false;
    }
    if (m_tabs[static_cast<size_t>(m_activeTabIndex)].filePath.isEmpty()) {
        saveAsDialog();
        const int idx = findTabIndexById(tabId);
        return idx >= 0 && !m_tabs[static_cast<size_t>(idx)].filePath.isEmpty() &&
               !m_tabs[static_cast<size_t>(idx)].dirty;
    }

    const int idx = findTabIndexById(tabId);
    if (idx < 0) return false;
    auto& tab = m_tabs[static_cast<size_t>(idx)];
    const QByteArray encoded = encodeForSave(tab.content, tab.encoding, tab.lineEnding);
    QString err;
    if (!writeFileAtomically(tab.filePath, encoded, err)) {
        setStatus(QStringLiteral("Save failed: %1").arg(err), true);
        return false;
    }
    const QFileInfo fi(tab.filePath);
    tab.savedContent = tab.content;
    tab.existsOnDisk = true;
    tab.dirty = false;
    tab.externallyModified = false;
    tab.externallyDeleted = false;
    tab.diskMtimeMs = fi.lastModified().toMSecsSinceEpoch();
    tab.diskSize = fi.size();
    removeRecoveryForTab(tab);
    watchTabPath(tab.filePath);
    setStatus(QStringLiteral("Saved %1").arg(tab.title), false);
    emit tabsChanged();
    return true;
}

bool EditorBridge::saveCurrentAs(const QString& filePath) {
    if (filePath.trimmed().isEmpty()) return false;
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    QFileInfo fi(filePath);
    const QString absPath = fi.absoluteFilePath();
    const QString canonTarget = fi.exists() ? fi.canonicalFilePath() : absPath;

    // Prevent silently having two tabs editing the exact same destination file
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        if (i == m_activeTabIndex) continue;
        const auto& other = m_tabs[static_cast<size_t>(i)];
        if (other.filePath == absPath || (!canonTarget.isEmpty() && other.canonicalPath == canonTarget)) {
            setStatus(QStringLiteral("That file is already open in another tab."), true);
            return false;
        }
    }

    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    const QByteArray encoded = encodeForSave(tab.content, tab.encoding, tab.lineEnding);
    QString err;
    if (!writeFileAtomically(absPath, encoded, err)) {
        setStatus(QStringLiteral("Save failed: %1").arg(err), true);
        return false;
    }
    const QFileInfo savedFi(absPath);
    tab.filePath = absPath;
    tab.canonicalPath = savedFi.canonicalFilePath().isEmpty() ? absPath : savedFi.canonicalFilePath();
    tab.title = savedFi.fileName().isEmpty() ? absPath : savedFi.fileName();
    tab.savedContent = tab.content;
    tab.existsOnDisk = true;
    tab.dirty = false;
    tab.externallyModified = false;
    tab.externallyDeleted = false;
    tab.isBinary = false;
    tab.readOnly = false;
    tab.diskMtimeMs = savedFi.lastModified().toMSecsSinceEpoch();
    tab.diskSize = savedFi.size();
    removeRecoveryForTab(tab);
    watchTabPath(absPath);
    unwatchUnusedPaths();
    setStatus(QStringLiteral("Saved %1").arg(tab.title), false);
    emit tabsChanged();
    emit activeTabChanged();
    return true;
}

void EditorBridge::saveAsDialog() {
    const int tabId = (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size()))
                          ? m_tabs[static_cast<size_t>(m_activeTabIndex)].id
                          : -1;
    if (m_useQmlChooser) {
        m_pendingSaveTabId = tabId;
        emit showSaveChooserRequested(activeSuggestedSavePath());
        return;
    }
    const QString chosen = QFileDialog::getSaveFileName(
        nullptr,
        QStringLiteral("Save File As"),
        activeSuggestedSavePath(),
        QStringLiteral("All Files (*);;Text Files (*.txt *.md *.json *.toml *.sh *.py *.cpp *.hpp)"));
    if (!chosen.isEmpty() && tabId >= 0) {
        const int idx = findTabIndexById(tabId);
        if (idx >= 0) {
            if (m_activeTabIndex != idx) switchTab(idx);
            saveCurrentAs(chosen);
        }
    }
}

void EditorBridge::switchTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size()) || index == m_activeTabIndex) {
        return;
    }
    m_activeTabIndex = index;
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
}

bool EditorBridge::isTabDirty(int index) const {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    return m_tabs[static_cast<size_t>(index)].dirty;
}

bool EditorBridge::hasDirtyTabs() const {
    for (const auto& tab : m_tabs) {
        if (tab.dirty) return true;
    }
    return false;
}

int EditorBridge::firstDirtyTabIndex() const {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i].dirty) return static_cast<int>(i);
    }
    return -1;
}

void EditorBridge::closeTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) {
        return;
    }
    if (m_tabs[static_cast<size_t>(index)].dirty) {
        emit closeConfirmationRequested(index, m_tabs[static_cast<size_t>(index)].title);
        return;
    }
    forceCloseTab(index);
}

void EditorBridge::forceCloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) {
        return;
    }
    removeRecoveryForTab(m_tabs[static_cast<size_t>(index)]);
    m_tabs.erase(m_tabs.begin() + index);
    unwatchUnusedPaths();
    if (m_tabs.empty()) {
        newTab();
        return;
    }
    if (m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
    } else if (m_activeTabIndex > index) {
        --m_activeTabIndex;
    }
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
}

bool EditorBridge::saveAndCloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) {
        return false;
    }
    const int tabId = m_tabs[static_cast<size_t>(index)].id;
    if (m_activeTabIndex != index) {
        switchTab(index);
    }
    if (!saveCurrent()) {
        return false;
    }
    const int updatedIdx = findTabIndexById(tabId);
    if (updatedIdx >= 0 && !m_tabs[static_cast<size_t>(updatedIdx)].dirty) {
        forceCloseTab(updatedIdx);
        return true;
    }
    return false;
}

void EditorBridge::updateActiveContent(const QString& text) {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return;
    }
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.readOnly || tab.content == text) {
        return;
    }
    tab.content = text;
    // A file that does not exist on disk yet stays dirty even if edited back to empty.
    const bool newDirty = !tab.existsOnDisk ? true : (tab.content != tab.savedContent);
    if (newDirty != tab.dirty) {
        tab.dirty = newDirty;
        emit tabsChanged();
    }
    if (newDirty) {
        scheduleRecoverySave();
    } else {
        removeRecoveryForTab(tab);
    }
}

void EditorBridge::scheduleRecoverySave() {
    m_recoveryTimer.start();
}

void EditorBridge::removeRecoveryForTab(EditorTab& tab) {
    if (!tab.recoveryKey.isEmpty()) {
        EditorRecoveryStore::removeRecord(tab.recoveryKey);
        tab.recoveryKey.clear();
    }
    if (!tab.filePath.isEmpty()) {
        const QString pathKey = EditorRecoveryStore::recordKeyForTab(tab.id, tab.filePath, static_cast<qint64>(::getpid()));
        EditorRecoveryStore::removeRecord(pathKey);
    }
}

void EditorBridge::flushRecoveryNow() {
    m_recoveryTimer.stop();
    const qint64 pid = static_cast<qint64>(::getpid());
    for (auto& tab : m_tabs) {
        if (!tab.dirty || tab.isBinary || tab.readOnly) {
            removeRecoveryForTab(tab);
            continue;
        }
        if (tab.recoveryKey.isEmpty()) {
            tab.recoveryKey = EditorRecoveryStore::recordKeyForTab(tab.id, tab.filePath, pid);
        }
        RecoveryRecord rec;
        rec.key = tab.recoveryKey;
        rec.title = tab.title;
        rec.filePath = tab.filePath;
        rec.content = tab.content;
        rec.encoding = static_cast<int>(tab.encoding);
        rec.lineEnding = static_cast<int>(tab.lineEnding);
        rec.existsOnDisk = tab.existsOnDisk;
        rec.cursorPosition = tab.cursorPosition;
        rec.savedAtMs = QDateTime::currentMSecsSinceEpoch();
        rec.pid = pid;
        EditorRecoveryStore::saveRecord(rec);
    }
}

int EditorBridge::restoreRecoveryTabs() {
    if (m_pendingRecoveries.empty()) return 0;
    const auto recs = std::move(m_pendingRecoveries);
    m_pendingRecoveries.clear();
    int restored = 0;

    // Replace the single clean empty starter tab if present.
    if (m_tabs.size() == 1 && !m_tabs[0].dirty && m_tabs[0].filePath.isEmpty() && m_tabs[0].content.isEmpty()) {
        m_tabs.clear();
        m_activeTabIndex = -1;
    }

    for (const auto& rec : recs) {
        EditorTab tab;
        tab.id = m_nextTabId++;
        tab.title = rec.title.isEmpty() ? QStringLiteral("Recovered") : rec.title;
        tab.filePath = rec.filePath;
        if (!rec.filePath.isEmpty()) {
            const QFileInfo fi(rec.filePath);
            tab.canonicalPath = fi.exists() ? fi.canonicalFilePath() : fi.absoluteFilePath();
        }
        tab.content = rec.content;
        tab.savedContent = rec.existsOnDisk ? QString() : QString();
        tab.dirty = true;
        tab.existsOnDisk = rec.existsOnDisk;
        tab.encoding = static_cast<TextEncoding>(std::clamp(rec.encoding, 0, 4));
        tab.lineEnding = (rec.lineEnding == static_cast<int>(LineEnding::CRLF)) ? LineEnding::CRLF : LineEnding::LF;
        tab.cursorPosition = std::max(0, rec.cursorPosition);
        tab.recoveryKey = rec.key;
        m_tabs.push_back(std::move(tab));
        ++restored;
    }
    if (!m_tabs.empty()) {
        m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
    }
    setStatus(QStringLiteral("Recovered %1 unsaved %2").arg(restored).arg(restored == 1 ? QStringLiteral("tab") : QStringLiteral("tabs")), false);
    emit recoveryChanged();
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
    return restored;
}

void EditorBridge::discardRecoveryTabs() {
    for (const auto& rec : m_pendingRecoveries) {
        EditorRecoveryStore::removeRecord(rec.key);
    }
    m_pendingRecoveries.clear();
    emit recoveryChanged();
}

void EditorBridge::zoomIn() {
    setFontSize(m_fontSize + 1);
}

void EditorBridge::zoomOut() {
    setFontSize(m_fontSize - 1);
}

void EditorBridge::resetZoom() {
    setFontSize(13);
}

int EditorBridge::countOccurrences(const QString& query, bool caseSensitive) const {
    if (query.isEmpty() || m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return 0;
    }
    const QString& haystack = m_tabs[static_cast<size_t>(m_activeTabIndex)].content;
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    int count = 0;
    qsizetype pos = 0;
    while ((pos = haystack.indexOf(query, pos, cs)) != -1) {
        ++count;
        pos += std::max<qsizetype>(1, query.size());
    }
    return count;
}

int EditorBridge::findNext(const QString& query, int fromPos, bool backward, bool caseSensitive) const {
    if (query.isEmpty() || m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return -1;
    }
    const QString& haystack = m_tabs[static_cast<size_t>(m_activeTabIndex)].content;
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (haystack.isEmpty()) return -1;

    if (!backward) {
        qsizetype start = std::clamp<qsizetype>(fromPos, 0, haystack.size());
        qsizetype idx = haystack.indexOf(query, start, cs);
        if (idx == -1 && start > 0) {
            idx = haystack.indexOf(query, 0, cs);
        }
        return static_cast<int>(idx);
    }
    if (fromPos < 0) {
        return static_cast<int>(haystack.lastIndexOf(query, -1, cs));
    }
    qsizetype start = std::clamp<qsizetype>(fromPos, 0, haystack.size() - 1);
    qsizetype idx = haystack.lastIndexOf(query, start, cs);
    if (idx == -1) {
        idx = haystack.lastIndexOf(query, -1, cs);
    }
    return static_cast<int>(idx);
}

int EditorBridge::replaceAll(const QString& query, const QString& replacement, bool caseSensitive) {
    if (query.isEmpty() || m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return 0;
    }
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.readOnly) {
        setStatus(QStringLiteral("Cannot replace in a read-only file."), true);
        return 0;
    }
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const int count = countOccurrences(query, caseSensitive);
    if (count <= 0) return 0;
    tab.content.replace(query, replacement, cs);
    tab.dirty = !tab.existsOnDisk ? true : (tab.content != tab.savedContent);
    setStatus(QStringLiteral("Replaced %1 occurrence(s).").arg(count), false);
    emit tabsChanged();
    emit activeContentChanged();
    return count;
}

} // namespace tinexus::editor

#include "moc_EditorBridge.cpp"
