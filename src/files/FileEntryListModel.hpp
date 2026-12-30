// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FileEntryListModel.hpp — Virtualized QAbstractListModel for tinexus-files
// ============================================================================
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QHash>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <vector>

namespace tinexus::files {

struct FileEntryRecord {
    QString name;
    QString path;
    QString sizeStr;
    QString modified;
    QString iconKind;
    QString iconName;
    QString kind;
    QString tag;
    QString relativePath;
    qint64 sizeBytes{0};
    qint64 modifiedMs{0};
    bool isDir{false};
    bool isSymLink{false};
    bool isHidden{false};

    QVariantMap toVariantMap() const;
};

class FileEntryListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        IsDirRole,
        IsSymLinkRole,
        IsHiddenRole,
        SizeBytesRole,
        SizeStrRole,
        ModifiedMsRole,
        ModifiedRole,
        IconKindRole,
        IconNameRole,
        KindRole,
        TagRole,
        RelativePathRole
    };

    explicit FileEntryListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return static_cast<int>(m_entries.size()); }

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfPath(const QString& path) const;
    Q_INVOKABLE QString pathAt(int row) const;

    const std::vector<FileEntryRecord>& entries() const { return m_entries; }
    std::vector<FileEntryRecord>& mutableEntries() { return m_entries; }

    void resetEntries(std::vector<FileEntryRecord> entries);
    void appendEntries(const std::vector<FileEntryRecord>& extra);
    void insertEntry(int row, FileEntryRecord entry);
    void removeRowAt(int row);
    void updateEntryAt(int row, FileEntryRecord entry, const QList<int>& roles = {});
    bool updateTagForPath(const QString& path, const QString& tag);
    QVariantList toVariantList() const;

signals:
    void countChanged();

private:
    void rebuildPathIndex();
    std::vector<FileEntryRecord> m_entries;
    QHash<QString, int> m_pathIndex;
};

} // namespace tinexus::files
