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
    Q_PROPERTY(int defaultFontSize READ defaultFontSize NOTIFY configChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY configChanged)
    Q_PROPERTY(QStringList availableMonoFonts READ availableMonoFonts CONSTANT)
    Q_PROPERTY(int paddingX READ paddingX NOTIFY configChanged)
    Q_PROPERTY(int paddingY READ paddingY NOTIFY configChanged)
    Q_PROPERTY(double windowOpacity READ windowOpacity NOTIFY configChanged)
    Q_PROPERTY(bool visualBell READ visualBell NOTIFY configChanged)
    Q_PROPERTY(QString configCursorShape READ configCursorShape NOTIFY configChanged)
    Q_PROPERTY(bool configCursorBlink READ configCursorBlink NOTIFY configChanged)
    Q_PROPERTY(int scrollbackLimit READ scrollbackLimit NOTIFY configChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString configPath READ configPath CONSTANT)
    Q_PROPERTY(QString currentDir READ currentDir NOTIFY currentDirChanged)
    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY windowTitleChanged)
    Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchChanged)
    Q_PROPERTY(int searchCurrentIndex READ searchCurrentIndex NOTIFY searchChanged)
    Q_PROPERTY(bool shellRunning READ shellRunning NOTIFY shellStateChanged)
    Q_PROPERTY(int exitCode READ exitCode NOTIFY shellStateChanged)
    Q_PROPERTY(bool activeFocus READ activeFocus WRITE setActiveFocus NOTIFY activeFocusChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY appearanceChanged)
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
    int defaultFontSize() const noexcept { return m_defaultFontSize; }
    QString fontFamily() const { return m_fontFamily; }
    QStringList availableMonoFonts() const;
    int paddingX() const noexcept { return m_paddingX; }
    int paddingY() const noexcept { return m_paddingY; }
    double windowOpacity() const noexcept { return m_windowOpacity; }
    bool visualBell() const noexcept { return m_visualBell; }
    QString configCursorShape() const { return m_configCursorShape; }
    bool configCursorBlink() const noexcept { return m_configCursorBlink; }
    int scrollbackLimit() const noexcept { return m_scrollbackLimit; }
    QString appVersion() const;
    QString configPath() const;
    QString currentDir() const { return m_currentDir; }
    int searchMatchCount() const noexcept { return static_cast<int>(m_searchMatches.size()); }
    int searchCurrentIndex() const noexcept { return m_searchIndex; }
    QString windowTitle() const { return m_windowTitle; }
    bool shellRunning() const noexcept { return m_shellRunning; }
    int exitCode() const noexcept { return m_exitCode; }
    bool activeFocus() const noexcept { return m_active_focus; }
    bool darkMode() const noexcept { return m_darkMode; }
    bool reducedMotion() const noexcept { return m_reducedMotion; }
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
    Q_INVOKABLE void setWorkingDirectory(const QString& dir);
    Q_INVOKABLE void prepareNextTabDir(const QString& dir);
    Q_INVOKABLE bool saveTerminalSettings(const QVariantMap& values);
    Q_INVOKABLE bool resetTerminalSettings();
    Q_INVOKABLE void openConfigFolder();
    Q_INVOKABLE void search(const QString& query, bool caseSensitive);
    Q_INVOKABLE void nextSearchMatch();
    Q_INVOKABLE void prevSearchMatch();
    Q_INVOKABLE void clearSearch();
    int searchMatchState(int visualRow, int col) const noexcept;
    QString urlAt(int visualRow, int col) const;
    bool openUrl(const QString& urlStr) const;
    QString rowText(int visualRow) const;
    void pasteDroppedPaths(const QStringList& localPaths);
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
    Q_INVOKABLE QString getSelectedTextAbs(int startAbsRow, int startCol, int endAbsRow, int endCol) const;
    int visualToAbsRow(int visualRow) const noexcept;
    int totalLines() const noexcept;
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
    void configChanged();
    void currentDirChanged();
    void searchChanged();
    void windowTitleChanged();
    void shellStateChanged();
    void bellRang();
    void scrollbackEvicted(int evicted);
    void scrollbackCleared();
    void activeFocusChanged(bool focused);
    void childExited();

private slots:
    void onPtyReadActivated();
    void onBlinkTimerTimeout();

private:
    void updateBlinkTimer();
    void reloadTerminalConfig();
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
    int  m_defaultFontSize{10};
    QString m_fontFamily{QStringLiteral("JetBrains Mono")};
    int  m_paddingX{10};
    int  m_paddingY{8};
    double m_windowOpacity{1.0};
    bool m_visualBell{false};
    QString m_configCursorShape{QStringLiteral("block")};
    bool m_configCursorBlink{true};
    int  m_scrollbackLimit{10000};
    QString m_currentDir;
    std::vector<SearchMatch> m_searchMatches;
    int  m_searchIndex{-1};
    QString m_searchQuery;
    bool m_searchCaseSensitive{false};
    bool m_blink_state{true};
    bool m_active_focus{false};
    bool m_darkMode{true};
    bool m_reducedMotion{false};
    bool m_shellRunning{false};
    int  m_exitCode{-1};
    bool m_suppressDamageEmit{false};
    int  m_lastScrollbackSize{0};
    int  m_lastScrollOffset{0};
    std::string m_lastTermCfgRaw;
    QString m_windowTitle{QStringLiteral("Tinexus Terminal")};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::terminal
