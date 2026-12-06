// SPDX-License-Identifier: GPL-2.0-or-later
#include "EditorBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QVariantMap>
#include <algorithm>

namespace tinexus::editor {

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

    newTab();
}

void EditorBridge::loadThemeConfig() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString newAccent = QString::fromStdString(st.accent_color);
    const int newIndex = st.accent_index;
    const QString newBtnText = QString::fromStdString(st.accent_btn_text);
    const bool newDark = st.dark_mode;
    if (newAccent != m_accentColor || newIndex != m_accentIndex ||
        newBtnText != m_accentBtnText || newDark != m_darkMode) {
        m_accentColor = newAccent;
        m_accentIndex = newIndex;
        m_accentBtnText = newBtnText;
        m_darkMode = newDark;
        emit themeChanged();
    }
}

void EditorBridge::setStatus(const QString& msg) {
    m_statusMessage = msg;
    emit statusMessageChanged();
}

QVariantList EditorBridge::tabs() const {
    QVariantList out;
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        const auto& t = m_tabs[static_cast<size_t>(i)];
        QVariantMap m;
        m[QStringLiteral("id")] = t.id;
        m[QStringLiteral("title")] = t.title;
        m[QStringLiteral("filePath")] = t.filePath;
        m[QStringLiteral("dirty")] = t.dirty;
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

void EditorBridge::setFontSize(int size) {
    const int clamped = std::clamp(size, 9, 32);
    if (clamped != m_fontSize) {
        m_fontSize = clamped;
        emit fontSizeChanged();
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

    // Reuse existing tab if already open
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        if (m_tabs[static_cast<size_t>(i)].filePath == absPath) {
            switchTab(i);
            return true;
        }
    }

    QFile file(absPath);
    QString text;
    if (fi.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            setStatus(QStringLiteral("Failed to open: %1").arg(file.errorString()));
            return false;
        }
        text = QString::fromUtf8(file.readAll());
    } else if (!fi.dir().exists()) {
        setStatus(QStringLiteral("Parent folder does not exist: %1").arg(fi.dir().absolutePath()));
        return false;
    }

    // Replace untouched initial empty tab if applicable
    if (m_tabs.size() == 1 && !m_tabs[0].dirty && m_tabs[0].filePath.isEmpty() && m_tabs[0].content.isEmpty()) {
        m_tabs[0].title = fi.fileName().isEmpty() ? absPath : fi.fileName();
        m_tabs[0].filePath = absPath;
        m_tabs[0].content = text;
        m_tabs[0].savedContent = text;
        m_tabs[0].dirty = !fi.exists();
        m_activeTabIndex = 0;
    } else {
        EditorTab t;
        t.id = m_nextTabId++;
        t.title = fi.fileName().isEmpty() ? absPath : fi.fileName();
        t.filePath = absPath;
        t.content = text;
        t.savedContent = text;
        t.dirty = !fi.exists();
        m_tabs.push_back(std::move(t));
        m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
    }

    setStatus(fi.exists() ? QStringLiteral("Opened %1").arg(fi.fileName())
                          : QStringLiteral("New file: %1").arg(fi.fileName()));
    emit tabsChanged();
    emit activeTabChanged();
    emit activeContentChanged();
    return true;
}

void EditorBridge::openFileDialog() {
    QString startDir = QDir::homePath();
    if (!activeFilePath().isEmpty()) {
        startDir = QFileInfo(activeFilePath()).absolutePath();
    }
    const QString chosen = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Open File"),
        startDir,
        QStringLiteral("All Files (*);;Text & Code (*.txt *.md *.json *.toml *.yaml *.yml *.sh *.py *.cpp *.hpp *.c *.h *.qml)"));
    if (!chosen.isEmpty()) {
        openFile(chosen);
    }
}

bool EditorBridge::writeFileAtomically(const QString& filePath, const QString& content, QString& errOut) {
    QSaveFile out(filePath);
    if (!out.open(QIODevice::WriteOnly)) {
        errOut = out.errorString();
        return false;
    }
    const QByteArray utf8 = content.toUtf8();
    if (out.write(utf8) != utf8.size()) {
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
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.filePath.isEmpty()) {
        saveAsDialog();
        return !tab.filePath.isEmpty() && !tab.dirty;
    }
    QString err;
    if (!writeFileAtomically(tab.filePath, tab.content, err)) {
        setStatus(QStringLiteral("Save failed: %1").arg(err));
        return false;
    }
    tab.savedContent = tab.content;
    tab.dirty = false;
    setStatus(QStringLiteral("Saved %1").arg(tab.title));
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
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];

    QString err;
    if (!writeFileAtomically(absPath, tab.content, err)) {
        setStatus(QStringLiteral("Save failed: %1").arg(err));
        return false;
    }
    tab.filePath = absPath;
    tab.title = fi.fileName().isEmpty() ? absPath : fi.fileName();
    tab.savedContent = tab.content;
    tab.dirty = false;
    setStatus(QStringLiteral("Saved %1").arg(tab.title));
    emit tabsChanged();
    emit activeTabChanged();
    return true;
}

void EditorBridge::saveAsDialog() {
    QString startPath = QDir::homePath() + QStringLiteral("/untitled.txt");
    if (!activeFilePath().isEmpty()) {
        startPath = activeFilePath();
    }
    const QString chosen = QFileDialog::getSaveFileName(
        nullptr,
        QStringLiteral("Save File As"),
        startPath,
        QStringLiteral("All Files (*);;Text Files (*.txt *.md *.json *.toml *.sh *.py *.cpp *.hpp)"));
    if (!chosen.isEmpty()) {
        saveCurrentAs(chosen);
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
    m_tabs.erase(m_tabs.begin() + index);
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
    if (m_activeTabIndex != index) {
        switchTab(index);
    }
    if (!saveCurrent()) {
        return false;
    }
    if (index >= 0 && index < static_cast<int>(m_tabs.size()) && !m_tabs[static_cast<size_t>(index)].dirty) {
        forceCloseTab(index);
        return true;
    }
    return false;
}

void EditorBridge::updateActiveContent(const QString& text) {
    if (m_activeTabIndex < 0 || m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
        return;
    }
    auto& tab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
    if (tab.content == text) {
        return;
    }
    tab.content = text;
    const bool newDirty = (tab.content != tab.savedContent);
    if (newDirty != tab.dirty) {
        tab.dirty = newDirty;
        emit tabsChanged();
    }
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
    } else {
        qsizetype start = std::clamp<qsizetype>(fromPos, 0, haystack.size() - 1);
        qsizetype idx = haystack.lastIndexOf(query, start, cs);
        if (idx == -1) {
            idx = haystack.lastIndexOf(query, -1, cs);
        }
        return static_cast<int>(idx);
    }
}

} // namespace tinexus::editor

#include "moc_EditorBridge.cpp"
