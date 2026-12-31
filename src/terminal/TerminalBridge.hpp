// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <QFileSystemWatcher>
#include <QSocketNotifier>
#include <QTimer>
#include <QString>
#include <QVariantMap>
#include <QClipboard>
#include <QGuiApplication>
#include "terminal/pty_process.hpp"
#include "terminal/TerminalEmulator.hpp"
#include <memory>
#include <string>

namespace tinexus::terminal {

class TerminalBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(int rows READ rows NOTIFY terminalResized)
    Q_PROPERTY(int cols READ cols NOTIFY terminalResized)
    Q_PROPERTY(bool blinkState READ blinkState NOTIFY blinkStateChanged)
    Q_PROPERTY(int cursorRow READ cursorRow NOTIFY cursorMoved)
    Q_PROPERTY(int cursorCol READ cursorCol NOTIFY cursorMoved)
    Q_PROPERTY(bool cursorVisible READ cursorVisible NOTIFY cursorStateChanged)
    Q_PROPERTY(bool cursorBlink READ cursorBlink NOTIFY cursorStateChanged)
    Q_PROPERTY(int cursorShape READ cursorShape NOTIFY cursorStateChanged)
    Q_PROPERTY(int scrollOffset READ scrollOffset NOTIFY scrollChanged)
    Q_PROPERTY(int scrollbackSize READ scrollbackSize NOTIFY scrollChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY windowTitleChanged)
    Q_PROPERTY(bool shellRunning READ shellRunning NOTIFY shellStateChanged)
    Q_PROPERTY(int exitCode READ exitCode NOTIFY shellStateChanged)
    Q_PROPERTY(bool activeFocus READ activeFocus WRITE setActiveFocus NOTIFY activeFocusChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)

public:
    explicit TerminalBridge(QObject* parent = nullptr);
    ~TerminalBridge() override;

    int rows() const noexcept { return m_rows; }
    int cols() const noexcept { return m_cols; }
    bool blinkState() const noexcept { return m_blink_state; }
    int cursorRow() const noexcept { return m_cursor_row; }
    int cursorCol() const noexcept { return m_cursor_col; }
    bool cursorVisible() const noexcept { return m_emulator ? m_emulator->cursor_visible() : true; }
    bool cursorBlink() const noexcept { return m_emulator ? m_emulator->cursor_blink() : true; }
    int cursorShape() const noexcept { return m_emulator ? m_emulator->cursor_shape() : VTERM_PROP_CURSORSHAPE_BLOCK; }
    int scrollOffset() const noexcept { return m_emulator ? m_emulator->scroll_offset() : 0; }
    int scrollbackSize() const noexcept { return m_emulator ? m_emulator->scrollback_size() : 0; }
    int fontSize() const noexcept { return m_fontSize; }
    QString windowTitle() const { return m_windowTitle; }
    bool shellRunning() const noexcept { return m_shellRunning; }
    int exitCode() const noexcept { return m_exitCode; }
    bool activeFocus() const noexcept { return m_active_focus; }
    bool darkMode() const noexcept { return m_darkMode; }
    QString accentColor() const { return m_accentColor; }
    int accentIndex() const noexcept { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    bool hasMouseReporting() const noexcept {
        return m_emulator && m_emulator->mouse_mode() != VTERM_PROP_MOUSE_NONE;
    }

    Q_INVOKABLE void setActiveFocus(bool focused);
    Q_INVOKABLE void setFontSize(int pt);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void zoomReset();

    TerminalEmulator* emulator() const noexcept { return m_emulator.get(); }
    PtyProcess& pty() noexcept { return m_pty; }

    Q_INVOKABLE void startShell(const QString& shellPath = QStringLiteral("/bin/sh"),
                                const QString& workingDir = QString());
    Q_INVOKABLE void restartShell();
    Q_INVOKABLE void openNewWindow();
    static void setDefaultWorkingDirectory(const QString& dir);
    static QString defaultWorkingDirectory();
    static void setInitialExecCommand(const QStringList& argv);
    static QStringList initialExecCommand();
    Q_INVOKABLE void resizeTerminal(int rows, int cols, int xpixel = 0, int ypixel = 0);
    Q_INVOKABLE void sendKey(int key, int modifiers, const QString& text);
    Q_INVOKABLE void sendInput(const QString& text);
    void sendMouseButton(int row, int col, int button, bool pressed, int modifiers);
    void sendMouseMove(int row, int col, int modifiers);
    Q_INVOKABLE void scrollUp(int lines);
    Q_INVOKABLE void scrollDown(int lines);
    Q_INVOKABLE void setScrollOffset(int offset);
    Q_INVOKABLE void scrollToTop();
    Q_INVOKABLE void resetScroll();
    Q_INVOKABLE void clearScrollback();
    Q_INVOKABLE void copyToClipboard(const QString& text, bool clipboardToo = true);
    Q_INVOKABLE void pasteFromClipboard(bool usePrimary = false);
    Q_INVOKABLE QString getSelectedText(int startRow, int startCol, int endRow, int endCol) const;
    QVariantMap wordBoundsAt(int row, int col) const;

public slots:
    void reloadAppearance();

signals:
    void appearanceChanged();
    void screenDamaged();
    void cursorMoved(int row, int col);
    void cursorStateChanged();
    void terminalResized(int rows, int cols);
    void blinkStateChanged(bool state);
    void scrollChanged(int offset);
    void fontSizeChanged(int pt);
    void windowTitleChanged();
    void shellStateChanged();
    void bellRang();
    void activeFocusChanged(bool focused);
    void childExited();

private slots:
    void onPtyReadActivated();
    void onBlinkTimerTimeout();

private:
    void updateBlinkTimer();
    QString defaultShellPath() const;

    std::unique_ptr<TerminalEmulator> m_emulator;
    PtyProcess                        m_pty;
    QSocketNotifier*                  m_notifier{nullptr};
    QTimer*                           m_blink_timer{nullptr};

    int  m_rows{24};
    int  m_cols{80};
    int  m_cursor_row{0};
    int  m_cursor_col{0};
    int  m_fontSize{10};
    bool m_blink_state{true};
    bool m_active_focus{false};
    bool m_darkMode{true};
    bool m_shellRunning{false};
    int  m_exitCode{-1};
    bool m_suppressDamageEmit{false};
    int  m_lastScrollbackSize{0};
    int  m_lastScrollOffset{0};
    QString m_windowTitle{QStringLiteral("Tinexus Terminal")};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::terminal
