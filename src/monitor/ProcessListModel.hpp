// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtCore/QVariantMap>
#include <cstdint>
#include <vector>

namespace tinexus::monitor {

struct ProcessRow {
    int pid{0};
    int ppid{0};
    qulonglong startTime{0};
    int threads{1};
    int treeDepth{0};
    QString name;
    QString cmdline;
    QString iconName;
    bool hasAppIcon{false};
    QString user;
    double cpu{0.0};
    QString cpuStr;
    qulonglong rss{0};
    QString rssStr;
    qulonglong diskRate{0};
    QString diskStr;
    QString state;
    QString energyImpact;
    bool isSystem{false};
    bool isProtected{false};
    bool requiresWarning{false};
    QString killPolicy;
};

class ProcessListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        PidRole = Qt::UserRole + 1,
        PpidRole,
        StartTimeRole,
        ThreadsRole,
        TreeDepthRole,
        NameRole,
        CmdlineRole,
        IconNameRole,
        HasAppIconRole,
        UserRole,
        CpuRole,
        CpuStrRole,
        RssRole,
        RssStrRole,
        DiskRateRole,
        DiskStrRole,
        StateRole,
        EnergyImpactRole,
        IsSystemRole,
        IsProtectedRole,
        RequiresWarningRole,
        KillPolicyRole
    };

    explicit ProcessListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void updateRows(std::vector<ProcessRow>&& nextRows);

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfPid(int pid) const;
    Q_INVOKABLE int pidAt(int row) const;

signals:
    void countChanged();

private:
    std::vector<ProcessRow> m_rows;
};

} // namespace tinexus::monitor
