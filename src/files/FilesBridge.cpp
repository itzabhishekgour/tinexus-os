// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesBridge.cpp â€” Qt6 Bridge for tinexus-files with Real Filesystem Backend
// ============================================================================
#include "FilesBridge.hpp"
#include "VolumeFilter.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/AppId.hpp>
#include <common/DBusNames.hpp>
#include <common/DesktopEntryFilter.hpp>
#include <common/DesktopEntryResolver.hpp>
#include <common/RestoreClient.hpp>
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ipcd/protocol/display_protocol.hpp>
#include <ipcd/protocol/header.hpp>
#include <files/TagManager.hpp>
#include <files/trash_manager.hpp>
#include <files/file_operations.hpp>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QMimeDatabase>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QStorageInfo>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QXmlStreamReader>
#include <QtDBus/QDBusConnection>
#include <QtGui/QClipboard>
#include <QtGui/QDrag>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <algorithm>
#include <filesystem>
#include <set>

namespace tinexus::files {

namespace {
QString format_size_str(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    if (bytes < 1024 * 1024 * 1024) return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

void notify_app_launch_started_ipc(const QString& desktopIdOrFile) {
    if (desktopIdOrFile.isEmpty() || qEnvironmentVariableIsSet("TINEXUS_NO_DETACHED_LAUNCH")) {
        return;
    }
    QString id = desktopIdOrFile.trimmed();
    if (id.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
        id.chop(8);
    }
    if (id.isEmpty()) return;

    const std::string sockPath = tinexus::common::RuntimePaths::get_ipc_socket_path();
    if (sockPath.empty() || sockPath.size() >= sizeof(sockaddr_un::sun_path)) return;

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return;

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return;
    }

    using tinexus::ipcd::protocol::AppLaunchStartedPayload;
    using tinexus::ipcd::protocol::DisplayMessageType;
    using tinexus::ipcd::protocol::Header;
    using tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    using tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;

    AppLaunchStartedPayload pld{};
    const QByteArray utf8 = id.toUtf8();
    std::strncpy(pld.app_id, utf8.constData(), sizeof(pld.app_id) - 1);

    Header hdr{};
    hdr.magic = TINEXUS_IPC_MAGIC;
    hdr.version = TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(DisplayMessageType::APP_LAUNCH_STARTED);
    hdr.flags = 0;
    hdr.sequence_id = 1;
    hdr.payload_len = static_cast<uint32_t>(sizeof(pld));
    hdr.checksum = 0;

    uint8_t buf[sizeof(Header) + sizeof(AppLaunchStartedPayload)];
    std::memcpy(buf, &hdr, sizeof(Header));
    std::memcpy(buf + sizeof(Header), &pld, sizeof(AppLaunchStartedPayload));
    (void)::send(fd, buf, sizeof(buf), MSG_NOSIGNAL | MSG_DONTWAIT);
    ::close(fd);
}

bool desktop_file_is_application(const QString& path, QString* launchIdOut = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    bool inDesktopEntry = false;
    bool isApp = false;
    QString startupWmClass;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inDesktopEntry = (line == QStringLiteral("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) continue;
        if (line.startsWith(QStringLiteral("Type="))) {
            isApp = (line.mid(5).trimmed() == QStringLiteral("Application"));
        } else if (line.startsWith(QStringLiteral("StartupWMClass="))) {
            startupWmClass = line.mid(15).trimmed();
        }
    }
    if (isApp && launchIdOut) {
        *launchIdOut = QFileInfo(path).fileName();
    }
    (void)startupWmClass;
    return isApp;
}

QString folder_views_config_path() {
    QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (cfg.isEmpty()) {
        QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty()) home = QDir::homePath();
        cfg = home + QStringLiteral("/.config");
    }
    return cfg + QStringLiteral("/tinexus/files_folder_views.json");
}

QString favorites_config_path() {
    QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (cfg.isEmpty()) {
        QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty()) home = QDir::homePath();
        cfg = home + QStringLiteral("/.config");
    }
    return cfg + QStringLiteral("/tinexus/files_favorites.json");
}

QString sidebar_ui_state_path() {
    QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (cfg.isEmpty()) {
        QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty()) home = QDir::homePath();
        cfg = home + QStringLiteral("/.config");
    }
    return cfg + QStringLiteral("/tinexus/files_ui_state.json");
}

QString xdg_config_home_dir() {
    QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (cfg.isEmpty()) {
        QString home = qEnvironmentVariable("HOME");
        if (home.isEmpty()) home = QDir::homePath();
        cfg = home + QStringLiteral("/.config");
    }
    return cfg;
}

bool atomic_write_bytes(const QString& targetFile, const QByteArray& bytes, mode_t mode = 0600) {
    const QString parentDir = QFileInfo(targetFile).absolutePath();
    if (!QDir().mkpath(parentDir)) return false;
    const QByteArray finalPath = QFile::encodeName(targetFile);
    QByteArray tmpl = finalPath + ".tmp.XXXXXX";
    const int fd = ::mkostemp(tmpl.data(), O_CLOEXEC);
    if (fd < 0) return false;
    ::fchmod(fd, mode);
    qsizetype written = 0;
    while (written < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.constData() + written, static_cast<size_t>(bytes.size() - written));
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(tmpl.constData());
            return false;
        }
        written += n;
    }
    if (::fsync(fd) != 0) {
        ::close(fd);
        ::unlink(tmpl.constData());
        return false;
    }
    if (::close(fd) != 0) {
        ::unlink(tmpl.constData());
        return false;
    }
    if (::rename(tmpl.constData(), finalPath.constData()) != 0) {
        ::unlink(tmpl.constData());
        return false;
    }
    const int dfd = ::open(QFile::encodeName(parentDir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
    return true;
}

int rename_noreplace_native(const QByteArray& src, const QByteArray& dst) noexcept {
#ifdef SYS_renameat2
    if (::syscall(SYS_renameat2, AT_FDCWD, src.constData(), AT_FDCWD, dst.constData(), RENAME_NOREPLACE) == 0) {
        return 0;
    }
    if (errno != ENOSYS && errno != EINVAL) {
        return errno;
    }
#endif
    struct stat st{};
    if (::lstat(dst.constData(), &st) == 0) return EEXIST;
    if (::rename(src.constData(), dst.constData()) == 0) return 0;
    return errno;
}

bool is_valid_desktop_filename(const QString& name) {
    if (name.isEmpty() || name.size() > 255) return false;
    if (!name.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) return false;
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
        name.contains(QLatin1Char('\r')) || name.contains(QLatin1Char('\n')) ||
        name.contains(QLatin1Char(';')) || name.contains(QLatin1Char('\0')) ||
        name.contains(QStringLiteral(".."))) {
        return false;
    }
    static const QRegularExpression kValidDesktopRe(QStringLiteral("^[A-Za-z0-9._+-]+\\.desktop$"));
    return kValidDesktopRe.match(name).hasMatch();
}

QStringList expand_desktop_exec_args(const QString& execTemplate, const QString& targetPath) {
    const QStringList rawArgs = QProcess::splitCommand(execTemplate);
    if (rawArgs.isEmpty()) return {};
    QStringList out;
    out.reserve(rawArgs.size() + 1);
    bool substitutedFile = false;
    const QString fileUrl = QUrl::fromLocalFile(targetPath).toString();
    for (const QString& tok : rawArgs) {
        // Strip metadata-only field codes (%i, %c, %k).
        if (tok == QLatin1String("%i") || tok == QLatin1String("%c") || tok == QLatin1String("%k")) {
            continue;
        }
        if (tok == QLatin1String("%f") || tok == QLatin1String("%F")) {
            out.append(targetPath);
            substitutedFile = true;
            continue;
        }
        if (tok == QLatin1String("%u") || tok == QLatin1String("%U")) {
            out.append(fileUrl);
            substitutedFile = true;
            continue;
        }
        if (tok.contains(QLatin1Char('%'))) {
            QString expanded;
            expanded.reserve(tok.size() + targetPath.size());
            for (qsizetype i = 0; i < tok.size(); ++i) {
                if (tok[i] == QLatin1Char('%') && i + 1 < tok.size()) {
                    const QChar code = tok[++i];
                    if (code == QLatin1Char('%')) {
                        expanded.append(QLatin1Char('%'));
                    } else if (code == QLatin1Char('f') || code == QLatin1Char('F')) {
                        expanded.append(targetPath);
                        substitutedFile = true;
                    } else if (code == QLatin1Char('u') || code == QLatin1Char('U')) {
                        expanded.append(fileUrl);
                        substitutedFile = true;
                    }
                    // Other deprecated/unsupported field codes dropped cleanly.
                } else {
                    expanded.append(tok[i]);
                }
            }
            if (!expanded.isEmpty()) out.append(expanded);
            continue;
        }
        out.append(tok);
    }
    if (!substitutedFile && !out.isEmpty()) {
        out.append(targetPath);
    }
    return out;
}

int natural_compare_names(const QString& a, const QString& b) {
    qsizetype i = 0;
    qsizetype j = 0;
    const qsizetype na = a.size();
    const qsizetype nb = b.size();
    while (i < na && j < nb) {
        const bool da = a[i].isDigit();
        const bool db = b[j].isDigit();
        if (da && db) {
            const qsizetype si = i;
            const qsizetype sj = j;
            while (i < na && a[i].isDigit()) ++i;
            while (j < nb && b[j].isDigit()) ++j;
            qsizetype zi = si;
            qsizetype zj = sj;
            while (zi < i && a[zi] == QLatin1Char('0')) ++zi;
            while (zj < j && b[zj] == QLatin1Char('0')) ++zj;
            const qsizetype lenA = i - zi;
            const qsizetype lenB = j - zj;
            if (lenA != lenB) return (lenA < lenB) ? -1 : 1;
            for (qsizetype k = 0; k < lenA; ++k) {
                if (a[zi + k] != b[zj + k]) {
                    return (a[zi + k] < b[zj + k]) ? -1 : 1;
                }
            }
            // Same numeric value (e.g. "01" vs "1"): shorter leading-zero run first.
            if ((i - si) != (j - sj)) {
                return ((i - si) < (j - sj)) ? -1 : 1;
            }
            continue;
        }
        const QChar ca = a[i].toLower();
        const QChar cb = b[j].toLower();
        if (ca != cb) return (ca < cb) ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < na) return 1;
    if (j < nb) return -1;
    return 0;
}

bool entry_less_than(const FileEntryRecord& a, const FileEntryRecord& b,
                     const QString& col, bool asc) {
    if (a.isDir != b.isDir) return a.isDir;

    const int nameCmp = natural_compare_names(a.name, b.name);
    if (col == QStringLiteral("modified")) {
        if (a.modifiedMs != b.modifiedMs) {
            return asc ? (a.modifiedMs < b.modifiedMs) : (a.modifiedMs > b.modifiedMs);
        }
        return nameCmp < 0;
    }
    if (col == QStringLiteral("size")) {
        if (a.sizeBytes != b.sizeBytes) {
            return asc ? (a.sizeBytes < b.sizeBytes) : (a.sizeBytes > b.sizeBytes);
        }
        return nameCmp < 0;
    }
    if (col == QStringLiteral("kind")) {
        const int kindCmp = QString::compare(a.kind, b.kind, Qt::CaseInsensitive);
        if (kindCmp != 0) {
            return asc ? (kindCmp < 0) : (kindCmp > 0);
        }
        return nameCmp < 0;
    }
    return asc ? (nameCmp < 0) : (nameCmp > 0);
}

void sort_entry_records(std::vector<FileEntryRecord>& items, const QString& col, bool asc) {
    std::stable_sort(items.begin(), items.end(),
        [&col, asc](const FileEntryRecord& a, const FileEntryRecord& b) -> bool {
            return entry_less_than(a, b, col, asc);
        });
}

bool is_internal_staging_name(const QString& name) {
    return name.startsWith(QStringLiteral(".tinexus-copy-")) ||
           name.startsWith(QStringLiteral(".tinexus-sym.")) ||
           name.startsWith(QStringLiteral(".tinexus-bak.")) ||
           name.startsWith(QStringLiteral(".tinexus-dir-stage."));
}

void classify_file_entry(const QFileInfo& info,
                         const QString& home,
                         QString& iconKindOut,
                         QString& iconNameOut,
                         QString& kindLabelOut) {
    if (info.isDir()) {
        iconKindOut = QStringLiteral("folder");
        kindLabelOut = QStringLiteral("Folder");
        const QString abs = info.absoluteFilePath();
        if (abs == home) iconNameOut = QStringLiteral("folders/folder-home");
        else if (abs == home + QStringLiteral("/Desktop")) iconNameOut = QStringLiteral("folders/folder-desktop");
        else if (abs == home + QStringLiteral("/Documents")) iconNameOut = QStringLiteral("folders/folder-documents");
        else if (abs == home + QStringLiteral("/Downloads")) iconNameOut = QStringLiteral("folders/folder-downloads");
        else if (abs == home + QStringLiteral("/Pictures")) iconNameOut = QStringLiteral("folders/folder-pictures");
        else if (abs == home + QStringLiteral("/Videos")) iconNameOut = QStringLiteral("folders/folder-videos");
        else if (abs == home + QStringLiteral("/Music")) iconNameOut = QStringLiteral("folders/folder-music");
        else if (abs == QStringLiteral("/opt/tinexus-apps")) iconNameOut = QStringLiteral("folders/folder-apps");
        else if (abs == QDir::cleanPath(QString::fromStdString((TrashManager::instance().get_trash_dir() / "files").string()))) {
            QDir trashDir(abs);
            const bool hasItems = !trashDir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
            iconNameOut = hasItems ? QStringLiteral("folders/folder-trash-full")
                                   : QStringLiteral("folders/folder-trash");
        } else {
            iconNameOut = QStringLiteral("folders/folder");
        }
        return;
    }

    const QString ext = info.suffix().toLower();
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "bmp" || ext == "gif" || ext == "svg") {
        iconKindOut = QStringLiteral("image");
        iconNameOut = QStringLiteral("filetypes/image");
        kindLabelOut = QStringLiteral("Image");
    } else if (ext == "mp4" || ext == "mkv" || ext == "mov" || ext == "avi" || ext == "webm") {
        iconKindOut = QStringLiteral("video");
        iconNameOut = QStringLiteral("filetypes/video");
        kindLabelOut = QStringLiteral("Video");
    } else if (ext == "mp3" || ext == "wav" || ext == "flac" || ext == "ogg" || ext == "m4a") {
        iconKindOut = QStringLiteral("audio");
        iconNameOut = QStringLiteral("filetypes/audio");
        kindLabelOut = QStringLiteral("Audio");
    } else if (ext == "pdf") {
        iconKindOut = QStringLiteral("pdf");
        iconNameOut = QStringLiteral("filetypes/pdf");
        kindLabelOut = QStringLiteral("PDF");
    } else if (ext == "zip" || ext == "tar" || ext == "gz" || ext == "xz" || ext == "7z" || ext == "bz2" || ext == "zst" || ext == "deb") {
        iconKindOut = QStringLiteral("archive");
        iconNameOut = QStringLiteral("filetypes/archive");
        kindLabelOut = QStringLiteral("Archive");
    } else if (ext == "iso" || ext == "img") {
        iconKindOut = QStringLiteral("archive");
        iconNameOut = QStringLiteral("filetypes/disk-image");
        kindLabelOut = QStringLiteral("Disk image");
    } else if (ext == "xls" || ext == "xlsx" || ext == "ods" || ext == "csv") {
        iconKindOut = QStringLiteral("spreadsheet");
        iconNameOut = QStringLiteral("filetypes/spreadsheet");
        kindLabelOut = QStringLiteral("Spreadsheet");
    } else if (ext == "ppt" || ext == "pptx" || ext == "odp") {
        iconKindOut = QStringLiteral("presentation");
        iconNameOut = QStringLiteral("filetypes/presentation");
        kindLabelOut = QStringLiteral("Presentation");
    } else if (ext == "txt" || ext == "log" || ext == "md" || ext == "doc" || ext == "docx" || ext == "odt" || ext == "rtf") {
        iconKindOut = QStringLiteral("text");
        iconNameOut = QStringLiteral("filetypes/text");
        kindLabelOut = QStringLiteral("Text");
    } else if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c" || ext == "hpp" || ext == "h" ||
               ext == "py" || ext == "json" || ext == "toml" || ext == "yaml" || ext == "yml" || ext == "xml" ||
               ext == "sh" || ext == "bash" || ext == "qml" || ext == "js" || ext == "ts" ||
               ext == "conf" || ext == "cfg" || ext == "ini" || ext == "service" || ext == "rules" ||
               ext == "list" || ext == "sources" || ext == "desktop") {
        iconKindOut = QStringLiteral("code");
        iconNameOut = QStringLiteral("filetypes/code");
        kindLabelOut = QStringLiteral("Source code");
    } else if (info.isExecutable()) {
        iconKindOut = QStringLiteral("executable");
        iconNameOut = QStringLiteral("filetypes/executable");
        kindLabelOut = QStringLiteral("Executable");
    } else {
        iconKindOut = QStringLiteral("file");
        iconNameOut = QStringLiteral("filetypes/file");
        kindLabelOut = QStringLiteral("File");
    }
}
} // namespace

FilesBridge::FilesBridge(const QString& initialPath, QObject* parent)
    : QObject(parent), m_fileModel(this)
{
    {
        std::lock_guard<std::mutex> lock(m_storageAlive->mu);
        m_storageAlive->owner = this;
    }
    loadFolderViewPrefs();
    loadFavorites();
    loadSidebarState();
    connect(this, &FilesBridge::fileListChanged, this, [this]() {
        ++m_fileListRevision;
        emit fileListRevisionChanged();
    });
    QString home = homePath();
    for (const auto& sub : {QStringLiteral("/Desktop"), QStringLiteral("/Documents"), QStringLiteral("/Downloads"), QStringLiteral("/Pictures"), QStringLiteral("/Videos")}) {
        QDir().mkpath(home + sub);
    }
    const QString trashRoot = QString::fromStdString(TrashManager::instance().get_trash_dir().string());
    QDir().mkpath(trashRoot + QStringLiteral("/files"));
    QDir().mkpath(trashRoot + QStringLiteral("/info"));

    QString start = initialPath;
    if (start.isEmpty() || !QDir(start).exists()) {
        if (!home.isEmpty() && QDir(home).exists()) {
            start = home;
        } else {
            start = QDir::currentPath();
        }
    }
    cd(start);

    // inotify Live Watcher: Initialize inotify watcher
    m_inotifyFd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (m_inotifyFd >= 0) {
        m_inotifyNotifier = new QSocketNotifier(m_inotifyFd, QSocketNotifier::Read, this);
        connect(m_inotifyNotifier, &QSocketNotifier::activated, this, &FilesBridge::onInotifyEvent);
        watchDirectory(m_currentPath);
    }

    // Tabs: Initialize Tab 0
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

    m_opsPublishTimer.setInterval(100); // Max ~10 Hz UI telemetry updates
    m_opsPublishTimer.setSingleShot(false);
    connect(&m_opsPublishTimer, &QTimer::timeout, this, [this]() {
        publishOperationsSnapshot(false);
    });

    m_inotifyDebounceTimer.setInterval(65);
    m_inotifyDebounceTimer.setSingleShot(true);
    connect(&m_inotifyDebounceTimer, &QTimer::timeout, this, [this]() {
        flushInotifyEvents();
    });

    if (QClipboard* cb = QGuiApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, &FilesBridge::onSystemClipboardChanged);
    }

    setupStorageMonitor();
}

void FilesBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    const int nextIndex = st.accent_index;
    const bool nextDark = st.dark_mode;
    const bool nextReduced = st.reduced_motion;
    if (m_accentColor != nextAccent || m_accentBtnText != nextBtnText ||
        m_accentIndex != nextIndex || m_darkMode != nextDark || m_reducedMotion != nextReduced) {
        m_accentColor = nextAccent;
        m_accentBtnText = nextBtnText;
        m_accentIndex = nextIndex;
        m_darkMode = nextDark;
        m_reducedMotion = nextReduced;
        emit appearanceChanged();
    }
}

FilesBridge::~FilesBridge() {
    {
        std::lock_guard<std::mutex> lock(m_storageAlive->mu);
        m_storageAlive->owner = nullptr;
    }
    if (m_loadStopFlag) {
        m_loadStopFlag->store(true, std::memory_order_release);
        m_loadStopFlag.reset();
    }
    if (m_textPreviewStopFlag) {
        m_textPreviewStopFlag->store(true, std::memory_order_release);
        m_textPreviewStopFlag.reset();
    }
    m_inotifyDebounceTimer.stop();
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
    cancelAllOperations();
    if (m_sizeStopFlag) {
        m_sizeStopFlag->store(true, std::memory_order_release);
        m_sizeStopFlag.reset();
    }
}

QString FilesBridge::currentDirName() const {
    if (m_currentPath == QStringLiteral("tinexus://computer")) return QStringLiteral("This Computer");
    if (m_currentPath == QStringLiteral("/")) return QStringLiteral("Root");
    return QFileInfo(m_currentPath).fileName();
}

bool FilesBridge::isThisComputer() const {
    return m_currentPath == QStringLiteral("tinexus://computer");
}

bool FilesBridge::isSpecialPage() const {
    return isThisComputer();
}

QVariantList FilesBridge::whatsNewEntries() const {
    QStringList candidates;
    if (qEnvironmentVariableIsSet("TINEXUS_FILES_WHATS_NEW")) {
        candidates.append(qEnvironmentVariable("TINEXUS_FILES_WHATS_NEW"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates.append(appDir + QStringLiteral("/../share/tinexus/files/whats-new.json"));
    candidates.append(appDir + QStringLiteral("/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus/files/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus-files/whats-new.json"));
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
    candidates.append(appDir + QStringLiteral("/../src/files/data/whats-new.json"));
    candidates.append(appDir + QStringLiteral("/../../src/files/data/whats-new.json"));
    candidates.append(QStringLiteral("src/files/data/whats-new.json"));
#endif
    for (const QString& path : candidates) {
        if (path.isEmpty() || !QFileInfo::exists(path)) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isArray()) continue;
        QVariantList out;
        for (const QJsonValue& val : doc.array()) {
            if (!val.isObject()) continue;
            out.append(val.toObject().toVariantMap());
        }
        return out;
    }
    return {};
}

QString FilesBridge::appVersion() const {
    QFile f(QStringLiteral("/etc/tinexus/release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("VERSION="))) {
                QString val = line.mid(8).trimmed();
                if (val.size() >= 2 && val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) {
                    val = val.mid(1, val.size() - 2);
                }
                if (!val.isEmpty()) return val;
            }
        }
    }
    const QString qtVer = QCoreApplication::applicationVersion();
    return qtVer.isEmpty() ? QStringLiteral("0.1.0") : qtVer;
}

QString FilesBridge::qtRuntimeVersion() const {
    return QString::fromLatin1(qVersion());
}

QString FilesBridge::osDisplayName() const {
    for (const char* path : {"/etc/os-release", "/usr/lib/os-release"}) {
        QFile f(QString::fromLatin1(path));
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("PRETTY_NAME="))) {
                QString val = line.mid(12).trimmed();
                if (val.size() >= 2 &&
                    ((val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) ||
                     (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\''))))) {
                    val = val.mid(1, val.size() - 2);
                }
                if (!val.isEmpty()) return val;
            }
        }
    }
    return QStringLiteral("Tinexus OS");
}

QString FilesBridge::logoUrl() const {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QStringLiteral("/usr/share/tinexus/tinexus-logo.png"),
        QStringLiteral("/usr/share/pixmaps/tinexus-logo.png"),
        QStringLiteral("/usr/share/icons/hicolor/scalable/apps/tinexus-logo.svg"),
        QStringLiteral("/usr/share/icons/hicolor/32x32/apps/tinexus-logo.png"),
        QStringLiteral("assets/logo/tinexus-logo.png"),
        QStringLiteral("../assets/logo/tinexus-logo.png"),
        QStringLiteral("../../assets/logo/tinexus-logo.png"),
        appDir + QStringLiteral("/../assets/logo/tinexus-logo.png"),
        appDir + QStringLiteral("/../../assets/logo/tinexus-logo.png"),
        appDir + QStringLiteral("/../../../assets/logo/tinexus-logo.png"),
    };
    for (const QString& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            return QUrl::fromLocalFile(QFileInfo(cand).absoluteFilePath()).toString();
        }
    }
    return QString();
}

QVariantList FilesBridge::quickFolders() const {
    QVariantList out;
    const QString home = homePath();
    if (home.isEmpty()) return out;
    const struct {
        const char* label;
        const char* suffix;
        const char* icon;
    } defs[] = {
        {"Home",      "",          "sidebar/home"},
        {"Desktop",   "/Desktop",  "sidebar/desktop"},
        {"Documents", "/Documents","sidebar/documents"},
        {"Downloads", "/Downloads","sidebar/downloads"},
        {"Pictures",  "/Pictures", "sidebar/pictures"},
        {"Videos",    "/Videos",   "sidebar/videos"},
    };
    for (const auto& d : defs) {
        const QString p = home + QString::fromLatin1(d.suffix);
        if (!QFileInfo::exists(p)) continue;
        QVariantMap m;
        m[QStringLiteral("label")] = QString::fromLatin1(d.label);
        m[QStringLiteral("path")] = p;
        m[QStringLiteral("iconName")] = QString::fromLatin1(d.icon);
        out.append(m);
    }
    return out;
}

QVariantList FilesBridge::systemDrives() const {
    QVariantList out;

    auto formatBytes = [](qint64 bytes) -> QString {
        if (bytes < 0) return QString();
        constexpr double kTiB = 1024.0 * 1024.0 * 1024.0 * 1024.0;
        constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
        constexpr double kMiB = 1024.0 * 1024.0;
        const double b = static_cast<double>(bytes);
        if (b >= kTiB) return QString::number(b / kTiB, 'f', 1) + QStringLiteral(" TB");
        if (b >= kGiB) return QString::number(b / kGiB, 'f', 1) + QStringLiteral(" GB");
        return QString::number(std::max(1.0, b / kMiB), 'f', 0) + QStringLiteral(" MB");
    };

    // Parse /proc/self/mountinfo once to detect bind mounts (field 4 root != "/").
    std::unordered_map<std::string, bool> bindMountByPoint;
    {
        QFile mi(QStringLiteral("/proc/self/mountinfo"));
        if (mi.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!mi.atEnd()) {
                const QString line = QString::fromUtf8(mi.readLine()).trimmed();
                const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (fields.size() >= 5) {
                    QString mRoot = fields[3];
                    QString mPoint = fields[4];
                    mPoint.replace(QStringLiteral("\\040"), QStringLiteral(" "));
                    const QString cleanMp = QDir::cleanPath(mPoint);
                    bindMountByPoint[cleanMp.toStdString()] = (mRoot != QStringLiteral("/"));
                }
            }
        }
    }

    std::vector<RawVolumeInfo> rawVolumes;
    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
        RawVolumeInfo info;
        info.valid = vol.isValid();
        info.ready = vol.isReady();
        info.readOnly = vol.isReadOnly();
        info.rootPath = QDir::cleanPath(vol.rootPath());
        info.device = QString::fromUtf8(vol.device());
        info.fsType = QString::fromLatin1(vol.fileSystemType());
        info.name = vol.name().trimmed();
        info.totalBytes = vol.bytesTotal();
        info.availableBytes = vol.bytesAvailable();
        auto bmIt = bindMountByPoint.find(info.rootPath.toStdString());
        if (bmIt != bindMountByPoint.end()) {
            info.isBindMount = bmIt->second;
        }
        rawVolumes.push_back(std::move(info));
    }

    std::set<QString> seenPaths;
    const std::vector<RawVolumeInfo> filtered = filterAndDedupeVolumes(rawVolumes);
    for (const RawVolumeInfo& v : filtered) {
        if (!seenPaths.insert(v.rootPath).second) continue;
        const bool isSystem = (v.rootPath == QStringLiteral("/"));
        const bool isMediaMount = v.rootPath.startsWith(QStringLiteral("/media/")) ||
                                  v.rootPath.startsWith(QStringLiteral("/run/media/")) ||
                                  v.rootPath.startsWith(QStringLiteral("/mnt/"));
        QString label = v.name;
        if (label.isEmpty()) {
            label = isSystem ? QStringLiteral("System") : QFileInfo(v.rootPath).fileName();
        }
        if (label.isEmpty()) label = v.rootPath;

        const qint64 total = v.totalBytes;
        const qint64 freeB = v.availableBytes;
        const qint64 usedB = (total >= freeB && freeB >= 0) ? (total - freeB) : 0;
        const double frac = (total > 0) ? std::clamp(static_cast<double>(usedB) / static_cast<double>(total), 0.0, 1.0) : 0.0;

        QVariantMap m;
        m[QStringLiteral("label")] = label;
        m[QStringLiteral("mountPath")] = v.rootPath;
        m[QStringLiteral("deviceNode")] = v.device;
        m[QStringLiteral("fsType")] = v.fsType.toUpper();
        m[QStringLiteral("totalBytes")] = total;
        m[QStringLiteral("freeBytes")] = freeB;
        m[QStringLiteral("usedBytes")] = usedB;
        m[QStringLiteral("usedFraction")] = frac;
        m[QStringLiteral("totalStr")] = formatBytes(total);
        m[QStringLiteral("freeStr")] = formatBytes(freeB);
        m[QStringLiteral("usedStr")] = formatBytes(usedB);
        m[QStringLiteral("isSystem")] = isSystem;
        m[QStringLiteral("isRemovable")] = isMediaMount;
        m[QStringLiteral("isReadOnly")] = v.readOnly;
        m[QStringLiteral("isMounted")] = true;
        m[QStringLiteral("canMount")] = false;
        m[QStringLiteral("canEject")] = isMediaMount;
        m[QStringLiteral("iconName")] = isSystem ? QStringLiteral("sidebar/drive") : QStringLiteral("sidebar/usb");
        out.append(m);
    }

    // GVfs mounts (phones, cameras, shares)
    const QString rtDir = qEnvironmentVariable("XDG_RUNTIME_DIR",
                                               QStringLiteral("/run/user/%1").arg(static_cast<qulonglong>(::getuid())));
    QDir gvfsDir(rtDir + QStringLiteral("/gvfs"));
    if (gvfsDir.exists()) {
        for (const auto& ge : gvfsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString clean = QDir::cleanPath(ge.absoluteFilePath());
            if (!seenPaths.insert(clean).second) continue;
            const QString rawName = ge.fileName();
            const bool isPhone = rawName.startsWith(QStringLiteral("mtp:")) || rawName.startsWith(QStringLiteral("gphoto2:"));
            QString friendly = rawName;
            const qsizetype eq = friendly.indexOf(QLatin1Char('='));
            if (eq >= 0) friendly = friendly.mid(eq + 1);
            friendly = QUrl::fromPercentEncoding(friendly.toUtf8()).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified();
            if (friendly.isEmpty()) friendly = isPhone ? QStringLiteral("Mobile Device") : rawName;
            QStorageInfo st(clean);
            const qint64 total = st.isValid() ? st.bytesTotal() : 0;
            const qint64 freeB = st.isValid() ? st.bytesAvailable() : 0;
            const qint64 usedB = (total >= freeB && freeB >= 0) ? (total - freeB) : 0;
            const double frac = (total > 0) ? std::clamp(static_cast<double>(usedB) / static_cast<double>(total), 0.0, 1.0) : 0.0;
            QVariantMap m;
            m[QStringLiteral("label")] = friendly;
            m[QStringLiteral("mountPath")] = clean;
            m[QStringLiteral("deviceNode")] = rawName;
            m[QStringLiteral("fsType")] = isPhone ? QStringLiteral("MTP") : QStringLiteral("GVFS");
            m[QStringLiteral("totalBytes")] = total;
            m[QStringLiteral("freeBytes")] = freeB;
            m[QStringLiteral("usedBytes")] = usedB;
            m[QStringLiteral("usedFraction")] = frac;
            m[QStringLiteral("totalStr")] = total > 0 ? formatBytes(total) : QString();
            m[QStringLiteral("freeStr")] = freeB > 0 ? formatBytes(freeB) : QString();
            m[QStringLiteral("usedStr")] = usedB > 0 ? formatBytes(usedB) : QString();
            m[QStringLiteral("isSystem")] = false;
            m[QStringLiteral("isRemovable")] = true;
            m[QStringLiteral("isReadOnly")] = st.isValid() && st.isReadOnly();
            m[QStringLiteral("isMounted")] = true;
            m[QStringLiteral("canMount")] = false;
            m[QStringLiteral("canEject")] = true;
            m[QStringLiteral("iconName")] = isPhone ? QStringLiteral("sidebar/phone") : QStringLiteral("sidebar/usb");
            out.append(m);
        }
    }

    // Unmounted removable volumes discovered asynchronously via lsblk
    for (const auto& uv : m_unmountedVolumes) {
        QVariantMap m;
        m[QStringLiteral("label")] = uv.label;
        m[QStringLiteral("mountPath")] = QString();
        m[QStringLiteral("deviceNode")] = uv.deviceNode;
        m[QStringLiteral("fsType")] = QStringLiteral("REMOVABLE");
        m[QStringLiteral("totalBytes")] = qint64(0);
        m[QStringLiteral("freeBytes")] = qint64(0);
        m[QStringLiteral("usedBytes")] = qint64(0);
        m[QStringLiteral("usedFraction")] = 0.0;
        m[QStringLiteral("totalStr")] = uv.sizeStr;
        m[QStringLiteral("freeStr")] = QString();
        m[QStringLiteral("usedStr")] = QString();
        m[QStringLiteral("isSystem")] = false;
        m[QStringLiteral("isRemovable")] = true;
        m[QStringLiteral("isMounted")] = false;
        m[QStringLiteral("canMount")] = true;
        m[QStringLiteral("canEject")] = false;
        m[QStringLiteral("iconName")] = QStringLiteral("sidebar/usb");
        out.append(m);
    }

    m_cachedSystemDriveCount = static_cast<int>(out.size());
    return out;
}

int FilesBridge::systemDriveCount() const {
    if (m_cachedSystemDriveCount < 0) {
        (void)systemDrives();
    }
    return std::max(0, m_cachedSystemDriveCount);
}

void FilesBridge::refreshSystemDrives() {
    onStorageMountsChanged();
    refreshUnmountedVolumesAsync();
    refreshThisComputerAsync();
    emit sidebarLocationsChanged();
}

void FilesBridge::refreshThisComputerAsync() {
    bool expected = false;
    if (!m_thisComputerRefreshInFlight.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    m_isLoadingThisComputer = true;
    emit thisComputerDataChanged();

    const QString osName = osDisplayName();
    const QString home = homePath();
    const QByteArray xdgDataEnv = qgetenv("XDG_DATA_HOME");
    const QString xdgDataDir = (!xdgDataEnv.isEmpty() && QDir::isAbsolutePath(QString::fromUtf8(xdgDataEnv)))
        ? QString::fromUtf8(xdgDataEnv)
        : (home + QStringLiteral("/.local/share"));
    const QString xbelPath = xdgDataDir + QStringLiteral("/recently-used.xbel");
    std::shared_ptr<StorageAliveGuard> alive = m_storageAlive;

    std::thread([this, alive, osName, home, xbelPath]() {
        struct ResetGuard {
            std::shared_ptr<StorageAliveGuard> aliveGuard;
            FilesBridge* bridge;
            ~ResetGuard() {
                std::lock_guard<std::mutex> lock(aliveGuard->mu);
                if (aliveGuard->owner == bridge) {
                    bridge->m_thisComputerRefreshInFlight.store(false, std::memory_order_release);
                }
            }
        } reset{alive, this};

        auto readFirstLine = [](const char* path) -> QString {
            QFile f(QString::fromLatin1(path));
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
            return QString::fromUtf8(f.readLine()).trimmed();
        };

        auto formatGiB = [](qint64 bytes) -> QString {
            if (bytes < 0) return QString();
            constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
            constexpr double kMiB = 1024.0 * 1024.0;
            const double b = static_cast<double>(bytes);
            if (b >= kGiB) return QString::number(b / kGiB, 'f', 1) + QStringLiteral(" GB");
            return QString::number(std::max(1.0, b / kMiB), 'f', 0) + QStringLiteral(" MB");
        };

        QVariantMap info;
        info[QStringLiteral("osName")] = osName;
        info[QStringLiteral("hostname")] = readFirstLine("/proc/sys/kernel/hostname");
        info[QStringLiteral("kernel")] = readFirstLine("/proc/sys/kernel/osrelease");
        info[QStringLiteral("cpuCores")] = static_cast<int>(std::thread::hardware_concurrency());

        QString cpuModel;
        {
            QFile cpuFile(QStringLiteral("/proc/cpuinfo"));
            if (cpuFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                while (true) {
                    const QByteArray raw = cpuFile.readLine();
                    if (raw.isEmpty()) break;
                    const QString line = QString::fromUtf8(raw);
                    if (line.startsWith(QStringLiteral("model name")) || line.startsWith(QStringLiteral("Hardware"))) {
                        const qsizetype colon = line.indexOf(QLatin1Char(':'));
                        if (colon >= 0) {
                            cpuModel = line.mid(colon + 1).trimmed();
                            if (!cpuModel.isEmpty()) break;
                        }
                    }
                }
            }
        }
        info[QStringLiteral("cpu")] = cpuModel;

        qint64 memTotalBytes = -1;
        qint64 memAvailBytes = -1;
        {
            QFile memFile(QStringLiteral("/proc/meminfo"));
            if (memFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                while (true) {
                    const QByteArray raw = memFile.readLine();
                    if (raw.isEmpty()) break;
                    const QString line = QString::fromUtf8(raw);
                    if (line.startsWith(QStringLiteral("MemTotal:"))) {
                        const QStringList parts = line.simplified().split(QLatin1Char(' '));
                        if (parts.size() >= 2) memTotalBytes = parts[1].toLongLong() * 1024LL;
                    } else if (line.startsWith(QStringLiteral("MemAvailable:"))) {
                        const QStringList parts = line.simplified().split(QLatin1Char(' '));
                        if (parts.size() >= 2) memAvailBytes = parts[1].toLongLong() * 1024LL;
                    }
                    if (memTotalBytes >= 0 && memAvailBytes >= 0) break;
                }
            }
        }
        if (memTotalBytes > 0) {
            const QString totalStr = formatGiB(memTotalBytes);
            info[QStringLiteral("memoryTotalStr")] = totalStr;
            if (memAvailBytes >= 0 && memAvailBytes <= memTotalBytes) {
                const qint64 usedBytes = memTotalBytes - memAvailBytes;
                const QString usedStr = formatGiB(usedBytes);
                info[QStringLiteral("memoryUsedStr")] = usedStr;
                info[QStringLiteral("memorySummary")] = QStringLiteral("%1 / %2").arg(usedStr, totalStr);
                info[QStringLiteral("memoryFraction")] = static_cast<double>(usedBytes) / static_cast<double>(memTotalBytes);
            } else {
                info[QStringLiteral("memorySummary")] = totalStr;
                info[QStringLiteral("memoryFraction")] = 0.0;
            }
        }

        // Parse XDG recently-used.xbel (local existing files only, newest first, max 12).
        struct RecentItem {
            QString path;
            qint64 modifiedMs{0};
        };
        std::vector<RecentItem> parsed;
        std::set<QString> seen;
        QFile xbel(xbelPath);
        if (xbel.exists() && xbel.size() <= 4 * 1024 * 1024 && xbel.open(QIODevice::ReadOnly)) {
            QXmlStreamReader xml(&xbel);
            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isStartElement() && xml.name() == QLatin1String("bookmark")) {
                    const auto attrs = xml.attributes();
                    const QString href = attrs.value(QLatin1String("href")).toString();
                    if (!href.startsWith(QStringLiteral("file://"))) continue;
                    const QString localPath = QUrl(href).toLocalFile();
                    if (localPath.isEmpty() || !seen.insert(localPath).second) continue;
                    if (!QFileInfo::exists(localPath)) continue;
                    const QString modStr = attrs.value(QLatin1String("modified")).toString();
                    qint64 modMs = QDateTime::fromString(modStr, Qt::ISODate).toMSecsSinceEpoch();
                    if (modMs <= 0) modMs = QFileInfo(localPath).lastModified().toMSecsSinceEpoch();
                    parsed.push_back(RecentItem{localPath, modMs});
                }
            }
        }
        std::sort(parsed.begin(), parsed.end(), [](const RecentItem& a, const RecentItem& b) {
            return a.modifiedMs > b.modifiedMs;
        });
        constexpr size_t kMaxRecent = 12;
        if (parsed.size() > kMaxRecent) parsed.resize(kMaxRecent);

        QVariantList recentOut;
        for (const auto& item : parsed) {
            const QFileInfo fi(item.path);
            QString iconKind, iconName, kindLabel;
            classify_file_entry(fi, home, iconKind, iconName, kindLabel);
            QVariantMap m;
            m[QStringLiteral("name")] = fi.fileName();
            m[QStringLiteral("path")] = item.path;
            m[QStringLiteral("parentDir")] = fi.absolutePath();
            m[QStringLiteral("isDir")] = fi.isDir();
            m[QStringLiteral("iconKind")] = iconKind;
            m[QStringLiteral("iconName")] = iconName;
            m[QStringLiteral("kind")] = kindLabel;
            m[QStringLiteral("modified")] = item.modifiedMs > 0
                ? QDateTime::fromMSecsSinceEpoch(item.modifiedMs).toString(QStringLiteral("MMM d, hh:mm"))
                : QString();
            recentOut.append(m);
        }

        std::lock_guard<std::mutex> lock(alive->mu);
        if (alive->owner != this) return;
        QMetaObject::invokeMethod(this, [this, alive, info = std::move(info), recentOut = std::move(recentOut)]() mutable {
            std::lock_guard<std::mutex> innerLock(alive->mu);
            if (alive->owner != this) return;
            m_systemInfo = std::move(info);
            m_recentFiles = std::move(recentOut);
            m_isLoadingThisComputer = false;
            emit thisComputerDataChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

QString FilesBridge::homePath() const {
    const char* h = getenv("HOME");
    if (h && QDir(QString::fromUtf8(h)).exists()) {
        return QString::fromUtf8(h);
    }
    return QDir::homePath();
}

QString FilesBridge::freeSpaceStr() const {
    if (isSpecialPage()) return QString();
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

QString FilesBridge::trashFilesPath() const {
    return QDir::cleanPath(QString::fromStdString((TrashManager::instance().get_trash_dir() / "files").string()));
}

bool FilesBridge::isInTrash() const {
    const QString trashFiles = trashFilesPath();
    return m_currentPath == trashFiles || m_currentPath.startsWith(trashFiles + QStringLiteral("/"));
}

QVariantList FilesBridge::breadcrumbs() const {
    QVariantList list;
    if (isThisComputer()) {
        QVariantMap c;
        c[QStringLiteral("label")] = QStringLiteral("This Computer");
        c[QStringLiteral("path")] = QStringLiteral("tinexus://computer");
        list.append(c);
        return list;
    }
    const QString home = homePath();
    const QString trashFiles = trashFilesPath();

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

    // FAVORITES (customizable, reorderable, atomically persisted)
    {
        const bool favCollapsed = m_collapsedSidebarSections.contains(QStringLiteral("FAVORITES"));
        QVariantMap hdr;
        hdr[QStringLiteral("label")] = QStringLiteral("FAVORITES");
        hdr[QStringLiteral("path")] = QString();
        hdr[QStringLiteral("iconKind")] = QString();
        hdr[QStringLiteral("iconName")] = QString();
        hdr[QStringLiteral("isHeader")] = true;
        hdr[QStringLiteral("sectionKey")] = QStringLiteral("FAVORITES");
        hdr[QStringLiteral("isCollapsed")] = favCollapsed;
        locations.append(hdr);
        if (!favCollapsed) {
            const int favCount = static_cast<int>(m_favorites.size());
            for (int fiIdx = 0; fiIdx < favCount; ++fiIdx) {
                const auto& fav = m_favorites[static_cast<size_t>(fiIdx)];
                QVariantMap m;
                m[QStringLiteral("label")] = fav.label;
                m[QStringLiteral("path")] = fav.path;
                m[QStringLiteral("iconKind")] = QStringLiteral("sidebar");
                m[QStringLiteral("iconName")] = fav.iconName.isEmpty() ? QStringLiteral("sidebar/home") : fav.iconName;
                m[QStringLiteral("isHeader")] = false;
                m[QStringLiteral("canEject")] = false;
                m[QStringLiteral("canMount")] = false;
                m[QStringLiteral("deviceNode")] = QString();
                m[QStringLiteral("sizeStr")] = QString();
                m[QStringLiteral("isFavoriteItem")] = true;
                m[QStringLiteral("favoriteIndex")] = fiIdx;
                m[QStringLiteral("canRemove")] = (QDir::cleanPath(fav.path) != QDir::cleanPath(home));
                m[QStringLiteral("canMoveUp")] = (fiIdx > 1);
                m[QStringLiteral("canMoveDown")] = (fiIdx > 0 && fiIdx + 1 < favCount);
                locations.append(m);
            }
        }
    }

    // LOCATIONS
    {
        const bool locCollapsed = m_collapsedSidebarSections.contains(QStringLiteral("LOCATIONS"));
        QVariantMap hdr;
        hdr[QStringLiteral("label")] = QStringLiteral("LOCATIONS");
        hdr[QStringLiteral("path")] = QString();
        hdr[QStringLiteral("iconKind")] = QString();
        hdr[QStringLiteral("iconName")] = QString();
        hdr[QStringLiteral("isHeader")] = true;
        hdr[QStringLiteral("sectionKey")] = QStringLiteral("LOCATIONS");
        hdr[QStringLiteral("isCollapsed")] = locCollapsed;
        locations.append(hdr);
        if (!locCollapsed) {
            addLoc(QStringLiteral("This Computer"), QStringLiteral("tinexus://computer"), QStringLiteral("sidebar"), false, QStringLiteral("sidebar/drive"));
            addLoc(QStringLiteral("Applications"), QStringLiteral("tinexus://applications"), QStringLiteral("sidebar"), false, QStringLiteral("sidebar/apps"));
            addLoc(QStringLiteral("File System"), QStringLiteral("/"), QStringLiteral("sidebar"), false, QStringLiteral("sidebar/filesystem"));
        }
    }

    // EXTERNAL STORAGE — live QStorageInfo volumes + /media /mnt /run/media fallback
    struct ExternalEntry {
        QString label;
        QString path;
        QString deviceNode;
        QString sizeStr;
        bool canEject{false};
        QString iconName{QStringLiteral("sidebar/usb")};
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
                isPhone ? QStringLiteral("sidebar/phone") : QStringLiteral("sidebar/usb")
            });
        }
    }

    if (!externalVolumes.isEmpty() || !m_unmountedVolumes.empty()) {
        const bool extCollapsed = m_collapsedSidebarSections.contains(QStringLiteral("EXTERNAL STORAGE"));
        QVariantMap hdr;
        hdr[QStringLiteral("label")] = QStringLiteral("EXTERNAL STORAGE");
        hdr[QStringLiteral("path")] = QString();
        hdr[QStringLiteral("iconKind")] = QString();
        hdr[QStringLiteral("iconName")] = QString();
        hdr[QStringLiteral("isHeader")] = true;
        hdr[QStringLiteral("sectionKey")] = QStringLiteral("EXTERNAL STORAGE");
        hdr[QStringLiteral("isCollapsed")] = extCollapsed;
        locations.append(hdr);
        if (!extCollapsed) {
            for (const auto& ev : externalVolumes) {
                addLoc(ev.label,
                       ev.path,
                       QStringLiteral("sidebar"),
                       false,
                       ev.iconName,
                       ev.canEject,
                       ev.deviceNode,
                       ev.sizeStr);
            }
            for (const auto& uv : m_unmountedVolumes) {
                QVariantMap m;
                m[QStringLiteral("label")] = uv.label;
                m[QStringLiteral("path")] = QString();
                m[QStringLiteral("iconKind")] = QStringLiteral("sidebar");
                m[QStringLiteral("iconName")] = QStringLiteral("sidebar/usb");
                m[QStringLiteral("isHeader")] = false;
                m[QStringLiteral("canEject")] = false;
                m[QStringLiteral("canMount")] = true;
                m[QStringLiteral("deviceNode")] = uv.deviceNode;
                m[QStringLiteral("sizeStr")] = uv.sizeStr;
                locations.append(m);
            }
        }
    }

    // Trash (directly in sidebar list without a duplicate section header)
    addLoc(QStringLiteral("Trash"), trashFilesPath(), QStringLiteral("sidebar"), false, QStringLiteral("sidebar/trash"));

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
    refreshUnmountedVolumesAsync();
}

void FilesBridge::onStorageMountsChanged() {
    m_cachedSystemDriveCount = -1;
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
    refreshUnmountedVolumesAsync();
    emit sidebarLocationsChanged();
}

void FilesBridge::refreshUnmountedVolumesAsync() {
    if (!QFileInfo::exists(QStringLiteral("/usr/bin/lsblk"))) return;
    bool expected = false;
    if (!m_unmountedRefreshInFlight.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    std::shared_ptr<StorageAliveGuard> alive = m_storageAlive;
    std::thread([this, alive]() {
        struct ResetGuard {
            std::shared_ptr<StorageAliveGuard> aliveGuard;
            FilesBridge* bridge;
            ~ResetGuard() {
                std::lock_guard<std::mutex> lock(aliveGuard->mu);
                if (aliveGuard->owner == bridge) {
                    bridge->m_unmountedRefreshInFlight.store(false, std::memory_order_release);
                }
            }
        } reset{alive, this};
        QProcess proc;
        proc.start(QStringLiteral("/usr/bin/lsblk"), {
                       QStringLiteral("-J"),
                       QStringLiteral("-o"), QStringLiteral("PATH,LABEL,SIZE,MOUNTPOINT,RM,HOTPLUG,TYPE")
                   });
        if (!proc.waitForFinished(1500) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
        if (!doc.isObject()) return;
        std::vector<UnmountedVolume> found;
        const QJsonArray blockdevs = doc.object().value(QStringLiteral("blockdevices")).toArray();
        for (const QJsonValue& val : blockdevs) {
            const QJsonObject obj = val.toObject();
            const QString type = obj.value(QStringLiteral("type")).toString();
            const QString mp = obj.value(QStringLiteral("mountpoint")).toString();
            const bool rm = obj.value(QStringLiteral("rm")).toBool() || obj.value(QStringLiteral("hotplug")).toBool();
            if (type == QStringLiteral("part") && rm && mp.isEmpty()) {
                const QString path = obj.value(QStringLiteral("path")).toString();
                if (path.isEmpty()) continue;
                QString label = obj.value(QStringLiteral("label")).toString().trimmed();
                if (label.isEmpty()) label = QFileInfo(path).fileName();
                found.push_back(UnmountedVolume{label, path, obj.value(QStringLiteral("size")).toString()});
            }
        }
        std::lock_guard<std::mutex> lock(alive->mu);
        if (!alive->owner) return;
        QMetaObject::invokeMethod(alive->owner, [alive, found = std::move(found)]() mutable {
            FilesBridge* self = nullptr;
            {
                std::lock_guard<std::mutex> innerLock(alive->mu);
                self = alive->owner;
            }
            if (!self) return;
            bool changed = (self->m_unmountedVolumes.size() != found.size());
            if (!changed) {
                for (size_t i = 0; i < found.size(); ++i) {
                    if (self->m_unmountedVolumes[i].deviceNode != found[i].deviceNode ||
                        self->m_unmountedVolumes[i].label != found[i].label) {
                        changed = true;
                        break;
                    }
                }
            }
            if (changed) {
                self->m_unmountedVolumes = std::move(found);
                emit self->sidebarLocationsChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();
}

bool FilesBridge::mountDevice(const QString& deviceNode) {
    const QString dev = deviceNode.trimmed();
    if (!dev.startsWith(QStringLiteral("/dev/"))) {
        setOperationError(QStringLiteral("Invalid storage device path."));
        return false;
    }
    if (!QFileInfo::exists(QStringLiteral("/usr/bin/udisksctl"))) {
        setOperationError(QStringLiteral("Mount helper (udisksctl) is not available."));
        return false;
    }
    std::shared_ptr<StorageAliveGuard> alive = m_storageAlive;
    std::thread([alive, dev]() {
        QProcess proc;
        proc.start(QStringLiteral("/usr/bin/udisksctl"),
                   {QStringLiteral("mount"), QStringLiteral("-b"), dev, QStringLiteral("--no-user-interaction")});
        proc.waitForFinished(12000);
        const bool ok = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
        const QString stdOut = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        const QString stdErr = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        QString mountedPath;
        const QString marker = QStringLiteral("Mounted ");
        const qsizetype atIdx = stdOut.indexOf(QStringLiteral(" at "));
        if (ok && atIdx >= 0 && stdOut.startsWith(marker)) {
            mountedPath = stdOut.mid(atIdx + 4).trimmed();
            while (mountedPath.endsWith(QLatin1Char('.'))) mountedPath.chop(1);
        }
        std::lock_guard<std::mutex> lock(alive->mu);
        if (!alive->owner) return;
        QMetaObject::invokeMethod(alive->owner, [alive, ok, stdErr, mountedPath]() {
            FilesBridge* self = nullptr;
            {
                std::lock_guard<std::mutex> innerLock(alive->mu);
                self = alive->owner;
            }
            if (!self) return;
            self->onStorageMountsChanged();
            if (ok && !mountedPath.isEmpty() && QDir(mountedPath).exists()) {
                self->clearOperationError();
                self->cd(mountedPath);
            } else if (!ok) {
                const QString msg = stdErr.isEmpty()
                    ? QStringLiteral("Mount failed. Check permissions or device state.")
                    : QStringLiteral("Mount failed: %1").arg(stdErr);
                self->setOperationError(msg);
            }
        }, Qt::QueuedConnection);
    }).detach();
    return true;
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

    std::shared_ptr<StorageAliveGuard> alive = m_storageAlive;
    std::thread([alive, cleanMount, dev, driveDev]() {
        bool unmounted = false;
        QString lastErr;
        if (QFileInfo::exists(QStringLiteral("/usr/bin/udisksctl")) && dev.startsWith(QStringLiteral("/dev/"))) {
            QProcess proc;
            proc.start(QStringLiteral("/usr/bin/udisksctl"),
                       {QStringLiteral("unmount"), QStringLiteral("-b"), dev, QStringLiteral("--no-user-interaction")});
            proc.waitForFinished(12000);
            unmounted = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
            if (!unmounted) {
                lastErr = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            }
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
            if (!unmounted) {
                const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                if (!err.isEmpty()) lastErr = err;
            }
        }
        if (!unmounted) {
            QProcess proc;
            proc.start(QStringLiteral("/bin/umount"), {cleanMount});
            proc.waitForFinished(10000);
            unmounted = (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0);
            if (!unmounted) {
                const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
                if (!err.isEmpty()) lastErr = err;
            }
        }

        std::lock_guard<std::mutex> lock(alive->mu);
        if (!alive->owner) return;
        QMetaObject::invokeMethod(alive->owner, [alive, unmounted, lastErr]() {
            FilesBridge* self = nullptr;
            {
                std::lock_guard<std::mutex> innerLock(alive->mu);
                self = alive->owner;
            }
            if (self) {
                if (!unmounted) {
                    const QString msg = lastErr.isEmpty()
                        ? QStringLiteral("Failed to eject device. It may still be in use.")
                        : QStringLiteral("Failed to eject device: %1").arg(lastErr);
                    self->setOperationError(msg);
                } else {
                    self->clearOperationError();
                }
                emit self->sidebarLocationsChanged();
            }
        }, Qt::QueuedConnection);
    }).detach();

    return true;
}

QVariantList FilesBridge::fileList() const {
    return m_fileModel.toVariantList();
}

FileEntryRecord FilesBridge::buildEntryRecord(const QFileInfo& info, const QString& relativePath) const {
    FileEntryRecord rec;
    rec.name = info.fileName();
    rec.path = info.absoluteFilePath();
    rec.relativePath = relativePath;
    rec.isDir = info.isDir();
    rec.isSymLink = info.isSymLink();
    rec.isHidden = info.isHidden() || rec.name.startsWith(QLatin1Char('.'));

    if (rec.isDir) {
        rec.sizeBytes = 0;
        rec.sizeStr = QStringLiteral("--");
    } else {
        rec.sizeBytes = info.size();
        rec.sizeStr = format_size_str(rec.sizeBytes);
    }

    const QDateTime lm = info.lastModified();
    rec.modifiedMs = lm.toMSecsSinceEpoch();
    rec.modified = lm.toString(QStringLiteral("MMM d, yyyy h:mm AP"));

    classify_file_entry(info, homePath(), rec.iconKind, rec.iconName, rec.kind);

    try {
        auto tag = tinexus::files::TagManager::instance().get_tag(
            std::filesystem::path(rec.path.toStdString()));
        rec.tag = tag.has_value() ? QString::fromStdString(tag.value()) : QString();
    } catch (...) {
        rec.tag.clear();
    }
    return rec;
}

void FilesBridge::loadFolderViewPrefs() {
    m_folderViewPrefs.clear();
    QFile f(folder_views_config_path());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject root = doc.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (!it.value().isObject()) continue;
        const QJsonObject obj = it.value().toObject();
        FolderViewPref pref;
        pref.viewMode = std::clamp(obj.value(QStringLiteral("viewMode")).toInt(0), 0, 3);
        pref.sortColumn = obj.value(QStringLiteral("sortColumn")).toString(QStringLiteral("name")).toLower();
        if (pref.sortColumn != QStringLiteral("name") &&
            pref.sortColumn != QStringLiteral("modified") &&
            pref.sortColumn != QStringLiteral("size") &&
            pref.sortColumn != QStringLiteral("kind")) {
            pref.sortColumn = QStringLiteral("name");
        }
        pref.sortAscending = obj.value(QStringLiteral("sortAscending")).toBool(true);
        m_folderViewPrefs[it.key().toStdString()] = std::move(pref);
    }
}

void FilesBridge::saveFolderViewPrefs() const {
    const QString path = folder_views_config_path();
    QJsonObject root;
    int saved = 0;
    for (const auto& kv : m_folderViewPrefs) {
        if (++saved > 512) break;
        QJsonObject obj;
        obj.insert(QStringLiteral("viewMode"), kv.second.viewMode);
        obj.insert(QStringLiteral("sortColumn"), kv.second.sortColumn);
        obj.insert(QStringLiteral("sortAscending"), kv.second.sortAscending);
        root.insert(QString::fromStdString(kv.first), obj);
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (!atomic_write_bytes(path, payload, 0644)) {
        tinexus::log::warn("[files] Failed to save folder view preferences to '{}'", path.toStdString());
    }
}

void FilesBridge::loadFavorites() {
    m_favorites.clear();
    const QString home = homePath();
    auto seedDefaults = [this, &home]() {
        m_favorites = {
            {QStringLiteral("Home"), home, QStringLiteral("sidebar/home")},
            {QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"), QStringLiteral("sidebar/desktop")},
            {QStringLiteral("Documents"), home + QStringLiteral("/Documents"), QStringLiteral("sidebar/documents")},
            {QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"), QStringLiteral("sidebar/downloads")},
            {QStringLiteral("Pictures"), home + QStringLiteral("/Pictures"), QStringLiteral("sidebar/pictures")},
            {QStringLiteral("Videos"), home + QStringLiteral("/Videos"), QStringLiteral("sidebar/videos")},
        };
    };

    QFile f(favorites_config_path());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        seedDefaults();
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) {
        seedDefaults();
        return;
    }
    const QJsonArray arr = doc.array();
    for (const QJsonValue& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString p = QDir::cleanPath(obj.value(QStringLiteral("path")).toString());
        if (p.isEmpty()) continue;
        // Hide the legacy default "/opt/tinexus-apps" favorite when that folder does not exist.
        // All other user favorites are kept untouched.
        if (p == QLatin1String("/opt/tinexus-apps") && !QFileInfo(p).isDir()) continue;
        QString lbl = obj.value(QStringLiteral("label")).toString();
        if (lbl.isEmpty()) lbl = QFileInfo(p).fileName();
        if (lbl.isEmpty()) lbl = p;
        QString icon = obj.value(QStringLiteral("iconName")).toString();
        if (icon.isEmpty()) icon = QStringLiteral("sidebar/folder");
        m_favorites.push_back(FavoriteEntry{lbl, p, icon});
    }
    if (m_favorites.empty()) {
        seedDefaults();
    }
}

void FilesBridge::saveFavorites() const {
    QJsonArray arr;
    for (const auto& fav : m_favorites) {
        QJsonObject obj;
        obj.insert(QStringLiteral("label"), fav.label);
        obj.insert(QStringLiteral("path"), fav.path);
        obj.insert(QStringLiteral("iconName"), fav.iconName);
        arr.append(obj);
    }
    atomic_write_bytes(favorites_config_path(), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void FilesBridge::loadSidebarState() {
    QFile f(sidebar_ui_state_path());
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("sidebarWidth"))) {
        m_sidebarWidth = std::clamp(obj.value(QStringLiteral("sidebarWidth")).toInt(204), 160, 340);
    }
    if (obj.contains(QStringLiteral("sidebarCollapsed"))) {
        m_sidebarCollapsed = obj.value(QStringLiteral("sidebarCollapsed")).toBool(false);
    }
    m_collapsedSidebarSections.clear();
    if (obj.contains(QStringLiteral("collapsedSections")) && obj.value(QStringLiteral("collapsedSections")).isArray()) {
        const QJsonArray arr = obj.value(QStringLiteral("collapsedSections")).toArray();
        for (const QJsonValue& v : arr) {
            const QString key = v.toString().trimmed();
            if (!key.isEmpty() && !m_collapsedSidebarSections.contains(key)) {
                m_collapsedSidebarSections.append(key);
            }
        }
    }
}

void FilesBridge::saveSidebarState() const {
    QJsonObject obj;
    obj.insert(QStringLiteral("sidebarWidth"), m_sidebarWidth);
    obj.insert(QStringLiteral("sidebarCollapsed"), m_sidebarCollapsed);
    QJsonArray secArr;
    for (const QString& key : m_collapsedSidebarSections) {
        secArr.append(key);
    }
    obj.insert(QStringLiteral("collapsedSections"), secArr);
    atomic_write_bytes(sidebar_ui_state_path(), QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void FilesBridge::setSidebarWidth(int width) {
    const int clamped = std::clamp(width, 160, 340);
    if (m_sidebarWidth != clamped) {
        m_sidebarWidth = clamped;
        saveSidebarState();
        emit sidebarStateChanged();
    }
}

void FilesBridge::resetSidebarWidth() {
    setSidebarWidth(204);
}

void FilesBridge::setSidebarCollapsed(bool collapsed) {
    if (m_sidebarCollapsed != collapsed) {
        m_sidebarCollapsed = collapsed;
        saveSidebarState();
        emit sidebarStateChanged();
    }
}

void FilesBridge::toggleSidebar() {
    setSidebarCollapsed(!m_sidebarCollapsed);
}

bool FilesBridge::isSidebarSectionCollapsed(const QString& section) const {
    return m_collapsedSidebarSections.contains(section.trimmed());
}

void FilesBridge::toggleSidebarSection(const QString& section) {
    const QString key = section.trimmed();
    if (key.isEmpty()) return;
    if (m_collapsedSidebarSections.contains(key)) {
        m_collapsedSidebarSections.removeAll(key);
    } else {
        m_collapsedSidebarSections.append(key);
    }
    saveSidebarState();
    emit sidebarStateChanged();
    emit sidebarLocationsChanged();
}

bool FilesBridge::isFavorite(const QString& path) const {
    const QString clean = QDir::cleanPath(path);
    for (const auto& fav : m_favorites) {
        if (QDir::cleanPath(fav.path) == clean) return true;
    }
    return false;
}

bool FilesBridge::addFavorite(const QString& path, const QString& label) {
    const QString clean = QDir::cleanPath(path);
    if (clean.isEmpty() || !QFileInfo(clean).isDir()) return false;
    if (isFavorite(clean)) return true;

    QString lbl = label.trimmed();
    if (lbl.isEmpty()) lbl = QFileInfo(clean).fileName();
    if (lbl.isEmpty()) lbl = clean;

    QString kind, iconName, kindLabel;
    classify_file_entry(QFileInfo(clean), homePath(), kind, iconName, kindLabel);
    if (iconName == QStringLiteral("folders/folder-home")) iconName = QStringLiteral("sidebar/home");
    else if (iconName == QStringLiteral("folders/folder-desktop")) iconName = QStringLiteral("sidebar/desktop");
    else if (iconName == QStringLiteral("folders/folder-documents")) iconName = QStringLiteral("sidebar/documents");
    else if (iconName == QStringLiteral("folders/folder-downloads")) iconName = QStringLiteral("sidebar/downloads");
    else if (iconName == QStringLiteral("folders/folder-pictures")) iconName = QStringLiteral("sidebar/pictures");
    else if (iconName == QStringLiteral("folders/folder-videos")) iconName = QStringLiteral("sidebar/videos");
    else if (iconName == QStringLiteral("folders/folder-apps")) iconName = QStringLiteral("sidebar/apps");
    else iconName = QStringLiteral("folders/folder");

    m_favorites.push_back(FavoriteEntry{lbl, clean, iconName});
    saveFavorites();
    emit sidebarLocationsChanged();
    return true;
}

bool FilesBridge::removeFavorite(const QString& path) {
    const QString clean = QDir::cleanPath(path);
    if (clean == QDir::cleanPath(homePath())) return false; // keep Home pinned
    for (auto it = m_favorites.begin(); it != m_favorites.end(); ++it) {
        if (QDir::cleanPath(it->path) == clean) {
            m_favorites.erase(it);
            saveFavorites();
            emit sidebarLocationsChanged();
            return true;
        }
    }
    return false;
}

bool FilesBridge::moveFavorite(int fromIndex, int toIndex) {
    const int n = static_cast<int>(m_favorites.size());
    // Index 0 (Home) stays pinned at top
    if (fromIndex <= 0 || fromIndex >= n || toIndex <= 0 || toIndex >= n || fromIndex == toIndex) {
        return false;
    }
    FavoriteEntry item = std::move(m_favorites[static_cast<size_t>(fromIndex)]);
    m_favorites.erase(m_favorites.begin() + fromIndex);
    m_favorites.insert(m_favorites.begin() + toIndex, std::move(item));
    saveFavorites();
    emit sidebarLocationsChanged();
    return true;
}

bool FilesBridge::moveFavoritePath(const QString& path, int delta) {
    const QString clean = QDir::cleanPath(path);
    for (int i = 0; i < static_cast<int>(m_favorites.size()); ++i) {
        if (QDir::cleanPath(m_favorites[static_cast<size_t>(i)].path) == clean) {
            return moveFavorite(i, i + delta);
        }
    }
    return false;
}

void FilesBridge::recordCurrentFolderPref() {
    if (m_isSearching || m_currentPath.isEmpty()) return;
    FolderViewPref pref;
    pref.viewMode = m_viewMode;
    pref.sortColumn = m_sortColumn;
    pref.sortAscending = m_sortAscending;
    m_folderViewPrefs[m_currentPath.toStdString()] = pref;
    saveFolderViewPrefs();
}

QAbstractListModel* FilesBridge::columnModelAt(int colIdx) const {
    if (colIdx < 0 || colIdx >= static_cast<int>(m_columnModels.size())) return nullptr;
    return m_columnModels[static_cast<size_t>(colIdx)].get();
}

QString FilesBridge::columnPathAt(int colIdx) const {
    if (colIdx < 0 || colIdx >= m_columnsData.size()) return {};
    return m_columnsData[colIdx].toMap().value(QStringLiteral("path")).toString();
}

QVariantList FilesBridge::columnItemsAt(int colIdx) const {
    if (colIdx < 0 || colIdx >= static_cast<int>(m_columnsData.size())) return {};
    return m_columnsData[colIdx].toMap().value(QStringLiteral("items")).toList();
}

void FilesBridge::ensureColumnModelCount(int count) {
    const int target = std::max(0, count);
    const int oldCount = static_cast<int>(m_columnModels.size());
    if (oldCount == target) return;
    if (oldCount < target) {
        m_columnModels.reserve(static_cast<size_t>(target));
        while (static_cast<int>(m_columnModels.size()) < target) {
            m_columnModels.push_back(std::make_unique<FileEntryListModel>(this));
        }
    } else {
        m_columnModels.resize(static_cast<size_t>(target));
    }
    emit columnsCountChanged();
}

std::vector<FileEntryRecord> FilesBridge::getFolderEntryRecords(const QString& folderPath) const {
    std::vector<FileEntryRecord> recs;
    QDir dir(folderPath);
    if (!dir.exists()) return recs;

    QDir::Filters filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles) filters |= QDir::Hidden;
    const QFileInfoList entries = dir.entryInfoList(filters, QDir::NoSort);
    recs.reserve(static_cast<size_t>(entries.size()));
    for (const auto& info : entries) {
        recs.push_back(const_cast<FilesBridge*>(this)->buildEntryRecord(info));
    }
    sort_entry_records(recs, m_sortColumn, m_sortAscending);
    return recs;
}

void FilesBridge::rebuildColumnsData() {
    m_columnsData.clear();
    m_activeColumnIndex = 0;
    const auto& rootRecs = m_isSearching ? m_searchEntries : m_dirEntries;
    ensureColumnModelCount(1);
    m_columnModels[0]->resetEntries(rootRecs);

    QVariantMap rootCol;
    rootCol[QStringLiteral("columnIndex")] = 0;
    rootCol[QStringLiteral("path")] = m_currentPath;
    rootCol[QStringLiteral("dirName")] = m_isSearching ? QStringLiteral("Search Results") : currentDirName();
    rootCol[QStringLiteral("selectedIndex")] = -1;
    rootCol[QStringLiteral("items")] = m_columnModels[0]->toVariantList();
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
        const QFileInfo targetInfo(targetPath);
        const QString targetCanon = targetInfo.canonicalFilePath();
        bool createsCycle = (targetInfo.isSymLink() && targetCanon.isEmpty());
        if (!createsCycle && !targetCanon.isEmpty()) {
            for (int c = 0; c <= colIdx; ++c) {
                const QString colPath = newCols[c].toMap().value(QStringLiteral("path")).toString();
                if (colPath.isEmpty()) continue;
                const QString colCanon = QFileInfo(colPath).canonicalFilePath();
                if (!colCanon.isEmpty() && colCanon == targetCanon) {
                    createsCycle = true;
                    break;
                }
            }
        }
        if (createsCycle) {
            ensureColumnModelCount(colIdx + 1);
            m_columnsData = newCols;
            m_activeColumnIndex = colIdx;
            m_columnsVersion++;
            emit columnsDataChanged();
            return;
        }
        std::vector<FileEntryRecord> subRecs = getFolderEntryRecords(targetPath);
        ensureColumnModelCount(colIdx + 2);
        m_columnModels[static_cast<size_t>(colIdx + 1)]->resetEntries(subRecs);
        QVariantMap nextCol;
        nextCol[QStringLiteral("columnIndex")] = colIdx + 1;
        nextCol[QStringLiteral("path")] = targetPath;
        nextCol[QStringLiteral("dirName")] = item[QStringLiteral("name")].toString();
        nextCol[QStringLiteral("selectedIndex")] = -1;
        nextCol[QStringLiteral("items")] = m_columnModels[static_cast<size_t>(colIdx + 1)]->toVariantList();
        newCols.append(nextCol);
    } else {
        ensureColumnModelCount(colIdx + 1);
    }

    m_columnsData = newCols;
    m_activeColumnIndex = colIdx;
    m_columnsVersion++;
    emit columnsDataChanged();
}

void FilesBridge::navigateColumnKeyboard(int dx, int dy) {
    if (m_columnsData.isEmpty()) {
        rebuildColumnsData();
    }
    if (m_columnsData.isEmpty()) return;

    int col = std::clamp(m_activeColumnIndex, 0, static_cast<int>(m_columnsData.size()) - 1);
    if (dx < 0 && col > 0) {
        col--;
        const int selIdx = std::max(0, getColumnSelectedIndex(col));
        selectColumnItem(col, selIdx);
        return;
    }
    if (dx > 0) {
        if (col + 1 < static_cast<int>(m_columnsData.size())) {
            const QVariantMap nextCol = m_columnsData[col + 1].toMap();
            const QVariantList nextItems = nextCol.value(QStringLiteral("items")).toList();
            if (!nextItems.isEmpty()) {
                selectColumnItem(col + 1, 0);
            }
        }
        return;
    }
    if (dy != 0) {
        const QVariantMap colMap = m_columnsData[col].toMap();
        const QVariantList items = colMap.value(QStringLiteral("items")).toList();
        if (items.isEmpty()) return;
        const int cur = getColumnSelectedIndex(col);
        const int next = (cur < 0)
                             ? (dy > 0 ? 0 : static_cast<int>(items.size()) - 1)
                             : std::clamp(cur + dy, 0, static_cast<int>(items.size()) - 1);
        selectColumnItem(col, next);
    }
}

int FilesBridge::jumpToPrefix(const QString& prefix, bool cycleSameChar) {
    if (prefix.isEmpty()) return -1;
    const auto& entries = m_fileModel.entries();
    const int n = static_cast<int>(entries.size());
    if (n <= 0) return -1;

    int startIdx = 0;
    if (cycleSameChar && prefix.size() == 1 && !m_selectedPaths.isEmpty()) {
        const int curIdx = m_fileModel.indexOfPath(m_selectedPaths.first());
        if (curIdx >= 0 && entries[static_cast<size_t>(curIdx)].name.startsWith(prefix, Qt::CaseInsensitive)) {
            startIdx = (curIdx + 1) % n;
        }
    }

    for (int offset = 0; offset < n; ++offset) {
        const int idx = (startIdx + offset) % n;
        if (entries[static_cast<size_t>(idx)].name.startsWith(prefix, Qt::CaseInsensitive)) {
            selectItem(entries[static_cast<size_t>(idx)].path);
            return idx;
        }
    }
    return -1;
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
        recordCurrentFolderPref();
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
    const auto& entries = m_fileModel.entries();
    if (entries.empty()) return;

    int targetIdx = -1;
    int anchorIdx = -1;
    QString anchorPath = !m_selectionAnchorPath.isEmpty()
        ? m_selectionAnchorPath
        : (m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.first());

    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        const QString& p = entries[static_cast<size_t>(i)].path;
        if (p == targetPath) targetIdx = i;
        if (!anchorPath.isEmpty() && p == anchorPath) anchorIdx = i;
    }

    if (targetIdx == -1 && m_viewMode == 2) {
        // Column View Shift+Click support for subfolder columns (colIdx >= 1) (H-6).
        for (int c = 0; c < m_columnsData.size(); ++c) {
            const QVariantMap colMap = m_columnsData[c].toMap();
            const QVariantList items = colMap.value(QStringLiteral("items")).toList();
            int cTarget = -1;
            int cAnchor = -1;
            for (int i = 0; i < items.size(); ++i) {
                const QString p = items[i].toMap().value(QStringLiteral("path")).toString();
                if (p == targetPath) cTarget = i;
                if (!anchorPath.isEmpty() && p == anchorPath) cAnchor = i;
            }
            if (cTarget != -1) {
                if (cAnchor == -1) {
                    cAnchor = 0;
                    m_selectionAnchorPath = items[0].toMap().value(QStringLiteral("path")).toString();
                } else if (m_selectionAnchorPath.isEmpty()) {
                    m_selectionAnchorPath = anchorPath;
                }
                m_selectionLeadPath = targetPath;
                const int start = std::min(cAnchor, cTarget);
                const int end = std::max(cAnchor, cTarget);
                m_selectedPaths.clear();
                m_selectedPaths.reserve(end - start + 1);
                for (int i = start; i <= end; ++i) {
                    m_selectedPaths.append(items[i].toMap().value(QStringLiteral("path")).toString());
                }
                m_activeColumnIndex = c;
                if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
                    m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
                }
                emit selectedPathsChanged();
                emit selectedPathChanged();
                return;
            }
        }
    }

    if (targetIdx == -1) return;
    if (anchorIdx == -1) {
        anchorIdx = 0;
        m_selectionAnchorPath = entries[0].path;
    } else if (m_selectionAnchorPath.isEmpty()) {
        m_selectionAnchorPath = anchorPath;
    }
    m_selectionLeadPath = targetPath;

    const int start = std::min(anchorIdx, targetIdx);
    const int end = std::max(anchorIdx, targetIdx);

    m_selectedPaths.clear();
    m_selectedPaths.reserve(end - start + 1);
    for (int i = start; i <= end; ++i) {
        m_selectedPaths.append(entries[static_cast<size_t>(i)].path);
    }
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
    }
    emit selectedPathsChanged();
    emit selectedPathChanged();
}

void FilesBridge::selectAll() {
    m_selectedPaths.clear();
    const auto& entries = m_fileModel.entries();
    m_selectedPaths.reserve(static_cast<qsizetype>(entries.size()));
    for (const auto& entry : entries) {
        m_selectedPaths.append(entry.path);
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
    // Clear stale column cursor highlight (H-7).
    bool colsChanged = false;
    for (int i = 0; i < m_columnsData.size(); ++i) {
        QVariantMap col = m_columnsData[i].toMap();
        if (col.value(QStringLiteral("selectedIndex"), -1).toInt() != -1) {
            col[QStringLiteral("selectedIndex")] = -1;
            m_columnsData[i] = col;
            colsChanged = true;
        }
    }
    if (colsChanged) {
        m_columnsVersion++;
        emit columnsDataChanged();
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
    for (const auto& p : std::as_const(m_selectedPaths)) {
        setTagOnItem(p, tagName);
    }
}

void FilesBridge::loadDirectory(const QString& path, bool addToHistory, bool applyFolderMemory, bool preserveSelection) {
    if (m_isSearching) {
        clearSearch();
    }
    if (path == QStringLiteral("tinexus://computer")) {
        unwatchDirectory();
        m_currentPath = path;
        clearAddressError();
        clearSelection();
        m_dirEntries.clear();
        m_fileModel.resetEntries(m_dirEntries);
        if (addToHistory) {
            if (m_historyIndex >= 0 && m_historyIndex + 1 < static_cast<int>(m_history.size())) {
                m_history.erase(m_history.begin() + m_historyIndex + 1, m_history.end());
            }
            m_history.push_back(path);
            m_historyIndex = static_cast<int>(m_history.size()) - 1;
            emit navigationChanged();
        }
        emit currentPathChanged();
        emit fileListChanged();
        refreshUnmountedVolumesAsync();
        refreshThisComputerAsync();
        emit sidebarLocationsChanged();
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
            active.currentPath = m_currentPath;
            active.title = currentDirName();
            active.history = m_history;
            active.historyIndex = m_historyIndex;
            active.selectedPaths = m_selectedPaths;
            emit tabsChanged();
        }
        return;
    }
    QDir dir(path);
    if (!dir.exists()) {
        tinexus::log::warn("[files] Path does not exist: {}", path.toStdString());
        setOperationError(QStringLiteral("Folder does not exist: \"%1\".").arg(QFileInfo(path).fileName().isEmpty() ? path : QFileInfo(path).fileName()));
        return;
    }

    QString canonical = dir.canonicalPath();
    if (canonical.isEmpty()) canonical = path;

    const bool pathChanged = (canonical != m_currentPath);
    m_currentPath = canonical;
    clearAddressError();
    if (pathChanged && !preserveSelection) {
        clearSelection();
    }

    if (applyFolderMemory) {
        const auto prefIt = m_folderViewPrefs.find(canonical.toStdString());
        const int targetView = (prefIt != m_folderViewPrefs.end()) ? prefIt->second.viewMode : 0;
        const QString targetCol = (prefIt != m_folderViewPrefs.end()) ? prefIt->second.sortColumn : QStringLiteral("name");
        const bool targetAsc = (prefIt != m_folderViewPrefs.end()) ? prefIt->second.sortAscending : true;
        if (m_viewMode != targetView) {
            m_viewMode = targetView;
            emit viewModeChanged();
        }
        if (m_sortColumn != targetCol || m_sortAscending != targetAsc) {
            m_sortColumn = targetCol;
            m_sortAscending = targetAsc;
            emit sortChanged();
        }
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
            active.viewMode = m_viewMode;
            active.sortColumn = m_sortColumn;
            active.sortAscending = m_sortAscending;
        }
    }

    if (addToHistory) {
        if (m_historyIndex >= 0 && m_historyIndex + 1 < static_cast<int>(m_history.size())) {
            m_history.erase(m_history.begin() + m_historyIndex + 1, m_history.end());
        }
        m_history.push_back(canonical);
        m_historyIndex = static_cast<int>(m_history.size()) - 1;
        emit navigationChanged();
    }

    // Cancel any in-flight async directory scan & pending debounced inotify batch.
    m_loadGeneration++;
    if (m_loadStopFlag) {
        m_loadStopFlag->store(true, std::memory_order_release);
        m_loadStopFlag.reset();
    }
    if (m_isLoadingDirectory) {
        m_isLoadingDirectory = false;
        emit isLoadingDirectoryChanged();
    }
    m_pendingFsEvents.clear();
    m_pendingFsOverflow = false;
    m_pendingFsSelfRemoved = false;
    m_inotifyDebounceTimer.stop();

    m_dirEntries.clear();

    // Detect unreadable folders (e.g. chmod 000) explicitly instead of showing an empty folder.
    const QByteArray dirNative = QFile::encodeName(canonical);
    DIR* probe = ::opendir(dirNative.constData());
    if (probe) {
        if (m_operationError.startsWith(QStringLiteral("Permission denied opening folder ")) ||
            m_operationError.startsWith(QStringLiteral("Cannot open folder "))) {
            clearOperationError();
        }
    } else {
        const int err = errno;
        if (err == EACCES || err == EPERM) {
            setOperationError(QStringLiteral("Permission denied opening folder \"%1\".").arg(QFileInfo(canonical).fileName()));
        } else {
            setOperationError(QStringLiteral("Cannot open folder \"%1\": %2")
                                  .arg(QFileInfo(canonical).fileName(), QString::fromUtf8(std::strerror(err))));
        }
    }

    const bool includeHidden = m_showHiddenFiles || isInTrash();
    constexpr size_t kSyncFastLimit = 250;
    bool moreRemaining = false;

    if (probe) {
        while (struct dirent* de = ::readdir(probe)) {
            const char* dname = de->d_name;
            if (!dname || (dname[0] == '.' && (dname[1] == '\0' || (dname[1] == '.' && dname[2] == '\0')))) {
                continue;
            }
            const QString name = QFile::decodeName(dname);
            if (!includeHidden && name.startsWith(QLatin1Char('.'))) continue;
            if (m_dirEntries.size() >= kSyncFastLimit) {
                moreRemaining = true;
                break;
            }
            const QString fullPath = (canonical == QStringLiteral("/"))
                ? (QStringLiteral("/") + name)
                : (canonical + QLatin1Char('/') + name);
            m_dirEntries.push_back(buildEntryRecord(QFileInfo(fullPath)));
        }
        ::closedir(probe);
    }

    sort_entry_records(m_dirEntries, m_sortColumn, m_sortAscending);
    m_fileModel.resetEntries(m_dirEntries);

    if (!m_desktopMode && !m_dirEntries.empty() && m_selectedPaths.isEmpty() && !pathChanged) {
        m_selectedPaths = QStringList{m_dirEntries.front().path};
        m_selectionAnchorPath = m_selectedPaths.first();
        m_selectionLeadPath = m_selectedPaths.first();
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
    if (m_desktopMode) {
        syncDesktopLayout(false);
    }

    emit currentPathChanged();
    emit fileListChanged();
    if (m_viewMode == 2) {
        rebuildColumnsData();
    }

    // inotify Live Watcher: Ensure active directory is watched by inotify
    watchDirectory(m_currentPath);

    // Tabs: Sync active tab state
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.currentPath = m_currentPath;
        active.title = currentDirName();
        active.history = m_history;
        active.historyIndex = m_historyIndex;
        active.selectedPaths = m_selectedPaths;
        emit tabsChanged();
    }

    // Large directory (>250 entries): stream & sort full listing off the UI thread.
    if (moreRemaining) {
        const uint64_t loadGen = m_loadGeneration;
        const QString sortCol = m_sortColumn;
        const bool sortAsc = m_sortAscending;
        auto stopFlag = std::make_shared<std::atomic<bool>>(false);
        m_loadStopFlag = stopFlag;
        m_isLoadingDirectory = true;
        emit isLoadingDirectoryChanged();

        const auto guard = m_storageAlive;
        const QByteArray dirPathNative = dirNative;
        const QString home = homePath();
        std::thread([this, guard, stopFlag, loadGen, canonical, dirPathNative, includeHidden, sortCol, sortAsc, pathChanged]() {
            DIR* d = ::opendir(dirPathNative.constData());
            if (!d) {
                std::lock_guard<std::mutex> lock(guard->mu);
                if (!guard->owner) return;
                QMetaObject::invokeMethod(guard->owner, [this, loadGen]() {
                    if (m_loadGeneration != loadGen) return;
                    m_isLoadingDirectory = false;
                    emit isLoadingDirectoryChanged();
                }, Qt::QueuedConnection);
                return;
            }
            std::vector<FileEntryRecord> all;
            all.reserve(1024);
            while (struct dirent* de = ::readdir(d)) {
                if (stopFlag->load(std::memory_order_acquire)) {
                    ::closedir(d);
                    return;
                }
                const char* dname = de->d_name;
                if (!dname || (dname[0] == '.' && (dname[1] == '\0' || (dname[1] == '.' && dname[2] == '\0')))) {
                    continue;
                }
                const QString name = QFile::decodeName(dname);
                if (!includeHidden && name.startsWith(QLatin1Char('.'))) continue;
                const QString fullPath = (canonical == QStringLiteral("/"))
                    ? (QStringLiteral("/") + name)
                    : (canonical + QLatin1Char('/') + name);
                all.push_back(buildEntryRecord(QFileInfo(fullPath)));
            }
            ::closedir(d);
            if (stopFlag->load(std::memory_order_acquire)) return;

            sort_entry_records(all, sortCol, sortAsc);
            if (stopFlag->load(std::memory_order_acquire)) return;

            auto result = std::make_shared<std::vector<FileEntryRecord>>(std::move(all));
            std::lock_guard<std::mutex> lock(guard->mu);
            if (!guard->owner) return;
            QMetaObject::invokeMethod(guard->owner, [this, loadGen, canonical, result, pathChanged]() {
                if (m_loadGeneration != loadGen || m_currentPath != canonical) return;
                m_dirEntries = std::move(*result);
                if (!m_isSearching) {
                    m_fileModel.resetEntries(m_dirEntries);
                }
                if (!m_desktopMode && !m_dirEntries.empty() && m_selectedPaths.isEmpty() && !pathChanged) {
                    m_selectedPaths = QStringList{m_dirEntries.front().path};
                    m_selectionAnchorPath = m_selectedPaths.first();
                    m_selectionLeadPath = m_selectedPaths.first();
                    emit selectedPathsChanged();
                    emit selectedPathChanged();
                }
                if (m_desktopMode) {
                    syncDesktopLayout(false);
                }
                m_isLoadingDirectory = false;
                emit isLoadingDirectoryChanged();
                emit fileListChanged();
                if (m_viewMode == 2) rebuildColumnsData();
            }, Qt::QueuedConnection);
        }).detach();
    }
}

void FilesBridge::cd(const QString& path) {
    loadDirectory(path, true, true);
}

void FilesBridge::goUp() {
    if (isSpecialPage()) return;
    QDir dir(m_currentPath);
    if (dir.cdUp()) {
        loadDirectory(dir.absolutePath(), true, true);
    }
}

void FilesBridge::goBack() {
    if (canGoBack()) {
        m_historyIndex--;
        emit navigationChanged();
        loadDirectory(m_history[static_cast<size_t>(m_historyIndex)], false, true);
    }
}

void FilesBridge::goForward() {
    if (canGoForward()) {
        m_historyIndex++;
        emit navigationChanged();
        loadDirectory(m_history[static_cast<size_t>(m_historyIndex)], false, true);
    }
}

QStringList FilesBridge::currentEntryNames() const {
    QStringList names;
    names.reserve(static_cast<qsizetype>(m_dirEntries.size()));
    for (const auto& entry : m_dirEntries) {
        names.append(entry.name);
    }
    return names;
}

void FilesBridge::syncDesktopLayout(bool forceSave) {
    if (!m_desktopMode) return;
    if (!m_desktopLayoutLoaded) {
        m_desktopLayout.load();
        m_desktopLayoutLoaded = true;
        if (m_sortColumn != m_desktopLayout.sortColumn() ||
            m_sortAscending != m_desktopLayout.sortAscending()) {
            m_sortColumn = m_desktopLayout.sortColumn();
            m_sortAscending = m_desktopLayout.sortAscending();
            sort_entry_records(m_dirEntries, m_sortColumn, m_sortAscending);
            m_fileModel.resetEntries(m_dirEntries);
            emit sortChanged();
        }
    }
    const QStringList names = currentEntryNames();
    m_desktopLayout.removeMissing(names);
    const bool changed = m_desktopLayout.ensurePositions(names, m_desktopViewportW, m_desktopViewportH);
    if (changed || forceSave) {
        m_desktopLayout.save();
    }
    ++m_desktopLayoutVersion;
    emit desktopPositionsChanged();
}

void FilesBridge::setDesktopMode(bool enabled) {
    if (m_desktopMode != enabled) {
        m_desktopMode = enabled;
        if (m_desktopMode) {
            // Never leave item 0 auto-selected on desktop startup.
            clearSelection();
            syncDesktopLayout(false);
        }
        emit desktopModeChanged();
    }
}

void FilesBridge::setDesktopLayoutPath(const QString& path) {
    m_desktopLayout.setStoragePath(path);
    m_desktopLayoutLoaded = false;
    if (m_desktopMode) {
        syncDesktopLayout(false);
    }
}

void FilesBridge::setDesktopViewport(int width, int height) {
    const int safeW = std::max(DesktopLayoutStore::kDefaultCellWidth, width);
    const int safeH = std::max(DesktopLayoutStore::kDefaultCellHeight, height);
    if (m_desktopViewportW == safeW && m_desktopViewportH == safeH) return;
    m_desktopViewportW = safeW;
    m_desktopViewportH = safeH;
    if (m_desktopMode) {
        syncDesktopLayout(false);
    }
}

QVariantMap FilesBridge::desktopPositions() const {
    return m_desktopLayout.positionsAsVariantMap(currentEntryNames(), m_desktopViewportW, m_desktopViewportH);
}

QVariantMap FilesBridge::desktopIconPosition(const QString& path) const {
    const QString name = QFileInfo(path).fileName();
    QPoint pt = m_desktopLayout.positionFor(name);
    pt = DesktopLayoutStore::clampPosition(pt.x(), pt.y(), m_desktopViewportW, m_desktopViewportH);
    QVariantMap out;
    out.insert(QStringLiteral("x"), pt.x());
    out.insert(QStringLiteral("y"), pt.y());
    return out;
}

void FilesBridge::moveDesktopItem(const QString& path, int x, int y) {
    if (path.isEmpty()) return;
    const QString name = QFileInfo(path).fileName();
    if (!m_desktopLayout.moveItem(name, x, y, currentEntryNames(), m_desktopViewportW, m_desktopViewportH)) {
        return;
    }
    m_desktopLayout.save();
    ++m_desktopLayoutVersion;
    emit desktopPositionsChanged();
}

void FilesBridge::moveDesktopItems(const QStringList& paths, int dx, int dy) {
    if (paths.isEmpty()) return;
    QStringList names;
    names.reserve(paths.size());
    for (const QString& p : paths) {
        const QString name = QFileInfo(p).fileName();
        if (!name.isEmpty()) names.append(name);
    }
    if (!m_desktopLayout.moveItems(names, dx, dy, currentEntryNames(), m_desktopViewportW, m_desktopViewportH)) {
        return;
    }
    m_desktopLayout.save();
    ++m_desktopLayoutVersion;
    emit desktopPositionsChanged();
}

void FilesBridge::setDesktopDragOrigin(int x, int y) {
    m_desktopDragOriginX = x;
    m_desktopDragOriginY = y;
}

bool FilesBridge::platformSupportsSystemDrag() const {
    return QGuiApplication::platformName() != QStringLiteral("offscreen");
}

void FilesBridge::cleanUpDesktop() {
    m_desktopLayout.cleanUpPositions(currentEntryNames(), m_desktopViewportW, m_desktopViewportH);
    m_desktopLayout.save();
    ++m_desktopLayoutVersion;
    emit desktopPositionsChanged();
}

void FilesBridge::sortDesktopBy(const QString& column, bool ascending) {
    const QString col = column.toLower();
    m_sortColumn = col;
    m_sortAscending = ascending;
    m_desktopLayout.setSort(col, ascending);
    sort_entry_records(m_dirEntries, m_sortColumn, m_sortAscending);
    m_fileModel.resetEntries(m_dirEntries);
    m_desktopLayout.cleanUpPositions(currentEntryNames(), m_desktopViewportW, m_desktopViewportH);
    m_desktopLayout.save();
    ++m_desktopLayoutVersion;
    emit sortChanged();
    emit fileListChanged();
    emit desktopPositionsChanged();
}

void FilesBridge::navigateDesktopArrow(int dx, int dy, bool extendSelection) {
    if (m_dirEntries.empty()) return;
    if (dx == 0 && dy == 0) return;

    QString curPath = !m_selectionLeadPath.isEmpty()
        ? m_selectionLeadPath
        : (!m_selectedPaths.isEmpty() ? m_selectedPaths.last() : QString());

    if (curPath.isEmpty()) {
        // Pick top-leftmost icon when nothing is selected yet.
        int bestIdx = 0;
        QPoint bestPt = DesktopLayoutStore::clampPosition(
            m_desktopLayout.positionFor(m_dirEntries[0].name).x(),
            m_desktopLayout.positionFor(m_dirEntries[0].name).y(),
            m_desktopViewportW, m_desktopViewportH);
        for (int i = 1; i < static_cast<int>(m_dirEntries.size()); ++i) {
            const QPoint pt = m_desktopLayout.positionFor(m_dirEntries[static_cast<size_t>(i)].name);
            if (pt.x() < bestPt.x() || (pt.x() == bestPt.x() && pt.y() < bestPt.y())) {
                bestPt = pt;
                bestIdx = i;
            }
        }
        selectItem(m_dirEntries[static_cast<size_t>(bestIdx)].path);
        return;
    }

    const QString curName = QFileInfo(curPath).fileName();
    const QPoint curPt = m_desktopLayout.positionFor(curName);
    int bestIdx = -1;
    double bestScore = 1e18;

    for (int i = 0; i < static_cast<int>(m_dirEntries.size()); ++i) {
        const auto& rec = m_dirEntries[static_cast<size_t>(i)];
        if (rec.path == curPath) continue;
        const QPoint pt = m_desktopLayout.positionFor(rec.name);
        const double vx = static_cast<double>(pt.x() - curPt.x());
        const double vy = static_cast<double>(pt.y() - curPt.y());
        const double primary = vx * dx + vy * dy;
        if (primary <= 4.0) continue; // strictly in requested direction
        const double perp = std::abs(vx * dy - vy * dx);
        const double score = primary + perp * 2.2;
        if (score < bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }

    if (bestIdx < 0) return;
    const QString targetPath = m_dirEntries[static_cast<size_t>(bestIdx)].path;
    if (extendSelection) {
        if (!m_selectedPaths.contains(targetPath)) {
            m_selectedPaths.append(targetPath);
        }
        m_selectionLeadPath = targetPath;
        emit selectedPathsChanged();
        emit selectedPathChanged();
    } else {
        selectItem(targetPath);
    }
}

bool FilesBridge::openSettingsAppearance() {
    if (qEnvironmentVariableIsSet("TINEXUS_NO_DETACHED_LAUNCH")) {
        tinexus::log::info("[files] Simulated Settings Appearance launch");
        return true;
    }
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/tinexus-settings-ui");
    QString exe = QFileInfo::exists(sibling) ? sibling : QStringLiteral("/usr/bin/tinexus-settings-ui");
    if (!QFileInfo::exists(exe)) exe = QStringLiteral("tinexus-settings-ui");
    if (!QProcess::startDetached(exe, {QStringLiteral("--page"), QStringLiteral("personalization")})) {
        setOperationError(QStringLiteral("Could not open Settings -> Appearance."));
        return false;
    }
    return true;
}

QVariantMap FilesBridge::getMultiFileSummary(const QStringList& paths) const {
    QVariantMap out;
    int fileCount = 0;
    int dirCount = 0;
    qint64 totalBytes = 0;
    QString parentDir;
    QStringList names;
    for (const QString& p : paths) {
        QFileInfo fi(p);
        if (!fi.exists()) continue;
        names.append(fi.fileName());
        if (parentDir.isEmpty()) parentDir = fi.absolutePath();
        else if (parentDir != fi.absolutePath()) parentDir = QStringLiteral("Multiple locations");
        if (fi.isDir()) {
            ++dirCount;
        } else {
            ++fileCount;
            totalBytes += fi.size();
        }
    }
    const int total = fileCount + dirCount;
    out[QStringLiteral("count")] = total;
    out[QStringLiteral("fileCount")] = fileCount;
    out[QStringLiteral("dirCount")] = dirCount;
    out[QStringLiteral("names")] = names;
    out[QStringLiteral("location")] = parentDir.isEmpty() ? m_currentPath : parentDir;
    QString sizeStr;
    if (totalBytes < 1024) sizeStr = QStringLiteral("%1 B").arg(totalBytes);
    else if (totalBytes < 1024 * 1024) sizeStr = QStringLiteral("%1 KB").arg(static_cast<double>(totalBytes) / 1024.0, 0, 'f', 1);
    else if (totalBytes < 1024 * 1024 * 1024) sizeStr = QStringLiteral("%1 MB").arg(static_cast<double>(totalBytes) / (1024.0 * 1024.0), 0, 'f', 1);
    else sizeStr = QStringLiteral("%1 GB").arg(static_cast<double>(totalBytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    out[QStringLiteral("sizeStr")] = dirCount > 0
        ? QStringLiteral("%1 (%2 folder%3)").arg(sizeStr).arg(dirCount).arg(dirCount == 1 ? QString() : QStringLiteral("s"))
        : sizeStr;
    QString kindStr;
    if (fileCount > 0 && dirCount > 0) kindStr = QStringLiteral("%1 files, %2 folders").arg(fileCount).arg(dirCount);
    else if (dirCount > 0) kindStr = (dirCount == 1) ? QStringLiteral("Folder") : QStringLiteral("%1 folders").arg(dirCount);
    else if (fileCount > 0) kindStr = (fileCount == 1) ? QStringLiteral("File") : QStringLiteral("%1 files").arg(fileCount);
    else kindStr = QStringLiteral("Empty selection");
    out[QStringLiteral("kind")] = kindStr;
    out[QStringLiteral("name")] = (total == 1 && !names.isEmpty())
        ? names.first()
        : QStringLiteral("%1 items").arg(total);
    return out;
}

bool FilesBridge::openNewWindow(const QString& path) {
    QString target = path.isEmpty() ? m_currentPath : path;
    if (target.isEmpty() || !QDir(target).exists()) {
        target = homePath();
    }
    if (qEnvironmentVariableIsSet("TINEXUS_NO_DETACHED_LAUNCH")) {
        tinexus::log::info("[files] Simulated new window launch at '{}'", target.toStdString());
        return true;
    }
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/tinexus-files");
    QString exe = QFileInfo::exists(sibling) ? sibling : QStringLiteral("/usr/bin/tinexus-files");
    if (!QFileInfo::exists(exe)) {
        exe = QStringLiteral("tinexus-files");
    }
    tinexus::log::info("[files] Launching new window '{}' at '{}'", exe.toStdString(), target.toStdString());
    return QProcess::startDetached(exe, {target});
}

void FilesBridge::openItem(const QString& path, bool isDir) {
    if (isDir) {
        if (m_desktopMode) {
            openNewWindow(path);
        } else {
            cd(path);
        }
    } else if (path.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
        tinexus::log::info("[files] Launching desktop entry: {}", path.toStdString());
        QString launchId;
        if (desktop_file_is_application(path, &launchId)) {
            const auto parsed = tinexus::common::desktop::parse_desktop_entry(std::filesystem::path(path.toStdString()));
            if (parsed &&
                tinexus::common::try_restore_single_instance_on_launch(
                    launchId.toStdString(), parsed->exec, parsed->terminal, parsed->single_main_window)) {
                tinexus::log::info("[files] Restored existing single-instance window for '{}'", launchId.toStdString());
                return;
            }
            notify_app_launch_started_ipc(launchId);
        }
        if (!QProcess::startDetached(QStringLiteral("gio"), {QStringLiteral("launch"), path})) {
            if (!QProcess::startDetached(QStringLiteral("xdg-open"), {path})) {
                QProcess::startDetached(QStringLiteral("gio"), {QStringLiteral("open"), path});
            }
        }
    } else if (isInstallablePackage(path)) {
        tinexus::log::info("[files] Opening app installer for: {}", path.toStdString());
        openAppInstaller(path);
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

bool FilesBridge::areAllSelectedDirs() const {
    if (m_selectedPaths.isEmpty()) return false;
    for (const QString& p : m_selectedPaths) {
        if (p.isEmpty() || !QFileInfo(p).isDir()) return false;
    }
    return true;
}

bool FilesBridge::areAllSelectedArchives() const {
    if (m_selectedPaths.isEmpty()) return false;
    for (const QString& p : m_selectedPaths) {
        QFileInfo fi(p);
        if (!fi.isFile() || !isArchiveFile(p)) return false;
    }
    return true;
}

bool FilesBridge::areAllSelectedFavorites() const {
    if (m_selectedPaths.isEmpty()) return false;
    for (const QString& p : m_selectedPaths) {
        if (!isFavorite(p)) return false;
    }
    return true;
}

bool FilesBridge::addSelectedToFavorites() {
    if (m_selectedPaths.isEmpty()) return false;
    bool any = false;
    for (const QString& p : m_selectedPaths) {
        if (QFileInfo(p).isDir()) {
            any = addFavorite(p) || any;
        }
    }
    return any;
}

bool FilesBridge::removeSelectedFromFavorites() {
    if (m_selectedPaths.isEmpty()) return false;
    bool any = false;
    for (const QString& p : m_selectedPaths) {
        any = removeFavorite(p) || any;
    }
    return any;
}

bool FilesBridge::openSelectedInNewTabs() {
    if (m_selectedPaths.isEmpty()) return false;
    const QStringList snapshot = m_selectedPaths;
    int firstTab = -1;
    for (const QString& p : snapshot) {
        if (QFileInfo(p).isDir()) {
            const int idx = createTab(p);
            if (idx >= 0 && firstTab < 0) firstTab = idx;
        }
    }
    if (firstTab >= 0) {
        switchTab(firstTab);
        return true;
    }
    return false;
}

bool FilesBridge::extractSelectedArchives() {
    if (m_selectedPaths.isEmpty()) return false;
    const QStringList snapshot = m_selectedPaths;
    bool any = false;
    for (const QString& p : snapshot) {
        if (QFileInfo(p).isFile() && isArchiveFile(p)) {
            any = extractArchive(p) || any;
        }
    }
    return any;
}

bool FilesBridge::openSelected() {
    if (m_selectedPaths.isEmpty()) return false;
    const QStringList snapshot = m_selectedPaths;
    if (snapshot.size() == 1) {
        const QString& p = snapshot.first();
        openItem(p, QFileInfo(p).isDir());
        return true;
    }
    bool openedAny = false;
    int firstDirTab = -1;
    for (const QString& p : snapshot) {
        QFileInfo fi(p);
        if (!fi.exists()) continue;
        if (fi.isDir()) {
            if (m_desktopMode) {
                openNewWindow(p);
            } else {
                const int idx = createTab(p);
                if (idx >= 0 && firstDirTab < 0) firstDirTab = idx;
            }
            openedAny = true;
        } else {
            openItem(p, false);
            openedAny = true;
        }
    }
    if (firstDirTab >= 0) {
        switchTab(firstDirTab);
    }
    return openedAny;
}

void FilesBridge::refresh() {
    loadDirectory(m_currentPath, false, false);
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
    if (!fi.exists() || !fi.isFile() || !fi.isReadable()) return {};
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

void FilesBridge::requestTextPreviewAsync(const QString& path, int maxBytes) {
    m_textPreviewGeneration++;
    if (m_textPreviewStopFlag) {
        m_textPreviewStopFlag->store(true, std::memory_order_release);
        m_textPreviewStopFlag.reset();
    }
    if (path.isEmpty()) {
        if (!m_textPreviewPath.isEmpty() || !m_textPreviewContent.isEmpty()) {
            m_textPreviewPath.clear();
            m_textPreviewContent.clear();
            emit textPreviewChanged();
        }
        return;
    }
    if (m_textPreviewPath == path) return;

    const uint64_t gen = m_textPreviewGeneration;
    const int clampedBytes = std::clamp(maxBytes, 512, 65536);
    auto stopFlag = std::make_shared<std::atomic<bool>>(false);
    m_textPreviewStopFlag = stopFlag;
    auto guard = m_storageAlive;
    std::thread([this, guard, stopFlag, gen, path, clampedBytes]() {
        if (stopFlag->load(std::memory_order_acquire)) return;
        QString result;
        QFileInfo fi(path);
        if (fi.exists() && fi.isFile() && fi.isReadable()) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray raw = f.read(clampedBytes);
                if (raw.contains('\0')) {
                    result = QStringLiteral("[Binary file — %1]").arg(fi.size() < 1024
                        ? QStringLiteral("%1 B").arg(fi.size())
                        : QStringLiteral("%1 KB").arg(fi.size() / 1024));
                } else {
                    result = QString::fromUtf8(raw);
                }
            }
        }
        if (stopFlag->load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> lock(guard->mu);
        if (!guard->owner) return;
        QMetaObject::invokeMethod(guard->owner, [this, gen, path, result]() {
            if (m_textPreviewGeneration != gen) return;
            m_textPreviewPath = path;
            m_textPreviewContent = result;
            emit textPreviewChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

void FilesBridge::openInTerminal(const QString& path) {
    QString dirPath = path.isEmpty() ? m_currentPath : path;
    QFileInfo fi(dirPath);
    if (fi.exists() && !fi.isDir()) {
        dirPath = fi.absolutePath();
    }
    if (!QDir(dirPath).exists()) dirPath = m_currentPath;

    if (qEnvironmentVariableIsSet("TINEXUS_TEST_NO_TERMINAL")) {
        setOperationError(QStringLiteral("Could not launch a terminal emulator."));
        return;
    }

    auto tryLaunch = [&](const QString& exe, const QStringList& args) -> bool {
        if (exe.isEmpty()) return false;
        const bool isAbs = exe.startsWith(QLatin1Char('/'));
        if (isAbs && !QFileInfo::exists(exe)) return false;
        if (!isAbs && QStandardPaths::findExecutable(exe).isEmpty()) return false;
        return QProcess::startDetached(exe, args);
    };

    const QString siblingTx = QCoreApplication::applicationDirPath() + QStringLiteral("/tinexus-terminal");
    if (tryLaunch(siblingTx, {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("/usr/bin/tinexus-terminal"), {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("tinexus-terminal"), {QStringLiteral("--working-directory"), dirPath})) {
        clearOperationError();
        return;
    }

    const QString envTerm = qEnvironmentVariable("TERMINAL").trimmed();
    if (!envTerm.isEmpty() && !envTerm.contains(QLatin1Char(' '))) {
        if (tryLaunch(envTerm, {QStringLiteral("--working-directory"), dirPath}) ||
            tryLaunch(envTerm, {dirPath})) {
            clearOperationError();
            return;
        }
    }

    if (tryLaunch(QStringLiteral("x-terminal-emulator"), {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("/usr/bin/foot"), {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("foot"), {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("kitty"), {QStringLiteral("--directory"), dirPath}) ||
        tryLaunch(QStringLiteral("alacritty"), {QStringLiteral("--working-directory"), dirPath}) ||
        tryLaunch(QStringLiteral("gnome-terminal"), {QStringLiteral("--working-directory=") + dirPath}) ||
        tryLaunch(QStringLiteral("konsole"), {QStringLiteral("--workdir"), dirPath})) {
        clearOperationError();
        return;
    }

    setOperationError(QStringLiteral("Could not launch a terminal emulator. Install tinexus-terminal or set TERMINAL."));
}

void FilesBridge::setOperationError(const QString& error) {
    if (m_operationError != error) {
        m_operationError = error;
        emit operationErrorChanged();
    }
}

void FilesBridge::clearOperationError() {
    setOperationError(QString());
}

void FilesBridge::pushUndo(UndoEntry entry) {
    if (m_undoStack.size() >= 64) {
        m_undoStack.erase(m_undoStack.begin());
    }
    m_undoStack.push_back(std::move(entry));
    emit undoStateChanged();
}

QString FilesBridge::undoLabel() const {
    if (m_undoStack.empty()) return {};
    return m_undoStack.back().label;
}

void FilesBridge::beginInlineRename(const QString& path) {
    QString target = path.isEmpty() ? selectedPath() : path;
    if (target.isEmpty() || isInTrash()) return;
    if (!QFileInfo::exists(target)) return;
    if (m_inlineRenamePath != target) {
        m_inlineRenamePath = target;
        emit inlineRenamePathChanged();
    }
}

void FilesBridge::cancelInlineRename() {
    if (!m_inlineRenamePath.isEmpty()) {
        m_inlineRenamePath.clear();
        emit inlineRenamePathChanged();
    }
}

bool FilesBridge::commitInlineRename(const QString& newName) {
    const QString oldPath = m_inlineRenamePath;
    cancelInlineRename();
    if (oldPath.isEmpty()) return false;
    // Empty inline rename keeps the existing item name (standard inline-rename behavior).
    if (newName.trimmed().isEmpty()) {
        clearOperationError();
        return true;
    }
    return renameItemInternal(oldPath, newName, true);
}

bool FilesBridge::createNewFolder(const QString& folderName) {
    return createNewFolderIn(m_currentPath, folderName);
}

bool FilesBridge::createNewFolderIn(const QString& parentDir, const QString& folderName) {
    const QString targetParent = parentDir.isEmpty() ? m_currentPath : QDir::cleanPath(parentDir);
    const QString cleanName = folderName.trimmed();
    if (cleanName.isEmpty() || cleanName == QStringLiteral(".") ||
        cleanName == QStringLiteral("..") || cleanName.contains(QLatin1Char('/'))) {
        setOperationError(QStringLiteral("Invalid folder name."));
        return false;
    }

    QDir dir(targetParent);
    const QString target = dir.filePath(cleanName);
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
        if (cleanName == QStringLiteral("Untitled Folder") || cleanName == QStringLiteral("New Folder")) {
            auto res = FileOperations::create_folder(targetParent.toStdString(), cleanName.toStdString());
            if (!res.success) {
                setOperationError(QString::fromStdString(res.error_message));
                return false;
            }
            clearOperationError();
            if (targetParent == m_currentPath) refresh();
            else if (m_viewMode == 2) rebuildColumnsData();
            selectItem(QString::fromStdString(res.resulting_path.string()));
            return true;
        }
        setOperationError(QStringLiteral("An item named \"%1\" already exists.").arg(cleanName));
        return false;
    }

    if (::mkdir(target.toUtf8().constData(), 0755) != 0) {
        const int err = errno;
        if (err == EACCES || err == EPERM) {
            setOperationError(QStringLiteral("Permission denied creating folder \"%1\".").arg(cleanName));
        } else if (err == ENOSPC || err == EDQUOT) {
            setOperationError(QStringLiteral("Disk full: cannot create folder \"%1\".").arg(cleanName));
        } else if (err == EROFS) {
            setOperationError(QStringLiteral("Cannot create folder \"%1\": filesystem is read-only.").arg(cleanName));
        } else {
            setOperationError(QStringLiteral("Failed to create folder: %1").arg(QString::fromUtf8(std::strerror(err))));
        }
        return false;
    }

    clearOperationError();
    if (targetParent == m_currentPath) refresh();
    else if (m_viewMode == 2) rebuildColumnsData();
    selectItem(target);
    return true;
}

bool FilesBridge::createNewFile(const QString& fileName) {
    return createNewFileIn(m_currentPath, fileName);
}

bool FilesBridge::createNewFileIn(const QString& parentDir, const QString& fileName) {
    const QString targetParent = parentDir.isEmpty() ? m_currentPath : QDir::cleanPath(parentDir);
    const QString cleanName = fileName.trimmed();
    if (cleanName.isEmpty()) {
        setOperationError(QStringLiteral("Invalid file name."));
        return false;
    }
    auto res = FileOperations::create_file(targetParent.toStdString(), cleanName.toStdString());
    if (!res.success) {
        const QString err = QString::fromStdString(res.error_message);
        tinexus::log::warn("[files] Failed to create file '{}': {}", cleanName.toStdString(), res.error_message);
        setOperationError(err);
        return false;
    }
    clearOperationError();
    if (targetParent == m_currentPath) refresh();
    else if (m_viewMode == 2) rebuildColumnsData();
    selectItem(QString::fromStdString(res.resulting_path.string()));
    return true;
}

bool FilesBridge::renameItemInternal(const QString& oldPath, const QString& newName, bool recordUndo) {
    const QString cleanName = newName.trimmed();
    if (oldPath.isEmpty() || cleanName.isEmpty() || cleanName == QStringLiteral(".") ||
        cleanName == QStringLiteral("..") || cleanName.contains(QLatin1Char('/'))) {
        setOperationError(QStringLiteral("Invalid item name."));
        return false;
    }
    const QFileInfo oldInfo(oldPath);
    if (cleanName == oldInfo.fileName()) {
        return true;
    }
    auto res = FileOperations::rename_path(oldPath.toStdString(), cleanName.toStdString());
    if (!res.success) {
        const QString err = QString::fromStdString(res.error_message);
        setOperationError(err);
        return false;
    }
    const QString target = QString::fromStdString(res.resulting_path.string());
    if (recordUndo) {
        UndoEntry u;
        u.kind = UndoEntry::Kind::Rename;
        u.label = QStringLiteral("Rename \"%1\"").arg(cleanName);
        u.oldPath = oldPath;
        u.newPath = target;
        pushUndo(std::move(u));
    }
    int idx = static_cast<int>(m_selectedPaths.indexOf(oldPath));
    if (idx >= 0) {
        m_selectedPaths[idx] = target;
        if (m_selectionAnchorPath == oldPath) m_selectionAnchorPath = target;
        if (m_selectionLeadPath == oldPath) m_selectionLeadPath = target;
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
        }
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
    clearOperationError();
    refresh();
    return true;
}

bool FilesBridge::renameItem(const QString& oldPath, const QString& newName) {
    return renameItemInternal(oldPath, newName, true);
}

static bool isDirectTrashFile(const std::filesystem::path& target) {
    const std::filesystem::path trashDir = TrashManager::instance().get_trash_dir();
    if (trashDir.empty() || target.parent_path().empty()) return false;
    std::error_code ec1;
    std::error_code ec2;
    const auto canonTrashFiles = std::filesystem::weakly_canonical(trashDir / "files", ec1);
    const auto canonParent = std::filesystem::weakly_canonical(target.parent_path(), ec2);
    return !ec1 && !ec2 && canonParent == canonTrashFiles;
}

bool FilesBridge::deleteItem(const QString& path, bool confirmedPermanent) {
    if (path.isEmpty()) return false;
    bool ok = false;
    QString trashedName;
    const bool inTrash = isInTrash();
    const bool permanent = confirmedPermanent || inTrash;
    if (permanent) {
        if (inTrash && !confirmedPermanent) {
            tinexus::log::warn("[files] Refusing unconfirmed permanent delete for '{}'", path.toStdString());
            setOperationError(QStringLiteral("Confirmation required to delete permanently."));
            return false;
        }
        std::error_code ec;
        std::filesystem::path target(path.toStdString());
        const bool directTrashEntry = isDirectTrashFile(target);
        std::filesystem::remove_all(target, ec);
        ok = !ec;
        if (!ok) {
            setOperationError(QStringLiteral("Failed to delete item permanently: %1").arg(QString::fromStdString(ec.message())));
        } else if (directTrashEntry) {
            std::error_code infoEc;
            std::filesystem::path infoFile = TrashManager::instance().get_trash_dir() / "info" / (target.filename().string() + ".trashinfo");
            std::filesystem::remove(infoFile, infoEc);
        }
    } else {
        auto res = FileOperations::trash_path(path.toStdString());
        ok = res.success;
        if (!ok) {
            tinexus::log::warn("[files] Failed to trash item: {}", res.error_message);
            setOperationError(QString::fromStdString(res.error_message));
        } else {
            trashedName = QFileInfo(QString::fromStdString(res.resulting_path.string())).fileName();
        }
    }
    if (ok) {
        if (!permanent && !trashedName.isEmpty()) {
            UndoEntry u;
            u.kind = UndoEntry::Kind::Trash;
            u.label = QStringLiteral("Move \"%1\" to Trash").arg(QFileInfo(path).fileName());
            u.trashNames = QStringList{trashedName};
            pushUndo(std::move(u));
        }
        if (m_selectedPaths.contains(path)) {
            m_selectedPaths.removeAll(path);
            if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
                m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
            }
            emit selectedPathsChanged();
            emit selectedPathChanged();
        }
        clearOperationError();
        refresh();
        return true;
    }
    return false;
}

bool FilesBridge::deleteSelected(bool confirmedPermanent) {
    if (m_selectedPaths.isEmpty()) return false;
    QStringList toDelete = m_selectedPaths;
    bool allOk = true;
    QString firstError;
    QStringList trashedNames;
    const bool inTrash = isInTrash();
    const bool permanent = confirmedPermanent || inTrash;
    if (inTrash && !confirmedPermanent) {
        tinexus::log::warn("[files] Refusing unconfirmed permanent batch delete ({} items)", toDelete.size());
        setOperationError(QStringLiteral("Confirmation required to delete items permanently."));
        return false;
    }
    for (const auto& p : toDelete) {
        if (permanent) {
            std::error_code ec;
            std::filesystem::path target(p.toStdString());
            const bool directTrashEntry = isDirectTrashFile(target);
            std::filesystem::remove_all(target, ec);
            if (ec) {
                allOk = false;
                if (firstError.isEmpty()) firstError = QString::fromStdString(ec.message());
            } else if (directTrashEntry) {
                std::error_code infoEc;
                std::filesystem::path infoFile = TrashManager::instance().get_trash_dir() / "info" / (target.filename().string() + ".trashinfo");
                std::filesystem::remove(infoFile, infoEc);
            }
        } else {
            auto res = FileOperations::trash_path(p.toStdString());
            if (!res.success) {
                allOk = false;
                if (firstError.isEmpty()) firstError = QString::fromStdString(res.error_message);
                tinexus::log::warn("[files] Failed to trash '{}': {}", p.toStdString(), res.error_message);
            } else {
                trashedNames.append(QFileInfo(QString::fromStdString(res.resulting_path.string())).fileName());
            }
        }
    }
    if (!permanent && !trashedNames.isEmpty()) {
        UndoEntry u;
        u.kind = UndoEntry::Kind::Trash;
        u.label = trashedNames.size() > 1
            ? QStringLiteral("Trash (%1 items)").arg(trashedNames.size())
            : QStringLiteral("Move \"%1\" to Trash").arg(QFileInfo(toDelete.first()).fileName());
        u.trashNames = trashedNames;
        pushUndo(std::move(u));
    }
    if (!allOk && !firstError.isEmpty()) setOperationError(firstError);
    else clearOperationError();
    clearSelection();
    refresh();
    return allOk;
}

bool FilesBridge::deletePathsPermanently(const QStringList& paths, bool confirmedPermanent) {
    if (paths.isEmpty()) return false;
    if (!confirmedPermanent) {
        tinexus::log::warn("[files] Refusing unconfirmed permanent batch delete ({} items)", paths.size());
        setOperationError(QStringLiteral("Confirmation required to delete items permanently."));
        return false;
    }
    bool allOk = true;
    QString firstError;
    bool selectionChanged = false;
    for (const QString& p : paths) {
        if (p.isEmpty()) continue;
        std::error_code ec;
        std::filesystem::path target(p.toStdString());
        const bool directTrashEntry = isDirectTrashFile(target);
        std::filesystem::remove_all(target, ec);
        if (ec) {
            allOk = false;
            if (firstError.isEmpty()) firstError = QString::fromStdString(ec.message());
            continue;
        }
        if (directTrashEntry) {
            std::error_code infoEc;
            std::filesystem::path infoFile = TrashManager::instance().get_trash_dir() / "info" / (target.filename().string() + ".trashinfo");
            std::filesystem::remove(infoFile, infoEc);
        }
        if (m_selectedPaths.removeAll(p) > 0) {
            selectionChanged = true;
        }
    }
    if (selectionChanged) {
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
        }
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
    if (!allOk && !firstError.isEmpty()) setOperationError(firstError);
    else clearOperationError();
    refresh();
    return allOk;
}

bool FilesBridge::restoreItem(const QString& path) {
    if (path.isEmpty()) return false;
    const QString name = QFileInfo(path).fileName();
    bool ok = TrashManager::instance().restore_from_trash(name.toStdString());
    if (ok) {
        clearOperationError();
        clearSelection();
        refresh();
    } else {
        setOperationError(QStringLiteral("Could not restore \"%1\" from Trash.").arg(name));
    }
    return ok;
}

bool FilesBridge::restoreSelected() {
    if (m_selectedPaths.isEmpty()) return false;
    bool allOk = true;
    const QStringList toRestore = m_selectedPaths;
    for (const auto& p : toRestore) {
        if (!TrashManager::instance().restore_from_trash(QFileInfo(p).fileName().toStdString())) {
            allOk = false;
        }
    }
    if (!allOk) {
        setOperationError(QStringLiteral("Some selected items could not be restored from Trash."));
    } else {
        clearOperationError();
    }
    clearSelection();
    refresh();
    return allOk;
}

bool FilesBridge::emptyTrash(bool confirmed) {
    if (!confirmed) {
        tinexus::log::warn("[files] Refusing unconfirmed emptyTrash call");
        setOperationError(QStringLiteral("Confirmation required to empty Trash."));
        return false;
    }
    const auto trashDir = TrashManager::instance().get_trash_dir();
    std::error_code ec;
    bool hadError = false;
    for (const char* sub : {"files", "info"}) {
        const auto dir = trashDir / sub;
        if (std::filesystem::exists(dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                std::error_code rmEc;
                std::filesystem::remove_all(entry.path(), rmEc);
                if (rmEc) hadError = true;
            }
        }
    }
    if (hadError) setOperationError(QStringLiteral("Some items in Trash could not be deleted."));
    else clearOperationError();
    clearSelection();
    refresh();
    return !hadError;
}

bool FilesBridge::moveItem(const QString& srcPath, const QString& destDir) {
    if (srcPath.isEmpty() || destDir.isEmpty()) return false;
    return performDropPaths(QStringList{srcPath}, destDir, 0, 1);
}

bool FilesBridge::isPathOrDescendant(const QString& candidateChild, const QString& potentialAncestor) const {
    if (candidateChild.isEmpty() || potentialAncestor.isEmpty()) return false;
    auto normalize = [](const QString& raw) -> QString {
        QString cleaned = QDir::cleanPath(raw);
        while (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/'))) {
            cleaned.chop(1);
        }
        QFileInfo fi(cleaned);
        if (fi.exists()) {
            const QString canon = fi.canonicalFilePath();
            if (!canon.isEmpty()) return canon;
        }
        return cleaned;
    };
    const QString child = normalize(candidateChild);
    const QString ancestor = normalize(potentialAncestor);
    if (child == ancestor) return true;
    if (ancestor == QStringLiteral("/")) return child.startsWith(QLatin1Char('/'));
    return child.startsWith(ancestor + QLatin1Char('/'));
}

bool FilesBridge::areSameVolume(const QString& pathA, const QString& pathB) const {
    auto existingPathFor = [](const QString& p) -> QString {
        QFileInfo fi(QDir::cleanPath(p));
        QString cur = fi.absoluteFilePath();
        while (!cur.isEmpty() && !QFileInfo::exists(cur)) {
            const QString parent = QFileInfo(cur).absolutePath();
            if (parent == cur) break;
            cur = parent;
        }
        return cur;
    };
    const QString exA = existingPathFor(pathA);
    const QString exB = existingPathFor(pathB);
    if (exA.isEmpty() || exB.isEmpty()) return true;

    struct stat stA {};
    struct stat stB {};
    if (::stat(exA.toUtf8().constData(), &stA) == 0 &&
        ::stat(exB.toUtf8().constData(), &stB) == 0) {
        return stA.st_dev == stB.st_dev;
    }

    QStorageInfo volA(exA);
    QStorageInfo volB(exB);
    if (volA.isValid() && volB.isValid()) {
        return volA.rootPath() == volB.rootPath() && volA.device() == volB.device();
    }
    return true;
}

QStringList FilesBridge::urlsToLocalPaths(const QList<QUrl>& urls) const {
    QStringList out;
    out.reserve(urls.size());
    for (const QUrl& u : urls) {
        if (!u.isValid()) continue;
        QString p = u.isLocalFile() ? u.toLocalFile() : u.toString();
        if (!p.isEmpty()) {
            out.append(QDir::cleanPath(p));
        }
    }
    return out;
}

int FilesBridge::resolveDropAction(const QStringList& sourcePaths, const QString& targetDir, int modifiers) const {
    if (sourcePaths.isEmpty() || targetDir.isEmpty()) return 0;

    const QString cleanTarget = QDir::cleanPath(targetDir);
    const QString trashFiles = trashFilesPath();
    const bool targetIsTrashRoot = (cleanTarget == trashFiles);
    const bool targetInsideTrashSubdir = !targetIsTrashRoot && cleanTarget.startsWith(trashFiles + QLatin1Char('/'));
    if (targetInsideTrashSubdir) return 0;

    if (!targetIsTrashRoot) {
        QFileInfo dstInfo(cleanTarget);
        if (!dstInfo.exists() || !dstInfo.isDir()) return 0;
    }

    bool allSameParentAsTarget = true;
    bool allSameVolume = true;
    for (const QString& rawSrc : sourcePaths) {
        if (rawSrc.trimmed().isEmpty()) return 0;
        const QString cleanSrc = QDir::cleanPath(rawSrc);
        QFileInfo srcInfo(cleanSrc);
        if (!srcInfo.exists() && !srcInfo.isSymLink()) return 0;

        if (targetIsTrashRoot) {
            if (cleanSrc == trashFiles || cleanSrc.startsWith(trashFiles + QLatin1Char('/'))) {
                return 0;
            }
            continue;
        }

        if (srcInfo.isDir() && isPathOrDescendant(cleanTarget, cleanSrc)) {
            return 0; // Forbidden: cannot drop folder into itself or its own subfolder
        }

        const QString srcParent = QDir::cleanPath(srcInfo.absolutePath());
        if (srcParent != cleanTarget) {
            allSameParentAsTarget = false;
        }
        if (!areSameVolume(srcParent, cleanTarget)) {
            allSameVolume = false;
        }
    }

    if (targetIsTrashRoot) {
        return 3; // Move to Trash
    }

    const unsigned int effectiveMods = static_cast<unsigned int>(
        (modifiers < 0)
            ? static_cast<int>(QGuiApplication::queryKeyboardModifiers())
            : modifiers);
    const bool ctrlHeld = (effectiveMods & static_cast<unsigned int>(Qt::ControlModifier)) != 0;
    const bool shiftHeld = (effectiveMods & static_cast<unsigned int>(Qt::ShiftModifier)) != 0;

    if (allSameParentAsTarget && !ctrlHeld) {
        return 0; // Dropping onto own parent without Copy modifier is a no-op
    }

    if (ctrlHeld) return 2; // Force Copy
    if (shiftHeld) return 1; // Force Move
    return allSameVolume ? 1 : 2;
}

QString FilesBridge::dropActionLabel(const QStringList& sourcePaths, const QString& targetDir, int modifiers) const {
    const int act = resolveDropAction(sourcePaths, targetDir, modifiers);
    if (act == 1) return QStringLiteral("Move");
    if (act == 2) return QStringLiteral("Copy");
    if (act == 3) return QStringLiteral("Move to Trash");
    return QStringLiteral("Not allowed");
}

bool FilesBridge::canDropUrls(const QList<QUrl>& urls, const QString& targetDir, int modifiers) const {
    return canDropPaths(urlsToLocalPaths(urls), targetDir, modifiers);
}

bool FilesBridge::canDropPaths(const QStringList& sourcePaths, const QString& targetDir, int modifiers) const {
    return resolveDropAction(sourcePaths, targetDir, modifiers) != 0;
}

bool FilesBridge::performDrop(const QList<QUrl>& urls, const QString& targetDir, int modifiers, int explicitAction) {
    return performDropPaths(urlsToLocalPaths(urls), targetDir, modifiers, explicitAction);
}

bool FilesBridge::performDropPaths(const QStringList& sourcePaths, const QString& targetDir, int modifiers, int explicitAction) {
    if (sourcePaths.isEmpty() || targetDir.isEmpty()) return false;

    const QString cleanTarget = QDir::cleanPath(targetDir);
    const int resolved = resolveDropAction(sourcePaths, cleanTarget, modifiers);
    if (resolved == 0) {
        // Explicit safety error if self/descendant drop was attempted
        for (const QString& s : sourcePaths) {
            if (QFileInfo(s).isDir() && isPathOrDescendant(cleanTarget, s)) {
                setOperationError(QStringLiteral("Cannot move or copy a folder into itself or one of its subfolders."));
                return false;
            }
        }
        return false;
    }

    int action = resolved;
    if (explicitAction >= 1 && explicitAction <= 3) {
        if (resolved == 3) action = 3;
        else action = (explicitAction == 2) ? 2 : 1;
    }

    // Check trash drop
    if (action == 3) {
        QStringList trashedNames;
        bool hadError = false;
        QString firstErr;
        for (const QString& rawSrc : sourcePaths) {
            const QString cleanSrc = QDir::cleanPath(rawSrc);
            auto res = FileOperations::trash_path(cleanSrc.toStdString());
            if (res.success) {
                if (!res.resulting_path.empty()) {
                    trashedNames.append(QFileInfo(QString::fromStdString(res.resulting_path.string())).fileName());
                }
            } else {
                hadError = true;
                if (firstErr.isEmpty()) {
                    firstErr = QString::fromStdString(res.error_message);
                }
            }
        }
        if (!trashedNames.isEmpty()) {
            UndoEntry u;
            u.kind = UndoEntry::Kind::Trash;
            u.label = trashedNames.size() > 1
                ? QStringLiteral("Move %1 items to Trash").arg(trashedNames.size())
                : QStringLiteral("Move \"%1\" to Trash").arg(QFileInfo(sourcePaths.first()).fileName());
            u.trashNames = trashedNames;
            pushUndo(std::move(u));
        }
        if (hadError && !firstErr.isEmpty()) setOperationError(firstErr);
        else clearOperationError();
        refresh();
        return !hadError;
    }

    // Fast synchronous path for unconflicted same-volume atomic Move
    if (action == 1) {
        bool canFastMove = !m_isOperating;
        if (canFastMove) {
            for (const QString& rawSrc : sourcePaths) {
                const QFileInfo sfi(QDir::cleanPath(rawSrc));
                const QString dstCandidate = QDir(cleanTarget).filePath(sfi.fileName());
                if (!areSameVolume(sfi.absolutePath(), cleanTarget) ||
                    QFileInfo::exists(dstCandidate) || QFileInfo(dstCandidate).isSymLink()) {
                    canFastMove = false;
                    break;
                }
            }
        }
        if (canFastMove) {
            std::vector<std::pair<QString, QString>> movedPairs;
            bool allOk = true;
            QString firstErr;
            for (const QString& rawSrc : sourcePaths) {
                const QString cleanSrc = QDir::cleanPath(rawSrc);
                const QString origParent = QFileInfo(cleanSrc).absolutePath();
                auto res = FileOperations::move_path(cleanSrc.toStdString(), cleanTarget.toStdString());
                if (res.success && res.error_message != "Skipped by user." && !res.resulting_path.empty()) {
                    movedPairs.push_back({QString::fromStdString(res.resulting_path.string()), origParent});
                } else if (!res.success) {
                    allOk = false;
                    if (firstErr.isEmpty()) firstErr = QString::fromStdString(res.error_message);
                }
            }
            if (!movedPairs.empty()) {
                UndoEntry u;
                u.kind = UndoEntry::Kind::Move;
                u.label = movedPairs.size() > 1
                    ? QStringLiteral("Move %1 items").arg(movedPairs.size())
                    : QStringLiteral("Move \"%1\"").arg(QFileInfo(movedPairs.front().first).fileName());
                u.movedPairs = std::move(movedPairs);
                pushUndo(std::move(u));
            }
            if (allOk) clearOperationError();
            else if (!firstErr.isEmpty()) setOperationError(firstErr);
            refresh();
            return allOk;
        }
    }

    std::vector<std::filesystem::path> srcFs;
    srcFs.reserve(static_cast<size_t>(sourcePaths.size()));
    for (const QString& p : sourcePaths) {
        srcFs.emplace_back(QDir::cleanPath(p).toStdString());
    }
    const QString opTitle = (action == 1)
        ? (srcFs.size() > 1 ? QStringLiteral("Moving %1 items...").arg(srcFs.size()) : QStringLiteral("Moving item..."))
        : (srcFs.size() > 1 ? QStringLiteral("Copying %1 items...").arg(srcFs.size()) : QStringLiteral("Copying item..."));
    return startTransferWorker(srcFs, cleanTarget.toStdString(), action == 1, opTitle);
}

int FilesBridge::beginExternalDrag(const QStringList& paths, int initialModifiers, QObject* sourceObj) {
    if (paths.isEmpty() || m_isDragging) return Qt::IgnoreAction;

    QList<QUrl> urls;
    QStringList cleanPaths;
    for (const QString& raw : paths) {
        const QString clean = QDir::cleanPath(raw);
        if (clean.isEmpty() || (!QFileInfo::exists(clean) && !QFileInfo(clean).isSymLink())) continue;
        cleanPaths.append(clean);
        urls.append(QUrl::fromLocalFile(clean));
    }
    if (cleanPaths.isEmpty()) return Qt::IgnoreAction;

    auto resolveSvgFile = [](const QString& iconRel) -> QString {
        const QString envRoot = qEnvironmentVariable("TINEXUS_FILE_ICONS_DIR");
        const QStringList roots = {
            envRoot,
            QStringLiteral("/usr/share/tinexus/icons/tinexus-file-icons"),
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
            QStringLiteral("/workspace/assets/icons/tinexus-file-icons"),
#endif
        };
        for (const QString& r : roots) {
            if (r.isEmpty()) continue;
            const QString cand = r + QLatin1Char('/') + iconRel + QStringLiteral(".svg");
            if (QFileInfo::exists(cand)) return cand;
        }
        return QString();
    };

    const QFileInfo firstInfo(cleanPaths.first());
    QString iconKind;
    QString iconName;
    QString kindLabel;
    classify_file_entry(firstInfo, homePath(), iconKind, iconName, kindLabel);

    // Render crisp multi-item drag badge pixmap for Wayland wl_surface drag icon
    const int count = static_cast<int>(cleanPaths.size());
    const QString badgeText = count > 1
        ? QStringLiteral("%1 items").arg(count)
        : firstInfo.fileName();
    QFont badgeFont(QStringLiteral("Inter"), 9, QFont::Medium);
    QFontMetrics fm(badgeFont);
    const int labelW = std::min(150, fm.horizontalAdvance(badgeText) + 18);
    const int pixW = std::max(72, labelW + 24);
    const int pixH = 72;
    QPixmap dragPix(pixW, pixH);
    dragPix.fill(Qt::transparent);

    QPainter painter(&dragPix);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QString svgPath = resolveSvgFile(iconName.isEmpty() ? QStringLiteral("filetypes/file") : iconName);
    QPixmap iconPix;
    if (!svgPath.isEmpty()) {
        iconPix.load(svgPath);
    }
    if (!iconPix.isNull()) {
        const QPixmap scaled = iconPix.scaled(42, 42, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap((pixW - scaled.width()) / 2, 2, scaled);
    } else {
        painter.setBrush(QColor(m_accentColor));
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect((pixW - 36) / 2, 6, 36, 36, 8, 8);
    }

    const QRect pillRect((pixW - labelW) / 2, 46, labelW, 22);
    painter.setBrush(count > 1 ? QColor(m_accentColor) : QColor(30, 34, 42, 232));
    painter.setPen(QPen(QColor(255, 255, 255, 65), 1.0));
    painter.drawRoundedRect(pillRect, 11, 11);
    painter.setPen(count > 1 ? QColor(m_accentBtnText) : QColor(245, 247, 250));
    painter.setFont(badgeFont);
    const QString elided = fm.elidedText(badgeText, Qt::ElideMiddle, labelW - 12);
    painter.drawText(pillRect, Qt::AlignCenter, elided);
    painter.end();

    // Build crisp drag action cursors (not-allowed red cross, copy '+', move arrow)
    auto makeBadgeCursor = [](const QString& mode) -> QPixmap {
        QPixmap cur(28, 28);
        cur.fill(Qt::transparent);
        QPainter cp(&cur);
        cp.setRenderHint(QPainter::Antialiasing, true);
        if (mode == QStringLiteral("ignore")) {
            cp.setBrush(QColor(220, 38, 38, 240));
            cp.setPen(QPen(Qt::white, 2.0));
            cp.drawEllipse(3, 3, 20, 20);
            cp.setPen(QPen(Qt::white, 2.4, Qt::SolidLine, Qt::RoundCap));
            cp.drawLine(8, 8, 18, 18);
            cp.drawLine(18, 8, 8, 18);
        } else if (mode == QStringLiteral("copy")) {
            cp.setBrush(QColor(21, 128, 61, 242));
            cp.setPen(QPen(Qt::white, 1.8));
            cp.drawEllipse(3, 3, 20, 20);
            cp.setPen(QPen(Qt::white, 2.2, Qt::SolidLine, Qt::RoundCap));
            cp.drawLine(13, 8, 13, 18);
            cp.drawLine(8, 13, 18, 13);
        } else {
            cp.setBrush(QColor(24, 96, 220, 242));
            cp.setPen(QPen(Qt::white, 1.8));
            cp.drawEllipse(3, 3, 20, 20);
            cp.setPen(QPen(Qt::white, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            cp.drawLine(8, 13, 18, 13);
            cp.drawLine(14, 9, 18, 13);
            cp.drawLine(14, 17, 18, 13);
        }
        cp.end();
        return cur;
    };

    // Own QDrag on the long-lived bridge (never a delegate item) so a model refresh
    // during drag->exec()'s nested event loop cannot destroy QDrag synchronously.
    Q_UNUSED(sourceObj);
    QDrag* drag = new QDrag(this);
    QMimeData* mime = new QMimeData();
    mime->setUrls(urls);
    mime->setData(QStringLiteral("application/x-tinexus-paths"), cleanPaths.join(QLatin1Char('\n')).toUtf8());
    mime->setText(cleanPaths.join(QLatin1Char('\n')));
    if (m_desktopMode) {
        const QByteArray originData = QStringLiteral("%1,%2")
            .arg(m_desktopDragOriginX)
            .arg(m_desktopDragOriginY)
            .toUtf8();
        mime->setData(QStringLiteral("application/x-tinexus-desktop-drag"), originData);
    }
    drag->setMimeData(mime);
    drag->setPixmap(dragPix);
    drag->setHotSpot(QPoint(pixW / 2, 24));
    drag->setDragCursor(makeBadgeCursor(QStringLiteral("ignore")), Qt::IgnoreAction);
    drag->setDragCursor(makeBadgeCursor(QStringLiteral("copy")), Qt::CopyAction);
    drag->setDragCursor(makeBadgeCursor(QStringLiteral("move")), Qt::MoveAction);

    // Advertise CopyAction only so browsers and third-party apps can never negotiate Move
    // or cause deletion of source files. First-party Tinexus drop targets (Files, folders)
    // apply same-fs Move / cross-fs Copy / Ctrl=Copy independently in performDropPaths().
    Q_UNUSED(initialModifiers);
    m_isDragging = true;
    emit isDraggingChanged();
    const Qt::DropAction result = drag->exec(Qt::CopyAction, Qt::CopyAction);
    drag->deleteLater();
    m_isDragging = false;
    emit isDraggingChanged();
    return static_cast<int>(result);
}

void FilesBridge::scheduleExternalDrag(const QStringList& paths, int initialModifiers, QObject* sourceObj) {
    Q_UNUSED(sourceObj);
    if (paths.isEmpty() || m_isDragging || m_dragPending) return;
    m_dragPending = true;
    // Defer drag->exec() out of the QML MouseArea signal handler so a model refresh
    // inside drag->exec()'s nested event loop cannot destroy a delegate while its
    // onPositionChanged handler is still on the call stack (Qt6 QML SIGABRT).
    QTimer::singleShot(0, this, [this, paths, initialModifiers]() {
        m_dragPending = false;
        if (m_isDragging) return;
        if (!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
            emit externalDragFinished(Qt::IgnoreAction);
            return;
        }
        const int action = beginExternalDrag(paths, initialModifiers, nullptr);
        emit externalDragFinished(action);
    });
}

bool FilesBridge::duplicateItem(const QString& path) {
    if (path.isEmpty() || isInTrash()) return false;
    std::error_code statEc;
    const std::filesystem::path srcFs(QFile::encodeName(path).constData());
    const auto srcSt = std::filesystem::symlink_status(srcFs, statEc);
    if (statEc || srcSt.type() == std::filesystem::file_type::not_found) {
        setOperationError(QStringLiteral("Source item no longer exists."));
        return false;
    }

    const QFileInfo fi(path);
    const QString parentDir = fi.absolutePath();
    const bool isLink = (srcSt.type() == std::filesystem::file_type::symlink);
    const bool isDir = (!isLink && srcSt.type() == std::filesystem::file_type::directory);
    const QString baseName = (isDir || isLink) ? fi.fileName() : fi.completeBaseName();
    const QString suffix = (!isDir && !isLink && !fi.suffix().isEmpty())
        ? (QStringLiteral(".") + fi.suffix())
        : QString();

    auto pathExistsNoFollow = [](const QString& p) -> bool {
        std::error_code ec;
        return std::filesystem::symlink_status(QFile::encodeName(p).constData(), ec).type() != std::filesystem::file_type::not_found && !ec;
    };

    QString candidate = parentDir + QLatin1Char('/') + baseName + QStringLiteral(" copy") + suffix;
    int idx = 2;
    while (pathExistsNoFollow(candidate) && idx < 10000) {
        candidate = parentDir + QLatin1Char('/') + baseName + QStringLiteral(" copy (%1)").arg(idx) + suffix;
        ++idx;
    }

    // Async duplicate for directories (avoids blocking the UI thread on recursive copies).
    if (isDir) {
        auto op = std::make_shared<ActiveOpEntry>();
        op->id = m_nextOpId++;
        op->kind = QStringLiteral("copy");
        op->title = QStringLiteral("Duplicating \"%1\"").arg(fi.fileName());
        op->destDir = parentDir;
        op->sourcePaths = QStringList{path};
        op->indeterminate = true;
        op->startedMs = QDateTime::currentMSecsSinceEpoch();
        op->currentFile = fi.fileName();
        op->itemsTotal = 1;
        m_activeOps.push_back(op);
        publishOperationsSnapshot(true);

        const std::filesystem::path dstFs(QFile::encodeName(candidate).constData());
        const auto guard = m_storageAlive;
        const std::stop_token st = op->stopSource.get_token();
        op->thread = std::jthread([this, guard, op, srcFs, dstFs, candidate, st]() {
            bool ok = false;
            QString errMsg;
            std::error_code ec;
            if (!st.stop_requested()) {
                std::filesystem::copy(srcFs, dstFs,
                                      std::filesystem::copy_options::recursive | std::filesystem::copy_options::copy_symlinks, ec);
                if (ec) {
                    errMsg = QStringLiteral("Failed to duplicate: %1").arg(QString::fromStdString(ec.message()));
                } else {
                    ok = true;
                }
            }
            std::lock_guard<std::mutex> lock(guard->mu);
            if (!guard->owner) return;
            QMetaObject::invokeMethod(guard->owner, [this, op, ok, errMsg, candidate]() {
                if (op->cancelRequested.load(std::memory_order_acquire)) return;
                const QStringList created = ok ? QStringList{candidate} : QStringList{};
                finalizeOperation(op, ok, errMsg, created, {}, {});
            }, Qt::QueuedConnection);
        });
        clearOperationError();
        return true;
    }

    std::error_code ec;
    const std::filesystem::path dstFs(QFile::encodeName(candidate).constData());
    if (isLink) {
        const auto linkTarget = std::filesystem::read_symlink(srcFs, ec);
        if (!ec) {
            if (::symlink(linkTarget.c_str(), dstFs.c_str()) != 0) {
                ec = std::error_code(errno, std::generic_category());
            }
        }
    } else {
        std::filesystem::copy_file(srcFs, dstFs, std::filesystem::copy_options::none, ec);
    }
    if (ec) {
        const QString msg = QStringLiteral("Failed to duplicate \"%1\": %2").arg(fi.fileName(), QString::fromStdString(ec.message()));
        setOperationError(msg);
        return false;
    }

    UndoEntry u;
    u.kind = UndoEntry::Kind::CopyCreated;
    u.label = QStringLiteral("Duplicate \"%1\"").arg(fi.fileName());
    u.createdPaths = QStringList{candidate};
    pushUndo(std::move(u));

    clearOperationError();
    refresh();
    selectItem(candidate);
    return true;
}

bool FilesBridge::duplicateSelected() {
    if (m_selectedPaths.isEmpty() || isInTrash()) return false;
    const QStringList targets = m_selectedPaths;
    if (targets.size() == 1) {
        return duplicateItem(targets.first());
    }

    bool hasDir = false;
    for (const auto& p : targets) {
        std::error_code ec;
        const auto st = std::filesystem::symlink_status(QFile::encodeName(p).constData(), ec);
        if (!ec && st.type() == std::filesystem::file_type::directory) {
            hasDir = true;
            break;
        }
    }
    if (hasDir) {
        bool allStarted = true;
        for (const auto& p : targets) {
            if (!duplicateItem(p)) allStarted = false;
        }
        return allStarted;
    }

    QStringList created;
    bool allOk = true;
    auto pathExistsNoFollow = [](const QString& p) -> bool {
        std::error_code ec;
        return std::filesystem::symlink_status(QFile::encodeName(p).constData(), ec).type() != std::filesystem::file_type::not_found && !ec;
    };
    for (const auto& p : targets) {
        std::error_code statEc;
        const std::filesystem::path srcFs(QFile::encodeName(p).constData());
        const auto srcSt = std::filesystem::symlink_status(srcFs, statEc);
        if (statEc || srcSt.type() == std::filesystem::file_type::not_found) { allOk = false; continue; }
        const QFileInfo fi(p);
        const bool isLink = (srcSt.type() == std::filesystem::file_type::symlink);
        const QString parentDir = fi.absolutePath();
        const QString baseName = isLink ? fi.fileName() : fi.completeBaseName();
        const QString suffix = (!isLink && !fi.suffix().isEmpty()) ? (QStringLiteral(".") + fi.suffix()) : QString();
        QString candidate = parentDir + QLatin1Char('/') + baseName + QStringLiteral(" copy") + suffix;
        int idx = 2;
        while (pathExistsNoFollow(candidate) && idx < 10000) {
            candidate = parentDir + QLatin1Char('/') + baseName + QStringLiteral(" copy (%1)").arg(idx) + suffix;
            ++idx;
        }
        std::error_code ec;
        const std::filesystem::path dstFs(QFile::encodeName(candidate).constData());
        if (isLink) {
            const auto linkTarget = std::filesystem::read_symlink(srcFs, ec);
            if (!ec && ::symlink(linkTarget.c_str(), dstFs.c_str()) != 0) {
                ec = std::error_code(errno, std::generic_category());
            }
        } else {
            std::filesystem::copy_file(srcFs, dstFs, std::filesystem::copy_options::none, ec);
        }
        if (ec) {
            allOk = false;
            setOperationError(QStringLiteral("Failed to duplicate \"%1\": %2").arg(fi.fileName(), QString::fromStdString(ec.message())));
        } else {
            created.append(candidate);
        }
    }
    if (!created.isEmpty()) {
        UndoEntry u;
        u.kind = UndoEntry::Kind::CopyCreated;
        u.label = QStringLiteral("Duplicate (%1 items)").arg(created.size());
        u.createdPaths = created;
        pushUndo(std::move(u));
    }
    if (allOk) clearOperationError();
    refresh();
    if (!created.isEmpty()) setSelectedPaths(created);
    return allOk;
}

bool FilesBridge::undoLastAction() {
    if (m_undoStack.empty() || m_isOperating) return false;
    UndoEntry u = std::move(m_undoStack.back());
    m_undoStack.pop_back();
    emit undoStateChanged();

    bool ok = true;
    QString errMsg;
    switch (u.kind) {
        case UndoEntry::Kind::Rename: {
            const QString origName = QFileInfo(u.oldPath).fileName();
            auto res = FileOperations::rename_path(u.newPath.toStdString(), origName.toStdString());
            ok = res.success;
            if (!ok) errMsg = QString::fromStdString(res.error_message);
            break;
        }
        case UndoEntry::Kind::Move: {
            for (const auto& pair : u.movedPairs) {
                auto res = FileOperations::move_path(pair.first.toStdString(), pair.second.toStdString());
                if (!res.success) {
                    ok = false;
                    if (errMsg.isEmpty()) errMsg = QString::fromStdString(res.error_message);
                }
            }
            break;
        }
        case UndoEntry::Kind::CopyCreated: {
            for (const QString& created : u.createdPaths) {
                if (QFileInfo::exists(created)) {
                    auto res = FileOperations::trash_path(created.toStdString());
                    if (!res.success) {
                        ok = false;
                        if (errMsg.isEmpty()) errMsg = QString::fromStdString(res.error_message);
                    }
                }
            }
            break;
        }
        case UndoEntry::Kind::Trash: {
            for (const QString& trashName : u.trashNames) {
                if (!TrashManager::instance().restore_from_trash(trashName.toStdString())) {
                    ok = false;
                    if (errMsg.isEmpty()) errMsg = QStringLiteral("Could not restore \"%1\" from Trash.").arg(trashName);
                }
            }
            break;
        }
    }

    if (!ok) setOperationError(errMsg);
    else clearOperationError();
    refresh();
    return ok;
}

namespace {
QString formatBytesHuman(qint64 bytes) {
    if (bytes < 0) bytes = 0;
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024LL * 1024LL) return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024LL * 1024LL) return QStringLiteral("%1 MB").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(double(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString formatSpeedHuman(double bytesPerSec) {
    if (bytesPerSec <= 0.0) return QString();
    if (bytesPerSec >= 1024.0 * 1024.0 * 1024.0) {
        return QStringLiteral("%1 GB/s").arg(bytesPerSec / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
    }
    if (bytesPerSec >= 1024.0 * 1024.0) {
        return QStringLiteral("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 1);
    }
    if (bytesPerSec >= 1024.0) {
        return QStringLiteral("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 B/s").arg(bytesPerSec, 0, 'f', 0);
}

QString formatEtaHuman(double remainingBytes, double bytesPerSec, bool indeterminate) {
    if (indeterminate) return QString();
    if (remainingBytes <= 0.0) return QStringLiteral("Finishing...");
    if (bytesPerSec < 1024.0) return QStringLiteral("Calculating...");
    const qint64 secs = static_cast<qint64>(std::ceil(remainingBytes / bytesPerSec));
    if (secs <= 1) return QStringLiteral("About 1 second left");
    if (secs < 60) return QStringLiteral("About %1 seconds left").arg(secs);
    const qint64 mins = secs / 60;
    const qint64 remSecs = secs % 60;
    if (mins < 60) {
        if (remSecs == 0) return mins == 1 ? QStringLiteral("About 1 minute left") : QStringLiteral("About %1 minutes left").arg(mins);
        return QStringLiteral("About %1m %2s left").arg(mins).arg(remSecs);
    }
    const qint64 hrs = mins / 60;
    const qint64 remMins = mins % 60;
    return QStringLiteral("About %1h %2m left").arg(hrs).arg(remMins);
}

QStringList parseUriListBytes(const QByteArray& raw) {
    QStringList out;
    const QList<QByteArray> lines = raw.split('\n');
    for (QByteArray line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const QUrl url = QUrl::fromEncoded(line);
        if (url.isLocalFile()) {
            const QString p = QDir::cleanPath(url.toLocalFile());
            if (!p.isEmpty()) out.append(p);
        }
    }
    return out;
}
} // namespace

bool FilesBridge::readSystemClipboard(QStringList& outPaths, bool& outIsCut) const {
    outPaths.clear();
    outIsCut = false;
    QClipboard* cb = QGuiApplication::clipboard();
    if (!cb) {
        outPaths = m_clipboardPaths;
        outIsCut = m_clipboardIsCut;
        return !outPaths.isEmpty();
    }

    const QMimeData* mime = cb->mimeData();
    if (!mime) {
        return false;
    }

    if (mime->hasFormat(QStringLiteral("x-special/gnome-copied-files"))) {
        const QByteArray raw = mime->data(QStringLiteral("x-special/gnome-copied-files"));
        const qsizetype nl = raw.indexOf('\n');
        if (nl > 0) {
            const QByteArray action = raw.left(nl).trimmed().toLower();
            outIsCut = (action == "cut");
            outPaths = parseUriListBytes(raw.mid(nl + 1));
        }
    }

    if (outPaths.isEmpty() && mime->hasUrls()) {
        for (const QUrl& url : mime->urls()) {
            if (url.isLocalFile()) {
                const QString p = QDir::cleanPath(url.toLocalFile());
                if (!p.isEmpty()) outPaths.append(p);
            }
        }
    }

    if (outPaths.isEmpty() && mime->hasFormat(QStringLiteral("text/uri-list"))) {
        outPaths = parseUriListBytes(mime->data(QStringLiteral("text/uri-list")));
    }

    if (!outIsCut && mime->hasFormat(QStringLiteral("application/x-kde-cutselection"))) {
        const QByteArray flag = mime->data(QStringLiteral("application/x-kde-cutselection")).trimmed();
        if (flag == "1") outIsCut = true;
    }

    return !outPaths.isEmpty();
}

void FilesBridge::writeSystemClipboard(const QStringList& paths, bool isCut) {
    QStringList cleanPaths;
    cleanPaths.reserve(paths.size());
    QList<QUrl> urls;
    QByteArray encodedUris;
    for (const QString& raw : paths) {
        if (raw.isEmpty()) continue;
        const QString clean = QDir::cleanPath(QFileInfo(raw).absoluteFilePath());
        cleanPaths.append(clean);
        const QUrl u = QUrl::fromLocalFile(clean);
        urls.append(u);
        if (!encodedUris.isEmpty()) encodedUris.append('\n');
        encodedUris.append(u.toEncoded());
    }
    m_clipboardPaths = cleanPaths;
    m_clipboardIsCut = isCut;

    if (QClipboard* cb = QGuiApplication::clipboard()) {
        auto* mime = new QMimeData();
        mime->setUrls(urls);
        QByteArray gnomePayload = isCut ? QByteArray("cut\n") : QByteArray("copy\n");
        gnomePayload.append(encodedUris);
        mime->setData(QStringLiteral("x-special/gnome-copied-files"), gnomePayload);
        mime->setData(QStringLiteral("application/x-kde-cutselection"), isCut ? QByteArray("1") : QByteArray("0"));
        cb->setMimeData(mime);
    }
    emit clipboardChanged();
}

void FilesBridge::clearSystemClipboardIfMatching(const QStringList& paths) {
    QStringList curPaths;
    bool curIsCut = false;
    if (readSystemClipboard(curPaths, curIsCut) && curIsCut) {
        QSet<QString> doneSet(paths.begin(), paths.end());
        bool allMatch = !curPaths.isEmpty();
        for (const QString& p : curPaths) {
            if (!doneSet.contains(QDir::cleanPath(p))) {
                allMatch = false;
                break;
            }
        }
        if (allMatch) {
            m_clipboardPaths.clear();
            m_clipboardIsCut = false;
            if (QClipboard* cb = QGuiApplication::clipboard()) {
                cb->clear();
            }
            emit clipboardChanged();
        }
    }
}

void FilesBridge::onSystemClipboardChanged() {
    QStringList paths;
    bool isCut = false;
    if (readSystemClipboard(paths, isCut)) {
        m_clipboardPaths = paths;
        m_clipboardIsCut = isCut;
    } else {
        m_clipboardPaths.clear();
        m_clipboardIsCut = false;
    }
    emit clipboardChanged();
}

bool FilesBridge::hasClipboard() const {
    QStringList paths;
    bool isCut = false;
    return readSystemClipboard(paths, isCut);
}

int FilesBridge::clipboardCount() const {
    QStringList paths;
    bool isCut = false;
    if (!readSystemClipboard(paths, isCut)) return 0;
    return static_cast<int>(paths.size());
}

void FilesBridge::copyItem(const QString& path) {
    if (path.isEmpty()) return;
    copyItems(QStringList{path});
}

void FilesBridge::copyItems(const QStringList& paths) {
    if (paths.isEmpty()) return;
    writeSystemClipboard(paths, false);
}

void FilesBridge::cutItem(const QString& path) {
    if (path.isEmpty()) return;
    cutItems(QStringList{path});
}

void FilesBridge::cutItems(const QStringList& paths) {
    if (paths.isEmpty()) return;
    writeSystemClipboard(paths, true);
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

void FilesBridge::copyPath(const QString& path) {
    QString text;
    if (m_selectedPaths.size() > 1) {
        text = m_selectedPaths.join(QLatin1Char('\n'));
    } else if (!path.isEmpty()) {
        text = path;
    } else if (!m_selectedPaths.isEmpty()) {
        text = m_selectedPaths.first();
    } else {
        text = m_currentPath;
    }
    if (text.isEmpty()) return;
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

void FilesBridge::setApplyToAll(bool val) {
    if (m_applyToAll != val) {
        m_applyToAll = val;
        emit applyToAllChanged();
    }
}

void FilesBridge::syncConflictDialogFromQueue() {
    bool show = false;
    QVariantMap nextDetails;
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        while (!m_conflictQueue.empty()) {
            const auto& front = m_conflictQueue.front();
            if (!front || front->resolved || !front->op ||
                front->op->cancelRequested.load(std::memory_order_acquire) ||
                front->op->finished.load(std::memory_order_acquire)) {
                m_conflictQueue.pop_front();
                continue;
            }
            show = true;
            nextDetails = front->details;
            break;
        }
    }
    const bool detailsChanged = (m_conflictDetails != nextDetails);
    const bool visChanged = (m_conflictDialogVisible != show);
    m_conflictDetails = nextDetails;
    m_conflictDialogVisible = show;
    if (detailsChanged) emit conflictDetailsChanged();
    if (visChanged) emit conflictDialogVisibleChanged();
}

void FilesBridge::resolveConflict(int resolution, bool applyToAll) {
    bool emitApplyReset = false;
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        if (!m_conflictQueue.empty()) {
            auto pc = m_conflictQueue.front();
            m_conflictQueue.pop_front();
            const auto chosen = static_cast<ConflictResolution>(resolution);
            pc->resolution = chosen;
            pc->resolved = true;
            if (pc->op && applyToAll && !(pc->isTypeMismatch && chosen == ConflictResolution::Replace)) {
                if (chosen == ConflictResolution::Skip) {
                    pc->op->batchConflictPolicy = BatchConflictPolicy::SkipAll;
                } else if (chosen == ConflictResolution::Replace) {
                    pc->op->batchConflictPolicy = BatchConflictPolicy::ReplaceAll;
                } else if (chosen == ConflictResolution::KeepBoth) {
                    pc->op->batchConflictPolicy = BatchConflictPolicy::KeepBothAll;
                }
            }
            pc->cv.notify_all();
        }
        if (m_applyToAll) {
            m_applyToAll = false;
            emitApplyReset = true;
        }
    }
    if (emitApplyReset) {
        emit applyToAllChanged();
    }
    syncConflictDialogFromQueue();
}

void FilesBridge::setBatchConflictPolicy(int policy) {
    std::lock_guard<std::mutex> lock(m_conflictMutex);
    const auto bp = static_cast<BatchConflictPolicy>(policy);
    m_defaultBatchConflictPolicy = bp;
    for (const auto& op : m_activeOps) {
        if (op && !op->finished.load(std::memory_order_acquire)) {
            op->batchConflictPolicy = bp;
        }
    }
}

double FilesBridge::itemProgressFor(const QString& path) const {
    if (path.isEmpty()) return -1.0;
    const auto it = m_publishedItemProgress.find(path);
    if (it == m_publishedItemProgress.end()) return -1.0;
    return it.value().toDouble();
}

bool FilesBridge::isSourceInActiveMove(const QString& path) const {
    const QString clean = QDir::cleanPath(path);
    for (const auto& op : m_activeOps) {
        if (!op || !op->isCut || op->finished.load(std::memory_order_acquire)) continue;
        for (const QString& sp : op->sourcePaths) {
            if (QDir::cleanPath(sp) == clean) return true;
        }
    }
    return false;
}

void FilesBridge::publishOperationsSnapshot(bool force) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    bool anyDirty = force;
    bool anyVisible = false;
    for (const auto& op : m_activeOps) {
        if (!op || op->finished.load(std::memory_order_acquire)) {
            anyDirty = true;
            continue;
        }
        const qint64 elapsed = nowMs - op->startedMs;
        // Never flash the progress window for quick ops (< 500 ms).
        if (!op->visible && elapsed >= 500) {
            op->visible = true;
            anyDirty = true;
        }
        if (op->visible) anyVisible = true;
        std::lock_guard<std::mutex> lock(op->statsMu);
        if (op->dirty) anyDirty = true;
    }

    const bool hasActive = !m_activeOps.empty();
    if (hasActive && !m_opsPublishTimer.isActive()) {
        m_opsPublishTimer.start();
    } else if (!hasActive && m_opsPublishTimer.isActive()) {
        m_opsPublishTimer.stop();
    }

    if (!anyDirty && hasActive == m_hasActiveOps && anyVisible == m_hasVisibleOps) {
        return;
    }

    QVariantList opsList;
    QVariantMap itemProg;
    double primaryProg = 0.0;
    qint64 primaryDone = 0;
    qint64 primaryTotal = 0;
    QString primarySpeed;
    QString primaryTitle;
    bool havePrimary = false;

    for (const auto& op : m_activeOps) {
        if (!op || op->finished.load(std::memory_order_acquire)) continue;
        double prog = 0.0;
        qint64 done = 0;
        qint64 total = 0;
        double bps = 0.0;
        QString curFile;
        int itemsDone = 0;
        int itemsTotal = 0;
        {
            std::lock_guard<std::mutex> lock(op->statsMu);
            prog = op->progress;
            done = op->bytesTransferred;
            total = op->totalBytes;
            bps = op->bytesPerSec;
            curFile = op->currentFile;
            itemsDone = op->itemsDone;
            itemsTotal = op->itemsTotal;
            op->dirty = false;
        }

        if (!havePrimary) {
            havePrimary = true;
            primaryProg = op->indeterminate ? 0.0 : prog;
            primaryDone = done;
            primaryTotal = total;
            primarySpeed = formatSpeedHuman(bps);
            primaryTitle = op->title;
        }

        if (op->visible) {
            for (const QString& sp : op->sourcePaths) {
                itemProg.insert(sp, op->indeterminate ? -2.0 : std::clamp(prog, 0.0, 1.0));
            }
            const int remaining = std::max(0, itemsTotal - itemsDone);
            QVariantMap m;
            m.insert(QStringLiteral("id"), op->id);
            m.insert(QStringLiteral("kind"), op->kind);
            m.insert(QStringLiteral("title"), op->title);
            m.insert(QStringLiteral("currentFile"), curFile);
            m.insert(QStringLiteral("destDir"), op->destDir);
            m.insert(QStringLiteral("indeterminate"), op->indeterminate);
            m.insert(QStringLiteral("progress"), op->indeterminate ? -1.0 : std::clamp(prog, 0.0, 1.0));
            m.insert(QStringLiteral("bytesTransferred"), done);
            m.insert(QStringLiteral("totalBytes"), total);
            m.insert(QStringLiteral("sizeSummary"),
                     op->indeterminate
                         ? QString()
                         : (total > 0
                                ? QStringLiteral("%1 of %2").arg(formatBytesHuman(done), formatBytesHuman(total))
                                : formatBytesHuman(done)));
            m.insert(QStringLiteral("speedStr"), op->indeterminate ? QString() : formatSpeedHuman(bps));
            m.insert(QStringLiteral("etaStr"),
                     formatEtaHuman(double(std::max<qint64>(0, total - done)), bps, op->indeterminate));
            m.insert(QStringLiteral("itemsDone"), itemsDone);
            m.insert(QStringLiteral("itemsTotal"), itemsTotal);
            m.insert(QStringLiteral("itemsRemaining"), remaining);
            m.insert(QStringLiteral("elapsedSec"), static_cast<int>(std::max<qint64>(0, (nowMs - op->startedMs) / 1000)));
            opsList.append(m);
        }
    }

    const bool operatingChanged = (m_isOperating != hasActive) || (m_currentOperationName != primaryTitle);
    m_hasActiveOps = hasActive;
    m_hasVisibleOps = anyVisible;
    m_isOperating = hasActive;
    m_operationProgress = primaryProg;
    m_bytesTransferred = primaryDone;
    m_totalBytes = primaryTotal;
    m_operationSpeedStr = primarySpeed;
    m_currentOperationName = primaryTitle;
    m_publishedOperations = opsList;
    m_publishedItemProgress = itemProg;

    emit activeOperationsChanged();
    emit operationProgressChanged();
    if (operatingChanged) emit operationStateChanged();
}

void FilesBridge::finalizeOperation(const std::shared_ptr<ActiveOpEntry>& op,
                                    bool ok,
                                    const QString& errMsg,
                                    const QStringList& createdCopies,
                                    const std::vector<std::pair<QString, QString>>& movedPairs,
                                    const QStringList& cutSourcePaths) {
    op->finished.store(true, std::memory_order_release);
    if (op->thread.joinable()) {
        op->thread.join();
    }

    auto it = std::find(m_activeOps.begin(), m_activeOps.end(), op);
    if (it != m_activeOps.end()) {
        m_activeOps.erase(it);
    }

    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        for (auto qit = m_conflictQueue.begin(); qit != m_conflictQueue.end();) {
            if (!*qit || (*qit)->op == op) {
                if (*qit) {
                    (*qit)->resolved = true;
                    (*qit)->resolution = ConflictResolution::Abort;
                    (*qit)->cv.notify_all();
                }
                qit = m_conflictQueue.erase(qit);
            } else {
                ++qit;
            }
        }
        if (m_activeOps.empty()) {
            m_defaultBatchConflictPolicy = BatchConflictPolicy::AskEach;
        }
    }
    syncConflictDialogFromQueue();

    // Clear the cut clipboard ONLY after the move succeeded completely and was not cancelled.
    if (op->isCut && ok && !op->cancelRequested.load(std::memory_order_acquire) && !cutSourcePaths.isEmpty()) {
        clearSystemClipboardIfMatching(cutSourcePaths);
    }

    if (op->isCut && !movedPairs.empty()) {
        UndoEntry u;
        u.kind = UndoEntry::Kind::Move;
        u.label = movedPairs.size() > 1
            ? QStringLiteral("Move (%1 items)").arg(movedPairs.size())
            : QStringLiteral("Move \"%1\"").arg(QFileInfo(movedPairs.front().first).fileName());
        u.movedPairs = movedPairs;
        pushUndo(std::move(u));
    } else if (!op->isCut && !createdCopies.isEmpty()) {
        UndoEntry u;
        u.kind = UndoEntry::Kind::CopyCreated;
        u.label = createdCopies.size() > 1
            ? QStringLiteral("Copy (%1 items)").arg(createdCopies.size())
            : QStringLiteral("Copy \"%1\"").arg(QFileInfo(createdCopies.first()).fileName());
        u.createdPaths = createdCopies;
        pushUndo(std::move(u));
    }

    if (!ok && !errMsg.isEmpty()) setOperationError(errMsg);
    else if (ok) clearOperationError();

    publishOperationsSnapshot(true);
    emit operationCompleted(ok, errMsg);
    refresh();

    if (m_activeOps.empty()) {
        emit allOperationsFinished();
        if (m_quitWhenOpsFinish) {
            QCoreApplication::quit();
        }
    }
}

void FilesBridge::cancelOperation(int opId) {
    std::shared_ptr<ActiveOpEntry> target;
    for (const auto& op : m_activeOps) {
        if (op && op->id == opId) {
            target = op;
            break;
        }
    }
    if (!target) return;

    target->cancelRequested.store(true, std::memory_order_release);
    target->stopSource.request_stop();
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        for (auto qit = m_conflictQueue.begin(); qit != m_conflictQueue.end();) {
            if (*qit && (*qit)->op == target) {
                (*qit)->resolution = ConflictResolution::Abort;
                (*qit)->resolved = true;
                (*qit)->cv.notify_all();
                qit = m_conflictQueue.erase(qit);
            } else {
                ++qit;
            }
        }
    }
    if (target->thread.joinable()) {
        target->thread.join();
    }
    target->finished.store(true, std::memory_order_release);

    auto it = std::find(m_activeOps.begin(), m_activeOps.end(), target);
    if (it != m_activeOps.end()) {
        m_activeOps.erase(it);
    }
    syncConflictDialogFromQueue();
    publishOperationsSnapshot(true);
    if (m_activeOps.empty()) {
        emit allOperationsFinished();
    }
    refresh();
}

void FilesBridge::cancelAllOperations() {
    m_opGeneration.fetch_add(1, std::memory_order_release);
    auto ops = m_activeOps;
    for (const auto& op : ops) {
        if (!op) continue;
        op->cancelRequested.store(true, std::memory_order_release);
        op->stopSource.request_stop();
    }
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        while (!m_conflictQueue.empty()) {
            auto pc = m_conflictQueue.front();
            m_conflictQueue.pop_front();
            if (pc) {
                pc->resolution = ConflictResolution::Abort;
                pc->resolved = true;
                pc->cv.notify_all();
            }
        }
        m_defaultBatchConflictPolicy = BatchConflictPolicy::AskEach;
    }
    for (const auto& op : ops) {
        if (op && op->thread.joinable()) {
            op->thread.join();
        }
        if (op) op->finished.store(true, std::memory_order_release);
    }
    m_activeOps.clear();
    if (m_workerThread.joinable()) {
        m_workerThread.request_stop();
        m_workerThread.join();
    }
    syncConflictDialogFromQueue();
    publishOperationsSnapshot(true);
    emit allOperationsFinished();
}

void FilesBridge::cancelCurrentOperation() {
    cancelAllOperations();
}

void FilesBridge::quitWhenOperationsFinish() {
    m_quitWhenOpsFinish = true;
    if (m_activeOps.empty()) {
        QCoreApplication::quit();
    }
}

bool FilesBridge::pasteItem(const QString& targetDir) {
    QStringList clipPaths;
    bool isCut = false;
    if (!readSystemClipboard(clipPaths, isCut)) return false;

    QString destDir = targetDir.isEmpty() ? m_currentPath : targetDir;
    const QString cleanDest = QDir::cleanPath(destDir);
    std::vector<std::filesystem::path> srcPaths;
    for (const auto& cp : clipPaths) {
        QFileInfo srcInfo(cp);
        if (!srcInfo.exists() && !srcInfo.isSymLink()) continue;
        const QString cleanSrc = QDir::cleanPath(srcInfo.absoluteFilePath());
        if (isCut && isSourceInActiveMove(cleanSrc)) {
            setOperationError(QStringLiteral("That item is already being moved."));
            return false;
        }
        if (srcInfo.isDir() && !srcInfo.isSymLink() && isPathOrDescendant(cleanDest, cleanSrc)) {
            setOperationError(QStringLiteral("Cannot move or copy a folder into itself or one of its subfolders."));
            return false;
        }
        srcPaths.push_back(cleanSrc.toStdString());
    }
    if (srcPaths.empty()) return false;

    const std::filesystem::path destDirFs = cleanDest.toStdString();
    const QString destName = QFileInfo(cleanDest).fileName().isEmpty() ? cleanDest : QFileInfo(cleanDest).fileName();
    const QString opTitle = isCut
        ? (srcPaths.size() > 1
               ? QStringLiteral("Moving %1 items to %2").arg(srcPaths.size()).arg(destName)
               : QStringLiteral("Moving \"%1\" to %2").arg(QString::fromStdString(srcPaths.front().filename().string()), destName))
        : (srcPaths.size() > 1
               ? QStringLiteral("Copying %1 items to %2").arg(srcPaths.size()).arg(destName)
               : QStringLiteral("Copying \"%1\" to %2").arg(QString::fromStdString(srcPaths.front().filename().string()), destName));

    // Do NOT clear the cut clipboard here — clear only after move succeeds!
    return startTransferWorker(srcPaths, destDirFs, isCut, opTitle);
}

bool FilesBridge::startTransferWorker(const std::vector<std::filesystem::path>& srcPaths,
                                      const std::filesystem::path& destDirFs,
                                      bool isCut,
                                      const QString& opTitle) {
    if (srcPaths.empty() || destDirFs.empty()) return false;

    bool emitApplyReset = false;
    BatchConflictPolicy initialPolicy = BatchConflictPolicy::AskEach;
    {
        std::lock_guard<std::mutex> lock(m_conflictMutex);
        if (m_activeOps.empty()) {
            initialPolicy = m_defaultBatchConflictPolicy;
            m_defaultBatchConflictPolicy = BatchConflictPolicy::AskEach;
            if (m_applyToAll) {
                m_applyToAll = false;
                emitApplyReset = true;
            }
        }
    }
    if (emitApplyReset) {
        emit applyToAllChanged();
    }

    auto op = std::make_shared<ActiveOpEntry>();
    op->id = m_nextOpId++;
    op->batchConflictPolicy = initialPolicy;
    op->kind = isCut ? QStringLiteral("move") : QStringLiteral("copy");
    op->destDir = QString::fromStdString(destDirFs.string());
    op->isCut = isCut;
    op->indeterminate = false;
    op->startedMs = QDateTime::currentMSecsSinceEpoch();
    op->itemsTotal = static_cast<int>(srcPaths.size());
    const QString destName = QFileInfo(op->destDir).fileName().isEmpty() ? op->destDir : QFileInfo(op->destDir).fileName();
    op->title = opTitle.isEmpty()
        ? (isCut
            ? (srcPaths.size() > 1
                   ? QStringLiteral("Moving %1 items to %2").arg(srcPaths.size()).arg(destName)
                   : QStringLiteral("Moving \"%1\" to %2").arg(QString::fromStdString(srcPaths.front().filename().string()), destName))
            : (srcPaths.size() > 1
                   ? QStringLiteral("Copying %1 items to %2").arg(srcPaths.size()).arg(destName)
                   : QStringLiteral("Copying \"%1\" to %2").arg(QString::fromStdString(srcPaths.front().filename().string()), destName)))
        : opTitle;
    QStringList cutSourcePaths;
    for (const auto& s : srcPaths) {
        const QString sq = QString::fromStdString(s.string());
        op->sourcePaths.append(sq);
        cutSourcePaths.append(sq);
    }

    m_activeOps.push_back(op);
    publishOperationsSnapshot(true);

    const uint64_t opGen = m_opGeneration.load(std::memory_order_acquire);
    const std::stop_token st = op->stopSource.get_token();

    op->thread = std::jthread([this, op, srcPaths, destDirFs, isCut, cutSourcePaths, opGen, st]() {
        uint64_t grandTotalBytes = 0;
        uint64_t grandTotalItems = 0;
        for (const auto& s : srcPaths) {
            if (st.stop_requested()) break;
            std::error_code ec;
            const auto fst = std::filesystem::symlink_status(s, ec);
            if (ec) continue;
            if (fst.type() == std::filesystem::file_type::directory) {
                uint64_t dc = 0, ds = 0;
                FileOperations::compute_dir_stats(s, dc, ds, st);
                grandTotalItems += std::max<uint64_t>(1, dc);
                grandTotalBytes += ds;
            } else {
                grandTotalItems += 1;
                if (fst.type() == std::filesystem::file_type::regular) {
                    const auto sz = std::filesystem::file_size(s, ec);
                    if (!ec) grandTotalBytes += sz;
                }
            }
        }
        {
            std::lock_guard<std::mutex> lock(op->statsMu);
            op->totalBytes = static_cast<qint64>(grandTotalBytes);
            op->itemsTotal = static_cast<int>(std::max<uint64_t>(1, grandTotalItems));
            op->dirty = true;
        }

        uint64_t completedBytesBefore = 0;
        uint64_t completedItemsBefore = 0;
        const auto opStartTime = std::chrono::steady_clock::now();

        const auto guard = m_storageAlive;
        auto conflict_cb = [this, guard, op, opGen, st](const ConflictInfo& info, std::stop_token token) -> ConflictResolution {
            std::unique_lock<std::mutex> lock(m_conflictMutex);
            if (token.stop_requested() || st.stop_requested() ||
                op->cancelRequested.load(std::memory_order_acquire) ||
                opGen != m_opGeneration.load(std::memory_order_acquire)) {
                return ConflictResolution::Abort;
            }

            if (op->batchConflictPolicy == BatchConflictPolicy::SkipAll) {
                return ConflictResolution::Skip;
            }
            if (op->batchConflictPolicy == BatchConflictPolicy::ReplaceAll && !info.is_type_mismatch) {
                return ConflictResolution::Replace;
            }
            if (op->batchConflictPolicy == BatchConflictPolicy::KeepBothAll) {
                return ConflictResolution::KeepBoth;
            }

            auto formatTime = [](int64_t sec) -> QString {
                if (sec <= 0) return QStringLiteral("Unknown");
                QDateTime dt = QDateTime::fromSecsSinceEpoch(sec);
                return dt.toString(QStringLiteral("MMM d, yyyy h:mm AP"));
            };

            auto pc = std::make_shared<PendingConflict>();
            pc->op = op;
            pc->isTypeMismatch = info.is_type_mismatch;
            pc->details[QStringLiteral("opId")] = op->id;
            pc->details[QStringLiteral("sourcePath")] = QString::fromStdString(info.source_path.string());
            pc->details[QStringLiteral("destPath")] = QString::fromStdString(info.dest_path.string());
            pc->details[QStringLiteral("fileName")] = QString::fromStdString(info.source_path.filename().string());
            pc->details[QStringLiteral("isDir")] = info.is_directory;
            pc->details[QStringLiteral("sourceSize")] = static_cast<qint64>(info.source_size);
            pc->details[QStringLiteral("destSize")] = static_cast<qint64>(info.dest_size);
            pc->details[QStringLiteral("sourceSizeStr")] = formatBytesHuman(static_cast<qint64>(info.source_size));
            pc->details[QStringLiteral("destSizeStr")] = formatBytesHuman(static_cast<qint64>(info.dest_size));
            pc->details[QStringLiteral("sourceMtimeStr")] = formatTime(info.source_mtime);
            pc->details[QStringLiteral("destMtimeStr")] = formatTime(info.dest_mtime);
            pc->details[QStringLiteral("isTypeMismatch")] = info.is_type_mismatch;
            pc->details[QStringLiteral("destDirItemCount")] = static_cast<int>(info.dest_dir_item_count);
            pc->details[QStringLiteral("destDirTotalSizeStr")] = formatBytesHuman(static_cast<qint64>(info.dest_dir_total_size));
            m_conflictQueue.push_back(pc);

            {
                std::lock_guard<std::mutex> aliveLock(guard->mu);
                if (guard->owner) {
                    QMetaObject::invokeMethod(guard->owner, [this, opGen]() {
                        if (opGen != m_opGeneration.load(std::memory_order_acquire)) return;
                        syncConflictDialogFromQueue();
                    }, Qt::QueuedConnection);
                }
            }

            pc->cv.wait(lock, token, [&pc, &op] {
                return pc->resolved || op->cancelRequested.load(std::memory_order_acquire);
            });

            if (token.stop_requested() || st.stop_requested() ||
                op->cancelRequested.load(std::memory_order_acquire)) {
                return ConflictResolution::Abort;
            }
            return pc->resolution;
        };

        bool allSucceeded = true;
        std::string lastError;
        std::vector<std::pair<QString, QString>> undoMoves;
        QStringList undoCopies;

        for (size_t i = 0; i < srcPaths.size(); ++i) {
            if (st.stop_requested()) {
                allSucceeded = false;
                lastError = "Operation cancelled by user.";
                break;
            }
            const auto& srcFs = srcPaths[i];
            std::error_code szEc;
            uint64_t thisBytes = 0;
            uint64_t thisItems = 1;
            const auto fst = std::filesystem::symlink_status(srcFs, szEc);
            if (!szEc && fst.type() == std::filesystem::file_type::directory) {
                FileOperations::compute_dir_stats(srcFs, thisItems, thisBytes, st);
                thisItems = std::max<uint64_t>(1, thisItems);
            } else if (!szEc && fst.type() == std::filesystem::file_type::regular) {
                const auto sz = std::filesystem::file_size(srcFs, szEc);
                if (!szEc) thisBytes = sz;
            }

            {
                std::lock_guard<std::mutex> lock(op->statsMu);
                op->currentFile = QString::fromStdString(srcFs.filename().string());
                op->dirty = true;
            }

            auto progress_cb = [op, completedBytesBefore, completedItemsBefore, grandTotalBytes, grandTotalItems, opStartTime](const CopyProgress& p) {
                const uint64_t totalDone = completedBytesBefore + p.bytes_transferred;
                const auto now = std::chrono::steady_clock::now();
                const double elapsed = std::chrono::duration<double>(now - opStartTime).count();
                const double speed = (elapsed > 0.001) ? (double(totalDone) / elapsed) : p.bytes_per_sec;
                const double frac = (grandTotalBytes > 0)
                    ? std::clamp(double(totalDone) / double(grandTotalBytes), 0.0, 1.0)
                    : (grandTotalItems > 0 ? std::clamp(double(completedItemsBefore + p.items_done) / double(grandTotalItems), 0.0, 1.0) : 1.0);
                std::lock_guard<std::mutex> lock(op->statsMu);
                op->bytesTransferred = static_cast<qint64>(totalDone);
                op->totalBytes = static_cast<qint64>(std::max<uint64_t>(grandTotalBytes, totalDone));
                op->bytesPerSec = speed;
                op->progress = frac;
                if (!p.current_file.empty()) {
                    op->currentFile = QString::fromStdString(p.current_file);
                }
                op->itemsDone = static_cast<int>(completedItemsBefore + p.items_done);
                op->dirty = true;
            };

            OperationResult res;
            if (isCut) {
                res = FileOperations::move_path(srcFs, destDirFs, st, progress_cb, conflict_cb);
            } else {
                res = FileOperations::copy_path_streaming(srcFs, destDirFs, st, progress_cb, conflict_cb);
            }
            if (!res.success) {
                allSucceeded = false;
                lastError = res.error_message;
            } else {
                completedBytesBefore += thisBytes;
                completedItemsBefore += thisItems;
                {
                    std::lock_guard<std::mutex> lock(op->statsMu);
                    op->bytesTransferred = static_cast<qint64>(completedBytesBefore);
                    op->itemsDone = static_cast<int>(completedItemsBefore);
                    op->progress = (grandTotalBytes > 0)
                        ? std::clamp(double(completedBytesBefore) / double(grandTotalBytes), 0.0, 1.0)
                        : 1.0;
                    op->dirty = true;
                }
                if (res.error_message != "Skipped by user." && !res.resulting_path.empty()) {
                    const QString dstQ = QString::fromStdString(res.resulting_path.string());
                    if (isCut) {
                        const QString origParent = QFileInfo(QString::fromStdString(srcFs.string())).absolutePath();
                        undoMoves.push_back({dstQ, origParent});
                    } else {
                        undoCopies.append(dstQ);
                    }
                }
            }
        }

        const QString errQ = QString::fromStdString(lastError);
        QMetaObject::invokeMethod(this, [this, op, allSucceeded, errQ, undoCopies, undoMoves, cutSourcePaths]() {
            if (op->cancelRequested.load(std::memory_order_acquire)) return;
            finalizeOperation(op, allSucceeded, errQ, undoCopies, undoMoves, cutSourcePaths);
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
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    return (dot > 0) ? fileName.left(dot) : (fileName + QStringLiteral("_extracted"));
}

QString uniqueSiblingPath(const QString& dirPath, const QString& baseName, const QString& suffix) {
    QDir dir(dirPath);
    QString candidate = dir.filePath(baseName + suffix);
    int n = 1;
    while ((QFileInfo::exists(candidate) || QFileInfo(candidate).isSymLink()) && n < 1000) {
        candidate = dir.filePath(QStringLiteral("%1 (%2)%3").arg(baseName).arg(n).arg(suffix));
        ++n;
    }
    return candidate;
}

// Exclusively creates a new non-colliding directory using mkdir(2) (no TOCTOU).
// Never returns a pre-existing directory.
QString createExclusiveSiblingDir(const QString& dirPath, const QString& baseName) {
    QDir dir(dirPath);
    for (int n = 0; n < 1000; ++n) {
        const QString name = (n == 0)
            ? baseName
            : QStringLiteral("%1 (%2)").arg(baseName).arg(n);
        const QString candidate = dir.filePath(name);
        const QByteArray native = QFile::encodeName(candidate);
        if (::mkdir(native.constData(), 0755) == 0) {
            return candidate;
        }
        if (errno != EEXIST) {
            return {};
        }
    }
    return {};
}

// Drains stdout and stderr while waiting for QProcess so verbose tools never
// deadlock on the 64 KB pipe buffer, and keeps only a bounded tail of stderr.
bool runProcessDrainingPipes(QProcess& proc,
                             const QString& exe,
                             const QStringList& args,
                             std::stop_token st,
                             const QString& cancelMsg,
                             QString& outErrMsg) {
    constexpr qsizetype kMaxStderrBytes = 8192;
    QByteArray stderrBuf;
    auto drain = [&]() {
        (void)proc.readAllStandardOutput();
        const QByteArray errChunk = proc.readAllStandardError();
        if (!errChunk.isEmpty()) {
            stderrBuf.append(errChunk);
            if (stderrBuf.size() > kMaxStderrBytes) {
                stderrBuf = stderrBuf.right(kMaxStderrBytes);
            }
        }
    };

    proc.setProcessChannelMode(QProcess::SeparateChannels);
    proc.start(exe, args);
    proc.closeWriteChannel();
    if (!proc.waitForStarted(5000)) {
        outErrMsg = QStringLiteral("Failed to start %1").arg(exe);
        return false;
    }

    while (!proc.waitForFinished(50)) {
        drain();
        if (st.stop_requested()) {
            proc.terminate();
            if (!proc.waitForFinished(250)) {
                proc.kill();
                proc.waitForFinished(1000);
            }
            drain();
            outErrMsg = cancelMsg;
            return false;
        }
    }
    drain();

    if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
        return true;
    }
    const QString stderrStr = QString::fromUtf8(stderrBuf).trimmed();
    outErrMsg = stderrStr.isEmpty()
        ? QStringLiteral("Process exited with code %1").arg(proc.exitCode())
        : stderrStr;
    return false;
}

QString createTempSiblingDir(const QString& parentDir, const char* prefix) {
    const QByteArray tmpl = QFile::encodeName(
        QDir(parentDir).filePath(QString::fromLatin1(prefix) + QStringLiteral("XXXXXX")));
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    if (::mkdtemp(buf.data()) == nullptr) {
        return {};
    }
    return QFile::decodeName(buf.data());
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

bool FilesBridge::isInstallablePackage(const QString& path) const {
    if (path.isEmpty()) return false;
    const QString lower = path.toLower();
    return lower.endsWith(QStringLiteral(".deb")) ||
           lower.endsWith(QStringLiteral(".appimage")) ||
           lower.endsWith(QStringLiteral(".tar.gz")) ||
           lower.endsWith(QStringLiteral(".tgz")) ||
           lower.endsWith(QStringLiteral(".tar.xz")) ||
           lower.endsWith(QStringLiteral(".txz")) ||
           lower.endsWith(QStringLiteral(".tar.bz2")) ||
           lower.endsWith(QStringLiteral(".tbz2")) ||
           lower.endsWith(QStringLiteral(".tar.zst")) ||
           lower.endsWith(QStringLiteral(".tzst")) ||
           lower.endsWith(QStringLiteral(".tar"));
}

static QString findAppInstallerExecutable() {
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/tinexus-app-installer");
    if (QFileInfo::exists(sibling)) return sibling;
    const QString usrBin = QStringLiteral("/usr/bin/tinexus-app-installer");
    if (QFileInfo::exists(usrBin)) return usrBin;
    return QStandardPaths::findExecutable(QStringLiteral("tinexus-app-installer"));
}

bool FilesBridge::openAppInstaller(const QString& path) {
    QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile() || !isInstallablePackage(path)) {
        return false;
    }
    const QString exe = findAppInstallerExecutable();
    if (exe.isEmpty()) {
        setOperationError(QStringLiteral("App Installer is not available."));
        return false;
    }
    if (!QProcess::startDetached(exe, {QStringLiteral("--install"), fi.absoluteFilePath()})) {
        setOperationError(QStringLiteral("Failed to launch App Installer."));
        return false;
    }
    clearOperationError();
    return true;
}

bool FilesBridge::openApplicationsPage() {
    const QString exe = findAppInstallerExecutable();
    if (exe.isEmpty()) {
        setOperationError(QStringLiteral("App Installer is not available."));
        return false;
    }
    if (!QProcess::startDetached(exe, {QStringLiteral("--page"), QStringLiteral("apps")})) {
        setOperationError(QStringLiteral("Failed to open Applications."));
        return false;
    }
    clearOperationError();
    return true;
}

bool FilesBridge::extractArchive(const QString& archivePath) {
    QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile() || !isArchiveFile(archivePath)) {
        emit operationCompleted(false, QStringLiteral("Unsupported or missing archive file."));
        return false;
    }

    const QString absArchive = fi.absoluteFilePath();
    const QString parentDir = fi.absolutePath();
    // Atomically create a brand-new directory via mkdir(2) so a failed extract
    // can never remove a directory that existed before the operation (H-20).
    const QString destDir = createExclusiveSiblingDir(parentDir, archiveBaseName(fi.fileName()));
    if (destDir.isEmpty()) {
        emit operationCompleted(false, QStringLiteral("Failed to create extraction directory."));
        return false;
    }

    auto op = std::make_shared<ActiveOpEntry>();
    op->id = m_nextOpId++;
    op->kind = QStringLiteral("extract");
    op->title = QStringLiteral("Extracting %1").arg(fi.fileName());
    op->destDir = destDir;
    op->sourcePaths = QStringList{absArchive};
    op->indeterminate = true; // Real byte percentage unavailable from unzip/tar
    op->startedMs = QDateTime::currentMSecsSinceEpoch();
    op->currentFile = fi.fileName();
    op->itemsTotal = 1;
    m_activeOps.push_back(op);
    publishOperationsSnapshot(true);

    const std::stop_token st = op->stopSource.get_token();
    op->thread = std::jthread([this, op, absArchive, destDir, st]() {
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

        auto isUnsafeArchiveEntry = [](const QString& rawEntry) -> bool {
            QString entry = rawEntry.trimmed();
            if (entry.isEmpty()) return false;
            entry.replace(QLatin1Char('\\'), QLatin1Char('/'));
            if (entry.startsWith(QLatin1Char('/'))) return true;
            const QStringList parts = entry.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            return parts.contains(QStringLiteral(".."));
        };

        auto stopPreflightProcess = [](QProcess& lproc) {
            lproc.terminate();
            if (!lproc.waitForFinished(250)) {
                lproc.kill();
                lproc.waitForFinished(1000);
            }
        };

        auto archivePreflightSafe = [&](const QString& listExe,
                                        const QStringList& listArgs,
                                        bool sevenZipSlt,
                                        QString& outErr) -> bool {
            constexpr qint64 kPreflightTimeoutMs = 5000;
            constexpr qint64 kMaxListingBytes = 16LL * 1024 * 1024;

            QProcess lproc;
            lproc.setProcessChannelMode(QProcess::SeparateChannels);
            lproc.start(listExe, listArgs);
            lproc.closeWriteChannel();
            if (!lproc.waitForStarted(2000)) {
                outErr = QStringLiteral("Failed to verify archive contents before extraction.");
                return false;
            }

            QByteArray pending;
            qint64 totalBytes = 0;
            bool unsafeFound = false;
            bool overflowed = false;

            auto scanChunk = [&]() {
                (void)lproc.readAllStandardError();
                const QByteArray chunk = lproc.readAllStandardOutput();
                if (chunk.isEmpty()) return;
                totalBytes += chunk.size();
                if (totalBytes > kMaxListingBytes) {
                    overflowed = true;
                    return;
                }
                pending.append(chunk);
                while (true) {
                    const qsizetype nl = pending.indexOf('\n');
                    if (nl < 0) break;
                    const QByteArray rawLine = pending.left(nl);
                    pending.remove(0, nl + 1);
                    const QString line = QString::fromUtf8(rawLine).trimmed();
                    if (sevenZipSlt) {
                        if (line.startsWith(QStringLiteral("Path = "))) {
                            if (isUnsafeArchiveEntry(line.mid(7))) {
                                unsafeFound = true;
                                return;
                            }
                        }
                    } else {
                        if (isUnsafeArchiveEntry(line)) {
                            unsafeFound = true;
                            return;
                        }
                    }
                }
            };

            QElapsedTimer elapsed;
            elapsed.start();
            while (!lproc.waitForFinished(50)) {
                scanChunk();
                if (unsafeFound) {
                    stopPreflightProcess(lproc);
                    outErr = QStringLiteral("Archive contains unsafe paths outside the extraction folder.");
                    return false;
                }
                if (overflowed) {
                    stopPreflightProcess(lproc);
                    outErr = QStringLiteral("Archive listing exceeded safety limit.");
                    return false;
                }
                if (st.stop_requested()) {
                    stopPreflightProcess(lproc);
                    outErr = QStringLiteral("Extraction cancelled.");
                    return false;
                }
                if (elapsed.elapsed() >= kPreflightTimeoutMs) {
                    stopPreflightProcess(lproc);
                    outErr = QStringLiteral("Timed out verifying archive contents before extraction.");
                    return false;
                }
            }

            scanChunk();
            if (!unsafeFound && !overflowed && !pending.isEmpty()) {
                const QString tail = QString::fromUtf8(pending).trimmed();
                if (sevenZipSlt) {
                    if (tail.startsWith(QStringLiteral("Path = ")) && isUnsafeArchiveEntry(tail.mid(7))) {
                        unsafeFound = true;
                    }
                } else if (isUnsafeArchiveEntry(tail)) {
                    unsafeFound = true;
                }
            }

            if (unsafeFound) {
                outErr = QStringLiteral("Archive contains unsafe paths outside the extraction folder.");
                return false;
            }
            if (overflowed) {
                outErr = QStringLiteral("Archive listing exceeded safety limit.");
                return false;
            }
            if (lproc.exitStatus() != QProcess::NormalExit || lproc.exitCode() != 0) {
                outErr = QStringLiteral("Failed to verify archive contents before extraction.");
                return false;
            }
            return true;
        };

        if (exe.isEmpty()) {
            errMsg = QStringLiteral("Required open-source archive tool (unzip/7z/tar) not installed.");
        } else if (!st.stop_requested()) {
            const QString exeName = QFileInfo(exe).fileName();
            bool safeToExtract = false;
            if (exeName == QStringLiteral("unzip")) {
                safeToExtract = archivePreflightSafe(exe, {QStringLiteral("-Z1"), absArchive}, false, errMsg);
            } else if (exeName == QStringLiteral("tar")) {
                safeToExtract = archivePreflightSafe(exe, {QStringLiteral("-tf"), absArchive}, false, errMsg);
            } else if (exeName == QStringLiteral("7z") || exeName == QStringLiteral("7zz")) {
                safeToExtract = archivePreflightSafe(
                    exe, {QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-ba"), absArchive}, true, errMsg);
            } else {
                errMsg = QStringLiteral("Unsupported archive verifier.");
            }
            if (safeToExtract) {
                QProcess proc;
                ok = runProcessDrainingPipes(proc, exe, args, st, QStringLiteral("Extraction cancelled."), errMsg);
            }
        }

        if (!ok) {
            // Safe: destDir was exclusively created by mkdir(2) for this extraction.
            QDir(destDir).removeRecursively();
        }

        QMetaObject::invokeMethod(this, [this, op, ok, errMsg]() {
            if (op->cancelRequested.load(std::memory_order_acquire)) return;
            finalizeOperation(op, ok, errMsg, {}, {}, {});
        }, Qt::QueuedConnection);
    });

    return true;
}

bool FilesBridge::compressItem(const QString& path) {
    if (path.trimmed().isEmpty()) return false;
    return compressToZip(QStringList{path});
}

bool FilesBridge::compressToZip(const QStringList& paths) {
    if (paths.isEmpty()) return false;

    QString parentDir;
    QStringList relNames;
    QStringList absSources;
    for (const auto& rawPath : paths) {
        QFileInfo fi(rawPath);
        if (!fi.exists() && !fi.isSymLink()) continue;
        if (parentDir.isEmpty()) {
            parentDir = fi.absolutePath();
        }
        if (fi.absolutePath() != parentDir) {
            emit operationCompleted(false, QStringLiteral("Cannot compress items from different folders into one archive."));
            return false;
        }
        relNames.append(fi.fileName());
        absSources.append(fi.absoluteFilePath());
    }
    if (relNames.isEmpty() || parentDir.isEmpty()) {
        emit operationCompleted(false, QStringLiteral("No valid files selected to compress."));
        return false;
    }

    const QString stem = (relNames.size() == 1)
        ? QFileInfo(relNames.first()).completeBaseName()
        : QStringLiteral("Archive");
    const QString base = stem.isEmpty() ? QStringLiteral("Archive") : stem;
    const QString stageDir = createTempSiblingDir(parentDir, ".tinexus-zip-");
    if (stageDir.isEmpty()) {
        emit operationCompleted(false, QStringLiteral("Failed to create temporary staging directory."));
        return false;
    }
    const QString stagedZip = QDir(stageDir).filePath(QStringLiteral("archive.zip"));
    const QString displayZip = uniqueSiblingPath(parentDir, base, QStringLiteral(".zip"));

    auto op = std::make_shared<ActiveOpEntry>();
    op->id = m_nextOpId++;
    op->kind = QStringLiteral("compress");
    op->title = QStringLiteral("Compressing to %1").arg(QFileInfo(displayZip).fileName());
    op->destDir = parentDir;
    op->sourcePaths = absSources;
    op->indeterminate = true; // Real byte percentage unavailable from zip/7z
    op->startedMs = QDateTime::currentMSecsSinceEpoch();
    op->currentFile = QFileInfo(displayZip).fileName();
    op->itemsTotal = static_cast<int>(relNames.size());
    m_activeOps.push_back(op);
    publishOperationsSnapshot(true);

    const std::stop_token st = op->stopSource.get_token();
    op->thread = std::jthread([this, op, parentDir, relNames, stageDir, stagedZip, base, st]() {
        bool ok = false;
        QString errMsg;

        QStringList safeNames;
        safeNames.reserve(relNames.size());
        for (const QString& n : relNames) {
            if (n.startsWith(QLatin1Char('-')) || n.startsWith(QLatin1Char('@'))) {
                safeNames.append(QStringLiteral("./") + n);
            } else {
                safeNames.append(n);
            }
        }

        QString exe = resolveExe({"zip"});
        QStringList args;
        if (!exe.isEmpty()) {
            args = {QStringLiteral("-r"), QStringLiteral("-q"), stagedZip, QStringLiteral("--")};
            args.append(safeNames);
        } else {
            exe = resolveExe({"7z", "7zz"});
            if (!exe.isEmpty()) {
                args = {QStringLiteral("a"), QStringLiteral("-tzip"), QStringLiteral("-y"), stagedZip, QStringLiteral("--")};
                args.append(safeNames);
            }
        }

        if (exe.isEmpty()) {
            errMsg = QStringLiteral("Required open-source zip/7z tool not installed.");
        } else {
            QProcess proc;
            proc.setWorkingDirectory(parentDir);
            ok = runProcessDrainingPipes(proc, exe, args, st, QStringLiteral("Compression cancelled."), errMsg);
        }

        if (ok) {
            // Publish atomically into a non-colliding final name (never overwrite existing archive).
            bool placed = false;
            const QByteArray srcNative = QFile::encodeName(stagedZip);
            for (int n = 0; n < 1000 && !placed; ++n) {
                const QString name = (n == 0)
                    ? (base + QStringLiteral(".zip"))
                    : QStringLiteral("%1 (%2).zip").arg(base).arg(n);
                const QString finalZip = QDir(parentDir).filePath(name);
                const QByteArray dstNative = QFile::encodeName(finalZip);
                const int rerr = rename_noreplace_native(srcNative, dstNative);
                if (rerr == 0) {
                    placed = true;
                } else if (rerr != EEXIST) {
                    errMsg = QStringLiteral("Failed to place archive: %1").arg(QString::fromLocal8Bit(std::strerror(rerr)));
                    break;
                }
            }
            if (!placed) {
                ok = false;
                errMsg = QStringLiteral("Failed to place finished archive.");
            }
        }

        QDir(stageDir).removeRecursively();

        QMetaObject::invokeMethod(this, [this, op, ok, errMsg]() {
            if (op->cancelRequested.load(std::memory_order_acquire)) return;
            finalizeOperation(op, ok, errMsg, {}, {}, {});
        }, Qt::QueuedConnection);
    });

    return true;
}

QVariantList FilesBridge::getFolderContents(const QString& folderPath) {
    QVariantList list;
    QDir dir(folderPath);
    if (!dir.exists()) return list;

    QDir::Filters filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles) filters |= QDir::Hidden;
    const QFileInfoList entries = dir.entryInfoList(filters, QDir::NoSort);
    std::vector<FileEntryRecord> recs;
    recs.reserve(static_cast<size_t>(entries.size()));
    for (const auto& info : entries) {
        recs.push_back(buildEntryRecord(info));
    }
    sort_entry_records(recs, m_sortColumn, m_sortAscending);
    list.reserve(static_cast<qsizetype>(recs.size()));
    for (const auto& rec : recs) {
        list.append(rec.toVariantMap());
    }
    return list;
}

QVariantMap FilesBridge::getFileDetails(const QString& path) {
    QVariantMap map;
    QFileInfo fi(path);
    if (!fi.exists() && !fi.isSymLink()) {
        map[QStringLiteral("name")] = QStringLiteral("No selection");
        map[QStringLiteral("path")] = QString();
        map[QStringLiteral("isDir")] = false;
        map[QStringLiteral("isSymLink")] = false;
        map[QStringLiteral("iconKind")] = QStringLiteral("file");
        map[QStringLiteral("iconName")] = QStringLiteral("filetypes/file");
        map[QStringLiteral("kind")] = QStringLiteral("--");
        map[QStringLiteral("sizeStr")] = QStringLiteral("--");
        map[QStringLiteral("created")] = QStringLiteral("--");
        map[QStringLiteral("modified")] = QStringLiteral("--");
        map[QStringLiteral("permissions")] = QStringLiteral("--");
        map[QStringLiteral("owner")] = QStringLiteral("--");
        map[QStringLiteral("group")] = QString();
        map[QStringLiteral("fullPath")] = QStringLiteral("--");
        return map;
    }

    map[QStringLiteral("name")] = fi.fileName();
    map[QStringLiteral("path")] = fi.absoluteFilePath();
    map[QStringLiteral("isDir")] = fi.isDir();
    map[QStringLiteral("isSymLink")] = fi.isSymLink();
    map[QStringLiteral("symLinkTarget")] = fi.isSymLink() ? fi.symLinkTarget() : QString();
    map[QStringLiteral("extension")] = fi.suffix().toUpper();

    QString kind;
    QString iconKind;
    QString iconName;
    classify_file_entry(fi, homePath(), iconKind, iconName, kind);

    if (fi.isDir()) {
        QDir dir(path);
        QDir::Filters countFilters = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (m_showHiddenFiles) countFilters |= QDir::Hidden;
        int count = static_cast<int>(dir.entryList(countFilters).count());
        map[QStringLiteral("sizeStr")] = (count == 1)
            ? QStringLiteral("1 item")
            : QStringLiteral("%1 items").arg(count);
    } else {
        qint64 bytes = fi.size();
        if (bytes < 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 B").arg(bytes);
        else if (bytes < 1024 * 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
        else if (bytes < 1024 * 1024 * 1024) map[QStringLiteral("sizeStr")] = QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
        else map[QStringLiteral("sizeStr")] = QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
    }

    QDateTime modifiedDt = fi.lastModified();
    QDateTime createdDt = fi.birthTime().isValid() ? fi.birthTime() : modifiedDt;
    if (fi.isSymLink()) {
        // Use lstat/statx without following the link so symlinks show their own
        // timestamps rather than the target's.
        const QByteArray nativePath = QFile::encodeName(path);
        struct stat lst {};
        if (::lstat(nativePath.constData(), &lst) == 0) {
            modifiedDt = QDateTime::fromSecsSinceEpoch(
                static_cast<qint64>(lst.st_mtim.tv_sec));
            createdDt = modifiedDt;
        }
#ifdef STATX_BTIME
        struct statx stx {};
        if (::statx(AT_FDCWD, nativePath.constData(), AT_SYMLINK_NOFOLLOW, STATX_BTIME, &stx) == 0 &&
            (stx.stx_mask & STATX_BTIME) != 0) {
            createdDt = QDateTime::fromSecsSinceEpoch(
                static_cast<qint64>(stx.stx_btime.tv_sec));
        }
#endif
    }

    map[QStringLiteral("kind")] = kind;
    map[QStringLiteral("iconKind")] = iconKind;
    map[QStringLiteral("iconName")] = iconName;
    map[QStringLiteral("modified")] = modifiedDt.toString(QStringLiteral("MMM d, yyyy h:mm AP"));
    map[QStringLiteral("created")] = createdDt.toString(QStringLiteral("MMM d, yyyy h:mm AP"));
    map[QStringLiteral("owner")] = fi.owner().isEmpty() ? QStringLiteral("user") : fi.owner();
    map[QStringLiteral("group")] = fi.group().isEmpty() ? QStringLiteral("user") : fi.group();
    map[QStringLiteral("fullPath")] = fi.isSymLink()
        ? fi.absoluteFilePath()
        : (fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath());

    QFile::Permissions p = fi.permissions();
    QString permStr;
    permStr += (fi.isSymLink() ? "l" : (fi.isDir() ? "d" : "-"));
    const bool uR = (p & QFile::ReadOwner);
    const bool uW = (p & QFile::WriteOwner);
    const bool uX = (p & QFile::ExeOwner);
    const bool gR = (p & QFile::ReadGroup);
    const bool gW = (p & QFile::WriteGroup);
    const bool gX = (p & QFile::ExeGroup);
    const bool oR = (p & QFile::ReadOther);
    const bool oW = (p & QFile::WriteOther);
    const bool oX = (p & QFile::ExeOther);
    permStr += uR ? "r" : "-";
    permStr += uW ? "w" : "-";
    permStr += uX ? "x" : "-";
    permStr += gR ? "r" : "-";
    permStr += gW ? "w" : "-";
    permStr += gX ? "x" : "-";
    permStr += oR ? "r" : "-";
    permStr += oW ? "w" : "-";
    permStr += oX ? "x" : "-";
    map[QStringLiteral("permissions")] = permStr;
    map[QStringLiteral("ownerRead")] = uR;
    map[QStringLiteral("ownerWrite")] = uW;
    map[QStringLiteral("ownerExec")] = uX;
    map[QStringLiteral("groupRead")] = gR;
    map[QStringLiteral("groupWrite")] = gW;
    map[QStringLiteral("groupExec")] = gX;
    map[QStringLiteral("otherRead")] = oR;
    map[QStringLiteral("otherWrite")] = oW;
    map[QStringLiteral("otherExec")] = oX;
    const int modeVal = ((uR ? 4 : 0) + (uW ? 2 : 0) + (uX ? 1 : 0)) * 100 +
                        ((gR ? 4 : 0) + (gW ? 2 : 0) + (gX ? 1 : 0)) * 10 +
                        ((oR ? 4 : 0) + (oW ? 2 : 0) + (oX ? 1 : 0));
    map[QStringLiteral("modeOctal")] = QStringLiteral("%1").arg(modeVal, 3, 10, QLatin1Char('0'));

    return map;
}

bool FilesBridge::setPermissions(const QString& path,
                                 bool ownerRead, bool ownerWrite, bool ownerExec,
                                 bool groupRead, bool groupWrite, bool groupExec,
                                 bool otherRead, bool otherWrite, bool otherExec) {
    if (path.isEmpty()) {
        setOperationError(QStringLiteral("Target path does not exist."));
        return false;
    }
    const QByteArray native = QFile::encodeName(path);
    struct stat lst{};
    if (::lstat(native.constData(), &lst) != 0) {
        setOperationError(QStringLiteral("Target path does not exist."));
        return false;
    }
    if (S_ISLNK(lst.st_mode)) {
        setOperationError(QStringLiteral("Cannot change permissions of a symbolic link."));
        return false;
    }
    mode_t mode = 0;
    if (ownerRead) mode |= S_IRUSR;
    if (ownerWrite) mode |= S_IWUSR;
    if (ownerExec) mode |= S_IXUSR;
    if (groupRead) mode |= S_IRGRP;
    if (groupWrite) mode |= S_IWGRP;
    if (groupExec) mode |= S_IXGRP;
    if (otherRead) mode |= S_IROTH;
    if (otherWrite) mode |= S_IWOTH;
    if (otherExec) mode |= S_IXOTH;

    if (::chmod(native.constData(), mode) != 0) {
        const int err = errno;
        setOperationError(QStringLiteral("Cannot change permissions: %1").arg(QString::fromLocal8Bit(std::strerror(err))));
        return false;
    }
    clearOperationError();
    refresh();
    emit selectedPathChanged();
    return true;
}

void FilesBridge::computeFolderSizeAsync(const QString& path) {
    m_sizeGeneration++;
    if (m_sizeStopFlag) {
        m_sizeStopFlag->store(true, std::memory_order_release);
        m_sizeStopFlag.reset();
    }
    if (path.isEmpty() || !QFileInfo(path).isDir()) {
        m_computedFolderSizePath.clear();
        m_computedFolderSizeStr.clear();
        emit folderSizeComputed();
        return;
    }

    const uint64_t gen = m_sizeGeneration;
    m_computedFolderSizePath = path;
    m_computedFolderSizeStr = QStringLiteral("Calculating...");
    emit folderSizeComputed();

    auto stopFlag = std::make_shared<std::atomic<bool>>(false);
    m_sizeStopFlag = stopFlag;
    auto guard = m_storageAlive;
    std::thread([this, guard, stopFlag, gen, path]() {
        uint64_t totalBytes = 0;
        uint64_t totalItems = 0;
        std::error_code ec;
        auto it = std::filesystem::recursive_directory_iterator(
            std::filesystem::path(QFile::encodeName(path).constData()),
            std::filesystem::directory_options::skip_permission_denied,
            ec);
        auto end = std::filesystem::recursive_directory_iterator();
        while (!ec && it != end && !stopFlag->load(std::memory_order_acquire)) {
            const auto& entry = *it;
            std::error_code szEc;
            if (!entry.is_symlink(szEc)) {
                ++totalItems;
                if (entry.is_regular_file(szEc)) {
                    const auto sz = entry.file_size(szEc);
                    if (!szEc) totalBytes += static_cast<uint64_t>(sz);
                }
            } else {
                ++totalItems;
            }
            ec.clear();
            it.increment(ec);
        }
        if (stopFlag->load(std::memory_order_acquire)) return;
        const QString formatted = QStringLiteral("%1 (%2 items)")
                                      .arg(format_size_str(static_cast<qint64>(totalBytes)))
                                      .arg(totalItems);
        std::lock_guard<std::mutex> lock(guard->mu);
        if (!guard->owner) return;
        QMetaObject::invokeMethod(guard->owner, [this, gen, path, formatted]() {
            if (m_sizeGeneration != gen) return;
            m_computedFolderSizePath = path;
            m_computedFolderSizeStr = formatted;
            emit folderSizeComputed();
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace tinexus::files

// ============================================================================
// Sort & Tag helpers
// ============================================================================
namespace tinexus::files {

void FilesBridge::reSortOpenColumnsInPlace() {
    if (m_columnsData.isEmpty()) {
        rebuildColumnsData();
        return;
    }
    ensureColumnModelCount(static_cast<int>(m_columnsData.size()));
    QVariantList updatedCols;
    updatedCols.reserve(m_columnsData.size());
    for (int i = 0; i < m_columnsData.size(); ++i) {
        QVariantMap col = m_columnsData[i].toMap();
        const QString colPath = col.value(QStringLiteral("path")).toString();
        const int oldSelIdx = col.value(QStringLiteral("selectedIndex"), -1).toInt();
        const QVariantList oldItems = col.value(QStringLiteral("items")).toList();
        QString selectedPath;
        if (oldSelIdx >= 0 && oldSelIdx < oldItems.size()) {
            selectedPath = oldItems[oldSelIdx].toMap().value(QStringLiteral("path")).toString();
        }
        std::vector<FileEntryRecord> newRecs = (i == 0)
            ? (m_isSearching ? m_searchEntries : m_dirEntries)
            : getFolderEntryRecords(colPath);
        m_columnModels[static_cast<size_t>(i)]->resetEntries(newRecs);
        const int newSelIdx = selectedPath.isEmpty()
            ? -1
            : m_columnModels[static_cast<size_t>(i)]->indexOfPath(selectedPath);
        col[QStringLiteral("items")] = m_columnModels[static_cast<size_t>(i)]->toVariantList();
        col[QStringLiteral("selectedIndex")] = newSelIdx;
        updatedCols.append(col);
    }
    m_columnsData = updatedCols;
    m_columnsVersion++;
    emit columnsDataChanged();
}

void FilesBridge::sortBy(const QString& column, bool ascending) {
    const QString col = column.toLower();
    m_sortColumn = col;
    m_sortAscending = ascending;
    if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
        auto& active = m_tabs[static_cast<size_t>(m_activeTabIndex)];
        active.sortColumn = m_sortColumn;
        active.sortAscending = m_sortAscending;
    }
    recordCurrentFolderPref();

    tinexus::log::info("[files] sortBy column='{}' ascending={}",
                       col.toStdString(), ascending);

    if (m_isSearching) {
        sort_entry_records(m_searchEntries, m_sortColumn, m_sortAscending);
        m_fileModel.resetEntries(m_searchEntries);
    } else {
        sort_entry_records(m_dirEntries, m_sortColumn, m_sortAscending);
        m_fileModel.resetEntries(m_dirEntries);
    }

    emit sortChanged();
    emit fileListChanged();
    if (m_viewMode == 2) reSortOpenColumnsInPlace();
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

    for (auto& entry : m_dirEntries) {
        if (entry.path == path) {
            entry.tag = tagName;
            break;
        }
    }
    if (m_isSearching) {
        for (auto& entry : m_searchEntries) {
            if (entry.path == path) {
                entry.tag = tagName;
                break;
            }
        }
    }
    m_fileModel.updateTagForPath(path, tagName);

    ++m_tagRevision;
    emit tagDataChanged();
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
    if (m_searchStopFlag) {
        m_searchStopFlag->store(true, std::memory_order_release);
        m_searchStopFlag.reset();
    }
    const bool hadFilters = hasActiveSearchFilters();
    if (hadFilters) {
        m_searchTypeFilter = QStringLiteral("all");
        m_searchSizeFilter = QStringLiteral("any");
        m_searchDateFilter = QStringLiteral("any");
        emit searchFiltersChanged();
    }
    if (m_isSearching || !m_searchEntries.empty() || !m_searchQuery.isEmpty() || hadFilters) {
        m_isSearching = false;
        m_searchFinished = true;
        m_searchTruncated = false;
        m_searchQuery.clear();
        m_searchEntries.clear();
        sort_entry_records(m_dirEntries, m_sortColumn, m_sortAscending);
        m_fileModel.resetEntries(m_dirEntries);
        emit searchStateChanged();
        emit searchQueryChanged();
        emit searchResultsChanged();
        emit searchFinishedChanged();
        emit fileListChanged();
        rebuildColumnsData();
    }
}

bool FilesBridge::hasActiveSearchFilters() const {
    return m_searchTypeFilter != QStringLiteral("all") ||
           m_searchSizeFilter != QStringLiteral("any") ||
           m_searchDateFilter != QStringLiteral("any");
}

void FilesBridge::setSearchFilters(const QString& typeFilter, const QString& sizeFilter, const QString& dateFilter) {
    const QString nextType = typeFilter.isEmpty() ? QStringLiteral("all") : typeFilter.toLower();
    const QString nextSize = sizeFilter.isEmpty() ? QStringLiteral("any") : sizeFilter.toLower();
    const QString nextDate = dateFilter.isEmpty() ? QStringLiteral("any") : dateFilter.toLower();
    if (m_searchTypeFilter == nextType && m_searchSizeFilter == nextSize && m_searchDateFilter == nextDate) {
        return;
    }
    m_searchTypeFilter = nextType;
    m_searchSizeFilter = nextSize;
    m_searchDateFilter = nextDate;
    emit searchFiltersChanged();
    if (m_isSearching || !m_searchQuery.trimmed().isEmpty() || hasActiveSearchFilters()) {
        startSearch(m_searchQuery, true);
    }
}

void FilesBridge::resetSearchFilters() {
    setSearchFilters(QStringLiteral("all"), QStringLiteral("any"), QStringLiteral("any"));
}

void FilesBridge::startSearch(const QString& query, bool recursive) {
    m_searchGeneration++;
    if (m_searchStopFlag) {
        m_searchStopFlag->store(true, std::memory_order_release);
        m_searchStopFlag.reset();
    }

    QString trimmed = query.trimmed();
    if (trimmed.isEmpty() && !hasActiveSearchFilters()) {
        clearSearch();
        return;
    }

    uint64_t currentGen = m_searchGeneration;
    m_isSearching = true;
    m_searchFinished = false;
    m_searchTruncated = false;
    m_searchQuery = query;
    m_searchEntries.clear();
    m_fileModel.resetEntries({});
    emit searchStateChanged();
    emit searchQueryChanged();
    emit searchResultsChanged();
    emit searchFinishedChanged();
    emit fileListChanged();
    if (m_viewMode == 2) rebuildColumnsData();

    QString searchDir = isThisComputer() ? homePath() : m_currentPath;
    const QString home = homePath();
    const QString typeF = m_searchTypeFilter;
    const QString sizeF = m_searchSizeFilter;
    const QString dateF = m_searchDateFilter;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    const bool includeHidden = m_showHiddenFiles || isInTrash();
    auto stopFlag = std::make_shared<std::atomic<bool>>(false);
    m_searchStopFlag = stopFlag;
    auto guard = m_storageAlive;
    std::thread([this, guard, stopFlag, currentGen, trimmed, searchDir, home, recursive, includeHidden, typeF, sizeF, dateF, nowMs]() {
        std::filesystem::path searchPath(QFile::encodeName(searchDir).constData());
        std::error_code ec;
        if (!std::filesystem::exists(searchPath, ec) || !std::filesystem::is_directory(searchPath, ec)) {
            std::lock_guard<std::mutex> lock(guard->mu);
            if (!guard->owner) return;
            QMetaObject::invokeMethod(guard->owner, [this, currentGen]() {
                if (m_searchGeneration != currentGen) return;
                m_searchFinished = true;
                emit searchFinishedChanged();
                emit searchFinished(0);
            }, Qt::QueuedConnection);
            return;
        }

        std::vector<FileEntryRecord> batch;
        int totalFound = 0;
        bool truncated = false;

        auto shouldSkipDir = [includeHidden](const std::string& name) -> bool {
            if (name == ".cache" || name == ".git" || name == "node_modules" || name == "__pycache__") {
                return true;
            }
            if (!includeHidden && !name.empty() && name[0] == '.') {
                return true;
            }
            return false;
        };

        auto matchesFilters = [&](const FileEntryRecord& rec) -> bool {
            if (typeF == QLatin1String("folders") && !rec.isDir) return false;
            if (typeF == QLatin1String("images") && rec.iconKind != QLatin1String("image")) return false;
            if (typeF == QLatin1String("documents") &&
                rec.iconKind != QLatin1String("text") && rec.iconKind != QLatin1String("pdf") &&
                rec.iconKind != QLatin1String("spreadsheet") && rec.iconKind != QLatin1String("presentation")) {
                return false;
            }
            if (typeF == QLatin1String("media") &&
                rec.iconKind != QLatin1String("video") && rec.iconKind != QLatin1String("audio")) {
                return false;
            }
            if (typeF == QLatin1String("archives") && rec.iconKind != QLatin1String("archive")) return false;

            if (sizeF != QLatin1String("any")) {
                if (rec.isDir) return false;
                constexpr qint64 k1MiB = 1024LL * 1024LL;
                constexpr qint64 k50MiB = 50LL * 1024LL * 1024LL;
                if (sizeF == QLatin1String("small") && rec.sizeBytes >= k1MiB) return false;
                if (sizeF == QLatin1String("medium") && (rec.sizeBytes < k1MiB || rec.sizeBytes > k50MiB)) return false;
                if (sizeF == QLatin1String("large") && rec.sizeBytes <= k50MiB) return false;
            }

            if (dateF != QLatin1String("any")) {
                constexpr qint64 kDayMs = 86400LL * 1000LL;
                qint64 windowMs = kDayMs;
                if (dateF == QLatin1String("week")) windowMs = 7LL * kDayMs;
                else if (dateF == QLatin1String("month")) windowMs = 30LL * kDayMs;
                if (nowMs - rec.modifiedMs > windowMs) return false;
            }
            return true;
        };

        auto processEntry = [&](const std::filesystem::directory_entry& entry) {
            if (stopFlag->load(std::memory_order_acquire)) return false;

            std::string filenameStr = entry.path().filename().string();
            if (filenameStr == "." || filenameStr == "..") return true;
            if (!includeHidden && !filenameStr.empty() && filenameStr[0] == '.') return true;

            QString fileName = QString::fromStdString(filenameStr);
            std::filesystem::path rel = entry.path().lexically_relative(searchPath);
            QString relPathStr = QString::fromStdString(rel.empty() ? filenameStr : rel.string());

            bool matchesText = trimmed.isEmpty() ||
                               fileName.contains(trimmed, Qt::CaseInsensitive) ||
                               relPathStr.contains(trimmed, Qt::CaseInsensitive);

            if (matchesText) {
                QFileInfo qfi(QString::fromStdString(entry.path().string()));
                FileEntryRecord rec = buildEntryRecord(qfi, relPathStr);
                if (!matchesFilters(rec)) return true;
                batch.push_back(std::move(rec));
                totalFound++;

                const int flushThreshold = (totalFound <= 8) ? 1 : 12;
                if (static_cast<int>(batch.size()) >= flushThreshold) {
                    auto chunk = std::make_shared<std::vector<FileEntryRecord>>(std::move(batch));
                    batch.clear();
                    std::lock_guard<std::mutex> lock(guard->mu);
                    if (!guard->owner) return false;
                    QMetaObject::invokeMethod(guard->owner, [this, currentGen, chunk]() {
                        if (m_searchGeneration != currentGen || !m_isSearching) return;
                        m_searchEntries.insert(m_searchEntries.end(), chunk->begin(), chunk->end());
                        m_fileModel.appendEntries(*chunk);
                        emit searchResultsChanged();
                        emit fileListChanged();
                        if (m_viewMode == 2) rebuildColumnsData();
                    }, Qt::QueuedConnection);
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
            while (!ec && it != end && !stopFlag->load(std::memory_order_acquire)) {
                const auto& entry = *it;
                std::error_code dirEc;
                if (entry.is_directory(dirEc) && shouldSkipDir(entry.path().filename().string())) {
                    it.disable_recursion_pending();
                    ec.clear();
                    it.increment(ec);
                    continue;
                }
                if (!processEntry(entry)) break;
                if (totalFound >= 400) {
                    truncated = true;
                    break;
                }
                ec.clear();
                it.increment(ec);
            }
        } else {
            auto it = std::filesystem::directory_iterator(
                searchPath,
                std::filesystem::directory_options::skip_permission_denied,
                ec);
            auto end = std::filesystem::directory_iterator();
            while (!ec && it != end && !stopFlag->load(std::memory_order_acquire)) {
                const auto& entry = *it;
                if (!processEntry(entry)) break;
                ec.clear();
                it.increment(ec);
            }
        }

        if (stopFlag->load(std::memory_order_acquire)) return;
        auto tail = std::make_shared<std::vector<FileEntryRecord>>(std::move(batch));
        std::lock_guard<std::mutex> lock(guard->mu);
        if (!guard->owner) return;
        QMetaObject::invokeMethod(guard->owner, [this, currentGen, tail, totalFound, truncated]() {
            if (m_searchGeneration != currentGen || !m_isSearching) return;
            if (!tail->empty()) {
                m_searchEntries.insert(m_searchEntries.end(), tail->begin(), tail->end());
                m_fileModel.appendEntries(*tail);
            }
            m_searchTruncated = truncated;
            m_searchFinished = true;
            emit searchFinishedChanged();
            emit searchFinished(totalFound);
            emit searchResultsChanged();
            emit fileListChanged();
            rebuildColumnsData();
        }, Qt::QueuedConnection);
    }).detach();
}

bool FilesBridge::navigateToPath(const QString& rawPath) {
    QString p = rawPath.trimmed();
    if (p.isEmpty()) return false;

    if (p == QStringLiteral("tinexus://computer")) {
        cd(p);
        return true;
    }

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
    const QString mimeAppsPath = xdg_config_home_dir() + QStringLiteral("/mimeapps.list");
    if (QFile::exists(mimeAppsPath)) {
        QFile mf(mimeAppsPath);
        if (mf.open(QIODevice::ReadOnly)) {
            bool inDefaults = false;
            const QByteArray targetKey = mimeName.toUtf8() + '=';
            while (!mf.atEnd()) {
                const QByteArray ln = mf.readLine().trimmed();
                if (ln.startsWith('[')) {
                    inDefaults = (ln == "[Default Applications]");
                } else if (inDefaults && ln.startsWith(targetKey)) {
                    const QString val = QString::fromUtf8(ln.mid(targetKey.size())).split(QLatin1Char(';')).first().trimmed();
                    if (!val.isEmpty()) defaultDesktopFile = val;
                }
            }
        }
    }
    if (defaultDesktopFile.isEmpty()) {
        QProcess proc;
        proc.start(QStringLiteral("gio"), {QStringLiteral("mime"), mimeName});
        if (proc.waitForFinished(120)) {
            const QString out = QString::fromUtf8(proc.readAllStandardOutput());
            const qsizetype idx = out.indexOf(QLatin1Char(':'));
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
    Q_UNUSED(execCmd);
    if (path.isEmpty()) return false;

    const bool hasDesktopFile = !desktopFile.isEmpty();
    if (hasDesktopFile && !is_valid_desktop_filename(desktopFile)) {
        setOperationError(QStringLiteral("Invalid application desktop entry name."));
        return false;
    }

    if (setAsDefault && hasDesktopFile) {
        QMimeDatabase mimeDb;
        const QString mimeName = mimeDb.mimeTypeForFile(QFileInfo(path)).name();
        if (!mimeName.isEmpty() && !mimeName.contains(QLatin1Char('\r')) &&
            !mimeName.contains(QLatin1Char('\n')) && !mimeName.contains(QLatin1Char('='))) {
            const QString mimeAppsPath = xdg_config_home_dir() + QStringLiteral("/mimeapps.list");
            QStringList lines;
            if (QFile::exists(mimeAppsPath)) {
                QFile mf(mimeAppsPath);
                if (mf.open(QIODevice::ReadOnly)) {
                    const QString raw = QString::fromUtf8(mf.readAll());
                    lines = raw.split(QLatin1Char('\n'));
                }
            }
            qsizetype defSectionIdx = -1;
            qsizetype nextSectionIdx = lines.size();
            qsizetype existingKeyIdx = -1;
            for (qsizetype i = 0; i < lines.size(); ++i) {
                const QString tr = lines[i].trimmed();
                if (tr.startsWith(QLatin1Char('['))) {
                    if (defSectionIdx >= 0) {
                        nextSectionIdx = i;
                        break;
                    }
                    if (tr == QStringLiteral("[Default Applications]")) {
                        defSectionIdx = i;
                    }
                } else if (defSectionIdx >= 0 && tr.startsWith(mimeName + QLatin1Char('='))) {
                    existingKeyIdx = i;
                }
            }
            const QString assignment = mimeName + QLatin1Char('=') + desktopFile;
            if (defSectionIdx < 0) {
                if (!lines.isEmpty() && !lines.last().isEmpty()) lines.append(QString());
                lines.append(QStringLiteral("[Default Applications]"));
                lines.append(assignment);
            } else if (existingKeyIdx >= 0) {
                lines[existingKeyIdx] = assignment;
            } else {
                lines.insert(nextSectionIdx, assignment);
            }
            if (!atomic_write_bytes(mimeAppsPath, (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8(), 0644)) {
                setOperationError(QStringLiteral("Failed to save default application preference."));
                return false;
            }
        }
    }

    if (qEnvironmentVariableIsSet("TINEXUS_NO_DETACHED_LAUNCH")) {
        return true;
    }

    if (!hasDesktopFile) {
        setOperationError(QStringLiteral("Application cannot be verified without a desktop entry."));
        return false;
    }

    // Never trust raw execCmd from caller: resolve strictly from DesktopEntryResolver.
    QString resolvedExec;
    auto& resolver = tinexus::common::DesktopEntryResolver::instance();
    const auto matchFrom = [&](const std::vector<tinexus::common::DesktopEntryInfo>& entries) {
        for (const auto& e : entries) {
            if (QString::fromStdString(e.desktop_file_name).compare(desktopFile, Qt::CaseInsensitive) == 0) {
                resolvedExec = QString::fromStdString(e.exec);
                return true;
            }
        }
        return false;
    };
    QMimeDatabase mimeDb;
    const QString mimeName = mimeDb.mimeTypeForFile(QFileInfo(path)).name();
    if (!mimeName.isEmpty()) {
        matchFrom(resolver.list_apps_for_mime(mimeName.toStdString()));
    }
    if (resolvedExec.isEmpty()) {
        matchFrom(resolver.list_visible_apps());
    }
    if (resolvedExec.isEmpty()) {
        setOperationError(QStringLiteral("Selected application could not be found."));
        return false;
    }

    QStringList args = expand_desktop_exec_args(resolvedExec, path);
    if (args.isEmpty()) return false;
    notify_app_launch_started_ipc(desktopFile);
    const QString prog = args.takeFirst();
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
    loadDirectory(target, true, false);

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

    loadDirectory(nextTab.currentPath, false, false, true);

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
        loadDirectory(homePath(), true, true);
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
        loadDirectory(nextTab.currentPath, false, false, true);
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
// inotify Live Watcher: inotify Live File Watcher Implementation
// ============================================================================
void FilesBridge::watchDirectory(const QString& path) {
    if (m_inotifyFd < 0 || path.isEmpty()) return;
    unwatchDirectory();

    QByteArray p = QFile::encodeName(path);
    m_watchDescriptor = inotify_add_watch(m_inotifyFd, p.constData(),
        IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_MODIFY | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF);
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
    m_pendingFsEvents.clear();
    m_pendingFsOverflow = false;
    m_pendingFsSelfRemoved = false;
    m_inotifyDebounceTimer.stop();
}

void FilesBridge::onInotifyEvent() {
    if (m_inotifyFd < 0) return;

    alignas(struct inotify_event) char buffer[16384];
    bool anyQueued = false;
    while (true) {
        const ssize_t len = ::read(m_inotifyFd, buffer, sizeof(buffer));
        if (len <= 0) break;

        const struct inotify_event* event = nullptr;
        for (char* ptr = buffer; ptr < buffer + len;
             ptr += sizeof(struct inotify_event) + event->len) {
            event = reinterpret_cast<const struct inotify_event*>(ptr);

            if (event->mask & IN_Q_OVERFLOW) {
                m_pendingFsOverflow = true;
                anyQueued = true;
                continue;
            }
            if (event->wd != m_watchDescriptor) continue;
            if ((event->mask & IN_DELETE_SELF) || (event->mask & IN_MOVE_SELF)) {
                m_pendingFsSelfRemoved = true;
                anyQueued = true;
                continue;
            }
            if (event->len == 0) continue;
            const QString name = QFile::decodeName(event->name);
            if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..") ||
                is_internal_staging_name(name)) {
                continue;
            }

            PendingFsEvent& pe = m_pendingFsEvents[name];
            if ((event->mask & IN_CREATE) || (event->mask & IN_MOVED_TO)) {
                pe.created = true;
                pe.deleted = false;
            }
            if ((event->mask & IN_DELETE) || (event->mask & IN_MOVED_FROM)) {
                pe.deleted = true;
                pe.created = false;
            }
            if ((event->mask & IN_MODIFY) || (event->mask & IN_ATTRIB)) {
                pe.modified = true;
            }
            anyQueued = true;
        }
    }

    if (anyQueued && !m_inotifyDebounceTimer.isActive()) {
        m_inotifyDebounceTimer.start();
    }
}

void FilesBridge::flushInotifyEvents() {
    if (m_pendingFsSelfRemoved) {
        m_pendingFsSelfRemoved = false;
        m_pendingFsOverflow = false;
        m_pendingFsEvents.clear();
        unwatchDirectory();
        setOperationError(QStringLiteral("Current folder was moved or deleted."));
        return;
    }
    if (m_pendingFsOverflow) {
        m_pendingFsOverflow = false;
        m_pendingFsEvents.clear();
        refresh();
        return;
    }
    if (m_pendingFsEvents.empty()) return;

    const auto batch = std::move(m_pendingFsEvents);
    m_pendingFsEvents.clear();

    const bool includeHidden = m_showHiddenFiles || isInTrash();
    bool anyListChanged = false;
    bool selChanged = false;

    auto dirPathIndex = [&]() {
        std::unordered_map<QString, size_t> idx;
        idx.reserve(m_dirEntries.size());
        for (size_t i = 0; i < m_dirEntries.size(); ++i) {
            idx.emplace(m_dirEntries[i].path, i);
        }
        return idx;
    };
    auto pathMap = dirPathIndex();

    for (const auto& [name, pe] : batch) {
        const QString fullPath = (m_currentPath == QStringLiteral("/"))
            ? (QStringLiteral("/") + name)
            : (m_currentPath + QLatin1Char('/') + name);
        const QFileInfo fi(fullPath);
        const bool existsNow = fi.exists() || fi.isSymLink();
        const bool isHiddenEntry = name.startsWith(QLatin1Char('.')) || (existsNow && fi.isHidden());

        auto existingIt = pathMap.find(fullPath);

        if (pe.deleted && !existsNow) {
            if (existingIt != pathMap.end()) {
                const int modelRow = m_fileModel.indexOfPath(fullPath);
                if (!m_isSearching && modelRow >= 0) {
                    m_fileModel.removeRowAt(modelRow);
                }
                const size_t eraseIdx = existingIt->second;
                m_dirEntries.erase(m_dirEntries.begin() + static_cast<ptrdiff_t>(eraseIdx));
                pathMap = dirPathIndex();
                anyListChanged = true;
            }
            if (m_selectedPaths.removeAll(fullPath) > 0) {
                selChanged = true;
            }
            if (m_selectionAnchorPath == fullPath) m_selectionAnchorPath.clear();
            if (m_selectionLeadPath == fullPath) m_selectionLeadPath.clear();
            continue;
        }

        if (!existsNow) continue;
        if (!includeHidden && isHiddenEntry) continue;

        FileEntryRecord rec = buildEntryRecord(fi);
        if (existingIt != pathMap.end()) {
            if (pe.modified || pe.created) {
                const size_t curIdx = existingIt->second;
                const bool sortKeyChanged =
                    (m_dirEntries[curIdx].isDir != rec.isDir) ||
                    (m_sortColumn == QLatin1String("modified") && m_dirEntries[curIdx].modifiedMs != rec.modifiedMs) ||
                    (m_sortColumn == QLatin1String("size") && m_dirEntries[curIdx].sizeBytes != rec.sizeBytes) ||
                    (m_sortColumn == QLatin1String("kind") && m_dirEntries[curIdx].kind != rec.kind) ||
                    (m_dirEntries[curIdx].name != rec.name);

                m_dirEntries[curIdx] = rec;
                if (!m_isSearching) {
                    const int modelRow = m_fileModel.indexOfPath(fullPath);
                    if (sortKeyChanged && modelRow >= 0) {
                        m_fileModel.removeRowAt(modelRow);
                        auto insIt = std::lower_bound(
                            m_fileModel.entries().begin(), m_fileModel.entries().end(), rec,
                            [&](const FileEntryRecord& a, const FileEntryRecord& b) {
                                return entry_less_than(a, b, m_sortColumn, m_sortAscending);
                            });
                        const int insRow = static_cast<int>(insIt - m_fileModel.entries().begin());
                        m_fileModel.insertEntry(insRow, rec);
                    } else if (modelRow >= 0) {
                        m_fileModel.updateEntryAt(modelRow, rec);
                    }
                }
                anyListChanged = true;
            }
        } else {
            auto insIt = std::lower_bound(
                m_dirEntries.begin(), m_dirEntries.end(), rec,
                [&](const FileEntryRecord& a, const FileEntryRecord& b) {
                    return entry_less_than(a, b, m_sortColumn, m_sortAscending);
                });
            m_dirEntries.insert(insIt, rec);
            pathMap = dirPathIndex();
            if (!m_isSearching) {
                auto mIt = std::lower_bound(
                    m_fileModel.entries().begin(), m_fileModel.entries().end(), rec,
                    [&](const FileEntryRecord& a, const FileEntryRecord& b) {
                        return entry_less_than(a, b, m_sortColumn, m_sortAscending);
                    });
                const int mRow = static_cast<int>(mIt - m_fileModel.entries().begin());
                m_fileModel.insertEntry(mRow, rec);
            }
            anyListChanged = true;
        }
    }

    if (selChanged) {
        if (m_activeTabIndex >= 0 && m_activeTabIndex < static_cast<int>(m_tabs.size())) {
            m_tabs[static_cast<size_t>(m_activeTabIndex)].selectedPaths = m_selectedPaths;
        }
        emit selectedPathsChanged();
        emit selectedPathChanged();
    }
    if (anyListChanged) {
        if (m_desktopMode) {
            syncDesktopLayout(false);
        }
        emit fileListChanged();
        if (m_viewMode == 2) rebuildColumnsData();
    }
}

} // namespace tinexus::files

#include "moc_FilesBridge.cpp"
