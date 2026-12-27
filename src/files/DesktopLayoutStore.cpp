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
    ::fsync(fd);
    ::close(fd);

    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        ::unlink(tmp.c_str());
        return false;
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
