// SPDX-License-Identifier: GPL-2.0-or-later
#include "FileChooserBridge.hpp"

#include <common/AppearanceUtils.hpp>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QVariantMap>
#include <algorithm>
#include <utility>

namespace tinexus::chooser {

ChooserEntryModel::ChooserEntryModel(QObject* parent)
    : QAbstractListModel(parent)
{}

int ChooserEntryModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(m_entries.size());
}

QVariant ChooserEntryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_entries.size())) {
        return {};
    }
    const ChooserEntry& e = m_entries[static_cast<size_t>(index.row())];
    switch (role) {
        case NameRole:       return e.name;
        case PathRole:       return e.path;
        case IsDirRole:      return e.isDir;
        case IsHiddenRole:   return e.isHidden;
        case IsSymlinkRole:  return e.isSymlink;
        case IsReadableRole: return e.isReadable;
        case SizeTextRole:   return e.sizeText;
        case DateTextRole:   return e.dateText;
        case IconNameRole:   return e.iconName;
        case SelectedRole:   return m_selected.contains(e.path);
        default:             return {};
    }
}

QHash<int, QByteArray> ChooserEntryModel::roleNames() const {
    return {
        { NameRole,       "name" },
        { PathRole,       "path" },
        { IsDirRole,      "isDir" },
        { IsHiddenRole,   "isHidden" },
        { IsSymlinkRole,  "isSymlink" },
        { IsReadableRole, "isReadable" },
        { SizeTextRole,   "sizeText" },
        { DateTextRole,   "dateText" },
        { IconNameRole,   "iconName" },
        { SelectedRole,   "selected" }
    };
}

void ChooserEntryModel::setEntries(std::vector<ChooserEntry> entries, const QSet<QString>& selected) {
    beginResetModel();
    m_entries = std::move(entries);
    m_selected = selected;
    endResetModel();
}

void ChooserEntryModel::updateSelection(const QSet<QString>& selected) {
    m_selected = selected;
    if (!m_entries.empty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(m_entries.size()) - 1, 0), { SelectedRole });
    }
}

const ChooserEntry* ChooserEntryModel::entryAt(int row) const {
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return nullptr;
    return &m_entries[static_cast<size_t>(row)];
}

FileChooserBridge::FileChooserBridge(QObject* parent)
    : QObject(parent)
    , m_model(this)
{
    loadThemeConfig();
    const QString cfgPath = QString::fromStdString(tinexus::common::settings_toml_path());
    if (QFileInfo::exists(cfgPath)) m_settingsWatcher.addPath(cfgPath);
    const QString cfgDir = QFileInfo(cfgPath).absolutePath();
    if (QDir(cfgDir).exists()) m_settingsWatcher.addPath(cfgDir);
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this, cfgPath](const QString&) {
        if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
            m_settingsWatcher.addPath(cfgPath);
        }
        loadThemeConfig();
    });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this, cfgPath](const QString&) {
        if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
            m_settingsWatcher.addPath(cfgPath);
        }
        loadThemeConfig();
    });

    m_currentDir = QDir::homePath();
    m_filters = { { QStringLiteral("All Files (*)"), { QStringLiteral("*") } } };
    reloadDirectory();
}

void FileChooserBridge::loadThemeConfig() {
    const auto st = tinexus::common::load_appearance_settings();
    if (st.dark_mode != m_darkMode || st.accent_index != m_accentIndex) {
        m_darkMode = st.dark_mode;
        m_accentIndex = st.accent_index;
        emit themeChanged();
    }
}

bool FileChooserBridge::canGoUp() const {
    if (m_currentDir.isEmpty()) return false;
    QDir d(m_currentDir);
    return !d.isRoot();
}

QVariantList FileChooserBridge::sidebarPlaces() const {
    QVariantList out;
    auto add = [&](const QString& label, const QString& icon, const QString& path) {
        if (path.isEmpty() || !QDir(path).exists()) return;
        QVariantMap m;
        m[QStringLiteral("label")] = label;
        m[QStringLiteral("icon")] = icon;
        m[QStringLiteral("path")] = QDir(path).absolutePath();
        out.append(m);
    };
    add(QStringLiteral("Home"), QStringLiteral("user-home"), QDir::homePath());
    add(QStringLiteral("Desktop"), QStringLiteral("user-desktop"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add(QStringLiteral("Documents"), QStringLiteral("folder-documents"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    add(QStringLiteral("Downloads"), QStringLiteral("folder-download"),
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    add(QStringLiteral("Pictures"), QStringLiteral("folder-pictures"),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    add(QStringLiteral("Music"), QStringLiteral("folder-music"),
        QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    add(QStringLiteral("Videos"), QStringLiteral("folder-videos"),
        QStandardPaths::writableLocation(QStandardPaths::MoviesLocation));
    add(QStringLiteral("This Computer"), QStringLiteral("computer"), QStringLiteral("/"));
    return out;
}

QVariantList FileChooserBridge::filters() const {
    QVariantList out;
    for (const auto& f : m_filters) {
        QVariantMap m;
        m[QStringLiteral("label")] = f.label;
        m[QStringLiteral("patterns")] = f.patterns;
        out.append(m);
    }
    return out;
}

QStringList FileChooserBridge::selectedPaths() const {
    QStringList list = m_selectedPaths.values();
    std::sort(list.begin(), list.end());
    return list;
}

QStringList FileChooserBridge::selectedUris() const {
    QStringList uris;
    for (const QString& p : selectedPaths()) {
        uris.append(QUrl::fromLocalFile(p).toString());
    }
    return uris;
}

QString FileChooserBridge::activeFilterLabel() const {
    if (m_activeFilterIndex >= 0 && m_activeFilterIndex < m_filters.size()) {
        return m_filters.at(m_activeFilterIndex).label;
    }
    return {};
}

void FileChooserBridge::setMode(const QString& mode) {
    const QString norm = mode.trimmed().toLower();
    if (norm != QStringLiteral("open") && norm != QStringLiteral("multi") &&
        norm != QStringLiteral("folder") && norm != QStringLiteral("save")) {
        return;
    }
    if (m_mode != norm) {
        m_mode = norm;
        if (m_mode == QStringLiteral("save")) m_acceptLabel = QStringLiteral("Save");
        else if (m_mode == QStringLiteral("folder")) m_acceptLabel = QStringLiteral("Select Folder");
        else m_acceptLabel = QStringLiteral("Open");
        emit configChanged();
        reloadDirectory();
    }
}

void FileChooserBridge::setTitle(const QString& title) {
    if (m_title != title) {
        m_title = title;
        emit configChanged();
    }
}

void FileChooserBridge::setAcceptLabel(const QString& label) {
    if (!label.trimmed().isEmpty() && m_acceptLabel != label) {
        m_acceptLabel = label;
        emit configChanged();
    }
}

void FileChooserBridge::setShowHidden(bool show) {
    if (m_showHidden != show) {
        m_showHidden = show;
        emit configChanged();
        reloadDirectory();
    }
}

void FileChooserBridge::setViewMode(const QString& mode) {
    const QString norm = (mode == QStringLiteral("grid")) ? QStringLiteral("grid") : QStringLiteral("list");
    if (m_viewMode != norm) {
        m_viewMode = norm;
        emit configChanged();
    }
}

void FileChooserBridge::setSortBy(const QString& field) {
    if (field != QStringLiteral("name") && field != QStringLiteral("size") && field != QStringLiteral("date")) {
        return;
    }
    if (m_sortBy != field) {
        m_sortBy = field;
        emit configChanged();
        reloadDirectory();
    }
}

void FileChooserBridge::setSortDescending(bool desc) {
    if (m_sortDescending != desc) {
        m_sortDescending = desc;
        emit configChanged();
        reloadDirectory();
    }
}

void FileChooserBridge::setSearchText(const QString& text) {
    if (m_searchText != text) {
        m_searchText = text;
        reloadDirectory();
    }
}

void FileChooserBridge::setSaveFileName(const QString& name) {
    if (m_saveFileName != name) {
        m_saveFileName = name;
        setError(QString());
        emit selectionChanged();
    }
}

void FileChooserBridge::setActiveFilterIndex(int index) {
    if (index < 0 || index >= m_filters.size() || index == m_activeFilterIndex) return;
    m_activeFilterIndex = index;
    emit configChanged();
    reloadDirectory();
}

void FileChooserBridge::setError(const QString& msg) {
    if (m_errorText != msg) {
        m_errorText = msg;
        emit errorChanged();
    }
}

QList<ChooserFilter> FileChooserBridge::parseQtFilters(const QString& qtFilterString) {
    QList<ChooserFilter> out;
    if (qtFilterString.trimmed().isEmpty()) {
        out.append({ QStringLiteral("All Files (*)"), { QStringLiteral("*") } });
        return out;
    }
    const QStringList groups = qtFilterString.split(QStringLiteral(";;"), Qt::SkipEmptyParts);
    static const QRegularExpression kParenRe(QStringLiteral(R"(\(([^)]*)\))"));
    for (const QString& g : groups) {
        const QString trimmed = g.trimmed();
        if (trimmed.isEmpty()) continue;
        ChooserFilter f;
        f.label = trimmed;
        const auto m = kParenRe.match(trimmed);
        if (m.hasMatch()) {
            f.patterns = m.captured(1).split(QRegularExpression(QStringLiteral(R"(\s+)")), Qt::SkipEmptyParts);
        } else {
            f.patterns = { QStringLiteral("*") };
        }
        if (!f.patterns.isEmpty()) out.append(f);
    }
    if (out.isEmpty()) {
        out.append({ QStringLiteral("All Files (*)"), { QStringLiteral("*") } });
    }
    return out;
}

void FileChooserBridge::setRawFilters(const QList<ChooserFilter>& filters, int activeIdx) {
    if (filters.isEmpty()) {
        m_filters = { { QStringLiteral("All Files (*)"), { QStringLiteral("*") } } };
    } else {
        m_filters = filters;
    }
    m_activeFilterIndex = std::clamp(activeIdx, 0, static_cast<int>(m_filters.size()) - 1);
    emit configChanged();
    reloadDirectory();
}

void FileChooserBridge::configureOpen(const QString& title, const QString& startDir,
                                      const QString& qtFilterString, bool multiple) {
    m_history.clear();
    m_selectedPaths.clear();
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    m_searchText.clear();
    m_saveFileName.clear();
    setError(QString());

    m_mode = multiple ? QStringLiteral("multi") : QStringLiteral("open");
    m_title = title.isEmpty() ? (multiple ? QStringLiteral("Open Files") : QStringLiteral("Open File")) : title;
    m_acceptLabel = QStringLiteral("Open");
    m_filters = parseQtFilters(qtFilterString);
    m_activeFilterIndex = 0;

    QString target = startDir.trimmed();
    if (target.isEmpty() || !QDir(target).exists()) target = QDir::homePath();
    m_currentDir = QDir(target).absolutePath();
    emit configChanged();
    emit overwriteConfirmChanged();
    emit selectionChanged();
    reloadDirectory();
}

void FileChooserBridge::configureFolder(const QString& title, const QString& startDir) {
    m_history.clear();
    m_selectedPaths.clear();
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    m_searchText.clear();
    m_saveFileName.clear();
    setError(QString());

    m_mode = QStringLiteral("folder");
    m_title = title.isEmpty() ? QStringLiteral("Select Folder") : title;
    m_acceptLabel = QStringLiteral("Select Folder");
    m_filters = { { QStringLiteral("Folders"), { QStringLiteral("*") } } };
    m_activeFilterIndex = 0;

    QString target = startDir.trimmed();
    if (target.isEmpty() || !QDir(target).exists()) target = QDir::homePath();
    m_currentDir = QDir(target).absolutePath();
    emit configChanged();
    emit overwriteConfirmChanged();
    emit selectionChanged();
    reloadDirectory();
}

void FileChooserBridge::configureSave(const QString& title, const QString& suggestedPath,
                                      const QString& qtFilterString) {
    m_history.clear();
    m_selectedPaths.clear();
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    m_searchText.clear();
    setError(QString());

    m_mode = QStringLiteral("save");
    m_title = title.isEmpty() ? QStringLiteral("Save File As") : title;
    m_acceptLabel = QStringLiteral("Save");
    m_filters = parseQtFilters(qtFilterString);
    m_activeFilterIndex = 0;

    QFileInfo fi(suggestedPath.trimmed());
    if (suggestedPath.trimmed().isEmpty()) {
        m_currentDir = QDir::homePath();
        m_saveFileName = QStringLiteral("Untitled.txt");
    } else if (fi.isDir()) {
        m_currentDir = fi.absoluteFilePath();
        m_saveFileName = QStringLiteral("Untitled.txt");
    } else {
        const QString parentDir = fi.absolutePath();
        m_currentDir = QDir(parentDir).exists() ? parentDir : QDir::homePath();
        m_saveFileName = fi.fileName().isEmpty() ? QStringLiteral("Untitled.txt") : fi.fileName();
    }
    emit configChanged();
    emit overwriteConfirmChanged();
    emit selectionChanged();
    reloadDirectory();
}

bool FileChooserBridge::matchesActiveFilter(const QString& fileName) const {
    if (m_activeFilterIndex < 0 || m_activeFilterIndex >= m_filters.size()) return true;
    const QStringList& patterns = m_filters.at(m_activeFilterIndex).patterns;
    for (const QString& rawPat : patterns) {
        const QString pat = rawPat.trimmed();
        if (pat.isEmpty() || pat == QStringLiteral("*") || pat == QStringLiteral("*.*")) return true;
        // Handle MIME-like patterns (e.g. "image/*") gracefully
        if (pat.contains(QLatin1Char('/'))) {
            static QMimeDatabase mimeDb;
            const QString mime = mimeDb.mimeTypeForFile(fileName, QMimeDatabase::MatchExtension).name();
            const QRegularExpression re = QRegularExpression::fromWildcard(pat, Qt::CaseInsensitive);
            if (re.match(mime).hasMatch()) return true;
            continue;
        }
        const QRegularExpression re = QRegularExpression::fromWildcard(pat, Qt::CaseInsensitive);
        if (re.match(fileName).hasMatch()) return true;
    }
    return false;
}

QString FileChooserBridge::formatSize(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024) return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString FileChooserBridge::iconForEntry(const QString& name, bool isDir) {
    if (isDir) return QStringLiteral("folder");
    const QString ext = QFileInfo(name).suffix().toLower();
    if (ext == QStringLiteral("png") || ext == QStringLiteral("jpg") ||
        ext == QStringLiteral("jpeg") || ext == QStringLiteral("webp") ||
        ext == QStringLiteral("bmp") || ext == QStringLiteral("gif") ||
        ext == QStringLiteral("svg")) {
        return QStringLiteral("image-x-generic");
    }
    if (ext == QStringLiteral("pdf")) return QStringLiteral("application-pdf");
    if (ext == QStringLiteral("mp3") || ext == QStringLiteral("flac") || ext == QStringLiteral("ogg") || ext == QStringLiteral("wav")) {
        return QStringLiteral("audio-x-generic");
    }
    if (ext == QStringLiteral("mp4") || ext == QStringLiteral("mkv") || ext == QStringLiteral("webm")) {
        return QStringLiteral("video-x-generic");
    }
    if (ext == QStringLiteral("zip") || ext == QStringLiteral("tar") || ext == QStringLiteral("gz") || ext == QStringLiteral("xz")) {
        return QStringLiteral("package-x-generic");
    }
    return QStringLiteral("text-x-generic");
}

void FileChooserBridge::reloadDirectory() {
    QDir dir(m_currentDir);
    if (!dir.exists() || !dir.isReadable()) {
        m_model.setEntries({}, {});
        setError(QStringLiteral("Folder does not exist or cannot be opened."));
        emit directoryChanged();
        return;
    }

    setError(QString());
    QDir::Filters flags = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (m_showHidden) flags |= QDir::Hidden;

    const QFileInfoList infos = dir.entryInfoList(flags);
    std::vector<ChooserEntry> entries;
    entries.reserve(static_cast<size_t>(infos.size()));
    const QString needle = m_searchText.trimmed();

    for (const QFileInfo& fi : infos) {
        const QString name = fi.fileName();
        const bool isDir = fi.isDir();
        if (!needle.isEmpty() && !name.contains(needle, Qt::CaseInsensitive)) continue;
        if (m_mode == QStringLiteral("folder") && !isDir) continue;
        if (!isDir && m_mode != QStringLiteral("folder") && !matchesActiveFilter(name)) continue;

        ChooserEntry e;
        e.name = name;
        e.path = fi.absoluteFilePath();
        e.isDir = isDir;
        e.isHidden = fi.isHidden() || name.startsWith(QLatin1Char('.'));
        e.isSymlink = fi.isSymLink();
        e.isReadable = fi.isReadable();
        e.size = isDir ? 0 : fi.size();
        e.modifiedMs = fi.lastModified().toMSecsSinceEpoch();
        e.sizeText = isDir ? QStringLiteral("—") : formatSize(e.size);
        e.dateText = fi.lastModified().toString(QStringLiteral("MMM d, yyyy"));
        e.iconName = iconForEntry(name, isDir);
        entries.push_back(std::move(e));
    }

    std::sort(entries.begin(), entries.end(), [this](const ChooserEntry& a, const ChooserEntry& b) {
        if (a.isDir != b.isDir) return a.isDir;
        int cmp = 0;
        if (m_sortBy == QStringLiteral("size")) {
            cmp = (a.size < b.size) ? -1 : ((a.size > b.size) ? 1 : QString::compare(a.name, b.name, Qt::CaseInsensitive));
        } else if (m_sortBy == QStringLiteral("date")) {
            cmp = (a.modifiedMs < b.modifiedMs) ? -1 : ((a.modifiedMs > b.modifiedMs) ? 1 : QString::compare(a.name, b.name, Qt::CaseInsensitive));
        } else {
            cmp = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        }
        return m_sortDescending ? (cmp > 0) : (cmp < 0);
    });

    m_model.setEntries(std::move(entries), m_selectedPaths);
    emit directoryChanged();
}

bool FileChooserBridge::navigateTo(const QString& path) {
    QString target = path.trimmed();
    if (target.isEmpty()) return false;
    if (target == QStringLiteral("~")) target = QDir::homePath();
    else if (target.startsWith(QStringLiteral("~/"))) target = QDir::homePath() + target.mid(1);
    else if (target.startsWith(QStringLiteral("file://"))) {
        const QUrl u(target);
        if (u.isLocalFile()) target = u.toLocalFile();
    }

    QFileInfo fi(target);
    if (!fi.exists() || !fi.isDir()) {
        setError(QStringLiteral("Folder not found: %1").arg(target));
        return false;
    }
    const QString abs = fi.absoluteFilePath();
    if (abs != m_currentDir) {
        m_history.append(m_currentDir);
        if (m_history.size() > 64) m_history.removeFirst();
        m_currentDir = abs;
        m_selectedPaths.clear();
        m_searchText.clear();
        emit selectionChanged();
    }
    reloadDirectory();
    return true;
}

void FileChooserBridge::goUp() {
    if (!canGoUp()) return;
    QDir d(m_currentDir);
    if (d.cdUp()) {
        navigateTo(d.absolutePath());
    }
}

void FileChooserBridge::goBack() {
    if (m_history.isEmpty()) return;
    const QString prev = m_history.takeLast();
    if (QDir(prev).exists()) {
        m_currentDir = prev;
        m_selectedPaths.clear();
        emit selectionChanged();
        reloadDirectory();
    }
}

void FileChooserBridge::refresh() {
    reloadDirectory();
}

void FileChooserBridge::selectIndex(int row, bool toggle) {
    const ChooserEntry* e = m_model.entryAt(row);
    if (!e) return;

    if (m_mode == QStringLiteral("multi") && toggle) {
        if (m_selectedPaths.contains(e->path)) m_selectedPaths.remove(e->path);
        else m_selectedPaths.insert(e->path);
    } else {
        m_selectedPaths.clear();
        m_selectedPaths.insert(e->path);
    }

    if (m_mode == QStringLiteral("save") && !e->isDir) {
        m_saveFileName = e->name;
    }

    m_model.updateSelection(m_selectedPaths);
    emit selectionChanged();
}

void FileChooserBridge::selectAll() {
    if (m_mode != QStringLiteral("multi")) return;
    m_selectedPaths.clear();
    for (int i = 0; i < m_model.count(); ++i) {
        const ChooserEntry* e = m_model.entryAt(i);
        if (e && !e->isDir) m_selectedPaths.insert(e->path);
    }
    m_model.updateSelection(m_selectedPaths);
    emit selectionChanged();
}

void FileChooserBridge::clearSelection() {
    if (!m_selectedPaths.isEmpty()) {
        m_selectedPaths.clear();
        m_model.updateSelection(m_selectedPaths);
        emit selectionChanged();
    }
}

void FileChooserBridge::activateIndex(int row) {
    const ChooserEntry* e = m_model.entryAt(row);
    if (!e) return;
    if (e->isDir) {
        navigateTo(e->path);
        return;
    }
    selectIndex(row, false);
    if (m_mode == QStringLiteral("open") || m_mode == QStringLiteral("multi") || m_mode == QStringLiteral("save")) {
        accept();
    }
}

int FileChooserBridge::indexOfPath(const QString& path) const {
    for (int i = 0; i < m_model.count(); ++i) {
        if (const auto* e = m_model.entryAt(i); e && e->path == path) return i;
    }
    return -1;
}

QString FileChooserBridge::pathAt(int row) const {
    const auto* e = m_model.entryAt(row);
    return e ? e->path : QString();
}

bool FileChooserBridge::isDirAt(int row) const {
    const auto* e = m_model.entryAt(row);
    return e ? e->isDir : false;
}

void FileChooserBridge::accept() {
    if (m_mode == QStringLiteral("folder")) {
        QString target = m_currentDir;
        if (m_selectedPaths.size() == 1) {
            const QString sel = *m_selectedPaths.constBegin();
            if (QFileInfo(sel).isDir()) target = sel;
        }
        emit accepted({ target });
        return;
    }

    if (m_mode == QStringLiteral("save")) {
        const QString name = m_saveFileName.trimmed();
        if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..") ||
            name.contains(QLatin1Char('/'))) {
            setError(QStringLiteral("Enter a valid file name."));
            return;
        }
        const QString fullPath = QDir(m_currentDir).filePath(name);
        QFileInfo fi(fullPath);
        if (fi.isDir()) {
            navigateTo(fullPath);
            return;
        }
        if (fi.exists()) {
            m_pendingOverwritePath = fullPath;
            m_overwriteConfirmOpen = true;
            emit overwriteConfirmChanged();
            return;
        }
        emit accepted({ fullPath });
        return;
    }

    // Open / Multi-open
    QStringList files;
    for (const QString& p : selectedPaths()) {
        if (QFileInfo(p).isDir()) {
            if (m_selectedPaths.size() == 1) {
                navigateTo(p);
                return;
            }
            continue;
        }
        files.append(p);
    }
    if (files.isEmpty()) {
        setError(QStringLiteral("Select a file to continue."));
        return;
    }
    emit accepted(files);
}

void FileChooserBridge::confirmOverwrite() {
    if (!m_overwriteConfirmOpen || m_pendingOverwritePath.isEmpty()) return;
    const QString out = m_pendingOverwritePath;
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    emit overwriteConfirmChanged();
    emit accepted({ out });
}

void FileChooserBridge::cancelOverwrite() {
    if (!m_overwriteConfirmOpen) return;
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    emit overwriteConfirmChanged();
}

void FileChooserBridge::cancel() {
    m_overwriteConfirmOpen = false;
    m_pendingOverwritePath.clear();
    emit overwriteConfirmChanged();
    emit cancelled();
}

} // namespace tinexus::chooser

#include "moc_FileChooserBridge.cpp"
