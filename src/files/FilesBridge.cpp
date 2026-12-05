// ============================================================================
// FilesBridge.cpp â€” Qt6 Bridge for tinexus-files with Real Filesystem Backend
// ============================================================================
#include "FilesBridge.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/logger.hpp>
#include <files/TagManager.hpp>
#include <files/trash_manager.hpp>
#include <files/file_operations.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QMimeDatabase>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QDateTime>
#include <QtCore/QStandardPaths>
#include <QtCore/QStorageInfo>
#include <QtCore/QUrl>
#include <QtDBus/QDBusConnection>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <filesystem>
#include <set>

namespace tinexus::files {

namespace {
void classify_file_icon(const QFileInfo& info, const QString& home, QString& iconKindOut, QString& iconNameOut) {
    if (info.isDir()) {
        iconKindOut = QStringLiteral("folder");
        const QString abs = info.absoluteFilePath();
        if (abs == home) iconNameOut = QStringLiteral("user-home");
        else if (abs == home + QStringLiteral("/Desktop")) iconNameOut = QStringLiteral("user-desktop");
        else if (abs == home + QStringLiteral("/Documents")) iconNameOut = QStringLiteral("folder-documents");
        else if (abs == home + QStringLiteral("/Downloads")) iconNameOut = QStringLiteral("folder-downloads");
        else if (abs == home + QStringLiteral("/Pictures")) iconNameOut = QStringLiteral("folder-pictures");
        else if (abs == home + QStringLiteral("/Videos")) iconNameOut = QStringLiteral("folder-videos");
        else if (abs == home + QStringLiteral("/.local/share/Trash/files")) iconNameOut = QStringLiteral("user-trash");
        else iconNameOut = QStringLiteral("inode-directory");
        return;
    }

    const QString ext = info.suffix().toLower();
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "bmp" || ext == "gif" || ext == "svg") {
        iconKindOut = QStringLiteral("image");
        iconNameOut = QStringLiteral("image-x-generic");
    } else if (ext == "mp4" || ext == "mkv" || ext == "mov" || ext == "avi" || ext == "webm") {
        iconKindOut = QStringLiteral("video");
        iconNameOut = QStringLiteral("video-x-generic");
    } else if (ext == "mp3" || ext == "wav" || ext == "flac" || ext == "ogg" || ext == "m4a") {
        iconKindOut = QStringLiteral("audio");
        iconNameOut = QStringLiteral("audio-x-generic");
    } else if (ext == "pdf") {
        iconKindOut = QStringLiteral("pdf");
        iconNameOut = QStringLiteral("application-pdf");
    } else if (ext == "zip" || ext == "tar" || ext == "gz" || ext == "xz" || ext == "7z" || ext == "bz2" || ext == "zst" || ext == "deb") {
        iconKindOut = QStringLiteral("archive");
        iconNameOut = QStringLiteral("application-x-archive");
    } else if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("text-x-c++src");
    } else if (ext == "hpp" || ext == "h") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("text-x-c++hdr");
    } else if (ext == "py") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("text-x-python");
    } else if (ext == "json" || ext == "toml" || ext == "yaml" || ext == "yml" || ext == "xml") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("application-json");
    } else if (ext == "md") {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("text-markdown");
    } else if (ext == "sh" || ext == "bash" || ext == "qml" || ext == "js" || ext == "ts" ||
               ext == "conf" || ext == "cfg" || ext == "ini" || ext == "service" || ext == "rules" || ext == "list" || ext == "sources") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("text-x-script");
    } else if (ext == "iso" || ext == "img") {
        iconKindOut = QStringLiteral("archive");
        iconNameOut = QStringLiteral("application-x-cd-image");
    } else if (ext == "doc" || ext == "docx" || ext == "odt" || ext == "rtf") {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("x-office-document");
    } else if (ext == "xls" || ext == "xlsx" || ext == "ods" || ext == "csv") {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("x-office-spreadsheet");
    } else if (ext == "desktop") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("application-x-desktop");
    } else if (ext == "txt" || ext == "log") {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("text-x-generic");
    } else if (info.isExecutable()) {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("application-x-executable");
    } else {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("text-x-generic");
    }
}
} // namespace

FilesBridge::FilesBridge(const QString& initialPath, QObject* parent)
    : QObject(parent)
{
    QString home = homePath();
    for (const auto& sub : {QStringLiteral("/Desktop"), QStringLiteral("/Documents"), QStringLiteral("/Downloads"), QStringLiteral("/Pictures"), QStringLiteral("/Videos"), QStringLiteral("/.local/share/Trash/files")}) {
        QDir().mkpath(home + sub);
    }

    QString start = initialPath;
    if (start.isEmpty() || !QDir(start).exists()) {
        if (!home.isEmpty() && QDir(home).exists()) {
            start = home;
        } else {
            start = QDir::currentPath();
        }
    }
    cd(start);

    // Phase 6: Initialize inotify watcher
    m_inotifyFd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd >= 0) {
        m_inotifyNotifier = new QSocketNotifier(m_inotifyFd, QSocketNotifier::Read, this);
        connect(m_inotifyNotifier, &QSocketNotifier::activated, this, &FilesBridge::onInotifyEvent);
        watchDirectory(m_currentPath);
    }

    // Phase 4: Initialize Tab 0
    TabInfo initialTab;
    initialTab.id = ++m_nextTabId;
    initialTab.currentPath = m_currentPath;
    initialTab.title = currentDirName();
    initialTab.history = m_history;
    initialTab.historyIndex = m_historyIndex;
    initialTab.viewMode = m_viewMode;
    initialTab.selectedPaths = m_selectedPaths;
    initialTab.sortColumn = m_sortColumn;
    initialTab.sortAscending = m_sortAscending;
    m_tabs.push_back(initialTab);
    m_activeTabIndex = 0;

    reloadAppearance();
    const QString settingsFile = QString::fromStdString(tinexus::common::settings_toml_path());
    const QString settingsDir = QFileInfo(settingsFile).absolutePath();
    if (QDir(settingsDir).exists()) {
        m_settingsWatcher.addPath(settingsDir);
    }
    if (QFile::exists(settingsFile)) {
        m_settingsWatcher.addPath(settingsFile);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this, settingsFile](const QString&) {
        reloadAppearance();
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
    });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this, settingsFile](const QString&) {
        reloadAppearance();
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
    });

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const QString primarySvc = tinexus::common::dbus::qservice::Settings();
        const QString primaryPath = tinexus::common::dbus::qpath::Settings();
        const QString primaryIface = tinexus::common::dbus::qinterface::Settings();
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        const QString legacySvc = tinexus::common::dbus::qservice::legacy::Settings();
        const QString legacyPath = tinexus::common::dbus::qpath::legacy::Settings();
        const QString legacyIface = tinexus::common::dbus::qinterface::legacy::Settings();
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
    }

    setupStorageMonitor();
}

void FilesBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    const int nextIndex = st.accent_index;
    const bool nextDark = st.dark_mode;
    if (m_accentColor != nextAccent || m_accentBtnText != nextBtnText ||
        m_accentIndex != nextIndex || m_darkMode != nextDark) {
        m_accentColor = nextAccent;
        m_accentBtnText = nextBtnText;
        m_accentIndex = nextIndex;
        m_darkMode = nextDark;
        emit appearanceChanged();
    }
}

FilesBridge::~FilesBridge() {
    unwatchDirectory();
    if (m_inotifyFd >= 0) {
        ::close(m_inotifyFd);
        m_inotifyFd = -1;
    }
    if (m_mountinfoFd >= 0) {
        ::close(m_mountinfoFd);
        m_mountinfoFd = -1;
    }
    clearSearch();
    cancelCurrentOperation();
}

QString FilesBridge::currentDirName() const {
    if (m_currentPath == QStringLiteral("/")) return QStringLiteral("Root");
    return QFileInfo(m_currentPath).fileName();
}

QString FilesBridge::homePath() const {
    const char* h = getenv("HOME");
    if (h && QDir(QString::fromUtf8(h)).exists()) {
        return QString::fromUtf8(h);
    }
    return QDir::homePath();
}

QString FilesBridge::freeSpaceStr() const {
    const QString target = m_currentPath.isEmpty() ? homePath() : m_currentPath;
    QStorageInfo storage(target);
    if (!storage.isValid() || storage.bytesAvailable() < 0) return QString();
    const qint64 avail = storage.bytesAvailable();
    constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
    constexpr double kMiB = 1024.0 * 1024.0;
    if (avail >= static_cast<qint64>(kGiB)) {
        return QString::number(static_cast<double>(avail) / kGiB, 'f', 1) + QStringLiteral(" GB available");
    }
    return QString::number(std::max<qint64>(1, avail / static_cast<qint64>(kMiB))) + QStringLiteral(" MB available");
}

bool FilesBridge::isInTrash() const {
    const QString trashFiles = homePath() + QStringLiteral("/.local/share/Trash/files");
    return m_currentPath == trashFiles || m_currentPath.startsWith(trashFiles + QStringLiteral("/"));
}

QVariantList FilesBridge::breadcrumbs() const {
    QVariantList list;
    const QString home = homePath();
    const QString trashFiles = home + QStringLiteral("/.local/share/Trash/files");

    if (m_currentPath == trashFiles || m_currentPath.startsWith(trashFiles + QStringLiteral("/"))) {
        QVariantMap t;
        t[QStringLiteral("label")] = QStringLiteral("Trash");
        t[QStringLiteral("path")] = trashFiles;
        list.append(t);
        QString rem = m_currentPath.mid(trashFiles.length());
        QString acc = trashFiles;
        for (const auto& seg : rem.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            acc += QStringLiteral("/") + seg;
            QVariantMap m;
            m[QStringLiteral("label")] = seg;
            m[QStringLiteral("path")] = acc;
            list.append(m);
        }
        return list;
    }

    if (!home.isEmpty() && (m_currentPath == home || m_currentPath.startsWith(home + QStringLiteral("/")))) {
        QVariantMap h;
        h[QStringLiteral("label")] = QStringLiteral("Home");
        h[QStringLiteral("path")] = home;
        list.append(h);
        QString rem = m_currentPath.mid(home.length());
        QString acc = home;
        for (const auto& seg : rem.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            acc += QStringLiteral("/") + seg;
            QVariantMap m;
            m[QStringLiteral("label")] = seg;
            m[QStringLiteral("path")] = acc;
            list.append(m);
        }
        return list;
    }

    QVariantMap root;
    root[QStringLiteral("label")] = QStringLiteral("/");
    root[QStringLiteral("path")] = QStringLiteral("/");
    list.append(root);
    QString acc;
    for (const auto& seg : m_currentPath.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        acc += QStringLiteral("/") + seg;
        QVariantMap m;
        m[QStringLiteral("label")] = seg;
        m[QStringLiteral("path")] = acc;
        list.append(m);
    }
    return list;
}

QVariantList FilesBridge::sidebarLocations() const {
    QVariantList locations;
    QString home = homePath();

    auto addLoc = [&](const QString& label, const QString& path, const QString& iconKind, bool isHeader,
                      const QString& iconName = QString(), bool canEject = false,
                      const QString& deviceNode = QString(), const QString& sizeStr = QString()) {
        QVariantMap m;
        m[QStringLiteral("label")] = label;
        m[QStringLiteral("path")] = path;
        m[QStringLiteral("iconKind")] = iconKind;
        m[QStringLiteral("iconName")] = iconName;
        m[QStringLiteral("isHeader")] = isHeader;
        m[QStringLiteral("canEject")] = canEject;
        m[QStringLiteral("deviceNode")] = deviceNode;
        m[QStringLiteral("sizeStr")] = sizeStr;
        locations.append(m);
    };

    auto formatVolumeSize = [](qint64 bytes) -> QString {
        if (bytes <= 0) return QString();
        constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
        constexpr double kMiB = 1024.0 * 1024.0;
        if (bytes >= static_cast<qint64>(kGiB)) {
            return QString::number(static_cast<double>(bytes) / kGiB, 'f', 1) + QStringLiteral(" GB");
        }
        return QString::number(std::max<qint64>(1, bytes / static_cast<qint64>(kMiB))) + QStringLiteral(" MB");
    };

    // FAVORITES
    addLoc(QStringLiteral("FAVORITES"), QString(), QString(), true);
    addLoc(QStringLiteral("Home"), home, QStringLiteral("folder"), false, QStringLiteral("user-home"));
    addLoc(QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"), QStringLiteral("folder"), false, QStringLiteral("user-desktop"));
    addLoc(QStringLiteral("Documents"), home + QStringLiteral("/Documents"), QStringLiteral("folder"), false, QStringLiteral("folder-documents"));
    addLoc(QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("folder"), false, QStringLiteral("folder-downloads"));
    addLoc(QStringLiteral("Pictures"), home + QStringLiteral("/Pictures"), QStringLiteral("image"), false, QStringLiteral("folder-pictures"));
    addLoc(QStringLiteral("Videos"), home + QStringLiteral("/Videos"), QStringLiteral("video"), false, QStringLiteral("folder-videos"));
    addLoc(QStringLiteral("Apps"), QStringLiteral("/opt/tinexus-apps"), QStringLiteral("code"), false, QStringLiteral("system-software-install"));

    // LOCATIONS
    addLoc(QStringLiteral("LOCATIONS"), QString(), QString(), true);
    addLoc(QStringLiteral("File System"), QStringLiteral("/"), QStringLiteral("folder"), false, QStringLiteral("drive-harddisk"));

    // EXTERNAL STORAGE — live QStorageInfo volumes + /media /mnt /run/media fallback
    struct ExternalEntry {
        QString label;
        QString path;
        QString deviceNode;
        QString sizeStr;
        bool canEject{false};
        QString iconName{QStringLiteral("drive-removable-media")};
    };
    QList<ExternalEntry> externalVolumes;
    std::set<QString> seenPaths;

    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady()) continue;
        const QString root = QDir::cleanPath(vol.rootPath());
        if (root.isEmpty() || root == QStringLiteral("/")) continue;
        if (root.startsWith(QStringLiteral("/boot")) ||
            root.startsWith(QStringLiteral("/snap")) ||
            root.startsWith(QStringLiteral("/var")) ||
            root.startsWith(QStringLiteral("/usr")) ||
            root.startsWith(QStringLiteral("/dev")) ||
            root.startsWith(QStringLiteral("/proc")) ||
            root.startsWith(QStringLiteral("/sys")) ||
            root == QStringLiteral("/tmp") ||
            (root.startsWith(QStringLiteral("/run")) && !root.startsWith(QStringLiteral("/run/media")))) {
            continue;
        }

        const QString fsType = QString::fromLatin1(vol.fileSystemType()).toLower();
        if (fsType == QStringLiteral("overlay") || fsType == QStringLiteral("squashfs") ||
            fsType == QStringLiteral("tmpfs") || fsType == QStringLiteral("devtmpfs") ||
            fsType == QStringLiteral("proc") || fsType == QStringLiteral("sysfs") ||
            fsType == QStringLiteral("cgroup2") || fsType == QStringLiteral("efivarfs") ||
            fsType == QStringLiteral("iso9660")) {
            // Allow iso9660 under /media or /run/media (mounted USB ISOs), skip system live-medium ISO elsewhere
            if (fsType != QStringLiteral("iso9660") ||
                (!root.startsWith(QStringLiteral("/media/")) && !root.startsWith(QStringLiteral("/run/media/")))) {
                continue;
            }
        }

        const QString dev = QString::fromUtf8(vol.device());
        const bool isMediaMount = root.startsWith(QStringLiteral("/media/")) ||
                                  root.startsWith(QStringLiteral("/run/media/")) ||
                                  root.startsWith(QStringLiteral("/mnt/"));
        const bool isBlockDev = dev.startsWith(QStringLiteral("/dev/sd")) ||
                                dev.startsWith(QStringLiteral("/dev/nvme")) ||
                                dev.startsWith(QStringLiteral("/dev/mmcblk"));
        if (!isMediaMount && !isBlockDev) continue;

        if (seenPaths.insert(root).second) {
            QString label = vol.name().trimmed();
            if (label.isEmpty()) label = QFileInfo(root).fileName();
            if (label.isEmpty()) label = vol.displayName();
            externalVolumes.push_back(ExternalEntry{
                label,
                root,
                dev,
                formatVolumeSize(vol.bytesTotal()),
                true
            });
        }
    }

    for (const auto& rootLoc : {QStringLiteral("/media"), QStringLiteral("/mnt"), QStringLiteral("/run/media")}) {
        QDir rootDir(rootLoc);
        if (!rootDir.exists()) continue;
        const auto list = rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& d : list) {
            if (rootLoc == QStringLiteral("/run/media")) {
                QDir sub(d.absoluteFilePath());
                const auto subList = sub.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
                for (const auto& sd : subList) {
                    const QString clean = QDir::cleanPath(sd.absoluteFilePath());
                    if (seenPaths.insert(clean).second) {
                        QStorageInfo st(clean);
                        const QString dev = st.isValid() ? QString::fromUtf8(st.device()) : QString();
                        externalVolumes.push_back(ExternalEntry{
                            sd.fileName(), clean, dev, formatVolumeSize(st.bytesTotal()), !dev.isEmpty()
                        });
                    }
                }
            } else {
                const QString clean = QDir::cleanPath(d.absoluteFilePath());
                if (seenPaths.insert(clean).second) {
                    QStorageInfo st(clean);
                    const QString dev = st.isValid() ? QString::fromUtf8(st.device()) : QString();
                    externalVolumes.push_back(ExternalEntry{
                        d.fileName(), clean, dev, formatVolumeSize(st.bytesTotal()), !dev.isEmpty()
                    });
                }
            }
        }
    }

    // GVfs user-space mounts (Android MTP / File Transfer, PTP cameras, GIO shares)
    const QString rtDir = qEnvironmentVariable("XDG_RUNTIME_DIR",
                                               QStringLiteral("/run/user/%1").arg(static_cast<qulonglong>(::getuid())));
    const QString gvfsRoot = rtDir + QStringLiteral("/gvfs");
    QDir gvfsDir(gvfsRoot);
    if (gvfsDir.exists()) {
        const auto gvfsEntries = gvfsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& ge : gvfsEntries) {
            const QString clean = QDir::cleanPath(ge.absoluteFilePath());
            if (!seenPaths.insert(clean).second) continue;
            const QString rawName = ge.fileName();
            QString friendly = rawName;
            bool isPhone = false;
            if (friendly.startsWith(QStringLiteral("mtp:host="))) {
                friendly = friendly.mid(9);
                isPhone = true;
            } else if (friendly.startsWith(QStringLiteral("gphoto2:host="))) {
                friendly = friendly.mid(13);
                isPhone = true;
            } else {
                const qsizetype eq = friendly.indexOf(QLatin1Char('='));
                if (eq >= 0) friendly = friendly.mid(eq + 1);
            }
            friendly = QUrl::fromPercentEncoding(friendly.toUtf8());
            friendly.replace(QLatin1Char('_'), QLatin1Char(' '));
            friendly = friendly.simplified();
            if (friendly.isEmpty()) friendly = isPhone ? QStringLiteral("Mobile Device") : rawName;

            QStorageInfo st(clean);
            const QString szStr = (st.isValid() && st.bytesTotal() > 0) ? formatVolumeSize(st.bytesTotal()) : QString();
            externalVolumes.push_back(ExternalEntry{
                friendly,
                clean,
                rawName,
                szStr,
                true,
                isPhone ? QStringLiteral("smartphone") : QStringLiteral("drive-removable-media")
            });
        }
    }

    if (!externalVolumes.isEmpty()) {
        addLoc(QStringLiteral("EXTERNAL STORAGE"), QString(), QString(), true);
        for (const auto& ev : externalVolumes) {
            addLoc(ev.label,
                   ev.path,
                   QStringLiteral("archive"),
                   false,
                   ev.iconName,
                   ev.canEject,
                   ev.deviceNode,
                   ev.sizeStr);
        }
    }

    // TRASH
    addLoc(QStringLiteral("TRASH"), QString(), QString(), true);
    addLoc(QStringLiteral("Trash"), home + QStringLiteral("/.local/share/Trash/files"), QStringLiteral("file"), false, QStringLiteral("user-trash"));

    return locations;
}

void FilesBridge::setupStorageMonitor() {
    m_storageDebounceTimer.setSingleShot(true);
    m_storageDebounceTimer.setInterval(150);
    connect(&m_storageDebounceTimer, &QTimer::timeout, this, &FilesBridge::onStorageMountsChanged);

    connect(&m_mediaWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        m_storageDebounceTimer.start();
    });

    const QString userName = qEnvironmentVariable("USER");
    const QString rtDir = qEnvironmentVariable("XDG_RUNTIME_DIR",
                                               QStringLiteral("/run/user/%1").arg(static_cast<qulonglong>(::getuid())));
    QStringList watchDirs = {
        QStringLiteral("/media"),
        QStringLiteral("/run/media"),
        QStringLiteral("/mnt"),
        rtDir,
        rtDir + QStringLiteral("/gvfs"),
    };
    if (!userName.isEmpty()) {
        watchDirs << (QStringLiteral("/media/") + userName)
                  << (QStringLiteral("/run/media/") + userName);
    }
    for (const auto& dir : watchDirs) {
        if (QFileInfo(dir).isDir() && !m_mediaWatcher.directories().contains(dir)) {
            m_mediaWatcher.addPath(dir);
        }
    }

    auto sessBus = QDBusConnection::sessionBus();
    if (sessBus.isConnected()) {
        sessBus.connect(
            QStringLiteral("org.gtk.vfs.Daemon"),
            QStringLiteral("/org/gtk/vfs/mounttracker"),
            QStringLiteral("org.gtk.vfs.MountTracker"),
            QStringLiteral("Mounted"),
            this,
            SLOT(onStorageMountsChanged())
        );
        sessBus.connect(
            QStringLiteral("org.gtk.vfs.Daemon"),
            QStringLiteral("/org/gtk/vfs/mounttracker"),
            QStringLiteral("org.gtk.vfs.MountTracker"),
            QStringLiteral("Unmounted"),
            this,
            SLOT(onStorageMountsChanged())
        );
    }

    // Monitor kernel /proc/self/mountinfo POLLPRI/POLLERR events for instant mount/unmount updates
    m_mountinfoFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_mountinfoFd >= 0) {
        m_mountinfoNotifier = new QSocketNotifier(m_mountinfoFd, QSocketNotifier::Exception, this);
        connect(m_mountinfoNotifier, &QSocketNotifier::activated, this, [this](QSocketDescriptor) {
            m_storageDebounceTimer.start();
        });
    }

    auto sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        sysBus.connect(
            QStringLiteral("org.freedesktop.UDisks2"),
            QStringLiteral("/org/freedesktop/UDisks2"),
            QStringLiteral("org.freedesktop.DBus.ObjectManager"),
            QStringLiteral("InterfacesAdded"),
            this,
            SLOT(onStorageMountsChanged())
        );
        sysBus.connect(
            QStringLiteral("org.freedesktop.UDisks2"),
            QStringLiteral("/org/freedesktop/UDisks2"),
            QStringLiteral("org.freedesktop.DBus.ObjectManager"),
            QStringLiteral("InterfacesRemoved"),
            this,
            SLOT(onStorageMountsChanged())
        );
    }
}

void FilesBridge::onStorageMountsChanged() {
    const QString userName = qEnvironmentVariable("USER");
    const QString rtDir = qEnvironmentVariable("XDG_RUNTIME_DIR",
                                               QStringLiteral("/run/user/%1").arg(static_cast<qulonglong>(::getuid())));
    for (const auto& dir : {
             QStringLiteral("/media"),
             QStringLiteral("/run/media"),
             QStringLiteral("/mnt"),
             rtDir,
             rtDir + QStringLiteral("/gvfs"),
             userName.isEmpty() ? QString() : (QStringLiteral("/media/") + userName),
             userName.isEmpty() ? QString() : (QStringLiteral("/run/media/") + userName),
         }) {
        if (!dir.isEmpty() && QFileInfo(dir).isDir() && !m_mediaWatcher.directories().contains(dir)) {
            m_mediaWatcher.addPath(dir);
        }
    }
    emit sidebarLocationsChanged();
}

bool FilesBridge::ejectDevice(const QString& mountPath, const QString& deviceNode) {
    const QString cleanMount = QDir::cleanPath(mountPath);
    if (cleanMount.isEmpty() || cleanMount == QStringLiteral("/")) {
        return false;
    }

    // Release active inotify watch and navigate any open tabs out of the USB mount first
    const QString fallbackHome = homePath();
    auto isInsideMount = [&cleanMount](const QString& p) {
        return p == cleanMount || p.startsWith(cleanMount + QLatin1Char('/'));
    };
    if (isInsideMount(m_currentPath)) {
        unwatchDirectory();
        cd(fallbackHome);
    }
    bool tabsUpdated = false;
    for (auto& tab : m_tabs) {
        if (isInsideMount(tab.currentPath)) {
            tab.currentPath = fallbackHome;
            tab.title = QFileInfo(fallbackHome).fileName();
            tabsUpdated = true;
        }
    }
    if (tabsUpdated) {
        emit tabsChanged();
    }

    QString dev = deviceNode.trimmed();
    if (dev.isEmpty()) {
        QStorageInfo st(cleanMount);
        if (st.isValid()) {
            dev = QString::fromUtf8(st.device());
        }
    }

    QString driveDev = dev;
    if (driveDev.startsWith(QStringLiteral("/dev/"))) {
        // Strip partition suffix to obtain the physical parent drive for safe power-off
        if (driveDev.contains(QStringLiteral("nvme")) || driveDev.contains(QStringLiteral("mmcblk"))) {
            const qsizetype pIdx = driveDev.lastIndexOf(QLatin1Char('p'));
            if (pIdx > 5) {
                bool ok = false;
                driveDev.mid(pIdx + 1).toInt(&ok);
                if (ok) driveDev = driveDev.left(pIdx);
            }
        } else {
            while (!driveDev.isEmpty() && driveDev.back().isDigit()) {
                driveDev.chop(1);
            }
        }
    }

    QPointer<FilesBridge> self(this);
    std::thread([self, cleanMount, dev, driveDev]() {
        bool unmounted = false;
        if (QFileInfo::exists(QStringLiteral("/usr/bin/udisksctl")) && dev.startsWith(QStringLiteral("/dev/"))) {
            QProcess proc;
            proc.start(QStringLiteral("/usr/bin/udisksctl"),
                       {QStringLiteral("unmount"), QStringLiteral("-b"), dev, QStringLiteral("--no-user-interaction")});
            proc.waitForFinished(12000);
            unmounted = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
            if (unmounted && driveDev.startsWith(QStringLiteral("/dev/"))) {
                QProcess poProc;
                poProc.start(QStringLiteral("/usr/bin/udisksctl"),
                             {QStringLiteral("power-off"), QStringLiteral("-b"), driveDev, QStringLiteral("--no-user-interaction")});
                poProc.waitForFinished(8000);
            }
        }
        if (!unmounted && QFileInfo::exists(QStringLiteral("/usr/bin/gio"))) {
            QProcess proc;
            proc.start(QStringLiteral("/usr/bin/gio"), {QStringLiteral("mount"), QStringLiteral("-u"), cleanMount});
            proc.waitForFinished(10000);
            unmounted = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
        }
        if (!unmounted) {
            QProcess proc;
            proc.start(QStringLiteral("/bin/umount"), {cleanMount});
            proc.waitForFinished(10000);
        }

        if (self) {
            QMetaObject::invokeMethod(self, [self]() {
                if (self) {
                    emit self->sidebarLocationsChanged();
                }
            }, Qt::QueuedConnection);
        }
    }).detach();

    return true;
}

void FilesBridge::rebuildColumnsData() {
    m_columnsData.clear();
    QVariantMap rootCol;
    rootCol[QStringLiteral("columnIndex")] = 0;
    rootCol[QStringLiteral("path")] = m_currentPath;
    rootCol[QStringLiteral("dirName")] = m_isSearching ? QStringLiteral("Search Results") : currentDirName();
    rootCol[QStringLiteral("selectedIndex")] = -1;
    rootCol[QStringLiteral("items")] = fileList();
    m_columnsData.append(rootCol);
    m_columnsVersion++;
    emit columnsDataChanged();
}

int FilesBridge::getColumnSelectedIndex(int colIdx) const {
    if (colIdx >= 0 && colIdx < m_columnsData.size()) {
        return m_columnsData[colIdx].toMap().value(QStringLiteral("selectedIndex"), -1).toInt();
    }
    return -1;
}

void FilesBridge::selectColumnItem(int colIdx, int itemIdx) {
    if (colIdx < 0 || colIdx >= m_columnsData.size()) return;

    QVariantList newCols = m_columnsData;
    QVariantMap col = newCols[colIdx].toMap();
    QVariantList items = col[QStringLiteral("items")].toList();
    if (itemIdx < 0 || itemIdx >= items.size()) return;

    col[QStringLiteral("selectedIndex")] = itemIdx;
    newCols[colIdx] = col;

    // Pop any columns to the right of colIdx
    while (newCols.size() > colIdx + 1) {
        newCols.removeLast();
    }

    QVariantMap item = items[itemIdx].toMap();
    QString targetPath = item[QStringLiteral("path")].toString();
    bool isDir = item[QStringLiteral("isDir")].toBool();

    selectItem(targetPath);

    if (isDir) {
        QVariantList subItems = getFolderContents(targetPath);
        QVariantMap nextCol;
        nextCol[QStringLiteral("columnIndex")] = colIdx + 1;
        nextCol[QStringLiteral("path")] = targetPath;
        nextCol[QStringLiteral("dirName")] = item[QStringLiteral("name")].toString();
        nextCol[QStringLiteral("selectedIndex")] = -1;
        nextCol[QStringLiteral("items")] = subItems;
        newCols.append(nextCol);
    }

    m_columnsData = newCols;
    m_columnsVersion++;
    emit columnsDataChanged();
}

void FilesBridge::openColumnItem(int colIdx, int itemIdx) {
    if (colIdx < 0 || colIdx >= m_columnsData.size()) return;
    QVariantMap col = m_columnsData[colIdx].toMap();
    QVariantList items = col[QStringLiteral("items")].toList();
    if (itemIdx < 0 || itemIdx >= items.size()) return;
    QVariantMap item = items[itemIdx].toMap();
    openItem(item[QStringLiteral("path")].toString(), item[QStringLiteral("isDir")].toBool());
}

void FilesBridge::setViewMode(int mode) {
    if (m_viewMode != mode) {
        m_viewMode = mode;
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].viewMode = m_viewMode;
            emit tabsChanged();
        }
        if (m_viewMode == 2) {
            rebuildColumnsData();
        }
        emit viewModeChanged();
    }
}

void FilesBridge::selectItem(const QString& path) {
    if (path.isEmpty()) {
        clearSelection();
        return;
    }
    if (m_selectedPaths.size() == 1 && m_selectedPaths.first() == path &&
        m_selectionAnchorPath == path && m_selectionLeadPath == path) {
        return;
    }
    m_selectedPaths = QStringList{path};
    m_selectionAnchorPath = path;
    m_selectionLeadPath = path;
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
    }
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

void FilesBridge::setSelectedPaths(const QStringList& paths) {
    if (m_selectedPaths != paths) {
        m_selectedPaths = paths;
        if (m_selectedPaths.isEmpty()) {
            m_selectionAnchorPath.clear();
            m_selectionLeadPath.clear();
        } else {
            if (m_selectionAnchorPath.isEmpty() || !m_selectedPaths.contains(m_selectionAnchorPath)) {
                m_selectionAnchorPath = m_selectedPaths.first();
            }
            m_selectionLeadPath = m_selectedPaths.last();
        }
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
        }
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
}

void FilesBridge::toggleSelectItem(const QString& path) {
    if (path.isEmpty()) return;
    if (m_selectedPaths.contains(path)) {
        m_selectedPaths.removeAll(path);
        if (m_selectionAnchorPath == path) {
            m_selectionAnchorPath = m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.first();
        }
        m_selectionLeadPath = m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.last();
    } else {
        m_selectedPaths.append(path);
        m_selectionAnchorPath = path;
        m_selectionLeadPath = path;
    }
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
    }
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

void FilesBridge::selectRange(const QString& targetPath) {
    if (targetPath.isEmpty()) return;
    const auto& items = fileList();
    if (items.isEmpty()) return;

    int targetIdx = -1;
    int anchorIdx = -1;
    QString anchorPath = !m_selectionAnchorPath.isEmpty()
        ? m_selectionAnchorPath
        : (m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.first());

    for (int i = 0; i < items.size(); ++i) {
        QString p = items[i].toMap()[QStringLiteral("path")].toString();
        if (p == targetPath) targetIdx = i;
        if (!anchorPath.isEmpty() && p == anchorPath) anchorIdx = i;
    }

    if (targetIdx == -1) return;
    if (anchorIdx == -1) {
        anchorIdx = 0;
        m_selectionAnchorPath = items[0].toMap()[QStringLiteral("path")].toString();
    } else if (m_selectionAnchorPath.isEmpty()) {
        m_selectionAnchorPath = anchorPath;
    }
    m_selectionLeadPath = targetPath;

    int start = std::min(anchorIdx, targetIdx);
    int end = std::max(anchorIdx, targetIdx);

    m_selectedPaths.clear();
    for (int i = start; i <= end; ++i) {
        m_selectedPaths.append(items[i].toMap()[QStringLiteral("path")].toString());
    }
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
    }
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

void FilesBridge::selectAll() {
    m_selectedPaths.clear();
    for (const auto& item : fileList()) {
        m_selectedPaths.append(item.toMap()[QStringLiteral("path")].toString());
    }
    m_selectionAnchorPath = m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.first();
    m_selectionLeadPath = m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.last();
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
    }
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

void FilesBridge::clearSelection() {
    m_selectionAnchorPath.clear();
    m_selectionLeadPath.clear();
    if (!m_selectedPaths.isEmpty()) {
        m_selectedPaths.clear();
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
        }
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
}

bool FilesBridge::isSelected(const QString& path) const {
    return m_selectedPaths.contains(path);
}

QVariantMap FilesBridge::selectedItemDetails() const {
    if (m_selectedPaths.isEmpty()) return QVariantMap();
    return const_cast<FilesBridge*>(this)->getFileDetails(m_selectedPaths.first());
}

void FilesBridge::setTagOnSelected(const QString& tagName) {
    for (const auto& p : m_selectedPaths) {
        setTagOnItem(p, tagName);
    }
}

void FilesBridge::loadDirectory(const QString& path, bool addToHistory) {
    if (m_isSearching) {
        clearSearch();
    }
    QDir dir(path);
    if (!dir.exists()) {
        QDir().mkpath(path);
    }
    if (!dir.exists()) {
        tinexus::log::warn("[files] Path does not exist and could not be created: {}", path.toStdString());
        return;
    }

    QString canonical = dir.canonicalPath();
    if (canonical.isEmpty()) canonical = path;

    m_currentPath = canonical;
    clearAddressError();

    if (addToHistory) {
        if (m_historyIndex >= 0 && m_historyIndex + 1 < static_cast<int>(m_history.size())) {
            m_history.erase(m_history.begin() + m_historyIndex + 1, m_history.end());
        }
        m_history.push_back(canonical);
        m_historyIndex = static_cast<int>(m_history.size()) - 1;
        emit navigationChanged();
    }

    m_fileList.clear();

    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles || isInTrash()) {
        filters |= QDir::Hidden;
    }
    QFileInfoList entries = dir.entryInfoList(filters, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

    for (const auto& info : entries) {
        QVariantMap item;
        item[QStringLiteral("name")] = info.fileName();
        item[QStringLiteral("path")] = info.absoluteFilePath();
        item[QStringLiteral("isDir")] = info.isDir();
        item[QStringLiteral("isSymLink")] = info.isSymLink();
        item[QStringLiteral("isHidden")] = info.isHidden();

        if (info.isDir()) {
            QDir subDir(info.absoluteFilePath());
            int count = static_cast<int>(subDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).count());
            item[QStringLiteral("sizeBytes")] = static_cast<qint64>(count);
            item[QStringLiteral("sizeStr")] = QStringLiteral("%1 items").arg(count);
        } else {
            qint64 bytes = info.size();
            item[QStringLiteral("sizeBytes")] = bytes;
            if (bytes < 1024) {
                item[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
            } else if (bytes < 1024 * 1024) {
                item[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
            } else if (bytes < 1024 * 1024 * 1024) {
                item[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
            } else {
                item[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
            }
        }

        const QDateTime lm = info.lastModified();
        item[QStringLiteral("modifiedMs")] = lm.toMSecsSinceEpoch();
        item[QStringLiteral("modified")] = lm.toString(QStringLiteral("MMM d, yyyy h:mm AP"));

        // Icon hint based on extension & folder role
        QString iconKind;
        QString iconName;
        classify_file_icon(info, homePath(), iconKind, iconName);
        item[QStringLiteral("iconKind")] = iconKind;
        item[QStringLiteral("iconName")] = iconName;

        // Phase 1: embed current tag name so model is self-contained after restart
        {
            try {
                auto tag = tinexus::files::TagManager::instance().get_tag(
                    std::filesystem::path(info.absoluteFilePath().toStdString()));
                item[QStringLiteral("tag")] = tag.has_value()
                    ? QString::fromStdString(tag.value())
                    : QString();
            } catch (...) {
                item[QStringLiteral("tag")] = QString();
            }
        }

        m_fileList.append(item);
    }

    if (!m_fileList.isEmpty() && m_selectedPaths.isEmpty()) {
        m_selectedPaths = QStringList{m_fileList.first().toMap()[QStringLiteral("path")].toString()};
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }

    // ── Phase 1: Apply current sort state instead of always Name-ASC ──
    // Convert QVariantList to FileItem vector, sort, convert back
    {
        using tinexus::files::FileModel;
        using tinexus::files::SortCriteria;
        using tinexus::files::SortDirection;
        using tinexus::files::FileItem;
        using tinexus::files::FileType;

        // Build a lightweight key vector for sorting (avoids re-stating files)
        struct SortKey {
            int original_index;
            QString name;
            qint64 size_bytes;
            QDateTime modified;
            QString mime_kind; // iconKind used as Kind column proxy
        };

        QVariantList sorted = m_fileList;
        std::stable_sort(sorted.begin(), sorted.end(),
            [this](const QVariant& a, const QVariant& b) -> bool {
                const QVariantMap ma = a.toMap();
                const QVariantMap mb = b.toMap();

                // Dirs always first, regardless of sort column
                bool aDir = ma[QStringLiteral("isDir")].toBool();
                bool bDir = mb[QStringLiteral("isDir")].toBool();
                if (aDir != bDir) return aDir;

                bool result = false;
                if (m_sortColumn == QStringLiteral("name")) {
                    result = ma[QStringLiteral("name")].toString().compare(
                                 mb[QStringLiteral("name")].toString(),
                                 Qt::CaseInsensitive) < 0;
                } else if (m_sortColumn == QStringLiteral("modified")) {
                    result = ma[QStringLiteral("modifiedMs")].toLongLong() <
                             mb[QStringLiteral("modifiedMs")].toLongLong();
                } else if (m_sortColumn == QStringLiteral("size")) {
                    result = ma[QStringLiteral("sizeBytes")].toLongLong() <
                             mb[QStringLiteral("sizeBytes")].toLongLong();
                } else if (m_sortColumn == QStringLiteral("kind")) {
                    const QString& ika = ma[QStringLiteral("iconKind")].toString();
                    const QString& ikb = mb[QStringLiteral("iconKind")].toString();
                    if (ika != ikb) result = ika < ikb;
                    else result = ma[QStringLiteral("name")].toString().compare(
                                      mb[QStringLiteral("name")].toString(),
                                      Qt::CaseInsensitive) < 0;
                }

                return m_sortAscending ? result : !result;
            });
        m_fileList = sorted;
    }

    emit currentPathChanged();
    emit fileListChanged();
    rebuildColumnsData();

    // Phase 6: Ensure active directory is watched by inotify
    watchDirectory(m_currentPath);

    // Phase 4: Sync active tab state
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.currentPath = m_currentPath;
        active.title = currentDirName();
        active.history = m_history;
        active.historyIndex = m_historyIndex;
        active.selectedPaths = m_selectedPaths;
        emit tabsChanged();
    }
}

void FilesBridge::cd(const QString& path) {
    loadDirectory(path, true);
}

void FilesBridge::goUp() {
    QDir dir(m_currentPath);
    if (dir.cdUp()) {
        loadDirectory(dir.absolutePath(), true);
    }
}

void FilesBridge::goBack() {
    if (canGoBack()) {
        m_historyIndex--;
        emit navigationChanged();
        loadDirectory(m_history[static_cast<size_t>(m_historyIndex)], false);
    }
}

void FilesBridge::goForward() {
    if (canGoForward()) {
        m_historyIndex++;
        emit navigationChanged();
        loadDirectory(m_history[static_cast<size_t>(m_historyIndex)], false);
    }
}

void FilesBridge::openItem(const QString& path, bool isDir) {
    if (isDir) {
        cd(path);
    } else if (isArchiveFile(path)) {
        tinexus::log::info("[files] Extracting archive on open: {}", path.toStdString());
        extractArchive(path);
    } else {
        tinexus::log::info("[files] Opening file: {}", path.toStdString());
        if (!QProcess::startDetached(QStringLiteral("xdg-open"), {path})) {
            QProcess::startDetached(QStringLiteral("gio"), {QStringLiteral("open"), path});
        }
    }
}

void FilesBridge::refresh() {
    loadDirectory(m_currentPath, false);
}

void FilesBridge::setShowHiddenFiles(bool show) {
    if (m_showHiddenFiles != show) {
        m_showHiddenFiles = show;
        emit showHiddenFilesChanged();
        refresh();
    }
}

void FilesBridge::toggleHiddenFiles() {
    setShowHiddenFiles(!m_showHiddenFiles);
}

QString FilesBridge::readTextPreview(const QString& path, int maxBytes) const {
    if (path.isEmpty()) return {};
    QFileInfo fi(path);
    if (!fi.exists() || fi.isDir() || !fi.isReadable()) return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QByteArray raw = f.read(std::clamp(maxBytes, 512, 65536));
    if (raw.contains('\0')) {
        return QStringLiteral("[Binary file — %1]").arg(fi.size() < 1024
            ? QStringLiteral("%1 B").arg(fi.size())
            : QStringLiteral("%1 KB").arg(fi.size() / 1024));
    }
    return QString::fromUtf8(raw);
}

void FilesBridge::openInTerminal(const QString& path) {
    QString dirPath = path.isEmpty() ? m_currentPath : path;
    QFileInfo fi(dirPath);
    if (fi.exists() && !fi.isDir()) {
        dirPath = fi.absolutePath();
    }
    if (!QDir(dirPath).exists()) dirPath = m_currentPath;
    if (!QProcess::startDetached(QStringLiteral("/usr/bin/foot"), {QStringLiteral("--working-directory"), dirPath})) {
        QProcess::startDetached(QStringLiteral("foot"), {QStringLiteral("--working-directory"), dirPath});
    }
}

bool FilesBridge::createNewFolder(const QString& folderName) {
    if (folderName.trimmed().isEmpty()) return false;
    QDir dir(m_currentPath);
    bool ok = dir.mkdir(folderName.trimmed());
    if (ok) refresh();
    return ok;
}

bool FilesBridge::createNewFile(const QString& fileName) {
    const QString cleanName = fileName.trimmed();
    if (cleanName.isEmpty()) return false;
    auto res = FileOperations::create_file(m_currentPath.toStdString(), cleanName.toStdString());
    if (!res.success) {
        tinexus::log::warn("[files] Failed to create file '{}': {}", cleanName.toStdString(), res.error_message);
        return false;
    }
    refresh();
    selectItem(QString::fromStdString(res.resulting_path.string()));
    return true;
}

bool FilesBridge::renameItem(const QString& oldPath, const QString& newName) {
    if (newName.trimmed().isEmpty()) return false;
    QFileInfo fi(oldPath);
    if (!fi.exists()) return false;
    QString target = fi.dir().absoluteFilePath(newName.trimmed());
    bool ok = QFile::rename(oldPath, target);
    if (ok) {
        int idx = m_selectedPaths.indexOf(oldPath);
        if (idx >= 0) {
            m_selectedPaths[idx] = target;
            if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
                m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
            }
            emit selectedPathsChanged();
            emit selectedPathChanged();
        }
        refresh();
    }
    return ok;
}

bool FilesBridge::deleteItem(const QString& path, bool confirmedPermanent) {
    if (path.isEmpty()) return false;
    bool ok = false;
    if (isInTrash()) {
        if (!confirmedPermanent) {
            tinexus::log::warn("[files] Refusing unconfirmed permanent delete for '{}'", path.toStdString());
            return false;
        }
        std::error_code ec;
        std::filesystem::path target(path.toStdString());
        std::filesystem::remove_all(target, ec);
        ok = !ec;
        std::filesystem::path infoFile = TrashManager::instance().get_trash_dir() / "info" / (target.filename().string() + ".trashinfo");
        std::filesystem::remove(infoFile, ec);
    } else {
        auto res = FileOperations::trash_path(path.toStdString());
        ok = res.success;
        if (!ok) {
            tinexus::log::warn("[files] Failed to trash item: {}", res.error_message);
        }
    }
    if (ok) {
        if (m_selectedPaths.contains(path)) {
            m_selectedPaths.removeAll(path);
            if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
                m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
            }
            emit selectedPathsChanged();
            emit selectedPathChanged();
        }
        refresh();
        return true;
    }
    return false;
}

bool FilesBridge::deleteSelected(bool confirmedPermanent) {
    if (m_selectedPaths.isEmpty()) return false;
    QStringList toDelete = m_selectedPaths;
    bool allOk = true;
    const bool permanent = isInTrash();
    if (permanent && !confirmedPermanent) {
        tinexus::log::warn("[files] Refusing unconfirmed permanent batch delete ({} items)", toDelete.size());
        return false;
    }
    for (const auto& p : toDelete) {
        if (permanent) {
            std::error_code ec;
            std::filesystem::path target(p.toStdString());
            std::filesystem::remove_all(target, ec);
            if (ec) allOk = false;
            std::filesystem::path infoFile = TrashManager::instance().get_trash_dir() / "info" / (target.filename().string() + ".trashinfo");
            std::filesystem::remove(infoFile, ec);
        } else {
            auto res = FileOperations::trash_path(p.toStdString());
            if (!res.success) {
                allOk = false;
                tinexus::log::warn("[files] Failed to trash '{}': {}", p.toStdString(), res.error_message);
            }
        }
    }
    clearSelection();
    refresh();
    return allOk;
}

bool FilesBridge::restoreItem(const QString& path) {
    if (path.isEmpty()) return false;
    const QString name = QFileInfo(path).fileName();
    bool ok = TrashManager::instance().restore_from_trash(name.toStdString());
    if (ok) {
        clearSelection();
        refresh();
    }
    return ok;
}

bool FilesBridge::emptyTrash(bool confirmed) {
    if (!confirmed) {
        tinexus::log::warn("[files] Refusing unconfirmed emptyTrash call");
        return false;
    }
    const auto trashDir = TrashManager::instance().get_trash_dir();
    std::error_code ec;
    for (const char* sub : {"files", "info"}) {
        const auto dir = trashDir / sub;
        if (std::filesystem::exists(dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                std::filesystem::remove_all(entry.path(), ec);
            }
        }
    }
    clearSelection();
    refresh();
    return true;
}

bool FilesBridge::moveItem(const QString& srcPath, const QString& destDir) {
    if (srcPath.isEmpty() || destDir.isEmpty()) return false;
    auto res = FileOperations::move_path(srcPath.toStdString(), destDir.toStdString());
    if (res.success) {
        refresh();
        return true;
    }
    tinexus::log::warn("[files] Failed to move item: {}", res.error_message);
    return false;
}

void FilesBridge::copyItem(const QString& path) {
    if (path.isEmpty()) return;
    copyItems(QStringList{path});
}

void FilesBridge::copyItems(const QStringList& paths) {
    m_clipboardPaths = paths;
    m_clipboardIsCut = false;
    emit clipboardChanged();
}

void FilesBridge::cutItem(const QString& path) {
    if (path.isEmpty()) return;
    cutItems(QStringList{path});
}

void FilesBridge::cutItems(const QStringList& paths) {
    m_clipboardPaths = paths;
    m_clipboardIsCut = true;
    emit clipboardChanged();
}

void FilesBridge::copySelected() {
    if (!m_selectedPaths.isEmpty()) {
        copyItems(m_selectedPaths);
    }
}

void FilesBridge::cutSelected() {
    if (!m_selectedPaths.isEmpty()) {
        cutItems(m_selectedPaths);
    }
}

void FilesBridge::setApplyToAll(bool val) {
    if (m_applyToAll != val) {
        m_applyToAll = val;
        emit applyToAllChanged();
    }
}

void FilesBridge::resolveConflict(int resolution, bool applyToAll) {
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        m_chosenResolution = static_cast<ConflictResolution>(resolution);
        if (applyToAll) {
            if (m_chosenResolution == ConflictResolution::Skip) {
                m_batchConflictPolicy = BatchConflictPolicy::SkipAll;
            } else if (m_chosenResolution == ConflictResolution::Replace) {
                m_batchConflictPolicy = BatchConflictPolicy::ReplaceAll;
            } else if (m_chosenResolution == ConflictResolution::KeepBoth) {
                m_batchConflictPolicy = BatchConflictPolicy::KeepBothAll;
            }
        }
        m_conflictResolved = true;
        m_conflictCv.notify_all();
    }
    m_conflictDialogVisible = false;
    emit conflictDialogVisibleChanged();
}

void FilesBridge::setBatchConflictPolicy(int policy) {
    std::lock_guard<std::mutex> lock(m_conflictMutex);
    m_batchConflictPolicy = static_cast<BatchConflictPolicy>(policy);
}

void FilesBridge::cancelCurrentOperation() {
    if (m_workerThread.joinable()) {
        m_workerThread.request_stop();
        {
            std::lock_guard<std::mutex> lock(m_conflictMutex);
            m_conflictResolved = true;
            m_chosenResolution = ConflictResolution::Abort;
            m_conflictCv.notify_all();
        }
        m_workerThread.join(); // Cooperative wait until thread exits and partial files are removed
    }
    if (m_isOperating) {
        m_isOperating = false;
        m_operationProgress = 0.0;
        m_bytesTransferred = 0;
        m_totalBytes = 0;
        m_operationSpeedStr.clear();
        m_conflictDialogVisible = false;
        emit operationStateChanged();
        emit operationProgressChanged();
        emit conflictDialogVisibleChanged();
    }
}

bool FilesBridge::pasteItem(const QString& targetDir) {
    if (m_clipboardPaths.isEmpty()) return false;
    if (m_isOperating) {
        tinexus::log::warn("[files] Cannot paste: another operation is in progress");
        return false;
    }

    QString destDir = targetDir.isEmpty() ? m_currentPath : targetDir;
    std::vector<std::filesystem::path> srcPaths;
    for (const auto& cp : m_clipboardPaths) {
        QFileInfo srcInfo(cp);
        if (srcInfo.exists()) {
            srcPaths.push_back(srcInfo.absoluteFilePath().toStdString());
        }
    }
    if (srcPaths.empty()) return false;

    const std::filesystem::path destDirFs = destDir.toStdString();
    const bool isCut = m_clipboardIsCut;

    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        m_batchConflictPolicy = BatchConflictPolicy::AskEach;
        m_conflictResolved = false;
        m_conflictDialogVisible = false;
        m_applyToAll = false;
    }

    m_isOperating = true;
    m_operationProgress = 0.0;
    m_bytesTransferred = 0;
    m_totalBytes = 0;
    m_operationSpeedStr.clear();
    m_currentOperationName = isCut
        ? (srcPaths.size() > 1 ? QStringLiteral("Moving %1 items...").arg(srcPaths.size()) : QStringLiteral("Moving item..."))
        : (srcPaths.size() > 1 ? QStringLiteral("Copying %1 items...").arg(srcPaths.size()) : QStringLiteral("Copying item..."));
    emit operationStateChanged();
    emit operationProgressChanged();

    if (isCut) {
        m_clipboardPaths.clear();
        m_clipboardIsCut = false;
        emit clipboardChanged();
    }

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    // Launch background worker thread with cooperative std::stop_token
    m_workerThread = std::jthread([this, srcPaths, destDirFs, isCut](std::stop_token st) {
        auto progress_cb = [this](const CopyProgress& p) {
            // Marshalling to main UI thread
            QMetaObject::invokeMethod(this, [this, p]() {
                m_bytesTransferred = static_cast<qint64>(p.bytes_transferred);
                m_totalBytes = static_cast<qint64>(p.total_bytes);
                m_operationProgress = p.progress_fraction;

                if (p.bytes_per_sec >= 1024.0 * 1024.0 * 1024.0) {
                    m_operationSpeedStr = QStringLiteral("%1 GB/s").arg(p.bytes_per_sec / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
                } else if (p.bytes_per_sec >= 1024.0 * 1024.0) {
                    m_operationSpeedStr = QStringLiteral("%1 MB/s").arg(p.bytes_per_sec / (1024.0 * 1024.0), 0, 'f', 1);
                } else if (p.bytes_per_sec >= 1024.0) {
                    m_operationSpeedStr = QStringLiteral("%1 KB/s").arg(p.bytes_per_sec / 1024.0, 0, 'f', 1);
                } else {
                    m_operationSpeedStr = QStringLiteral("%1 B/s").arg(p.bytes_per_sec, 0, 'f', 0);
                }
                emit operationProgressChanged();
            }, Qt::QueuedConnection);
        };

        auto conflict_cb = [this](const ConflictInfo& info, std::stop_token token) -> ConflictResolution {
            std::unique_lock<std::mutex> lock(m_conflictMutex);

            // Fast-path for batch policy
            if (m_batchConflictPolicy == BatchConflictPolicy::SkipAll) {
                return ConflictResolution::Skip;
            }
            if (m_batchConflictPolicy == BatchConflictPolicy::ReplaceAll) {
                return ConflictResolution::Replace;
            }
            if (m_batchConflictPolicy == BatchConflictPolicy::KeepBothAll) {
                return ConflictResolution::KeepBoth;
            }

            m_conflictResolved = false;

            auto formatSize = [](uint64_t bytes) -> QString {
                if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
                if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
                if (bytes < 1024 * 1024 * 1024) return QStringLiteral("%1 MB").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
                return QStringLiteral("%1 GB").arg(double(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
            };

            auto formatTime = [](int64_t sec) -> QString {
                if (sec <= 0) return QStringLiteral("Unknown");
                QDateTime dt = QDateTime::fromSecsSinceEpoch(sec);
                return dt.toString(QStringLiteral("MMM d, yyyy h:mm AP"));
            };

            // Marshal to main GUI thread: zero direct QML mutation from worker thread
            QMetaObject::invokeMethod(this, [this, info, formatSize, formatTime]() {
                QVariantMap map;
                map[QStringLiteral("sourcePath")] = QString::fromStdString(info.source_path.string());
                map[QStringLiteral("destPath")] = QString::fromStdString(info.dest_path.string());
                map[QStringLiteral("fileName")] = QString::fromStdString(info.source_path.filename().string());
                map[QStringLiteral("isDir")] = info.is_directory;
                map[QStringLiteral("sourceSize")] = static_cast<qint64>(info.source_size);
                map[QStringLiteral("destSize")] = static_cast<qint64>(info.dest_size);
                map[QStringLiteral("sourceSizeStr")] = formatSize(info.source_size);
                map[QStringLiteral("destSizeStr")] = formatSize(info.dest_size);
                map[QStringLiteral("sourceMtimeStr")] = formatTime(info.source_mtime);
                map[QStringLiteral("destMtimeStr")] = formatTime(info.dest_mtime);
                map[QStringLiteral("isTypeMismatch")] = info.is_type_mismatch;
                map[QStringLiteral("destDirItemCount")] = static_cast<int>(info.dest_dir_item_count);
                map[QStringLiteral("destDirTotalSizeStr")] = formatSize(info.dest_dir_total_size);

                m_conflictDetails = map;
                m_conflictDialogVisible = true;
                emit conflictDetailsChanged();
                emit conflictDialogVisibleChanged();
            }, Qt::QueuedConnection);

            // Wait with C++20 stop_token awareness: unblocks immediately if operation is cancelled
            m_conflictCv.wait(lock, token, [this] {
                return m_conflictResolved;
            });

            if (token.stop_requested()) {
                return ConflictResolution::Abort;
            }

            return m_chosenResolution;
        };

        bool allSucceeded = true;
        std::string lastError;

        for (size_t i = 0; i < srcPaths.size(); ++i) {
            if (st.stop_requested()) {
                allSucceeded = false;
                break;
            }
            const auto& srcFs = srcPaths[i];
            OperationResult res;
            if (isCut) {
                res = FileOperations::move_path(srcFs, destDirFs, st, progress_cb, conflict_cb);
            } else {
                res = FileOperations::copy_path_streaming(srcFs, destDirFs, st, progress_cb, conflict_cb);
            }
            if (!res.success) {
                allSucceeded = false;
                lastError = res.error_message;
            }
        }

        // Completion dispatched to main UI thread
        QMetaObject::invokeMethod(this, [this, allSucceeded, lastError]() {
            m_isOperating = false;
            m_conflictDialogVisible = false;
            {
                std::lock_guard<std::mutex> lock(m_conflictMutex);
                m_batchConflictPolicy = BatchConflictPolicy::AskEach;
            }
            emit operationStateChanged();
            emit conflictDialogVisibleChanged();
            emit operationCompleted(allSucceeded, QString::fromStdString(lastError));
            refresh();
        }, Qt::QueuedConnection);
    });

    return true;
}

namespace {
QString archiveBaseName(const QString& fileName) {
    const QString lower = fileName.toLower();
    static const QStringList kCompound = {
        QStringLiteral(".tar.gz"), QStringLiteral(".tar.xz"),
        QStringLiteral(".tar.zst"), QStringLiteral(".tar.bz2")
    };
    for (const auto& ext : kCompound) {
        if (lower.endsWith(ext) && fileName.size() > ext.size()) {
            return fileName.left(fileName.size() - ext.size());
        }
    }
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    return (dot > 0) ? fileName.left(dot) : (fileName + QStringLiteral("_extracted"));
}

QString uniqueSiblingPath(const QString& dirPath, const QString& baseName, const QString& suffix) {
    QDir dir(dirPath);
    QString candidate = dir.filePath(baseName + suffix);
    int n = 1;
    while (QFileInfo::exists(candidate) && n < 1000) {
        candidate = dir.filePath(QStringLiteral("%1 (%2)%3").arg(baseName).arg(n).arg(suffix));
        ++n;
    }
    return candidate;
}

QString resolveExe(std::initializer_list<const char*> candidates) {
    for (const char* name : candidates) {
        const QString found = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!found.isEmpty()) return found;
        const QString usrBin = QStringLiteral("/usr/bin/") + QString::fromLatin1(name);
        if (QFileInfo::exists(usrBin)) return usrBin;
    }
    return {};
}
} // namespace

bool FilesBridge::isArchiveFile(const QString& path) const {
    const QString lower = path.toLower();
    return lower.endsWith(QStringLiteral(".zip")) ||
           lower.endsWith(QStringLiteral(".7z")) ||
           lower.endsWith(QStringLiteral(".tar")) ||
           lower.endsWith(QStringLiteral(".tar.gz")) ||
           lower.endsWith(QStringLiteral(".tgz")) ||
           lower.endsWith(QStringLiteral(".tar.xz")) ||
           lower.endsWith(QStringLiteral(".txz")) ||
           lower.endsWith(QStringLiteral(".tar.zst")) ||
           lower.endsWith(QStringLiteral(".tzst")) ||
           lower.endsWith(QStringLiteral(".tar.bz2")) ||
           lower.endsWith(QStringLiteral(".tbz2"));
}

bool FilesBridge::extractArchive(const QString& archivePath) {
    if (m_isOperating) return false;
    QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile() || !isArchiveFile(archivePath)) {
        emit operationCompleted(false, QStringLiteral("Unsupported or missing archive file."));
        return false;
    }

    const QString absArchive = fi.absoluteFilePath();
    const QString parentDir = fi.absolutePath();
    const QString destDir = uniqueSiblingPath(parentDir, archiveBaseName(fi.fileName()), QString());
    if (!QDir().mkpath(destDir)) {
        emit operationCompleted(false, QStringLiteral("Failed to create extraction directory."));
        return false;
    }

    m_isOperating = true;
    m_operationProgress = 0.0;
    m_bytesTransferred = 0;
    m_totalBytes = 0;
    m_operationSpeedStr.clear();
    m_currentOperationName = QStringLiteral("Extracting %1...").arg(fi.fileName());
    emit operationStateChanged();
    emit operationProgressChanged();

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    m_workerThread = std::jthread([this, absArchive, destDir](std::stop_token st) {
        bool ok = false;
        QString errMsg;
        const QString lower = absArchive.toLower();

        QString exe;
        QStringList args;
        if (lower.endsWith(QStringLiteral(".zip"))) {
            exe = resolveExe({"unzip"});
            if (!exe.isEmpty()) {
                args = {QStringLiteral("-o"), absArchive, QStringLiteral("-d"), destDir};
            } else {
                exe = resolveExe({"7z", "7zz"});
                if (!exe.isEmpty()) {
                    args = {QStringLiteral("x"), QStringLiteral("-y"), absArchive, QStringLiteral("-o") + destDir};
                }
            }
        } else if (lower.endsWith(QStringLiteral(".7z"))) {
            exe = resolveExe({"7z", "7zz"});
            if (!exe.isEmpty()) {
                args = {QStringLiteral("x"), QStringLiteral("-y"), absArchive, QStringLiteral("-o") + destDir};
            }
        } else {
            exe = resolveExe({"tar"});
            if (!exe.isEmpty()) {
                args = {QStringLiteral("-xf"), absArchive, QStringLiteral("-C"), destDir};
            }
        }

        if (exe.isEmpty()) {
            errMsg = QStringLiteral("Required open-source archive tool (unzip/7z/tar) not installed.");
        } else if (!st.stop_requested()) {
            QProcess proc;
            proc.start(exe, args);
            if (!proc.waitForStarted(5000)) {
                errMsg = QStringLiteral("Failed to start %1").arg(exe);
            } else {
                while (!proc.waitForFinished(100)) {
                    if (st.stop_requested()) {
                        proc.kill();
                        proc.waitForFinished(1000);
                        errMsg = QStringLiteral("Extraction cancelled.");
                        break;
                    }
                }
                if (errMsg.isEmpty()) {
                    if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
                        ok = true;
                    } else {
                        const QString stderrStr = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                        errMsg = stderrStr.isEmpty()
                            ? QStringLiteral("Extraction exited with code %1").arg(proc.exitCode())
                            : stderrStr;
                    }
                }
            }
        }

        if (!ok) {
            QDir(destDir).removeRecursively();
        }

        QMetaObject::invokeMethod(this, [this, ok, errMsg]() {
            m_isOperating = false;
            m_operationProgress = ok ? 1.0 : 0.0;
            m_currentOperationName.clear();
            emit operationProgressChanged();
            emit operationStateChanged();
            emit operationCompleted(ok, errMsg);
            refresh();
        }, Qt::QueuedConnection);
    });

    return true;
}

bool FilesBridge::compressItem(const QString& path) {
    if (path.trimmed().isEmpty()) return false;
    return compressToZip(QStringList{path});
}

bool FilesBridge::compressToZip(const QStringList& paths) {
    if (m_isOperating || paths.isEmpty()) return false;

    QString parentDir;
    QStringList relNames;
    for (const auto& rawPath : paths) {
        QFileInfo fi(rawPath);
        if (!fi.exists()) continue;
        if (parentDir.isEmpty()) {
            parentDir = fi.absolutePath();
        }
        if (fi.absolutePath() == parentDir) {
            relNames.append(fi.fileName());
        }
    }
    if (relNames.isEmpty() || parentDir.isEmpty()) {
        emit operationCompleted(false, QStringLiteral("No valid files selected to compress."));
        return false;
    }

    const QString stem = (relNames.size() == 1)
        ? QFileInfo(relNames.first()).completeBaseName()
        : QStringLiteral("Archive");
    const QString base = stem.isEmpty() ? QStringLiteral("Archive") : stem;
    const QString destZip = uniqueSiblingPath(parentDir, base, QStringLiteral(".zip"));

    m_isOperating = true;
    m_operationProgress = 0.0;
    m_bytesTransferred = 0;
    m_totalBytes = 0;
    m_operationSpeedStr.clear();
    m_currentOperationName = QStringLiteral("Compressing to %1...").arg(QFileInfo(destZip).fileName());
    emit operationStateChanged();
    emit operationProgressChanged();

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    m_workerThread = std::jthread([this, parentDir, relNames, destZip](std::stop_token st) {
        bool ok = false;
        QString errMsg;

        QString exe = resolveExe({"zip"});
        QStringList args;
        if (!exe.isEmpty()) {
            args = {QStringLiteral("-r"), QStringLiteral("-q"), destZip};
            args.append(relNames);
        } else {
            exe = resolveExe({"7z", "7zz"});
            if (!exe.isEmpty()) {
                args = {QStringLiteral("a"), QStringLiteral("-tzip"), QStringLiteral("-y"), destZip};
                args.append(relNames);
            }
        }

        if (exe.isEmpty()) {
            errMsg = QStringLiteral("Required open-source zip/7z tool not installed.");
        } else {
            QProcess proc;
            proc.setWorkingDirectory(parentDir);
            proc.start(exe, args);
            if (!proc.waitForStarted(5000)) {
                errMsg = QStringLiteral("Failed to start %1").arg(exe);
            } else {
                while (!proc.waitForFinished(100)) {
                    if (st.stop_requested()) {
                        proc.kill();
                        proc.waitForFinished(1000);
                        errMsg = QStringLiteral("Compression cancelled.");
                        break;
                    }
                }
                if (errMsg.isEmpty()) {
                    if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
                        ok = true;
                    } else {
                        const QString stderrStr = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                        errMsg = stderrStr.isEmpty()
                            ? QStringLiteral("Compression exited with code %1").arg(proc.exitCode())
                            : stderrStr;
                    }
                }
            }
        }

        if (!ok) {
            QFile::remove(destZip);
        }

        QMetaObject::invokeMethod(this, [this, ok, errMsg]() {
            m_isOperating = false;
            m_operationProgress = ok ? 1.0 : 0.0;
            m_currentOperationName.clear();
            emit operationProgressChanged();
            emit operationStateChanged();
            emit operationCompleted(ok, errMsg);
            refresh();
        }, Qt::QueuedConnection);
    });

    return true;
}

QVariantList FilesBridge::getFolderContents(const QString& folderPath) {
    QVariantList list;
    QDir dir(folderPath);
    if (!dir.exists()) return list;

    QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    const QString home = homePath();
    for (const auto& info : entries) {
        QVariantMap item;
        item[QStringLiteral("name")] = info.fileName();
        item[QStringLiteral("path")] = info.absoluteFilePath();
        item[QStringLiteral("isDir")] = info.isDir();
        QString iconKind;
        QString iconName;
        classify_file_icon(info, home, iconKind, iconName);
        item[QStringLiteral("iconKind")] = iconKind;
        item[QStringLiteral("iconName")] = iconName;
        list.append(item);
    }
    return list;
}

QVariantMap FilesBridge::getFileDetails(const QString& path) {
    QVariantMap map;
    QFileInfo fi(path);
    if (!fi.exists()) {
        map[QStringLiteral("name")] = QStringLiteral("No selection");
        map[QStringLiteral("isDir")] = false;
        map[QStringLiteral("kind")] = QStringLiteral("--");
        map[QStringLiteral("sizeStr")] = QStringLiteral("--");
        map[QStringLiteral("modified")] = QStringLiteral("--");
        return map;
    }

    map[QStringLiteral("name")] = fi.fileName();
    map[QStringLiteral("path")] = fi.absoluteFilePath();
    map[QStringLiteral("isDir")] = fi.isDir();
    map[QStringLiteral("extension")] = fi.suffix().toUpper();

    QString ext = fi.suffix().toLower();
    QString kind = QStringLiteral("Document");
    QString iconKind = QStringLiteral("file");

    if (fi.isDir()) {
        kind = QStringLiteral("Folder");
        iconKind = QStringLiteral("folder");
        QDir dir(path);
        int count = static_cast<int>(dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).count());
        map[QStringLiteral("sizeStr")] = QStringLiteral("%1 items").arg(count);
    } else {
        if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "svg") {
            kind = QStringLiteral("Image (%1)").arg(ext.toUpper());
            iconKind = QStringLiteral("image");
        } else if (ext == "mp4" || ext == "mkv" || ext == "mov") {
            kind = QStringLiteral("Video");
            iconKind = QStringLiteral("video");
        } else if (ext == "mp3" || ext == "wav" || ext == "flac") {
            kind = QStringLiteral("Audio");
            iconKind = QStringLiteral("audio");
        } else if (ext == "pdf") {
            kind = QStringLiteral("PDF Document");
            iconKind = QStringLiteral("pdf");
        } else if (ext == "cpp" || ext == "hpp" || ext == "py" || ext == "sh" || ext == "json") {
            kind = QStringLiteral("Source Code");
            iconKind = QStringLiteral("code");
        } else if (ext == "zip" || ext == "tar" || ext == "gz") {
            kind = QStringLiteral("Archive");
            iconKind = QStringLiteral("archive");
        }

        qint64 bytes = fi.size();
        if (bytes < 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
        else if (bytes < 1024 * 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
        else if (bytes < 1024 * 1024 * 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
        else map[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    }

    QString iconName;
    classify_file_icon(fi, homePath(), iconKind, iconName);
    map[QStringLiteral("kind")] = kind;
    map[QStringLiteral("iconKind")] = iconKind;
    map[QStringLiteral("iconName")] = iconName;
    map[QStringLiteral("modified")] = fi.lastModified().toString(QStringLiteral("MMM d, yyyy h:mm AP"));
    map[QStringLiteral("created")] = fi.birthTime().isValid() ? fi.birthTime().toString(QStringLiteral("MMM d, yyyy h:mm AP")) : fi.lastModified().toString(QStringLiteral("MMM d, yyyy h:mm AP"));
    map[QStringLiteral("owner")] = fi.owner().isEmpty() ? QStringLiteral("user") : fi.owner();
    map[QStringLiteral("group")] = fi.group().isEmpty() ? QStringLiteral("user") : fi.group();
    map[QStringLiteral("fullPath")] = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();

    QFile::Permissions p = fi.permissions();
    QString permStr;
    permStr += (fi.isDir() ? "d" : "-");
    permStr += (p & QFile::ReadOwner) ? "r" : "-";
    permStr += (p & QFile::WriteOwner) ? "w" : "-";
    permStr += (p & QFile::ExeOwner) ? "x" : "-";
    permStr += (p & QFile::ReadGroup) ? "r" : "-";
    permStr += (p & QFile::WriteGroup) ? "w" : "-";
    permStr += (p & QFile::ExeGroup) ? "x" : "-";
    permStr += (p & QFile::ReadOther) ? "r" : "-";
    permStr += (p & QFile::WriteOther) ? "w" : "-";
    permStr += (p & QFile::ExeOther) ? "x" : "-";
    map[QStringLiteral("permissions")] = permStr;

    return map;
}

} // namespace tinexus::files

// ============================================================================
// Phase 1 additions
// ============================================================================
namespace tinexus::files {

void FilesBridge::sortBy(const QString& column, bool ascending) {
    const QString col = column.toLower();
    // QML caller already computes the correct ascending value:
    //   bridge.sortColumn !== col ? true : !bridge.sortAscending
    // So we just apply what we're told directly.
    m_sortColumn    = col;
    m_sortAscending = ascending;
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.sortColumn = m_sortColumn;
        active.sortAscending = m_sortAscending;
    }

    tinexus::log::info("[files] sortBy column='{}' ascending={}",
                       col.toStdString(), ascending);

    // Re-sort in-place without hitting the filesystem again
    std::stable_sort(m_fileList.begin(), m_fileList.end(),
        [this](const QVariant& a, const QVariant& b) -> bool {
            const QVariantMap ma = a.toMap();
            const QVariantMap mb = b.toMap();

            bool aDir = ma[QStringLiteral("isDir")].toBool();
            bool bDir = mb[QStringLiteral("isDir")].toBool();
            if (aDir != bDir) return aDir;

            bool result = false;
            if (m_sortColumn == QStringLiteral("name")) {
                result = ma[QStringLiteral("name")].toString().compare(
                             mb[QStringLiteral("name")].toString(),
                             Qt::CaseInsensitive) < 0;
            } else if (m_sortColumn == QStringLiteral("modified")) {
                result = ma[QStringLiteral("modified")].toString() <
                         mb[QStringLiteral("modified")].toString();
            } else if (m_sortColumn == QStringLiteral("size")) {
                result = ma[QStringLiteral("sizeStr")].toString() <
                         mb[QStringLiteral("sizeStr")].toString();
            } else if (m_sortColumn == QStringLiteral("kind")) {
                const QString& ika = ma[QStringLiteral("iconKind")].toString();
                const QString& ikb = mb[QStringLiteral("iconKind")].toString();
                if (ika != ikb) result = ika < ikb;
                else result = ma[QStringLiteral("name")].toString().compare(
                                  mb[QStringLiteral("name")].toString(),
                                  Qt::CaseInsensitive) < 0;
            }
            return m_sortAscending ? result : !result;
        });

    emit sortChanged();
    emit fileListChanged();
    if (m_viewMode == 2) rebuildColumnsData();
}

void FilesBridge::setTagOnItem(const QString& path, const QString& tagName) {
    if (path.isEmpty()) return;

    try {
        if (tagName.isEmpty()) {
            TagManager::instance().remove_tag(
                std::filesystem::path(path.toStdString()));
            tinexus::log::info("[files] Removed tag from '{}'", path.toStdString());
        } else {
            TagManager::instance().set_tag(
                std::filesystem::path(path.toStdString()),
                tagName.toStdString());
            tinexus::log::info("[files] Set tag '{}' on '{}'",
                               tagName.toStdString(), path.toStdString());
        }
    } catch (const std::exception& e) {
        tinexus::log::error("[files] setTagOnItem exception: {}", e.what());
    }

    // Patch the tag field in-place inside m_fileList so model is consistent
    // without requiring a full loadDirectory() re-scan.
    for (int i = 0; i < m_fileList.size(); ++i) {
        QVariantMap entry = m_fileList[i].toMap();
        if (entry[QStringLiteral("path")].toString() == path) {
            entry[QStringLiteral("tag")] = tagName;
            m_fileList[i] = entry;
            break;
        }
    }

    if (m_isSearching) {
        for (int i = 0; i < m_searchResults.size(); ++i) {
            QVariantMap entry = m_searchResults[i].toMap();
            if (entry[QStringLiteral("path")].toString() == path) {
                entry[QStringLiteral("tag")] = tagName;
                m_searchResults[i] = entry;
                break;
            }
        }
    }

    // Increment revision BEFORE emitting so QML sees new value in same frame
    ++m_tagRevision;
    emit tagDataChanged();
    emit fileListChanged();
}

QString FilesBridge::getTagForItem(const QString& path) const {
    if (path.isEmpty()) return QString();
    try {
        auto tag = TagManager::instance().get_tag(
            std::filesystem::path(path.toStdString()));
        if (tag.has_value()) {
            return QString::fromStdString(tag.value());
        }
    } catch (...) {}
    return QString();
}

void FilesBridge::setSearchQuery(const QString& q) {
    if (m_searchQuery != q) {
        startSearch(q, true);
    }
}

void FilesBridge::clearSearch() {
    m_searchGeneration++;
    if (m_searchThread.joinable()) {
        m_searchThread.request_stop();
        m_searchThread.join();
    }
    if (m_isSearching || !m_searchResults.isEmpty() || !m_searchQuery.isEmpty()) {
        m_isSearching = false;
        m_searchFinished = true;
        m_searchQuery.clear();
        m_searchResults.clear();
        emit searchStateChanged();
        emit searchQueryChanged();
        emit searchResultsChanged();
        emit searchFinishedChanged();
        emit fileListChanged();
        rebuildColumnsData();
    }
}

void FilesBridge::startSearch(const QString& query, bool recursive) {
    // 1. Cancel and join any ongoing search thread
    m_searchGeneration++;
    if (m_searchThread.joinable()) {
        m_searchThread.request_stop();
        m_searchThread.join();
    }

    QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        clearSearch();
        return;
    }

    uint64_t currentGen = m_searchGeneration;
    m_isSearching = true;
    m_searchFinished = false;
    m_searchQuery = query;
    m_searchResults.clear();
    emit searchStateChanged();
    emit searchQueryChanged();
    emit searchResultsChanged();
    emit searchFinishedChanged();
    emit fileListChanged();
    rebuildColumnsData();

    QString searchDir = m_currentPath;

    // 2. Launch background search worker with cooperative stop_token
    const bool includeHidden = m_showHiddenFiles || isInTrash();
    m_searchThread = std::jthread([this, currentGen, trimmed, searchDir, recursive, includeHidden](std::stop_token st) {
        std::filesystem::path searchPath(searchDir.toStdString());
        std::error_code ec;
        if (!std::filesystem::exists(searchPath, ec) || !std::filesystem::is_directory(searchPath, ec)) {
            QMetaObject::invokeMethod(this, [this, currentGen]() {
                if (m_searchGeneration != currentGen) return;
                m_searchFinished = true;
                emit searchFinishedChanged();
                emit searchFinished(0);
            }, Qt::QueuedConnection);
            return;
        }

        QVariantList batch;
        int totalFound = 0;

        auto shouldSkipDir = [includeHidden](const std::string& name) -> bool {
            if (name == ".cache" || name == ".git" || name == "node_modules" || name == "__pycache__") {
                return true;
            }
            if (!includeHidden && !name.empty() && name[0] == '.') {
                return true;
            }
            return false;
        };

        auto processEntry = [&](const std::filesystem::directory_entry& entry) {
            if (st.stop_requested()) return false;

            std::string filenameStr = entry.path().filename().string();
            if (filenameStr == "." || filenameStr == "..") return true;
            if (!includeHidden && !filenameStr.empty() && filenameStr[0] == '.') return true;

            QString fileName = QString::fromStdString(filenameStr);
            std::filesystem::path rel = entry.path().lexically_relative(searchPath);
            QString relPathStr = QString::fromStdString(rel.empty() ? filenameStr : rel.string());

            bool matches = fileName.contains(trimmed, Qt::CaseInsensitive) ||
                           relPathStr.contains(trimmed, Qt::CaseInsensitive);

            if (matches) {
                QVariantMap item;
                item[QStringLiteral("name")] = fileName;
                item[QStringLiteral("relativePath")] = relPathStr;
                item[QStringLiteral("path")] = QString::fromStdString(entry.path().string());
                const bool isDir = entry.is_directory(ec);
                item[QStringLiteral("isDir")] = isDir;
                item[QStringLiteral("isSymLink")] = entry.is_symlink(ec);
                item[QStringLiteral("isHidden")] = fileName.startsWith('.');

                if (isDir) {
                    item[QStringLiteral("sizeStr")] = QStringLiteral("Folder");
                } else {
                    auto bytes = entry.file_size(ec);
                    if (ec) bytes = 0;
                    if (bytes < 1024) {
                        item[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
                    } else if (bytes < 1024 * 1024) {
                        item[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
                    } else if (bytes < 1024 * 1024 * 1024) {
                        item[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
                    } else {
                        item[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
                    }
                }

                // Date modified
                QFileInfo qfi(QString::fromStdString(entry.path().string()));
                item[QStringLiteral("modified")] = qfi.lastModified().toString(QStringLiteral("MMM d, yyyy h:mm AP"));

                // Icon kind
                QString ext = qfi.suffix().toLower();
                QString iconKind = QStringLiteral("file");
                if (isDir) {
                    iconKind = QStringLiteral("folder");
                } else if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "svg" || ext == "bmp") {
                    iconKind = QStringLiteral("image");
                } else if (ext == "mp4" || ext == "mkv" || ext == "mov" || ext == "avi") {
                    iconKind = QStringLiteral("video");
                } else if (ext == "mp3" || ext == "wav" || ext == "flac" || ext == "ogg") {
                    iconKind = QStringLiteral("audio");
                } else if (ext == "pdf") {
                    iconKind = QStringLiteral("pdf");
                } else if (ext == "txt" || ext == "md" || ext == "log" || ext == "cpp" || ext == "hpp" || ext == "py" || ext == "sh" || ext == "json") {
                    iconKind = QStringLiteral("code");
                } else if (ext == "zip" || ext == "tar" || ext == "gz" || ext == "xz" || ext == "7z") {
                    iconKind = QStringLiteral("archive");
                }
                item[QStringLiteral("iconKind")] = iconKind;

                // Tag
                try {
                    auto tag = TagManager::instance().get_tag(entry.path());
                    item[QStringLiteral("tag")] = tag.has_value() ? QString::fromStdString(tag.value()) : QString();
                } catch (...) {
                    item[QStringLiteral("tag")] = QString();
                }

                batch.append(item);
                totalFound++;

                const int flushThreshold = (totalFound <= 8) ? 1 : 12;
                if (batch.size() >= flushThreshold) {
                    QMetaObject::invokeMethod(this, [this, currentGen, b = std::move(batch)]() {
                        if (m_searchGeneration != currentGen || !m_isSearching) return;
                        m_searchResults.append(b);
                        emit searchResultsChanged();
                        emit fileListChanged();
                        rebuildColumnsData();
                    }, Qt::QueuedConnection);
                    batch.clear();
                }
            }
            return true;
        };

        if (recursive) {
            auto it = std::filesystem::recursive_directory_iterator(
                searchPath,
                std::filesystem::directory_options::skip_permission_denied,
                ec);
            auto end = std::filesystem::recursive_directory_iterator();
            while (!ec && it != end && !st.stop_requested()) {
                const auto& entry = *it;
                if (entry.is_directory(ec) && shouldSkipDir(entry.path().filename().string())) {
                    it.disable_recursion_pending();
                    it.increment(ec);
                    continue;
                }
                if (!processEntry(entry)) break;
                if (totalFound >= 400) break;
                it.increment(ec);
            }
        } else {
            auto it = std::filesystem::directory_iterator(
                searchPath,
                std::filesystem::directory_options::skip_permission_denied,
                ec);
            auto end = std::filesystem::directory_iterator();
            while (!ec && it != end && !st.stop_requested()) {
                const auto& entry = *it;
                if (!processEntry(entry)) break;
                it.increment(ec);
            }
        }

        // Post any remaining items and mark search finished
        QMetaObject::invokeMethod(this, [this, currentGen, b = std::move(batch), totalFound]() {
            if (m_searchGeneration != currentGen || !m_isSearching) return;
            if (!b.isEmpty()) {
                m_searchResults.append(b);
            }
            m_searchFinished = true;
            emit searchFinishedChanged();
            emit searchFinished(totalFound);
            emit searchResultsChanged();
            emit fileListChanged();
            rebuildColumnsData();
        }, Qt::QueuedConnection);
    });
}

bool FilesBridge::navigateToPath(const QString& rawPath) {
    QString p = rawPath.trimmed();
    if (p.isEmpty()) return false;

    // 1. Tilde expansion
    if (p == QStringLiteral("~") || p.startsWith(QStringLiteral("~/"))) {
        QString home = homePath();
        if (p == QStringLiteral("~")) {
            p = home;
        } else {
            p = home + p.mid(1);
        }
    }

    // 2. Relative path resolution
    QFileInfo checkFi(p);
    if (checkFi.isRelative()) {
        p = QDir(m_currentPath).filePath(p);
    }
    p = QDir::cleanPath(p);

    // 3. Existence check
    QFileInfo fi(p);
    if (!fi.exists()) {
        tinexus::log::warn("[files] navigateToPath: path does not exist '{}'", p.toStdString());
        m_addressError = QStringLiteral("Location not found: %1").arg(p);
        emit addressErrorChanged();
        return false;
    }

    clearAddressError();

    // 4. Navigate
    if (fi.isDir()) {
        cd(fi.canonicalFilePath());
        return true;
    } else if (fi.isFile()) {
        cd(fi.dir().canonicalPath());
        selectItem(fi.canonicalFilePath());
        return true;
    }

    cd(fi.canonicalFilePath());
    return true;
}

void FilesBridge::clearAddressError() {
    if (!m_addressError.isEmpty()) {
        m_addressError.clear();
        emit addressErrorChanged();
    }
}

void FilesBridge::setPreviewVisible(bool visible) {
    if (m_previewVisible != visible) {
        m_previewVisible = visible;
        emit previewVisibleChanged();
    }
}

void FilesBridge::togglePreview() {
    setPreviewVisible(!m_previewVisible);
}

QVariantMap FilesBridge::getOpenWithApps(const QString& path) {
    QVariantMap result;
    QFileInfo fi(path);
    QMimeDatabase mimeDb;
    const QMimeType mime = mimeDb.mimeTypeForFile(fi);
    const QString mimeName = mime.name().isEmpty() ? QStringLiteral("application/octet-stream") : mime.name();

    QString defaultDesktopFile;
    {
        QProcess proc;
        proc.start(QStringLiteral("gio"), {QStringLiteral("mime"), mimeName});
        if (proc.waitForFinished(120)) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            const int idx = out.indexOf(QLatin1Char(':'));
            if (idx >= 0) {
                const QString firstLine = out.left(out.indexOf(QLatin1Char('\n'), idx));
                const QString cand = firstLine.mid(idx + 1).trimmed();
                if (cand.endsWith(QStringLiteral(".desktop"))) {
                    defaultDesktopFile = cand;
                }
            }
        }
    }

    auto toMap = [&](const tinexus::common::DesktopEntryInfo& e) -> QVariantMap {
        QVariantMap m;
        const QString dFile = QString::fromStdString(e.desktop_file_name);
        const bool isDef = !defaultDesktopFile.isEmpty() &&
                           dFile.compare(defaultDesktopFile, Qt::CaseInsensitive) == 0;
        m[QStringLiteral("desktopId")] = QString::fromStdString(e.desktop_id);
        m[QStringLiteral("desktopFile")] = dFile;
        m[QStringLiteral("name")] = QString::fromStdString(e.name);
        m[QStringLiteral("exec")] = QString::fromStdString(e.exec);
        m[QStringLiteral("icon")] = QString::fromStdString(e.icon);
        m[QStringLiteral("isDefault")] = isDef;
        return m;
    };

    QVariantList recommended;
    std::set<std::string> recIds;
    const auto recEntries = tinexus::common::DesktopEntryResolver::instance().list_apps_for_mime(mimeName.toStdString());
    for (const auto& e : recEntries) {
        recIds.insert(e.desktop_id);
        QVariantMap m = toMap(e);
        if (m[QStringLiteral("isDefault")].toBool()) {
            recommended.prepend(m);
        } else {
            recommended.append(m);
        }
    }

    QVariantList otherApps;
    const auto allEntries = tinexus::common::DesktopEntryResolver::instance().list_visible_apps();
    for (const auto& e : allEntries) {
        if (recIds.contains(e.desktop_id)) continue;
        otherApps.append(toMap(e));
    }

    result[QStringLiteral("mimeType")] = mimeName;
    result[QStringLiteral("defaultDesktopFile")] = defaultDesktopFile;
    result[QStringLiteral("recommended")] = recommended;
    result[QStringLiteral("otherApps")] = otherApps;
    return result;
}

bool FilesBridge::openWithApp(const QString& path, const QString& execCmd,
                              const QString& desktopFile, bool setAsDefault) {
    if (path.isEmpty() || execCmd.isEmpty()) return false;

    if (setAsDefault && !desktopFile.isEmpty()) {
        QMimeDatabase mimeDb;
        const QString mimeName = mimeDb.mimeTypeForFile(QFileInfo(path)).name();
        if (!mimeName.isEmpty()) {
            QProcess::startDetached(QStringLiteral("xdg-mime"), {QStringLiteral("default"), desktopFile, mimeName});
        }
    }

    QStringList args = QProcess::splitCommand(execCmd);
    if (args.isEmpty()) return false;
    const QString prog = args.takeFirst();
    args.append(path);
    return QProcess::startDetached(prog, args);
}

QVariantList FilesBridge::tabs() const {
    QVariantList list;
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        const auto& t = m_tabs[static_cast<size_t>(i)];
        QVariantMap map;
        map[QStringLiteral("id")] = t.id;
        map[QStringLiteral("index")] = i;
        map[QStringLiteral("title")] = t.title;
        map[QStringLiteral("path")] = t.currentPath;
        map[QStringLiteral("viewMode")] = t.viewMode;
        map[QStringLiteral("isActive")] = (i == m_activeTabIndex);
        list.append(map);
    }
    return list;
}

int FilesBridge::createTab(const QString& path) {
    // 1. Save active tab state
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.currentPath = m_currentPath;
        active.history = m_history;
        active.historyIndex = m_historyIndex;
        active.viewMode = m_viewMode;
        active.selectedPaths = m_selectedPaths;
        active.sortColumn = m_sortColumn;
        active.sortAscending = m_sortAscending;
    }

    QString target = path;
    if (target.isEmpty() || !QDir(target).exists()) {
        target = m_currentPath.isEmpty() ? homePath() : m_currentPath;
    }

    TabInfo tab;
    tab.id = ++m_nextTabId;
    tab.currentPath = target;
    tab.title = QFileInfo(target).fileName();
    if (tab.title.isEmpty() || target == "/") tab.title = QStringLiteral("Root");
    tab.viewMode = m_viewMode;
    tab.sortColumn = m_sortColumn;
    tab.sortAscending = m_sortAscending;
    tab.selectedPaths.clear();

    m_tabs.push_back(tab);
    int newIndex = static_cast<int>(m_tabs.size()) - 1;
    m_activeTabIndex = newIndex;

    m_history.clear();
    m_historyIndex = -1;
    m_selectedPaths.clear();
    loadDirectory(target, true);

    emit tabsChanged();
    emit activeTabIndexChanged();
    emit selectedPathsChanged();
    emit selectedPathChanged();
    return newIndex;
}

void FilesBridge::switchTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size()) || index == m_activeTabIndex) {
        return;
    }

    // 1. Save state of current tab
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.currentPath = m_currentPath;
        active.history = m_history;
        active.historyIndex = m_historyIndex;
        active.viewMode = m_viewMode;
        active.selectedPaths = m_selectedPaths;
        active.sortColumn = m_sortColumn;
        active.sortAscending = m_sortAscending;
    }

    // 2. Switch
    m_activeTabIndex = index;
    const auto& nextTab = m_tabs[static_cast<size_t>(index)];
    m_viewMode = nextTab.viewMode;
    m_selectedPaths = nextTab.selectedPaths;
    m_sortColumn = nextTab.sortColumn;
    m_sortAscending = nextTab.sortAscending;
    m_history = nextTab.history;
    m_historyIndex = nextTab.historyIndex;

    loadDirectory(nextTab.currentPath, false);

    emit tabsChanged();
    emit activeTabIndexChanged();
    emit viewModeChanged();
    emit sortChanged();
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

bool FilesBridge::closeTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) {
        return false;
    }

    if (m_tabs.size() == 1) {
        // Single tab left, reset to home
        loadDirectory(homePath(), true);
        m_tabs[0].currentPath = m_currentPath;
        m_tabs[0].title = currentDirName();
        m_tabs[0].history = m_history;
        m_tabs[0].historyIndex = m_historyIndex;
        m_tabs[0].selectedPaths = m_selectedPaths;
        emit tabsChanged();
        return true;
    }

    bool wasActive = (index == m_activeTabIndex);
    m_tabs.erase(m_tabs.begin() + index);

    if (wasActive) {
        if (m_activeTabIndex >= static_cast<int>(m_tabs.size())) {
            m_activeTabIndex = static_cast<int>(m_tabs.size()) - 1;
        }
        const auto& nextTab = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        m_viewMode = nextTab.viewMode;
        m_selectedPaths = nextTab.selectedPaths;
        m_sortColumn = nextTab.sortColumn;
        m_sortAscending = nextTab.sortAscending;
        m_history = nextTab.history;
        m_historyIndex = nextTab.historyIndex;
        loadDirectory(nextTab.currentPath, false);
        emit viewModeChanged();
        emit sortChanged();
        emit selectedPathsChanged();
        emit selectedPathChanged();
    } else if (m_activeTabIndex > index) {
        m_activeTabIndex--;
    }

    emit tabsChanged();
    emit activeTabIndexChanged();
    return true;
}

void FilesBridge::duplicateTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
    createTab(m_tabs[static_cast<size_t>(index)].currentPath);
}

// ============================================================================
// Phase 6: inotify Live File Watcher Implementation
// ============================================================================
void FilesBridge::watchDirectory(const QString& path) {
    if (m_inotifyFd < 0 || path.isEmpty()) return;
    unwatchDirectory();

    QByteArray p = path.toUtf8();
    m_watchDescriptor = inotify_add_watch(m_inotifyFd, p.constData(),
        IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_MODIFY | IN_ATTRIB);
    if (m_watchDescriptor < 0) {
        tinexus::log::warn("[files] Failed to add inotify watch on: {}", path.toStdString());
    } else {
        tinexus::log::info("[files] inotify watching: {} (wd={})", path.toStdString(), m_watchDescriptor);
    }
}

void FilesBridge::unwatchDirectory() {
    if (m_inotifyFd >= 0 && m_watchDescriptor >= 0) {
        inotify_rm_watch(m_inotifyFd, m_watchDescriptor);
        m_watchDescriptor = -1;
    }
}

void FilesBridge::onInotifyEvent() {
    if (m_inotifyFd < 0) return;

    alignas(struct inotify_event) char buffer[4096];
    ssize_t len = ::read(m_inotifyFd, buffer, sizeof(buffer));
    if (len <= 0) return;

    bool modifiedList = false;
    const struct inotify_event* event = nullptr;

    for (char* ptr = buffer; ptr < buffer + len;
         ptr += sizeof(struct inotify_event) + event->len) {
        event = reinterpret_cast<const struct inotify_event*>(ptr);

        if (event->len == 0) continue;
        QString name = QString::fromUtf8(event->name);
        if (name.isEmpty() || name == "." || name == ".." || name.endsWith(".tmp")) continue;

        QString fullPath = m_currentPath + "/" + name;
        QFileInfo fi(fullPath);

        if ((event->mask & IN_CREATE) || (event->mask & IN_MOVED_TO)) {
            bool alreadyExists = false;
            for (const auto& item : m_fileList) {
                if (item.toMap()[QStringLiteral("name")].toString() == name) {
                    alreadyExists = true;
                    break;
                }
            }
            if (!alreadyExists && fi.exists()) {
                QVariantMap item;
                item[QStringLiteral("name")] = fi.fileName();
                item[QStringLiteral("path")] = fi.absoluteFilePath();
                item[QStringLiteral("isDir")] = fi.isDir();
                item[QStringLiteral("isSymLink")] = fi.isSymLink();
                item[QStringLiteral("isHidden")] = fi.isHidden();

                if (fi.isDir()) {
                    QDir subDir(fi.absoluteFilePath());
                    int count = static_cast<int>(subDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).count());
                    item[QStringLiteral("sizeStr")] = QStringLiteral("%1 items").arg(count);
                    item[QStringLiteral("iconKind")] = QStringLiteral("folder");
                } else {
                    qint64 bytes = fi.size();
                    if (bytes < 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
                    else if (bytes < 1024 * 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
                    else if (bytes < 1024 * 1024 * 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
                    else item[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);

                    QString ext = fi.suffix().toLower();
                    QString iconKind = QStringLiteral("file");
                    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "svg") iconKind = QStringLiteral("image");
                    else if (ext == "mp4" || ext == "mkv" || ext == "mov") iconKind = QStringLiteral("video");
                    else if (ext == "mp3" || ext == "wav" || ext == "flac") iconKind = QStringLiteral("audio");
                    else if (ext == "pdf") iconKind = QStringLiteral("pdf");
                    else if (ext == "txt" || ext == "md" || ext == "cpp" || ext == "hpp" || ext == "py") iconKind = QStringLiteral("code");
                    else if (ext == "zip" || ext == "tar" || ext == "gz") iconKind = QStringLiteral("archive");
                    item[QStringLiteral("iconKind")] = iconKind;
                }

                item[QStringLiteral("modified")] = fi.lastModified().toString(QStringLiteral("MMM d, yyyy h:mm AP"));

                try {
                    auto tag = TagManager::instance().get_tag(std::filesystem::path(fi.absoluteFilePath().toStdString()));
                    item[QStringLiteral("tag")] = tag.has_value() ? QString::fromStdString(tag.value()) : QString();
                } catch (...) {
                    item[QStringLiteral("tag")] = QString();
                }

                m_fileList.append(item);
                modifiedList = true;
            }
        } else if ((event->mask & IN_DELETE) || (event->mask & IN_MOVED_FROM)) {
            for (int i = 0; i < m_fileList.size(); ++i) {
                if (m_fileList[i].toMap()[QStringLiteral("name")].toString() == name) {
                    m_fileList.removeAt(i);
                    modifiedList = true;
                    break;
                }
            }
            if (m_selectedPaths.contains(fullPath)) {
                m_selectedPaths.removeAll(fullPath);
                if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
                    m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
                }
                emit selectedPathsChanged();
                emit selectedPathChanged();
            }
        } else if ((event->mask & IN_MODIFY) || (event->mask & IN_ATTRIB)) {
            for (int i = 0; i < m_fileList.size(); ++i) {
                QVariantMap item = m_fileList[i].toMap();
                if (item[QStringLiteral("name")].toString() == name) {
                    if (fi.exists()) {
                        qint64 bytes = fi.size();
                        if (bytes < 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
                        else if (bytes < 1024 * 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
                        else if (bytes < 1024 * 1024 * 1024) item[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
                        else item[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
                        item[QStringLiteral("modified")] = fi.lastModified().toString(QStringLiteral("MMM d, yyyy h:mm AP"));
                        m_fileList[i] = item;
                        modifiedList = true;
                    }
                    break;
                }
            }
        }
    }

    if (modifiedList) {
        sortBy(m_sortColumn, m_sortAscending);
    }
}

} // namespace tinexus::files

#include "moc_FilesBridge.cpp"
