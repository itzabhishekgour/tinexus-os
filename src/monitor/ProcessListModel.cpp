// SPDX-License-Identifier: GPL-2.0-or-later
#include "ProcessListModel.hpp"

namespace tinexus::monitor {

ProcessListModel::ProcessListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int ProcessListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(m_rows.size());
}

QHash<int, QByteArray> ProcessListModel::roleNames() const {
    return {
        {PidRole, "pid"},
        {PpidRole, "ppid"},
        {StartTimeRole, "startTime"},
        {ThreadsRole, "threads"},
        {TreeDepthRole, "treeDepth"},
        {NameRole, "name"},
        {CmdlineRole, "cmdline"},
        {IconNameRole, "iconName"},
        {HasAppIconRole, "hasAppIcon"},
        {UserRole, "user"},
        {CpuRole, "cpu"},
        {CpuStrRole, "cpuStr"},
        {RssRole, "rss"},
        {RssStrRole, "rssStr"},
        {DiskRateRole, "diskRate"},
        {DiskStrRole, "diskStr"},
        {StateRole, "state"},
        {EnergyImpactRole, "energyImpact"},
        {IsSystemRole, "isSystem"},
        {IsProtectedRole, "isProtected"},
        {RequiresWarningRole, "requiresWarning"},
        {KillPolicyRole, "killPolicy"}
    };
}

QVariant ProcessListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) return {};
    const int row = index.row();
    if (row < 0 || row >= static_cast<int>(m_rows.size())) return {};

    const auto& r = m_rows[static_cast<size_t>(row)];
    switch (role) {
        case PidRole:             return r.pid;
        case PpidRole:            return r.ppid;
        case StartTimeRole:       return r.startTime;
        case ThreadsRole:         return r.threads;
        case TreeDepthRole:       return r.treeDepth;
        case NameRole:            return r.name;
        case CmdlineRole:         return r.cmdline;
        case IconNameRole:        return r.iconName;
        case HasAppIconRole:      return r.hasAppIcon;
        case UserRole:            return r.user;
        case CpuRole:             return r.cpu;
        case CpuStrRole:          return r.cpuStr;
        case RssRole:             return r.rss;
        case RssStrRole:          return r.rssStr;
        case DiskRateRole:        return r.diskRate;
        case DiskStrRole:         return r.diskStr;
        case StateRole:           return r.state;
        case EnergyImpactRole:    return r.energyImpact;
        case IsSystemRole:        return r.isSystem;
        case IsProtectedRole:     return r.isProtected;
        case RequiresWarningRole: return r.requiresWarning;
        case KillPolicyRole:      return r.killPolicy;
        default:                  return {};
    }
}

void ProcessListModel::updateRows(std::vector<ProcessRow>&& nextRows) {
    const size_t n = nextRows.size();
    bool sameOrder = (n == m_rows.size());
    if (sameOrder) {
        for (size_t i = 0; i < n; ++i) {
            if (m_rows[i].pid != nextRows[i].pid ||
                m_rows[i].startTime != nextRows[i].startTime) {
                sameOrder = false;
                break;
            }
        }
    }

    if (sameOrder) {
        for (size_t i = 0; i < n; ++i) {
            auto& cur = m_rows[i];
            const auto& nxt = nextRows[i];
            QList<int> changed;
            if (cur.treeDepth != nxt.treeDepth) { cur.treeDepth = nxt.treeDepth; changed << TreeDepthRole; }
            if (cur.threads != nxt.threads) { cur.threads = nxt.threads; changed << ThreadsRole; }
            if (cur.name != nxt.name) { cur.name = nxt.name; changed << NameRole; }
            if (cur.iconName != nxt.iconName) { cur.iconName = nxt.iconName; changed << IconNameRole; }
            if (cur.hasAppIcon != nxt.hasAppIcon) { cur.hasAppIcon = nxt.hasAppIcon; changed << HasAppIconRole; }
            if (cur.cpuStr != nxt.cpuStr) {
                cur.cpu = nxt.cpu;
                cur.cpuStr = nxt.cpuStr;
                changed << CpuRole << CpuStrRole;
            } else {
                cur.cpu = nxt.cpu;
            }
            if (cur.rssStr != nxt.rssStr) {
                cur.rss = nxt.rss;
                cur.rssStr = nxt.rssStr;
                changed << RssRole << RssStrRole;
            } else {
                cur.rss = nxt.rss;
            }
            if (cur.diskStr != nxt.diskStr) {
                cur.diskRate = nxt.diskRate;
                cur.diskStr = nxt.diskStr;
                changed << DiskRateRole << DiskStrRole;
            } else {
                cur.diskRate = nxt.diskRate;
            }
            if (cur.state != nxt.state) { cur.state = nxt.state; changed << StateRole; }
            if (cur.energyImpact != nxt.energyImpact) { cur.energyImpact = nxt.energyImpact; changed << EnergyImpactRole; }
            if (cur.isProtected != nxt.isProtected || cur.killPolicy != nxt.killPolicy) {
                cur.isProtected = nxt.isProtected;
                cur.requiresWarning = nxt.requiresWarning;
                cur.killPolicy = nxt.killPolicy;
                changed << IsProtectedRole << RequiresWarningRole << KillPolicyRole;
            }
            if (!changed.isEmpty()) {
                const QModelIndex idx = index(static_cast<int>(i), 0);
                emit dataChanged(idx, idx, changed);
            }
        }
        return;
    }

    const int oldCount = static_cast<int>(m_rows.size());
    beginResetModel();
    m_rows = std::move(nextRows);
    endResetModel();
    if (oldCount != static_cast<int>(m_rows.size())) {
        emit countChanged();
    }
}

QVariantMap ProcessListModel::get(int row) const {
    if (row < 0 || row >= static_cast<int>(m_rows.size())) return {};
    const auto& r = m_rows[static_cast<size_t>(row)];
    QVariantMap m;
    m[QStringLiteral("pid")] = r.pid;
    m[QStringLiteral("ppid")] = r.ppid;
    m[QStringLiteral("startTime")] = r.startTime;
    m[QStringLiteral("threads")] = r.threads;
    m[QStringLiteral("treeDepth")] = r.treeDepth;
    m[QStringLiteral("name")] = r.name;
    m[QStringLiteral("cmdline")] = r.cmdline;
    m[QStringLiteral("iconName")] = r.iconName;
    m[QStringLiteral("hasAppIcon")] = r.hasAppIcon;
    m[QStringLiteral("user")] = r.user;
    m[QStringLiteral("cpu")] = r.cpu;
    m[QStringLiteral("cpuStr")] = r.cpuStr;
    m[QStringLiteral("rss")] = r.rss;
    m[QStringLiteral("rssStr")] = r.rssStr;
    m[QStringLiteral("diskRate")] = r.diskRate;
    m[QStringLiteral("diskStr")] = r.diskStr;
    m[QStringLiteral("state")] = r.state;
    m[QStringLiteral("energyImpact")] = r.energyImpact;
    m[QStringLiteral("isSystem")] = r.isSystem;
    m[QStringLiteral("isProtected")] = r.isProtected;
    m[QStringLiteral("requiresWarning")] = r.requiresWarning;
    m[QStringLiteral("killPolicy")] = r.killPolicy;
    return m;
}

int ProcessListModel::indexOfPid(int pid) const {
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].pid == pid) return static_cast<int>(i);
    }
    return -1;
}

int ProcessListModel::pidAt(int row) const {
    if (row < 0 || row >= static_cast<int>(m_rows.size())) return -1;
    return m_rows[static_cast<size_t>(row)].pid;
}

} // namespace tinexus::monitor
