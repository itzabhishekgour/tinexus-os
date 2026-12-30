// SPDX-License-Identifier: GPL-2.0-or-later
#include "DesktopLayoutStore.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/RuntimePaths.hpp>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>
#include <algorithm>
#include <cerrno>
#include <limits>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <set>
#include <unistd.h>

namespace tinexus::files {

namespace {
bool rectsOverlap(const QPoint& a, const QPoint& b, int cellW, int cellH) {
    const int minDx = std::max(1, cellW - 14);
    const int minDy = std::max(1, cellH - 14);
    return (std::abs(a.x() - b.x()) < minDx) && (std::abs(a.y() - b.y()) < minDy);
}

QPoint gridSlot(int index, int rows, int cellW, int cellH, int usableW, int usableH) {
    const int safeRows = std::max(1, rows);
    const int col = index / safeRows;
    const int row = index % safeRows;
    return DesktopLayoutStore::clampPosition(col * cellW, row * cellH, usableW, usableH, cellW, cellH);
}
} // namespace

QString DesktopLayoutStore::defaultStoragePath() {
    const QString xdgState = qEnvironmentVariable("XDG_STATE_HOME");
    if (!xdgState.isEmpty()) {
        return xdgState + QStringLiteral("/tinexus/desktop-layout.toml");
    }
    const QString home = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
    if (home.isEmpty()) return {};
    return home + QStringLiteral("/.local/state/tinexus/desktop-layout.toml");
}

void DesktopLayoutStore::setStoragePath(const QString& path) {
    m_storagePath = path;
}

bool DesktopLayoutStore::load() {
    const QString path = m_storagePath.isEmpty() ? defaultStoragePath() : m_storagePath;
    if (path.isEmpty()) return false;
    std::ifstream ifs(path.toStdString());
    if (!ifs.is_open()) return false;

    m_positions.clear();
    std::string line;
    std::string section;
    while (std::getline(ifs, line)) {
        std::string t = tinexus::common::detail::trim_copy(line);
        if (t.empty() || t.front() == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            section = tinexus::common::detail::lower_copy(t.substr(1, t.size() - 2));
            continue;
        }
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string rawKey = tinexus::common::detail::unquote_toml(t.substr(0, eq));
        const std::string rawVal = tinexus::common::detail::unquote_toml(t.substr(eq + 1));

        if (section.empty()) {
            if (rawKey == "sort_column" && !rawVal.empty()) {
                m_sortColumn = QString::fromStdString(rawVal);
            } else if (rawKey == "sort_ascending") {
                m_sortAscending = (rawVal != "false" && rawVal != "0");
            }
        } else if (section == "positions") {
            const size_t comma = rawVal.find(',');
            if (comma == std::string::npos) continue;
            try {
                const int x = std::stoi(rawVal.substr(0, comma));
                const int y = std::stoi(rawVal.substr(comma + 1));
                if (!rawKey.empty()) {
                    m_positions.insert(QString::fromStdString(rawKey), QPoint(x, y));
                }
            } catch (...) {}
        }
    }
    return true;
}

bool DesktopLayoutStore::save() const {
    const QString path = m_storagePath.isEmpty() ? defaultStoragePath() : m_storagePath;
    if (path.isEmpty()) return false;
    const QFileInfo fi(path);
    std::error_code ec;
    std::filesystem::create_directories(fi.absolutePath().toStdString(), ec);
    if (ec) return false;
    ::chmod(fi.absolutePath().toUtf8().constData(), 0700);

    std::string body;
    body.reserve(256 + static_cast<size_t>(m_positions.size()) * 48);
    body += "# Tinexus Desktop Icon Layout\n";
    body += "sort_column = \"" + tinexus::common::toml_escape(m_sortColumn.toStdString()) + "\"\n";
    body += std::string("sort_ascending = ") + (m_sortAscending ? "true" : "false") + "\n\n";
    body += "[positions]\n";

    QStringList keys = m_positions.keys();
    keys.sort(Qt::CaseInsensitive);
    for (const QString& key : keys) {
        const QPoint pt = m_positions.value(key);
        body += "\"" + tinexus::common::toml_escape(key.toStdString()) + "\" = \"" +
                std::to_string(pt.x()) + "," + std::to_string(pt.y()) + "\"\n";
    }

    const std::string target = path.toStdString();
    const std::string tmp = target + ".tmp." + std::to_string(::getpid());
    ::unlink(tmp.c_str());
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;

    size_t total = 0;
    while (total < body.size()) {
        const ssize_t n = ::write(fd, body.data() + total, body.size() - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        total += static_cast<size_t>(n);
    }
    if (::fsync(fd) != 0) {
        ::close(fd);
        ::unlink(tmp.c_str());
        return false;
    }
    if (::close(fd) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }

    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        ::unlink(tmp.c_str());
        return false;
    }
    const std::string parent = std::filesystem::path(target).parent_path().string();
    if (!parent.empty()) {
        const int dfd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd >= 0) {
            ::fsync(dfd);
            ::close(dfd);
        }
    }
    return true;
}

void DesktopLayoutStore::setSort(const QString& column, bool ascending) {
    if (column == QStringLiteral("name") || column == QStringLiteral("kind") ||
        column == QStringLiteral("size") || column == QStringLiteral("modified")) {
        m_sortColumn = column;
        m_sortAscending = ascending;
    }
}

bool DesktopLayoutStore::hasPosition(const QString& fileName) const {
    return m_positions.contains(fileName);
}

QPoint DesktopLayoutStore::positionFor(const QString& fileName) const {
    return m_positions.value(fileName, QPoint(0, 0));
}

QPoint DesktopLayoutStore::clampPosition(int x, int y, int usableW, int usableH, int cellW, int cellH) {
    const int maxX = std::max(0, usableW - cellW);
    const int maxY = std::max(0, usableH - cellH);
    return QPoint(std::clamp(x, 0, maxX), std::clamp(y, 0, maxY));
}

void DesktopLayoutStore::setPosition(const QString& fileName, int x, int y,
                                     int usableW, int usableH, int cellW, int cellH) {
    if (fileName.isEmpty()) return;
    m_positions.insert(fileName, clampPosition(x, y, usableW, usableH, cellW, cellH));
}

bool DesktopLayoutStore::moveItem(const QString& fileName, int x, int y,
                                  const QStringList& existingNames,
                                  int usableW, int usableH, int cellW, int cellH) {
    if (fileName.isEmpty()) return false;
    return moveItems(QStringList{fileName},
                     x - positionFor(fileName).x(),
                     y - positionFor(fileName).y(),
                     existingNames, usableW, usableH, cellW, cellH);
}

bool DesktopLayoutStore::moveItems(const QStringList& movingNames, int dx, int dy,
                                   const QStringList& existingNames,
                                   int usableW, int usableH, int cellW, int cellH) {
    if (movingNames.isEmpty() || usableW <= 0 || usableH <= 0) return false;

    const int safeCellW = std::max(1, cellW);
    const int safeCellH = std::max(1, cellH);
    const int rows = std::max(1, usableH / safeCellH);
    const int cols = std::max(1, usableW / safeCellW);
    const int maxX = std::max(0, usableW - safeCellW);
    const int maxY = std::max(0, usableH - safeCellH);

    // Ensure every existing item has a deterministic baseline coordinate.
    QHash<QString, QPoint> baseline;
    for (int i = 0; i < existingNames.size(); ++i) {
        const QString& n = existingNames[i];
        baseline.insert(n, m_positions.contains(n)
            ? clampPosition(m_positions.value(n).x(), m_positions.value(n).y(), usableW, usableH, safeCellW, safeCellH)
            : gridSlot(i, rows, safeCellW, safeCellH, usableW, usableH));
    }

    QStringList validMoving;
    QSet<QString> movingSet;
    for (const QString& raw : movingNames) {
        if (raw.isEmpty() || movingSet.contains(raw)) continue;
        movingSet.insert(raw);
        validMoving.append(raw);
        if (!baseline.contains(raw)) {
            baseline.insert(raw, clampPosition(m_positions.value(raw, QPoint(0, 0)).x(),
                                               m_positions.value(raw, QPoint(0, 0)).y(),
                                               usableW, usableH, safeCellW, safeCellH));
        }
    }
    if (validMoving.isEmpty()) return false;

    // Clamp group delta rigidly so multi-selection keeps its exact relative layout against screen edges.
    int minEffDx = -1000000;
    int maxEffDx =  1000000;
    int minEffDy = -1000000;
    int maxEffDy =  1000000;
    for (const QString& n : validMoving) {
        const QPoint cur = baseline.value(n);
        minEffDx = std::max(minEffDx, -cur.x());
        maxEffDx = std::min(maxEffDx, maxX - cur.x());
        minEffDy = std::max(minEffDy, -cur.y());
        maxEffDy = std::min(maxEffDy, maxY - cur.y());
    }
    const int effDx = (minEffDx <= maxEffDx) ? std::clamp(dx, minEffDx, maxEffDx) : dx;
    const int effDy = (minEffDy <= maxEffDy) ? std::clamp(dy, minEffDy, maxEffDy) : dy;

    QList<QPoint> occupied;
    occupied.reserve(existingNames.size() + validMoving.size());
    for (const QString& n : existingNames) {
        if (!movingSet.contains(n)) {
            occupied.append(baseline.value(n));
        }
    }

    auto collidesWith = [&](const QPoint& pt, const QList<QPoint>& list) -> bool {
        for (const QPoint& occ : list) {
            if (rectsOverlap(pt, occ, safeCellW, safeCellH)) return true;
        }
        return false;
    };

    auto findNearestFreeSlot = [&](const QPoint& pref, const QList<QPoint>& list, bool& found) -> QPoint {
        found = false;
        QPoint best = pref;
        qint64 bestDist2 = std::numeric_limits<qint64>::max();
        for (int c = 0; c < cols; ++c) {
            for (int r = 0; r < rows; ++r) {
                const QPoint cand = clampPosition(c * safeCellW, r * safeCellH, usableW, usableH, safeCellW, safeCellH);
                if (collidesWith(cand, list)) continue;
                const qint64 ddx = static_cast<qint64>(cand.x()) - pref.x();
                const qint64 ddy = static_cast<qint64>(cand.y()) - pref.y();
                const qint64 dist2 = ddx * ddx + ddy * ddy;
                if (dist2 < bestDist2) {
                    bestDist2 = dist2;
                    best = cand;
                    found = true;
                }
            }
        }
        return best;
    };

    // Pass 1: try rigid group placement preserving exact relative offsets.
    QList<QPoint> rigidTargets;
    rigidTargets.reserve(validMoving.size());
    bool rigidOk = true;
    for (const QString& n : validMoving) {
        const QPoint cur = baseline.value(n);
        const QPoint cand = clampPosition(cur.x() + effDx, cur.y() + effDy, usableW, usableH, safeCellW, safeCellH);
        if (collidesWith(cand, occupied) || collidesWith(cand, rigidTargets)) {
            rigidOk = false;
        }
        rigidTargets.append(cand);
    }

    if (rigidOk) {
        for (int i = 0; i < validMoving.size(); ++i) {
            m_positions.insert(validMoving[i], rigidTargets[i]);
        }
        return true;
    }

    // Pass 2: snap colliding items to their nearest free grid slots atomically.
    QHash<QString, QPoint> committed;
    for (int i = 0; i < validMoving.size(); ++i) {
        const QString& n = validMoving[i];
        const QPoint pref = rigidTargets[i];
        QPoint chosen = pref;
        if (collidesWith(chosen, occupied)) {
            bool found = false;
            chosen = findNearestFreeSlot(pref, occupied, found);
            if (!found) {
                // Full desktop: keep every moving item at its previous valid position.
                return false;
            }
        }
        committed.insert(n, chosen);
        occupied.append(chosen);
    }

    for (auto it = committed.constBegin(); it != committed.constEnd(); ++it) {
        m_positions.insert(it.key(), it.value());
    }
    return true;
}

void DesktopLayoutStore::removeMissing(const QStringList& existingNames) {
    QSet<QString> keep(existingNames.begin(), existingNames.end());
    for (auto it = m_positions.begin(); it != m_positions.end(); ) {
        if (!keep.contains(it.key())) it = m_positions.erase(it);
        else ++it;
    }
}

bool DesktopLayoutStore::ensurePositions(const QStringList& orderedNames, int usableW, int usableH,
                                         int cellW, int cellH) {
    if (usableW <= 0 || usableH <= 0) return false;
    bool changed = false;

    const int rows = std::max(1, usableH / std::max(1, cellH));
    const int cols = std::max(1, usableW / std::max(1, cellW));
    const int maxSlots = std::max(1, rows * cols);

    QList<QPoint> occupied;
    occupied.reserve(orderedNames.size());

    auto findFreeSlot = [&](int preferredCol, int preferredRow) -> QPoint {
        const int startIdx = std::clamp(preferredCol, 0, cols - 1) * rows + std::clamp(preferredRow, 0, rows - 1);
        for (int off = 0; off < maxSlots; ++off) {
            const int idx = (startIdx + off) % maxSlots;
            const QPoint cand = gridSlot(idx, rows, cellW, cellH, usableW, usableH);
            bool collides = false;
            for (const QPoint& occ : occupied) {
                if (rectsOverlap(cand, occ, cellW, cellH)) { collides = true; break; }
            }
            if (!collides) return cand;
        }
        // Fallback when more items exist than screen grid slots: keep strictly inside bounds.
        const int maxX = std::max(0, usableW - cellW);
        const int maxY = std::max(0, usableH - cellH);
        return QPoint(maxX, maxY);
    };

    // Pass 1: keep valid saved positions (clamped inside current usable bounds).
    QSet<QString> assigned;
    for (const QString& name : orderedNames) {
        if (!m_positions.contains(name)) continue;
        const QPoint raw = m_positions.value(name);
        QPoint clamped = clampPosition(raw.x(), raw.y(), usableW, usableH, cellW, cellH);
        bool collides = false;
        for (const QPoint& occ : occupied) {
            if (rectsOverlap(clamped, occ, cellW, cellH)) { collides = true; break; }
        }
        if (collides) {
            clamped = findFreeSlot(clamped.x() / std::max(1, cellW),
                                   clamped.y() / std::max(1, cellH));
        }
        if (clamped != raw) {
            m_positions.insert(name, clamped);
            changed = true;
        }
        occupied.append(clamped);
        assigned.insert(name);
    }

    // Pass 2: place new items into first free grid slot in order.
    for (const QString& name : orderedNames) {
        if (assigned.contains(name)) continue;
        const QPoint slot = findFreeSlot(0, 0);
        m_positions.insert(name, slot);
        occupied.append(slot);
        changed = true;
    }

    return changed;
}

void DesktopLayoutStore::cleanUpPositions(const QStringList& orderedNames, int usableW, int usableH,
                                          int cellW, int cellH) {
    m_positions.clear();
    const int rows = std::max(1, usableH / std::max(1, cellH));
    for (int i = 0; i < orderedNames.size(); ++i) {
        m_positions.insert(orderedNames[i], gridSlot(i, rows, cellW, cellH, usableW, usableH));
    }
}

QVariantMap DesktopLayoutStore::positionsAsVariantMap(const QStringList& orderedNames, int usableW, int usableH,
                                                      int cellW, int cellH) const {
    QVariantMap out;
    const int rows = std::max(1, usableH / std::max(1, cellH));
    for (int i = 0; i < orderedNames.size(); ++i) {
        const QString& name = orderedNames[i];
        QPoint pt = m_positions.contains(name)
            ? clampPosition(m_positions.value(name).x(), m_positions.value(name).y(), usableW, usableH, cellW, cellH)
            : gridSlot(i, rows, cellW, cellH, usableW, usableH);
        QVariantMap entry;
        entry.insert(QStringLiteral("x"), pt.x());
        entry.insert(QStringLiteral("y"), pt.y());
        out.insert(name, entry);
    }
    return out;
}

} // namespace tinexus::files
