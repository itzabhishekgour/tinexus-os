// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ============================================================================
// VolumeFilter.hpp — Pure Storage Volume Filtering & Deduplication
// Hides pseudo/snap/loop/EFI mounts and counts bind mounts & btrfs subvolumes once.
// ============================================================================
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <algorithm>
#include <set>
#include <unordered_map>
#include <vector>

namespace tinexus::files {

struct RawVolumeInfo {
    QString rootPath;
    QString device;
    QString fsType;
    QString name;
    qint64 totalBytes{0};
    qint64 availableBytes{0};
    bool valid{true};
    bool ready{true};
    bool readOnly{false};
    bool isBindMount{false}; // true when mountinfo root field != "/" for a non-root mount
};

inline bool isHiddenVolume(const RawVolumeInfo& vol) {
    if (!vol.valid || !vol.ready) return true;

    const QString root = QDir::cleanPath(vol.rootPath);
    if (root.isEmpty()) return true;

    const bool isSystemRoot = (root == QStringLiteral("/"));
    const QString fsLower = vol.fsType.trimmed().toLower();
    const QString dev = vol.device.trimmed();

    // Always hide loop devices and snap mounts.
    if (dev.startsWith(QStringLiteral("/dev/loop"))) return true;
    if (root == QStringLiteral("/snap") ||
        root.startsWith(QStringLiteral("/snap/")) ||
        root.startsWith(QStringLiteral("/var/snap/")) ||
        root.startsWith(QStringLiteral("/run/snapd/"))) {
        return true;
    }

    // Always hide EFI / boot partitions.
    if (root == QStringLiteral("/boot") ||
        root.startsWith(QStringLiteral("/boot/")) ||
        root == QStringLiteral("/efi") ||
        root.startsWith(QStringLiteral("/efi/"))) {
        return true;
    }

    // Pseudo / virtual filesystems (except allow root "/" even on overlay/tmpfs live ISO).
    if (!isSystemRoot) {
        static const QStringList kPseudoFs = {
            QStringLiteral("overlay"),    QStringLiteral("squashfs"),
            QStringLiteral("tmpfs"),      QStringLiteral("devtmpfs"),
            QStringLiteral("proc"),       QStringLiteral("sysfs"),
            QStringLiteral("cgroup"),     QStringLiteral("cgroup2"),
            QStringLiteral("efivarfs"),   QStringLiteral("autofs"),
            QStringLiteral("debugfs"),    QStringLiteral("tracefs"),
            QStringLiteral("securityfs"), QStringLiteral("pstore"),
            QStringLiteral("mqueue"),     QStringLiteral("hugetlbfs"),
            QStringLiteral("fusectl"),    QStringLiteral("configfs"),
            QStringLiteral("rpc_pipefs"), QStringLiteral("ramfs"),
            QStringLiteral("devpts"),     QStringLiteral("bpf"),
            QStringLiteral("binfmt_misc")
        };
        if (kPseudoFs.contains(fsLower)) return true;

        // System internal paths
        if (root.startsWith(QStringLiteral("/var")) ||
            root.startsWith(QStringLiteral("/usr")) ||
            root.startsWith(QStringLiteral("/dev")) ||
            root.startsWith(QStringLiteral("/proc")) ||
            root.startsWith(QStringLiteral("/sys")) ||
            root == QStringLiteral("/tmp") ||
            (root.startsWith(QStringLiteral("/run")) && !root.startsWith(QStringLiteral("/run/media")))) {
            return true;
        }
    }

    if (fsLower == QStringLiteral("iso9660") &&
        !root.startsWith(QStringLiteral("/media/")) &&
        !root.startsWith(QStringLiteral("/run/media/"))) {
        return true;
    }

    const bool isMediaMount = root.startsWith(QStringLiteral("/media/")) ||
                              root.startsWith(QStringLiteral("/run/media/")) ||
                              root.startsWith(QStringLiteral("/mnt/"));
    const bool isBlockDev = dev.startsWith(QStringLiteral("/dev/sd")) ||
                            dev.startsWith(QStringLiteral("/dev/nvme")) ||
                            dev.startsWith(QStringLiteral("/dev/mmcblk")) ||
                            dev.startsWith(QStringLiteral("/dev/vd")) ||
                            dev.startsWith(QStringLiteral("/dev/hd"));
    if (!isSystemRoot && !isMediaMount && !isBlockDev) {
        return true;
    }

    return false;
}

// Filters pseudo/snap/loop/EFI mounts and deduplicates bind mounts and btrfs subvolumes
// so each physical backing device appears once (preferring "/" or the primary non-bind mount,
// then shortest mount path).
inline std::vector<RawVolumeInfo> filterAndDedupeVolumes(const std::vector<RawVolumeInfo>& raw) {
    std::vector<RawVolumeInfo> candidates;
    candidates.reserve(raw.size());
    for (const auto& v : raw) {
        if (isHiddenVolume(v)) continue;
        RawVolumeInfo clean = v;
        clean.rootPath = QDir::cleanPath(v.rootPath);
        clean.device = v.device.trimmed();
        clean.fsType = v.fsType.trimmed().toLower();
        candidates.push_back(std::move(clean));
    }

    // Rank candidates so the canonical entry for each device wins:
    // 1. System root "/"
    // 2. Non-bind mount over bind mount
    // 3. Shorter mount path (e.g. "/data" beats "/data/subvol")
    auto rank = [](const RawVolumeInfo& v) -> std::tuple<int, int, qsizetype, QString> {
        const int rootPri = (v.rootPath == QStringLiteral("/")) ? 0 : 1;
        const int bindPri = v.isBindMount ? 1 : 0;
        return {rootPri, bindPri, v.rootPath.size(), v.rootPath};
    };
    std::stable_sort(candidates.begin(), candidates.end(),
                     [&](const RawVolumeInfo& a, const RawVolumeInfo& b) {
                         return rank(a) < rank(b);
                     });

    std::vector<RawVolumeInfo> out;
    std::set<QString> seenRoots;
    std::set<QString> seenDevices;

    for (auto& v : candidates) {
        if (!seenRoots.insert(v.rootPath).second) continue;

        const bool hasBlockDev = v.device.startsWith(QStringLiteral("/dev/"));
        if (hasBlockDev) {
            // Strip any "[/subvol]" suffix attached by some mount sources (e.g. /dev/nvme0n1p2[/home]).
            const qsizetype bracket = v.device.indexOf(QLatin1Char('['));
            const QString baseDev = (bracket > 0) ? v.device.left(bracket) : v.device;
            if (!seenDevices.insert(baseDev).second) {
                // Already represented (btrfs subvolume or bind mount on same device).
                continue;
            }
            v.device = baseDev;
        } else if (v.isBindMount) {
            continue;
        }

        out.push_back(std::move(v));
    }

    return out;
}

} // namespace tinexus::files
