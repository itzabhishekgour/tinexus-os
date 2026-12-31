// SPDX-License-Identifier: GPL-2.0-or-later
#include "TerminalBridge.hpp"
#include "TerminalConfig.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/logger.hpp>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QClipboard>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>
#include <QtDBus/QDBusConnection>
#include <algorithm>
#include <unistd.h>
#include <cerrno>
#include <cstdlib>

namespace tinexus::terminal {

namespace {
constexpr int kDefaultFontPt = 10;
constexpr int kMinFontPt = 7;
constexpr int kMaxFontPt = 32;

QString& defaultWorkingDirStorage() {
    static QString s_defaultWorkingDir;
    return s_defaultWorkingDir;
}
QString& pendingNextTabDirStorage() {
    static QString s_pendingNextTabDir;
    return s_pendingNextTabDir;
}
QStringList& initialExecArgvStorage() {
    static QStringList s_initialExecArgv;
    return s_initialExecArgv;
}

VTermModifier qtModsToVterm(int modifiers) noexcept {
    VTermModifier vmod = VTERM_MOD_NONE;
    const auto mods = static_cast<unsigned int>(modifiers);
    if (mods & Qt::ShiftModifier)   vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_SHIFT);
    if (mods & Qt::ControlModifier) vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_CTRL);
    if (mods & Qt::AltModifier)     vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_ALT);
    return vmod;
}

bool isWordChar(uint32_t cp) noexcept {
    if (cp == 0 || cp == static_cast<uint32_t>(-1)) return false;
    if (cp > 127) return true;
    const char c = static_cast<char>(cp);
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.' || c == '/' || c == '~' || c == ':';
}
} // namespace

void TerminalBridge::setDefaultWorkingDirectory(const QString& dir) {
    defaultWorkingDirStorage() = dir;
}

QString TerminalBridge::defaultWorkingDirectory() {
    return defaultWorkingDirStorage();
}

void TerminalBridge::setInitialExecCommand(const QStringList& argv) {
    initialExecArgvStorage() = argv;
}

QStringList TerminalBridge::initialExecCommand() {
    return initialExecArgvStorage();
}

QString TerminalBridge::defaultShellPath() const {
    const char* env_shell = std::getenv("SHELL");
    return (env_shell && env_shell[0] != '\0') ? QString::fromUtf8(env_shell) : QStringLiteral("/bin/sh");
}

TerminalBridge::TerminalBridge(QObject* parent)
    : QObject(parent) {
    m_emulator = std::make_unique<TerminalEmulator>(m_rows, m_cols);

    m_emulator->on_output = [this](const char* data, size_t len) {
        m_pty.write_bytes(data, len);
    };

    m_emulator->on_damage = [this]() {
        if (!m_suppressDamageEmit) {
            emit screenDamaged();
        }
    };

    m_emulator->on_cursor_move = [this](int r, int c) {
        m_cursor_row = r;
        m_cursor_col = c;
        emit cursorMoved(r, c);
    };

    m_emulator->on_title_change = [this](const std::string& t) {
        const QString next = QString::fromUtf8(t.data(), static_cast<qsizetype>(t.size())).trimmed();
        const QString effective = next.isEmpty() ? QStringLiteral("Tinexus Terminal") : next;
        if (m_windowTitle != effective) {
            m_windowTitle = effective;
            emit windowTitleChanged();
        }
    };

    m_emulator->on_cursor_visible_change = [this](bool) {
        emit cursorStateChanged();
    };

    m_emulator->on_cursor_blink_change = [this](bool) {
        updateBlinkTimer();
        emit cursorStateChanged();
    };

    m_emulator->on_cursor_shape_change = [this](int) {
        emit cursorStateChanged();
    };

    m_emulator->on_bell = [this]() {
        if (m_visualBell) {
            emit bellRang();
        }
    };

    m_emulator->on_cwd_change = [this](const std::string& cwd) {
        const QString qcwd = QString::fromUtf8(cwd.data(), static_cast<qsizetype>(cwd.size()));
        if (!qcwd.isEmpty() && QFileInfo(qcwd).isDir() && m_currentDir != qcwd) {
            m_currentDir = qcwd;
            emit currentDirChanged();
        }
    };

    m_emulator->on_clipboard_set = [this](const std::string& text, bool usePrimary) {
        const QString qtext = QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
        if (qtext.isEmpty()) return;
        if (QClipboard* cb = QGuiApplication::clipboard()) {
            cb->setText(qtext, usePrimary ? QClipboard::Selection : QClipboard::Clipboard);
        }
    };

    m_emulator->on_scrollback_evicted = [this](int evicted) {
        emit scrollbackEvicted(evicted);
    };

    m_blink_timer = new QTimer(this);
    connect(m_blink_timer, &QTimer::timeout, this, &TerminalBridge::onBlinkTimerTimeout);
    m_blink_state = true;

    reloadTerminalConfig();
    reloadAppearance();
    m_emulator->set_theme_colors(m_darkMode);
    m_currentDir = defaultWorkingDirectory().isEmpty() ? QDir::homePath() : defaultWorkingDirectory();

    const QString initCwd = !pendingNextTabDirStorage().isEmpty()
                                ? pendingNextTabDirStorage()
                                : defaultWorkingDirectory();
    pendingNextTabDirStorage().clear();

    const QStringList initArgv = initialExecCommand();
    if (!initArgv.isEmpty()) {
        std::string prog = initArgv.first().toStdString();
        std::vector<std::string> execArgs;
        execArgs.reserve(static_cast<size_t>(initArgv.size() - 1));
        for (int i = 1; i < initArgv.size(); ++i) {
            execArgs.push_back(initArgv.at(i).toStdString());
        }
        std::string cwd = initCwd.toUtf8().toStdString();
        if (!cwd.empty() && !QFileInfo(initCwd).isDir()) cwd.clear();
        if (m_pty.spawn(prog, execArgs, static_cast<uint16_t>(m_cols), static_cast<uint16_t>(m_rows), cwd)) {
            m_shellRunning = true;
            m_exitCode = -1;
            if (m_pty.master_fd() >= 0) {
                m_notifier = new QSocketNotifier(m_pty.master_fd(), QSocketNotifier::Read, this);
                connect(m_notifier, &QSocketNotifier::activated, this, &TerminalBridge::onPtyReadActivated);
            }
        } else {
            tinexus::log::warn("[terminal] Failed to exec -e program '{}'; falling back to login shell", prog);
            startShell(defaultShellPath(), initCwd);
        }
    } else {
        startShell(defaultShellPath(), initCwd);
    }
    if (!initCwd.isEmpty() && QFileInfo(initCwd).isDir()) {
        m_currentDir = initCwd;
    }

    const QString settingsFile = QString::fromStdString(tinexus::common::settings_toml_path());
    const QString termCfgFile = QString::fromStdString(terminal_config_path().string());
    const QString settingsDir = QFileInfo(settingsFile).absolutePath();
    if (QDir(settingsDir).exists()) {
        m_settingsWatcher.addPath(settingsDir);
    }
    if (QFile::exists(settingsFile)) {
        m_settingsWatcher.addPath(settingsFile);
    }
    if (QFile::exists(termCfgFile)) {
        m_settingsWatcher.addPath(termCfgFile);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this, settingsFile, termCfgFile](const QString& changedPath) {
        if (changedPath == settingsFile) {
            reloadAppearance();
        } else if (changedPath == termCfgFile) {
            reloadTerminalConfig();
        } else {
            reloadAppearance();
            reloadTerminalConfig();
        }
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
        if (QFile::exists(termCfgFile) && !m_settingsWatcher.files().contains(termCfgFile)) {
            m_settingsWatcher.addPath(termCfgFile);
        }
    });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this, settingsFile, termCfgFile](const QString&) {
        reloadAppearance();
        // Only reload terminal.toml if its contents actually changed so editing
        // settings.toml (e.g. theme/accent) never resets a running program's cursor.
        const auto cfgPath = terminal_config_path();
        std::string currentRaw;
        if (!cfgPath.empty()) {
            std::ifstream in(cfgPath);
            if (in.is_open()) {
                currentRaw.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            }
        }
        if (currentRaw != m_lastTermCfgRaw) {
            reloadTerminalConfig();
        }
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
        if (QFile::exists(termCfgFile) && !m_settingsWatcher.files().contains(termCfgFile)) {
            m_settingsWatcher.addPath(termCfgFile);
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
}

void TerminalBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const bool nextDark = st.dark_mode;
    const bool nextReduced = st.reduced_motion;
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const int nextIndex = st.accent_index;
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    const bool themeChanged = (m_darkMode != nextDark);
    if (themeChanged || m_reducedMotion != nextReduced || m_accentColor != nextAccent ||
        m_accentIndex != nextIndex || m_accentBtnText != nextBtnText) {
        m_darkMode = nextDark;
        m_reducedMotion = nextReduced;
        m_accentColor = nextAccent;
        m_accentIndex = nextIndex;
        m_accentBtnText = nextBtnText;
        if (themeChanged && m_emulator) {
            m_emulator->set_theme_colors(m_darkMode);
        }
        emit appearanceChanged();
    }
}

TerminalBridge::~TerminalBridge() {
    if (m_blink_timer) {
        m_blink_timer->stop();
    }
    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
    m_pty.terminate();
}

void TerminalBridge::startShell(const QString& shellPath, const QString& workingDir) {
    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
    m_pty.terminate();

    std::string path = shellPath.toStdString();
    std::string cwd = workingDir.toUtf8().toStdString();
    if (!cwd.empty() && !QFileInfo(workingDir).isDir()) {
        cwd.clear();
    }
    if (!m_pty.spawn(path, {"-i", "-l"}, static_cast<uint16_t>(m_cols), static_cast<uint16_t>(m_rows), cwd)) {
        m_pty.spawn("/bin/sh", {"-i", "-l"}, static_cast<uint16_t>(m_cols), static_cast<uint16_t>(m_rows), cwd);
    }

    m_shellRunning = (m_pty.master_fd() >= 0);
    m_exitCode = -1;
    emit shellStateChanged();

    if (m_pty.master_fd() >= 0) {
        m_notifier = new QSocketNotifier(m_pty.master_fd(), QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &TerminalBridge::onPtyReadActivated);
    }
}

void TerminalBridge::restartShell() {
    if (m_emulator) {
        m_emulator->clear_scrollback();
        // Reset screen cleanly (RIS)
        const char* ris = "\x1b" "c";
        m_emulator->write_input(ris, 2);
        m_emulator->set_theme_colors(m_darkMode);
    }
    m_windowTitle = QStringLiteral("Tinexus Terminal");
    emit windowTitleChanged();
    m_lastScrollbackSize = 0;
    m_lastScrollOffset = 0;
    emit scrollChanged(0);
    startShell(defaultShellPath(), defaultWorkingDirectory());
    emit screenDamaged();
}

QString TerminalBridge::appVersion() const {
#ifdef TINEXUS_PLATFORM_VERSION
    return QStringLiteral(TINEXUS_PLATFORM_VERSION);
#else
    return QStringLiteral("0.1.0");
#endif
}

QString TerminalBridge::configPath() const {
    return QString::fromStdString(terminal_config_path().string());
}

QStringList TerminalBridge::availableMonoFonts() const {
    QStringList out;
    const QStringList families = QFontDatabase::families(QFontDatabase::Any);
    for (const QString& fam : families) {
        if (fam.isEmpty() || fam.contains(QLatin1Char(','))) continue;
        if (fam.contains(QStringLiteral("Emoji"), Qt::CaseInsensitive) ||
            fam.contains(QStringLiteral("SignWriting"), Qt::CaseInsensitive) ||
            fam.contains(QStringLiteral("Symbols"), Qt::CaseInsensitive)) {
            continue;
        }
        // Skip weight-specific sub-family entries that clutter the picker.
        if (fam.endsWith(QStringLiteral(" ExtraBold")) ||
            fam.endsWith(QStringLiteral(" ExtraLight")) ||
            fam.endsWith(QStringLiteral(" SemiBold")) ||
            fam.endsWith(QStringLiteral(" Thin")) ||
            fam.endsWith(QStringLiteral(" Light")) ||
            fam.endsWith(QStringLiteral(" Medium")) ||
            fam.endsWith(QStringLiteral(" Bold")) ||
            fam.endsWith(QStringLiteral(" Regular"))) {
            continue;
        }
        if (!QFontDatabase::isFixedPitch(fam)) continue;
        if (!out.contains(fam)) {
            out.append(fam);
        }
    }
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) {
        if (a == QStringLiteral("JetBrains Mono")) return true;
        if (b == QStringLiteral("JetBrains Mono")) return false;
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    if (out.isEmpty()) {
        out.append(QStringLiteral("Monospace"));
    }
    return out;
}

void TerminalBridge::reloadTerminalConfig() {
    const auto cfgPath = terminal_config_path();
    std::string raw;
    if (!cfgPath.empty()) {
        std::ifstream in(cfgPath);
        if (in.is_open()) {
            raw.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }
    }
    m_lastTermCfgRaw = std::move(raw);
    const auto cfg = parse_terminal_config(m_lastTermCfgRaw);
    const QString nextFamily = QString::fromStdString(cfg.font_family);
    const QString nextShape = QString::fromStdString(cfg.cursor_shape);
    const bool fontSizeUpdated = (m_defaultFontSize != cfg.font_size);
    const bool changed = (m_fontFamily != nextFamily ||
                          m_paddingX != cfg.padding_x ||
                          m_paddingY != cfg.padding_y ||
                          std::abs(m_windowOpacity - cfg.opacity) > 0.001 ||
                          m_visualBell != cfg.visual_bell ||
                          m_configCursorShape != nextShape ||
                          m_configCursorBlink != cfg.cursor_blink ||
                          m_scrollbackLimit != cfg.scrollback ||
                          fontSizeUpdated);
    m_fontFamily = nextFamily;
    m_paddingX = cfg.padding_x;
    m_paddingY = cfg.padding_y;
    m_windowOpacity = cfg.opacity;
    m_defaultFontSize = cfg.font_size;
    m_visualBell = cfg.visual_bell;
    m_configCursorShape = nextShape;
    m_configCursorBlink = cfg.cursor_blink;
    m_scrollbackLimit = cfg.scrollback;

    if (m_emulator) {
        m_emulator->set_max_scrollback(cfg.scrollback);
        const int curSize = m_emulator->scrollback_size();
        const int curOff = m_emulator->scroll_offset();
        if (curSize != m_lastScrollbackSize || curOff != m_lastScrollOffset) {
            m_lastScrollbackSize = curSize;
            m_lastScrollOffset = curOff;
            emit scrollChanged(curOff);
        }
        m_emulator->set_cursor_blink(cfg.cursor_blink);
        int shapeEnum = VTERM_PROP_CURSORSHAPE_BLOCK;
        if (nextShape == QStringLiteral("underline")) shapeEnum = VTERM_PROP_CURSORSHAPE_UNDERLINE;
        else if (nextShape == QStringLiteral("bar")) shapeEnum = VTERM_PROP_CURSORSHAPE_BAR_LEFT;
        m_emulator->set_cursor_shape(shapeEnum);
    }
    updateBlinkTimer();
    emit cursorStateChanged();

    if (fontSizeUpdated) {
        m_fontSize = cfg.font_size;
        emit fontSizeChanged(m_fontSize);
    }
    if (changed) {
        emit configChanged();
    }
}

bool TerminalBridge::saveTerminalSettings(const QVariantMap& values) {
    TerminalConfig cfg = load_terminal_config();
    if (values.contains(QStringLiteral("fontFamily"))) {
        const std::string fam = values.value(QStringLiteral("fontFamily")).toString().trimmed().toStdString();
        if (!fam.empty() && fam.size() <= 128) cfg.font_family = fam;
    }
    if (values.contains(QStringLiteral("fontSize"))) {
        cfg.font_size = std::clamp(values.value(QStringLiteral("fontSize")).toInt(), 7, 32);
    }
    if (values.contains(QStringLiteral("scrollback"))) {
        cfg.scrollback = std::clamp(values.value(QStringLiteral("scrollback")).toInt(), 1000, 100000);
    }
    if (values.contains(QStringLiteral("paddingX"))) {
        cfg.padding_x = std::clamp(values.value(QStringLiteral("paddingX")).toInt(), 0, 48);
    }
    if (values.contains(QStringLiteral("paddingY"))) {
        cfg.padding_y = std::clamp(values.value(QStringLiteral("paddingY")).toInt(), 0, 48);
    }
    if (values.contains(QStringLiteral("cursorShape"))) {
        const QString s = values.value(QStringLiteral("cursorShape")).toString().toLower();
        if (s == QStringLiteral("block") || s == QStringLiteral("underline") || s == QStringLiteral("bar")) {
            cfg.cursor_shape = s.toStdString();
        }
    }
    if (values.contains(QStringLiteral("cursorBlink"))) {
        cfg.cursor_blink = values.value(QStringLiteral("cursorBlink")).toBool();
    }
    if (values.contains(QStringLiteral("visualBell"))) {
        cfg.visual_bell = values.value(QStringLiteral("visualBell")).toBool();
    }
    if (values.contains(QStringLiteral("opacity"))) {
        cfg.opacity = std::clamp(values.value(QStringLiteral("opacity")).toDouble(), 0.60, 1.0);
    }

    std::string err;
    if (!save_terminal_config(cfg, &err)) {
        tinexus::log::warn("[terminal] Failed to save terminal.toml: {}", err);
        return false;
    }
    reloadTerminalConfig();
    const QString termCfgFile = QString::fromStdString(terminal_config_path().string());
    if (QFile::exists(termCfgFile) && !m_settingsWatcher.files().contains(termCfgFile)) {
        m_settingsWatcher.addPath(termCfgFile);
    }
    return true;
}

bool TerminalBridge::resetTerminalSettings() {
    TerminalConfig defaults;
    std::string err;
    if (!save_terminal_config(defaults, &err)) {
        tinexus::log::warn("[terminal] Failed to reset terminal.toml: {}", err);
        return false;
    }
    reloadTerminalConfig();
    setFontSize(defaults.font_size);
    return true;
}

void TerminalBridge::openConfigFolder() {
    const auto p = terminal_config_path();
    if (p.empty()) return;
    const QString dir = QString::fromStdString(p.parent_path().string());
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void TerminalBridge::openNewWindow() {
    QStringList args;
    if (!m_currentDir.isEmpty() && QFileInfo(m_currentDir).isDir()) {
        args << QStringLiteral("--working-directory") << m_currentDir;
    }
    QProcess::startDetached(QCoreApplication::applicationFilePath(), args);
}

void TerminalBridge::setWorkingDirectory(const QString& dir) {
    if (dir.isEmpty() || !QFileInfo(dir).isDir()) return;
    m_currentDir = dir;
    emit currentDirChanged();
    startShell(defaultShellPath(), dir);
}

void TerminalBridge::prepareNextTabDir(const QString& dir) {
    if (!dir.isEmpty() && QFileInfo(dir).isDir()) {
        pendingNextTabDirStorage() = dir;
    } else {
        pendingNextTabDirStorage().clear();
    }
}

void TerminalBridge::search(const QString& query, bool caseSensitive) {
    m_searchQuery = query;
    m_searchCaseSensitive = caseSensitive;
    if (!m_emulator || query.isEmpty()) {
        clearSearch();
        return;
    }
    m_searchMatches = m_emulator->find_text(query.toUtf8().toStdString(), caseSensitive);
    if (m_searchMatches.empty()) {
        m_searchIndex = -1;
    } else {
        // Default to the newest match (bottom of scrollback/screen).
        m_searchIndex = static_cast<int>(m_searchMatches.size()) - 1;
        m_emulator->scroll_to_abs_row(m_searchMatches[static_cast<size_t>(m_searchIndex)].abs_row, m_rows);
        m_lastScrollOffset = m_emulator->scroll_offset();
        emit scrollChanged(m_lastScrollOffset);
    }
    emit searchChanged();
    emit screenDamaged();
}

void TerminalBridge::nextSearchMatch() {
    if (!m_emulator || m_searchMatches.empty()) return;
    m_searchIndex = (m_searchIndex + 1) % static_cast<int>(m_searchMatches.size());
    m_emulator->scroll_to_abs_row(m_searchMatches[static_cast<size_t>(m_searchIndex)].abs_row, m_rows);
    m_lastScrollOffset = m_emulator->scroll_offset();
    emit scrollChanged(m_lastScrollOffset);
    emit searchChanged();
    emit screenDamaged();
}

void TerminalBridge::prevSearchMatch() {
    if (!m_emulator || m_searchMatches.empty()) return;
    const int n = static_cast<int>(m_searchMatches.size());
    m_searchIndex = (m_searchIndex - 1 + n) % n;
    m_emulator->scroll_to_abs_row(m_searchMatches[static_cast<size_t>(m_searchIndex)].abs_row, m_rows);
    m_lastScrollOffset = m_emulator->scroll_offset();
    emit scrollChanged(m_lastScrollOffset);
    emit searchChanged();
    emit screenDamaged();
}

void TerminalBridge::clearSearch() {
    if (m_searchMatches.empty() && m_searchIndex == -1 && m_searchQuery.isEmpty()) return;
    m_searchMatches.clear();
    m_searchIndex = -1;
    m_searchQuery.clear();
    emit searchChanged();
    emit screenDamaged();
}

int TerminalBridge::searchMatchState(int visualRow, int col) const noexcept {
    if (!m_emulator || m_searchMatches.empty()) return 0;
    const int absRow = m_emulator->visual_row_to_abs_row(visualRow);
    int state = 0;
    for (size_t i = 0; i < m_searchMatches.size(); ++i) {
        const auto& m = m_searchMatches[i];
        if (m.abs_row == absRow && col >= m.start_col && col <= m.end_col) {
            if (static_cast<int>(i) == m_searchIndex) return 2;
            state = 1;
        }
    }
    return state;
}

QString TerminalBridge::rowText(int visualRow) const {
    if (!m_emulator || m_cols <= 0) return {};
    QString line;
    line.reserve(m_cols);
    for (int c = 0; c < m_cols; ++c) {
        const auto cell = m_emulator->get_cell(visualRow, c);
        if (cell.is_continuation()) continue;
        if (cell.codepoint != 0) {
            for (uint32_t cp : cell.chars) {
                if (cp == 0 || cp == static_cast<uint32_t>(-1)) break;
                const char32_t u = static_cast<char32_t>(cp);
                line.append(QString::fromUcs4(&u, 1));
            }
        } else {
            line.append(QLatin1Char(' '));
        }
    }
    return line;
}

QString TerminalBridge::urlAt(int visualRow, int col) const {
    const QString line = rowText(visualRow);
    if (line.isEmpty() || col < 0) return {};
    static const QRegularExpression re(
        QStringLiteral(R"((https?://[^\s<>"'\)\]]+|mailto:[^\s<>"'\)\]]+))"));
    auto it = re.globalMatch(line);
    while (it.hasNext()) {
        const auto m = it.next();
        if (col >= m.capturedStart(1) && col < m.capturedEnd(1)) {
            QString u = m.captured(1);
            while (u.endsWith(QLatin1Char('.')) || u.endsWith(QLatin1Char(',')) || u.endsWith(QLatin1Char(';'))) {
                u.chop(1);
            }
            return u;
        }
    }
    return {};
}

bool TerminalBridge::openUrl(const QString& urlStr) const {
    const QUrl url(urlStr);
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || (scheme != QStringLiteral("http") &&
                           scheme != QStringLiteral("https") &&
                           scheme != QStringLiteral("mailto"))) {
        return false;
    }
    return QDesktopServices::openUrl(url);
}

void TerminalBridge::pasteDroppedPaths(const QStringList& localPaths) {
    if (!m_emulator || !m_shellRunning || localPaths.isEmpty()) return;
    QStringList quoted;
    quoted.reserve(localPaths.size());
    for (const QString& p : localPaths) {
        if (p.isEmpty()) continue;
        QString esc = p;
        esc.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        quoted.append(QLatin1Char('\'') + esc + QLatin1Char('\''));
    }
    if (quoted.isEmpty()) return;
    const QByteArray payload = (quoted.join(QLatin1Char(' ')) + QLatin1Char(' ')).toUtf8();
    m_emulator->paste_text(payload.constData(), static_cast<size_t>(payload.size()));
}

void TerminalBridge::onPtyReadActivated() {
    if (m_pty.master_fd() < 0) return;

    char buffer[4096];
    constexpr size_t kMaxBytesPerTick = 64 * 1024;
    size_t totalRead = 0;
    bool gotData = false;
    bool exited = false;

    m_suppressDamageEmit = true;
    while (totalRead < kMaxBytesPerTick) {
        ssize_t n = m_pty.read_bytes(buffer, sizeof(buffer));
        if (n > 0) {
            totalRead += static_cast<size_t>(n);
            gotData = true;
            if (m_emulator) {
                m_emulator->write_input(buffer, static_cast<size_t>(n));
            }
            continue;
        }
        if (n == 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            if (!m_pty.is_running()) {
                exited = true;
            }
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (!m_pty.is_running()) {
            exited = true;
        } else if (errno == EIO) {
            exited = true;
        }
        break;
    }
    m_suppressDamageEmit = false;

    if (gotData) {
        if (m_emulator) {
            const int curSize = m_emulator->scrollback_size();
            const int curOff = m_emulator->scroll_offset();
            if (curSize != m_lastScrollbackSize || curOff != m_lastScrollOffset) {
                m_lastScrollbackSize = curSize;
                m_lastScrollOffset = curOff;
                emit scrollChanged(curOff);
            }
        }
        emit screenDamaged();
    }

    if (exited) {
        if (m_notifier) {
            m_notifier->setEnabled(false);
        }
        m_pty.is_running(); // ensure exit code is reaped if available
        m_shellRunning = false;
        m_exitCode = m_pty.exit_code();
        emit shellStateChanged();
        emit childExited();
    }
}

void TerminalBridge::updateBlinkTimer() {
    if (!m_blink_timer) return;
    const bool shouldBlink = m_active_focus && cursorBlink();
    if (shouldBlink) {
        m_blink_state = true;
        emit blinkStateChanged(true);
        if (!m_blink_timer->isActive()) {
            m_blink_timer->start(530);
        }
    } else {
        m_blink_timer->stop();
        m_blink_state = true;
        emit blinkStateChanged(true);
    }
}

void TerminalBridge::onBlinkTimerTimeout() {
    if (!m_active_focus || !cursorBlink()) {
        if (m_blink_timer) m_blink_timer->stop();
        m_blink_state = true;
        emit blinkStateChanged(true);
        return;
    }
    m_blink_state = !m_blink_state;
    emit blinkStateChanged(m_blink_state);
}

void TerminalBridge::setActiveFocus(bool focused) {
    if (m_active_focus == focused) return;
    m_active_focus = focused;
    if (m_emulator) {
        m_emulator->send_focus(focused);
    }
    emit activeFocusChanged(focused);
    updateBlinkTimer();
}

void TerminalBridge::setFontSize(int pt) {
    const int clamped = std::clamp(pt, kMinFontPt, kMaxFontPt);
    if (m_fontSize == clamped) return;
    m_fontSize = clamped;
    emit fontSizeChanged(m_fontSize);
}

void TerminalBridge::zoomIn() {
    setFontSize(m_fontSize + 1);
}

void TerminalBridge::zoomOut() {
    setFontSize(m_fontSize - 1);
}

void TerminalBridge::zoomReset() {
    setFontSize(m_defaultFontSize);
}

void TerminalBridge::resizeTerminal(int rows, int cols, int xpixel, int ypixel) {
    if (rows <= 0 || cols <= 0) return;
    if (rows == m_rows && cols == m_cols) {
        if (xpixel > 0 && ypixel > 0) {
            m_pty.set_window_size(static_cast<uint16_t>(cols), static_cast<uint16_t>(rows),
                                  static_cast<uint16_t>(xpixel), static_cast<uint16_t>(ypixel));
        }
        return;
    }

    m_rows = rows;
    m_cols = cols;

    if (m_emulator) {
        m_emulator->resize(rows, cols);
    }
    m_pty.set_window_size(static_cast<uint16_t>(cols), static_cast<uint16_t>(rows),
                          static_cast<uint16_t>(std::max(0, xpixel)),
                          static_cast<uint16_t>(std::max(0, ypixel)));
    emit terminalResized(rows, cols);
    emit screenDamaged();
}

void TerminalBridge::sendKey(int key, int modifiers, const QString& text) {
    if (!m_emulator || !m_shellRunning) return;

    // Any user typing resets scrollback to live view
    if (m_emulator->scroll_offset() > 0) {
        m_emulator->reset_scroll();
        m_lastScrollOffset = 0;
        emit scrollChanged(0);
    }

    const auto mods = static_cast<unsigned int>(modifiers);
    const VTermModifier vmod = qtModsToVterm(modifiers);

    // Qt sends Shift+Tab as Qt::Key_Backtab
    if (key == Qt::Key_Backtab) {
        m_emulator->send_key(VTERM_KEY_TAB, static_cast<VTermModifier>(vmod | VTERM_MOD_SHIFT));
        return;
    }

    VTermKey vkey = VTERM_KEY_NONE;
    switch (key) {
        case Qt::Key_Return:
        case Qt::Key_Enter:     vkey = VTERM_KEY_ENTER; break;
        case Qt::Key_Tab:       vkey = VTERM_KEY_TAB; break;
        case Qt::Key_Backspace: vkey = VTERM_KEY_BACKSPACE; break;
        case Qt::Key_Escape:    vkey = VTERM_KEY_ESCAPE; break;
        case Qt::Key_Up:        vkey = VTERM_KEY_UP; break;
        case Qt::Key_Down:      vkey = VTERM_KEY_DOWN; break;
        case Qt::Key_Left:      vkey = VTERM_KEY_LEFT; break;
        case Qt::Key_Right:     vkey = VTERM_KEY_RIGHT; break;
        case Qt::Key_Delete:    vkey = VTERM_KEY_DEL; break;
        case Qt::Key_Home:      vkey = VTERM_KEY_HOME; break;
        case Qt::Key_End:       vkey = VTERM_KEY_END; break;
        case Qt::Key_PageUp:    vkey = VTERM_KEY_PAGEUP; break;
        case Qt::Key_PageDown:  vkey = VTERM_KEY_PAGEDOWN; break;
        case Qt::Key_Insert:    vkey = VTERM_KEY_INS; break;
        case Qt::Key_F1:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(1)); break;
        case Qt::Key_F2:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(2)); break;
        case Qt::Key_F3:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(3)); break;
        case Qt::Key_F4:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(4)); break;
        case Qt::Key_F5:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(5)); break;
        case Qt::Key_F6:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(6)); break;
        case Qt::Key_F7:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(7)); break;
        case Qt::Key_F8:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(8)); break;
        case Qt::Key_F9:        vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(9)); break;
        case Qt::Key_F10:       vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(10)); break;
        case Qt::Key_F11:       vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(11)); break;
        case Qt::Key_F12:       vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(12)); break;
        default: break;
    }

    if (vkey != VTERM_KEY_NONE) {
        m_emulator->send_key(vkey, vmod);
        return;
    }

    // Control key sequences (Ctrl+A..Z and Ctrl+Space/[/\/]/^/_)
    if (mods & Qt::ControlModifier) {
        char ctrl = 0;
        bool matched = false;
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            ctrl = static_cast<char>(key - Qt::Key_A + 1);
            matched = true;
        } else if (key == Qt::Key_Space || key == Qt::Key_At) {
            ctrl = '\x00';
            matched = true;
        } else if (key == Qt::Key_BracketLeft) {
            ctrl = '\x1b';
            matched = true;
        } else if (key == Qt::Key_Backslash) {
            ctrl = '\x1c';
            matched = true;
        } else if (key == Qt::Key_BracketRight) {
            ctrl = '\x1d';
            matched = true;
        } else if (key == Qt::Key_AsciiCircum || key == Qt::Key_6) {
            ctrl = '\x1e';
            matched = true;
        } else if (key == Qt::Key_Underscore) {
            ctrl = '\x1f';
            matched = true;
        }
        if (matched) {
            if (mods & Qt::AltModifier) {
                const char esc = '\x1b';
                m_pty.write_bytes(&esc, 1);
            }
            m_pty.write_bytes(&ctrl, 1);
            return;
        }
    }

    if (!text.isEmpty()) {
        QByteArray utf8 = text.toUtf8();
        if ((mods & Qt::AltModifier) && !(utf8.size() >= 1 && utf8.at(0) == '\x1b')) {
            utf8.prepend('\x1b');
        }
        m_pty.write_bytes(utf8.constData(), static_cast<size_t>(utf8.size()));
    } else if ((mods & Qt::AltModifier) && key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde) {
        char ch = static_cast<char>(key);
        if (key >= Qt::Key_A && key <= Qt::Key_Z && !(mods & Qt::ShiftModifier)) {
            ch = static_cast<char>(ch + ('a' - 'A'));
        }
        const char seq[2] = {'\x1b', ch};
        m_pty.write_bytes(seq, 2);
    }
}

void TerminalBridge::sendInput(const QString& text) {
    if (text.isEmpty() || !m_shellRunning) return;
    QByteArray utf8 = text.toUtf8();
    m_pty.write_bytes(utf8.constData(), static_cast<size_t>(utf8.size()));
}

void TerminalBridge::sendMouseButton(int row, int col, int button, bool pressed, int modifiers) {
    if (!m_emulator || !m_shellRunning) return;
    m_emulator->send_mouse_button(row, col, button, pressed, qtModsToVterm(modifiers));
}

void TerminalBridge::sendMouseMove(int row, int col, int modifiers) {
    if (!m_emulator || !m_shellRunning) return;
    m_emulator->send_mouse_move(row, col, qtModsToVterm(modifiers));
}

void TerminalBridge::scrollUp(int lines) {
    if (m_emulator) {
        m_emulator->scroll_up(lines);
        m_lastScrollOffset = m_emulator->scroll_offset();
        emit scrollChanged(m_lastScrollOffset);
    }
}

void TerminalBridge::scrollDown(int lines) {
    if (m_emulator) {
        m_emulator->scroll_down(lines);
        m_lastScrollOffset = m_emulator->scroll_offset();
        emit scrollChanged(m_lastScrollOffset);
    }
}

void TerminalBridge::setScrollOffset(int offset) {
    if (m_emulator) {
        m_emulator->set_scroll_offset(offset);
        m_lastScrollOffset = m_emulator->scroll_offset();
        emit scrollChanged(m_lastScrollOffset);
    }
}

void TerminalBridge::scrollToTop() {
    if (m_emulator) {
        m_emulator->set_scroll_offset(m_emulator->scrollback_size());
        m_lastScrollOffset = m_emulator->scroll_offset();
        emit scrollChanged(m_lastScrollOffset);
    }
}

void TerminalBridge::resetScroll() {
    if (m_emulator && m_emulator->scroll_offset() > 0) {
        m_emulator->reset_scroll();
        m_lastScrollOffset = 0;
        emit scrollChanged(0);
    }
}

void TerminalBridge::clearScrollback() {
    if (m_emulator) {
        m_emulator->clear_scrollback();
        m_lastScrollbackSize = 0;
        m_lastScrollOffset = 0;
        emit scrollbackCleared();
        emit scrollChanged(0);
    }
}

void TerminalBridge::copyToClipboard(const QString& text, bool clipboardToo) {
    if (text.isEmpty()) return;
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (clipboard) {
        if (clipboardToo) {
            clipboard->setText(text, QClipboard::Clipboard);
        }
        clipboard->setText(text, QClipboard::Selection);
    }
}

void TerminalBridge::pasteFromClipboard(bool usePrimary) {
    if (!m_emulator || !m_shellRunning) return;
    QClipboard* clipboard = QGuiApplication::clipboard();
    if (!clipboard) return;
    const QString text = clipboard->text(usePrimary ? QClipboard::Selection : QClipboard::Clipboard);
    if (text.isEmpty()) return;

    if (m_emulator->scroll_offset() > 0) {
        m_emulator->reset_scroll();
        m_lastScrollOffset = 0;
        emit scrollChanged(0);
    }

    const QByteArray utf8 = text.toUtf8();
    m_emulator->paste_text(utf8.constData(), static_cast<size_t>(utf8.size()));
}

int TerminalBridge::visualToAbsRow(int visualRow) const noexcept {
    return m_emulator ? m_emulator->visual_row_to_abs_row(visualRow) : visualRow;
}

int TerminalBridge::totalLines() const noexcept {
    return m_emulator ? m_emulator->total_lines() : m_rows;
}

QString TerminalBridge::getSelectedTextAbs(int startAbsRow, int startCol, int endAbsRow, int endCol) const {
    if (!m_emulator || m_rows <= 0 || m_cols <= 0) return QString();

    const int maxAbs = std::max(0, m_emulator->total_lines() - 1);
    if (startAbsRow > endAbsRow || (startAbsRow == endAbsRow && startCol > endCol)) {
        std::swap(startAbsRow, endAbsRow);
        std::swap(startCol, endCol);
    }

    startAbsRow = std::clamp(startAbsRow, 0, maxAbs);
    endAbsRow   = std::clamp(endAbsRow, 0, maxAbs);
    startCol    = std::clamp(startCol, 0, m_cols - 1);
    endCol      = std::clamp(endCol, 0, m_cols - 1);

    QString result;
    for (int absR = startAbsRow; absR <= endAbsRow; ++absR) {
        const int c_start = (absR == startAbsRow) ? startCol : 0;
        const int c_end   = (absR == endAbsRow)   ? endCol   : (m_cols - 1);

        QString line;
        for (int c = c_start; c <= c_end; ++c) {
            const auto cell = m_emulator->get_cell_abs(absR, c);
            if (cell.is_continuation()) {
                continue;
            }
            if (cell.codepoint != 0) {
                for (uint32_t cp : cell.chars) {
                    if (cp == 0 || cp == static_cast<uint32_t>(-1)) break;
                    const char32_t u = static_cast<char32_t>(cp);
                    line.append(QString::fromUcs4(&u, 1));
                }
            } else {
                line.append(QLatin1Char(' '));
            }
        }
        while (line.endsWith(QLatin1Char(' '))) {
            line.chop(1);
        }
        result.append(line);
        if (absR < endAbsRow) {
            result.append(QLatin1Char('\n'));
        }
    }
    return result;
}

QString TerminalBridge::getSelectedText(int startRow, int startCol, int endRow, int endCol) const {
    if (!m_emulator) return QString();
    return getSelectedTextAbs(m_emulator->visual_row_to_abs_row(startRow), startCol,
                              m_emulator->visual_row_to_abs_row(endRow), endCol);
}

QVariantMap TerminalBridge::wordBoundsAt(int row, int col) const {
    QVariantMap out;
    if (!m_emulator || m_rows <= 0 || m_cols <= 0) {
        out.insert(QStringLiteral("startCol"), col);
        out.insert(QStringLiteral("endCol"), col);
        return out;
    }
    row = std::clamp(row, 0, m_rows - 1);
    col = std::clamp(col, 0, m_cols - 1);

    auto cpAt = [&](int c) -> uint32_t {
        const auto cell = m_emulator->get_cell(row, c);
        if (cell.is_continuation() && c > 0) {
            return m_emulator->get_cell(row, c - 1).codepoint;
        }
        return cell.codepoint;
    };

    if (!isWordChar(cpAt(col))) {
        out.insert(QStringLiteral("startCol"), col);
        out.insert(QStringLiteral("endCol"), col);
        return out;
    }

    int start = col;
    while (start > 0 && isWordChar(cpAt(start - 1))) --start;
    int end = col;
    while (end + 1 < m_cols && isWordChar(cpAt(end + 1))) ++end;

    out.insert(QStringLiteral("startCol"), start);
    out.insert(QStringLiteral("endCol"), end);
    return out;
}

} // namespace tinexus::terminal
