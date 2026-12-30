// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FileEntryListModel.cpp — Virtualized QAbstractListModel for tinexus-files
// ============================================================================
#include "FileEntryListModel.hpp"

namespace tinexus::files {

QVariantMap FileEntryRecord::toVariantMap() const {
    QVariantMap m;
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("path"), path);
    m.insert(QStringLiteral("isDir"), isDir);
    m.insert(QStringLiteral("isSymLink"), isSymLink);
    m.insert(QStringLiteral("isHidden"), isHidden);
    m.insert(QStringLiteral("sizeBytes"), sizeBytes);
    m.insert(QStringLiteral("sizeStr"), sizeStr);
    m.insert(QStringLiteral("modifiedMs"), modifiedMs);
    m.insert(QStringLiteral("modified"), modified);
    m.insert(QStringLiteral("iconKind"), iconKind);
    m.insert(QStringLiteral("iconName"), iconName);
    m.insert(QStringLiteral("kind"), kind);
    m.insert(QStringLiteral("tag"), tag);
    if (!relativePath.isEmpty()) {
        m.insert(QStringLiteral("relativePath"), relativePath);
    }
    return m;
}

FileEntryListModel::FileEntryListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int FileEntryListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(m_entries.size());
}

QVariant FileEntryListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) return {};
    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return {};

    const FileEntryRecord& r = m_entries[static_cast<size_t>(row)];
    switch (role) {
        case Qt::DisplayRole:
        case NameRole:
            return r.name;
        case PathRole:
            return r.path;
        case IsDirRole:
            return r.isDir;
        case IsSymLinkRole:
            return r.isSymLink;
        case IsHiddenRole:
            return r.isHidden;
        case SizeBytesRole:
            return r.sizeBytes;
        case SizeStrRole:
            return r.sizeStr;
        case ModifiedMsRole:
            return r.modifiedMs;
        case ModifiedRole:
            return r.modified;
        case IconKindRole:
            return r.iconKind;
        case IconNameRole:
            return r.iconName;
        case KindRole:
            return r.kind;
        case TagRole:
            return r.tag;
        case RelativePathRole:
            return r.relativePath;
        default:
            return {};
    }
}

QHash<int, QByteArray> FileEntryListModel::roleNames() const {
    static const QHash<int, QByteArray> roles = {
        {NameRole, "name"},
        {PathRole, "path"},
        {IsDirRole, "isDir"},
        {IsSymLinkRole, "isSymLink"},
        {IsHiddenRole, "isHidden"},
        {SizeBytesRole, "sizeBytes"},
        {SizeStrRole, "sizeStr"},
        {ModifiedMsRole, "modifiedMs"},
        {ModifiedRole, "modified"},
        {IconKindRole, "iconKind"},
        {IconNameRole, "iconName"},
        {KindRole, "kind"},
        {TagRole, "tag"},
        {RelativePathRole, "relativePath"},
    };
    return roles;
}

QVariantMap FileEntryListModel::get(int row) const {
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return {};
    return m_entries[static_cast<size_t>(row)].toVariantMap();
}

void FileEntryListModel::rebuildPathIndex() {
    m_pathIndex.clear();
    m_pathIndex.reserve(static_cast<qsizetype>(m_entries.size()));
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        m_pathIndex.insert(m_entries[static_cast<size_t>(i)].path, i);
    }
}

int FileEntryListModel::indexOfPath(const QString& path) const {
    if (path.isEmpty()) return -1;
    return m_pathIndex.value(path, -1);
}

QString FileEntryListModel::pathAt(int row) const {
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return {};
    return m_entries[static_cast<size_t>(row)].path;
}

void FileEntryListModel::resetEntries(std::vector<FileEntryRecord> entries) {
    // Avoid beginResetModel()/endResetModel(): Qt 6.10 leaks destroyed delegates
    // on full model resets (QTBUG-141963 / QTBUG-143473). Incremental remove/insert
    // keeps memory flat while preserving reset semantics (contentY -> 0, currentIndex -> -1).
    const int oldCount = static_cast<int>(m_entries.size());
    const int newCount = static_cast<int>(entries.size());
    if (oldCount == 0 && newCount == 0) {
        return;
    }
    if (oldCount > 0) {
        beginRemoveRows(QModelIndex(), 0, oldCount - 1);
        m_entries.clear();
        m_pathIndex.clear();
        endRemoveRows();
    }
    if (newCount > 0) {
        beginInsertRows(QModelIndex(), 0, newCount - 1);
        m_entries = std::move(entries);
        rebuildPathIndex();
        endInsertRows();
    }
    emit countChanged();
}

void FileEntryListModel::appendEntries(const std::vector<FileEntryRecord>& extra) {
    if (extra.empty()) return;
    const int first = static_cast<int>(m_entries.size());
    const int last = first + static_cast<int>(extra.size()) - 1;
    beginInsertRows(QModelIndex(), first, last);
    m_entries.insert(m_entries.end(), extra.begin(), extra.end());
    for (int i = first; i <= last; ++i) {
        m_pathIndex.insert(m_entries[static_cast<size_t>(i)].path, i);
    }
    endInsertRows();
    emit countChanged();
}

void FileEntryListModel::insertEntry(int row, FileEntryRecord entry) {
    const int clamped = std::max(0, std::min(row, static_cast<int>(m_entries.size())));
    beginInsertRows(QModelIndex(), clamped, clamped);
    m_entries.insert(m_entries.begin() + clamped, std::move(entry));
    if (clamped + 1 == static_cast<int>(m_entries.size())) {
        m_pathIndex.insert(m_entries[static_cast<size_t>(clamped)].path, clamped);
    } else {
        for (int i = clamped; i < static_cast<int>(m_entries.size()); ++i) {
            m_pathIndex.insert(m_entries[static_cast<size_t>(i)].path, i);
        }
    }
    endInsertRows();
    emit countChanged();
}

void FileEntryListModel::removeRowAt(int row) {
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return;
    beginRemoveRows(QModelIndex(), row, row);
    m_pathIndex.remove(m_entries[static_cast<size_t>(row)].path);
    m_entries.erase(m_entries.begin() + row);
    for (int i = row; i < static_cast<int>(m_entries.size()); ++i) {
        m_pathIndex.insert(m_entries[static_cast<size_t>(i)].path, i);
    }
    endRemoveRows();
    emit countChanged();
}

void FileEntryListModel::updateEntryAt(int row, FileEntryRecord entry, const QList<int>& roles) {
    if (row < 0 || row >= static_cast<int>(m_entries.size())) return;
    const QString oldPath = m_entries[static_cast<size_t>(row)].path;
    if (oldPath != entry.path) {
        m_pathIndex.remove(oldPath);
        m_pathIndex.insert(entry.path, row);
    }
    m_entries[static_cast<size_t>(row)] = std::move(entry);
    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx, roles);
}

bool FileEntryListModel::updateTagForPath(const QString& path, const QString& tag) {
    const int row = indexOfPath(path);
    if (row < 0) return false;
    auto& entry = m_entries[static_cast<size_t>(row)];
    if (entry.tag == tag) return true;
    entry.tag = tag;
    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx, {TagRole});
    return true;
}

QVariantList FileEntryListModel::toVariantList() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(m_entries.size()));
    for (const auto& entry : m_entries) {
        list.append(entry.toVariantMap());
    }
    return list;
}

} // namespace tinexus::files

#include "moc_FileEntryListModel.cpp"
