// SPDX-License-Identifier: GPL-2.0-or-later
#include "ShortcutsController.hpp"
#include <common/RuntimePaths.hpp>
#include <common/logger.hpp>
#include <ipcd/protocol/header.hpp>
#include <ipcd/protocol/display_protocol.hpp>
#include <QtCore/Qt>
#include <sys/socket.h>
#include <sys/un.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace tinexus::settings_ui {

namespace {

std::string resolve_shortcuts_toml_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        return std::string(xdg) + "/tinexus/shortcuts.toml";
    }
    const char* home = std::getenv("HOME");
    return std::string(home && *home ? home : "/root") + "/.config/tinexus/shortcuts.toml";
}

QStringList splitComboKeys(const QString& combo) {
    QStringList out;
    for (const QString& part : combo.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
        out.append(part.trimmed());
    }
    return out;
}

QString qtKeyToToken(int key) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return QString(QChar('A' + (key - Qt::Key_A)));
    }
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        return QString(QChar('0' + (key - Qt::Key_0)));
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
        return QStringLiteral("F%1").arg(1 + (key - Qt::Key_F1));
    }
    switch (key) {
        case Qt::Key_Exclam: return QStringLiteral("1");
        case Qt::Key_At: return QStringLiteral("2");
        case Qt::Key_NumberSign: return QStringLiteral("3");
        case Qt::Key_Dollar: return QStringLiteral("4");
        case Qt::Key_Percent: return QStringLiteral("5");
        case Qt::Key_AsciiCircum: return QStringLiteral("6");
        case Qt::Key_Ampersand: return QStringLiteral("7");
        case Qt::Key_Asterisk: return QStringLiteral("8");
        case Qt::Key_ParenLeft: return QStringLiteral("9");
        case Qt::Key_ParenRight: return QStringLiteral("0");
        case Qt::Key_Underscore: return QStringLiteral("Minus");
        case Qt::Key_Plus: return QStringLiteral("Equal");
        case Qt::Key_Space: return QStringLiteral("Space");
        case Qt::Key_Return:
        case Qt::Key_Enter: return QStringLiteral("Return");
        case Qt::Key_Tab:
        case Qt::Key_Backtab: return QStringLiteral("Tab");
        case Qt::Key_Escape: return QStringLiteral("Escape");
        case Qt::Key_Backspace: return QStringLiteral("BackSpace");
        case Qt::Key_Insert: return QStringLiteral("Insert");
        case Qt::Key_Delete: return QStringLiteral("Delete");
        case Qt::Key_Home: return QStringLiteral("Home");
        case Qt::Key_End: return QStringLiteral("End");
        case Qt::Key_PageUp: return QStringLiteral("PageUp");
        case Qt::Key_PageDown: return QStringLiteral("PageDown");
        case Qt::Key_Left: return QStringLiteral("Left");
        case Qt::Key_Right: return QStringLiteral("Right");
        case Qt::Key_Up: return QStringLiteral("Up");
        case Qt::Key_Down: return QStringLiteral("Down");
        case Qt::Key_Print:
        case Qt::Key_SysReq: return QStringLiteral("Print");
        case Qt::Key_Minus: return QStringLiteral("Minus");
        case Qt::Key_Equal: return QStringLiteral("Equal");
        case Qt::Key_BracketLeft: return QStringLiteral("BracketLeft");
        case Qt::Key_BracketRight: return QStringLiteral("BracketRight");
        case Qt::Key_Comma: return QStringLiteral("Comma");
        case Qt::Key_Period: return QStringLiteral("Period");
        case Qt::Key_Slash: return QStringLiteral("Slash");
        case Qt::Key_Semicolon: return QStringLiteral("Semicolon");
        case Qt::Key_Apostrophe: return QStringLiteral("Apostrophe");
        case Qt::Key_Backslash: return QStringLiteral("Backslash");
        case Qt::Key_QuoteLeft: return QStringLiteral("Grave");
        default: return {};
    }
}

QString normalizeComboDisplay(const QString& combo) {
    return splitComboKeys(combo).join(QLatin1String("+"));
}

} // namespace

ShortcutsController::ShortcutsController(QObject* parent)
    : QObject(parent)
{
    m_entries = {
        {QStringLiteral("launcher_toggle"),           QStringLiteral("Navigation & System"), QStringLiteral("Command Palette & Global Search"),        QStringLiteral("Alt+Space"),      QStringLiteral("Alt+Space")},
        {QStringLiteral("app_grid_toggle"),           QStringLiteral("Navigation & System"), QStringLiteral("Toggle full-screen App Grid & Spaces"),   QStringLiteral("Super"),          QStringLiteral("Super")},
        {QStringLiteral("alttab_next"),               QStringLiteral("Navigation & System"), QStringLiteral("Interactive window switcher"),            QStringLiteral("Alt+Tab"),        QStringLiteral("Alt+Tab")},
        {QStringLiteral("workspace_overview_toggle"), QStringLiteral("Navigation & System"), QStringLiteral("Task View & Desktop Switcher"),           QStringLiteral("Super+Tab"),      QStringLiteral("Super+Tab")},
        {QStringLiteral("workspace_prev"),            QStringLiteral("Navigation & System"), QStringLiteral("Switch to previous virtual desktop"),     QStringLiteral("Super+Ctrl+Left"),QStringLiteral("Super+Ctrl+Left")},
        {QStringLiteral("workspace_next"),            QStringLiteral("Navigation & System"), QStringLiteral("Switch to next virtual desktop"),         QStringLiteral("Super+Ctrl+Right"),QStringLiteral("Super+Ctrl+Right")},
        {QStringLiteral("lock_screen"),               QStringLiteral("Navigation & System"), QStringLiteral("Lock desktop session immediately"),       QStringLiteral("Super+L"),        QStringLiteral("Super+L")},

        {QStringLiteral("close_window"),              QStringLiteral("Window Management"),   QStringLiteral("Close focused window"),                   QStringLiteral("Alt+F4"),         QStringLiteral("Alt+F4")},
        {QStringLiteral("snap_left"),                 QStringLiteral("Window Management"),   QStringLiteral("Snap window to left half"),               QStringLiteral("Super+Left"),     QStringLiteral("Super+Left")},
        {QStringLiteral("snap_right"),                QStringLiteral("Window Management"),   QStringLiteral("Snap window to right half"),              QStringLiteral("Super+Right"),    QStringLiteral("Super+Right")},
        {QStringLiteral("maximize"),                  QStringLiteral("Window Management"),   QStringLiteral("Maximize focused window"),                QStringLiteral("Super+Up"),       QStringLiteral("Super+Up")},
        {QStringLiteral("restore"),                   QStringLiteral("Window Management"),   QStringLiteral("Restore / unmaximize window"),            QStringLiteral("Super+Down"),     QStringLiteral("Super+Down")},
        {QStringLiteral("fullscreen"),                QStringLiteral("Window Management"),   QStringLiteral("Toggle fullscreen window"),               QStringLiteral("Super+F"),        QStringLiteral("Super+F")},

        {QStringLiteral("open_terminal"),             QStringLiteral("Apps & Capture"),      QStringLiteral("Launch default terminal emulator"),       QStringLiteral("Super+Return"),   QStringLiteral("Super+Return")},
        {QStringLiteral("open_files"),                QStringLiteral("Apps & Capture"),      QStringLiteral("Launch file manager"),                    QStringLiteral("Super+E"),        QStringLiteral("Super+E")},
        {QStringLiteral("clipboard_history"),         QStringLiteral("Apps & Capture"),      QStringLiteral("Toggle clipboard history popover"),       QStringLiteral("Super+V"),        QStringLiteral("Super+V")},
        {QStringLiteral("screenshot_full"),           QStringLiteral("Apps & Capture"),      QStringLiteral("Capture full screen screenshot"),         QStringLiteral("Print"),          QStringLiteral("Print")},
        {QStringLiteral("screenshot_area"),           QStringLiteral("Apps & Capture"),      QStringLiteral("Capture interactive area screenshot"),    QStringLiteral("Super+Shift+4"),  QStringLiteral("Super+Shift+4")},
    };
    loadShortcuts();
}

ShortcutsController::~ShortcutsController() {
    if (!m_recordingAction.isEmpty()) {
        sendIpcInhibit(false);
    }
    if (m_ipcFd >= 0) {
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void ShortcutsController::rebuildVariantList() {
    m_shortcuts.clear();
    for (const auto& e : m_entries) {
        QVariantMap m;
        m[QStringLiteral("action")] = e.action;
        m[QStringLiteral("category")] = e.category;
        m[QStringLiteral("desc")] = e.description;
        m[QStringLiteral("combo")] = e.currentCombo;
        m[QStringLiteral("keys")] = splitComboKeys(e.currentCombo);
        m[QStringLiteral("isCustom")] = (e.currentCombo != e.defaultCombo);
        m_shortcuts.append(m);
    }
    emit shortcutsChanged();
}

void ShortcutsController::loadShortcuts() {
    for (auto& e : m_entries) {
        e.currentCombo = e.defaultCombo;
    }

    const std::string path = resolve_shortcuts_toml_path();
    std::ifstream in(path);
    if (in.is_open()) {
        std::string line;
        while (std::getline(in, line)) {
            const auto hash = line.find('#');
            if (hash != std::string::npos) line.erase(hash);
            auto trim = [](std::string s) {
                const size_t a = s.find_first_not_of(" \t\r\n");
                if (a == std::string::npos) return std::string{};
                const size_t b = s.find_last_not_of(" \t\r\n");
                return s.substr(a, b - a + 1);
            };
            line = trim(line);
            if (line.empty() || line.front() == '[') continue;
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string act = trim(line.substr(0, eq));
            std::string val = trim(line.substr(eq + 1));
            if (val.size() >= 2 &&
                ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
                val = val.substr(1, val.size() - 2);
            }
            if (act.empty() || val.empty()) continue;

            // Keep primary combo cleanly for display
            const auto comma = val.find(',');
            if (comma != std::string::npos) val = trim(val.substr(0, comma));

            for (auto& e : m_entries) {
                if (e.action.toStdString() == act) {
                    e.currentCombo = normalizeComboDisplay(QString::fromStdString(val));
                    break;
                }
            }
        }
    }

    rebuildVariantList();
}

bool ShortcutsController::saveShortcutsAtomic() const {
    const std::string path = resolve_shortcuts_toml_path();
    try {
        fs::create_directories(fs::path(path).parent_path());
        const std::string tmp = path + ".tmp";
        std::ofstream out(tmp, std::ios::trunc);
        if (!out.is_open()) return false;

        out << "# Tinexus OS Keyboard Shortcuts Configuration\n";
        out << "[global]\n";
        for (const auto& e : m_entries) {
            std::string val = e.currentCombo.toStdString();
            if (e.action == QLatin1String("close_window") && e.currentCombo == QLatin1String("Alt+F4")) {
                val = "Alt+F4, Super+Q";
            }
            out << e.action.toStdString() << " = \"" << val << "\"\n";
        }
        out.flush();
        out.close();

        int fd = ::open(tmp.c_str(), O_RDONLY);
        if (fd >= 0) {
            ::fsync(fd);
            ::close(fd);
        }
        std::error_code ec;
        fs::rename(tmp, path, ec);
        return !ec;
    } catch (...) {
        return false;
    }
}

void ShortcutsController::sendIpcReload() const {
    const std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
    tinexus::ipcd::protocol::Header hdr{};
    hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHORTCUTS_RELOAD);
    hdr.payload_len = 0;

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (m_ipcFd < 0) {
            m_ipcFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (m_ipcFd < 0) break;
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(m_ipcFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
                ::close(m_ipcFd);
                m_ipcFd = -1;
                break;
            }
        }
        ssize_t n = ::send(m_ipcFd, &hdr, sizeof(hdr), MSG_NOSIGNAL);
        if (n == static_cast<ssize_t>(sizeof(hdr))) {
            return;
        }
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void ShortcutsController::sendIpcInhibit(bool inhibited) const {
    const std::string sock_path = tinexus::common::RuntimePaths::get_ipc_socket_path();
    struct {
        tinexus::ipcd::protocol::Header hdr;
        tinexus::ipcd::protocol::ShortcutInhibitPayload pld;
    } __attribute__((packed)) msg{};
    msg.hdr.magic = tinexus::ipcd::protocol::TINEXUS_IPC_MAGIC;
    msg.hdr.version = tinexus::ipcd::protocol::TINEXUS_IPC_VERSION_1;
    msg.hdr.msg_type = static_cast<uint16_t>(tinexus::ipcd::protocol::DisplayMessageType::SHORTCUTS_INHIBIT);
    msg.hdr.payload_len = sizeof(msg.pld);
    msg.pld.inhibited = inhibited ? 1 : 0;

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (m_ipcFd < 0) {
            m_ipcFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (m_ipcFd < 0) break;
            struct sockaddr_un addr{};
            addr.sun_family = AF_UNIX;
            std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
            if (::connect(m_ipcFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
                ::close(m_ipcFd);
                m_ipcFd = -1;
                break;
            }
        }
        ssize_t n = ::send(m_ipcFd, &msg, sizeof(msg), MSG_NOSIGNAL);
        if (n == static_cast<ssize_t>(sizeof(msg))) {
            return;
        }
        ::close(m_ipcFd);
        m_ipcFd = -1;
    }
}

void ShortcutsController::beginRecording(const QString& action) {
    if (action.isEmpty()) return;
    m_recordingAction = action;
    sendIpcInhibit(true);
    emit recordingChanged();
}

void ShortcutsController::cancelRecording() {
    if (m_recordingAction.isEmpty()) return;
    m_recordingAction.clear();
    sendIpcInhibit(false);
    emit recordingChanged();
}

bool ShortcutsController::applyShortcut(const QString& action, int qtKey, int qtModifiers) {
    const auto mods = static_cast<unsigned int>(qtModifiers);
    if (qtKey == Qt::Key_Escape && (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) == 0u) {
        cancelRecording();
        return false;
    }

    // Ignore bare modifier key-press events
    if (qtKey == Qt::Key_Control || qtKey == Qt::Key_Shift ||
        qtKey == Qt::Key_Alt || qtKey == Qt::Key_Meta || qtKey == Qt::Key_Super_L || qtKey == Qt::Key_Super_R) {
        return false;
    }

    const QString keyTok = qtKeyToToken(qtKey);
    if (keyTok.isEmpty()) {
        emit toastRequested(QStringLiteral("Unsupported shortcut key"), true);
        return false;
    }

    QStringList parts;
    if (mods & Qt::ControlModifier) parts.append(QStringLiteral("Ctrl"));
    if (mods & Qt::MetaModifier)    parts.append(QStringLiteral("Super"));
    if (mods & Qt::AltModifier)     parts.append(QStringLiteral("Alt"));
    if (mods & Qt::ShiftModifier)   parts.append(QStringLiteral("Shift"));

    // Require at least one modifier unless it's PrintScreen / Function key
    const bool singleKeyAllowed = (keyTok == QLatin1String("Print") || keyTok.startsWith(QLatin1Char('F')));
    if (parts.isEmpty() && !singleKeyAllowed) {
        emit toastRequested(QStringLiteral("Shortcuts must include Ctrl, Alt, Super, or Shift"), true);
        return false;
    }

    parts.append(keyTok);
    const QString combo = parts.join(QLatin1Char('+'));

    for (const auto& e : m_entries) {
        if (e.action != action && e.currentCombo.compare(combo, Qt::CaseInsensitive) == 0) {
            emit toastRequested(
                QStringLiteral("%1 is already used by \"%2\"").arg(combo, e.description), true);
            return false;
        }
    }

    bool updated = false;
    for (auto& e : m_entries) {
        if (e.action == action) {
            e.currentCombo = combo;
            updated = true;
            break;
        }
    }

    m_recordingAction.clear();
    sendIpcInhibit(false);
    emit recordingChanged();

    if (!updated) return false;

    if (!saveShortcutsAtomic()) {
        emit toastRequested(QStringLiteral("Failed to write ~/.config/tinexus/shortcuts.toml"), true);
        return false;
    }
    sendIpcReload();
    rebuildVariantList();
    emit toastRequested(QStringLiteral("Shortcut updated to %1").arg(combo), false);
    return true;
}

void ShortcutsController::resetDefaults() {
    cancelRecording();
    for (auto& e : m_entries) {
        e.currentCombo = e.defaultCombo;
    }
    saveShortcutsAtomic();
    sendIpcReload();
    rebuildVariantList();
    emit toastRequested(QStringLiteral("Keyboard shortcuts reset to defaults"), false);
}

namespace {
QString normalizeNumLockMode(const QString& mode) {
    const QString low = mode.trimmed().toLower();
    if (low == QLatin1String("on") || low == QLatin1String("off")) return low;
    return QStringLiteral("last");
}
} // namespace

void ShortcutsController::setNumLockStartupSilent(const QString& mode) {
    const QString norm = normalizeNumLockMode(mode);
    if (m_numLockStartup != norm) {
        m_numLockStartup = norm;
        emit numLockStartupChanged();
    }
}

void ShortcutsController::setNumLockStartup(const QString& mode) {
    const QString norm = normalizeNumLockMode(mode);
    if (m_numLockStartup != norm) {
        m_numLockStartup = norm;
        emit numLockStartupChanged();
        emit settingModified(QStringLiteral("num_lock_startup"), norm);
        sendIpcReload();
    }
}

void ShortcutsController::setDisableWhileTypingSilent(bool enabled) {
    if (m_disableWhileTyping != enabled) {
        m_disableWhileTyping = enabled;
        emit disableWhileTypingChanged();
    }
}

void ShortcutsController::setDisableWhileTyping(bool enabled) {
    if (m_disableWhileTyping != enabled) {
        m_disableWhileTyping = enabled;
        emit disableWhileTypingChanged();
        emit settingModified(QStringLiteral("disable_while_typing"), enabled);
    }
}

} // namespace tinexus::settings_ui
