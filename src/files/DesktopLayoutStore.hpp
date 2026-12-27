// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QHash>
#include <QtCore/QPoint>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>

namespace tinexus::files {

class DesktopLayoutStore {
public:
    static constexpr int kDefaultCellWidth = 98;
    static constexpr int kDefaultCellHeight = 104;

    DesktopLayoutStore() = default;

    static QString defaultStoragePath();

    void setStoragePath(const QString& path);
    QString storagePath() const { return m_storagePath; }

    bool load();
    bool save() const;

    QString sortColumn() const { return m_sortColumn; }
    bool sortAscending() const { return m_sortAscending; }
    void setSort(const QString& column, bool ascending);

    bool hasPosition(const QString& fileName) const;
    QPoint positionFor(const QString& fileName) const;
    void setPosition(const QString& fileName, int x, int y,
                     int usableW, int usableH,
                     int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);
    // Attempts to move one item to (x, y); if it overlaps another item, snaps to
    // the nearest free grid slot. Returns false (leaving position unchanged) if
    // the desktop is full and no non-overlapping in-bounds slot exists.
    bool moveItem(const QString& fileName, int x, int y,
                  const QStringList& existingNames,
                  int usableW, int usableH,
                  int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);
    // Attempts to move a group of items by (dx, dy) while keeping their relative
    // layout whenever possible and guaranteeing zero overlaps. Returns false
    // (atomic no-op) if any item cannot fit in bounds without overlapping.
    bool moveItems(const QStringList& movingNames, int dx, int dy,
                   const QStringList& existingNames,
                   int usableW, int usableH,
                   int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);
    void removeMissing(const QStringList& existingNames);

    static QPoint clampPosition(int x, int y, int usableW, int usableH,
                                int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);

    // Ensures every entry in `orderedNames` has a valid, non-overlapping in-bounds position.
    // Returns true if any position was created, clamped, or de-overlapped.
    bool ensurePositions(const QStringList& orderedNames, int usableW, int usableH,
                         int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);

    // Snaps every entry in `orderedNames` to a clean top-to-bottom column grid.
    void cleanUpPositions(const QStringList& orderedNames, int usableW, int usableH,
                          int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight);

    QVariantMap positionsAsVariantMap(const QStringList& orderedNames, int usableW, int usableH,
                                      int cellW = kDefaultCellWidth, int cellH = kDefaultCellHeight) const;

private:
    QString m_storagePath;
    QString m_sortColumn{QStringLiteral("name")};
    bool m_sortAscending{true};
    QHash<QString, QPoint> m_positions;
};

} // namespace tinexus::files
