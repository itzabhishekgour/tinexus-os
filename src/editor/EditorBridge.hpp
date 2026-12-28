// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "EditorRecoveryStore.hpp"
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <vector>

namespace tinexus::editor {

enum class TextEncoding {
    Utf8,
    Utf8Bom,
    Utf16Le,
    Utf16Be,
    Latin1
};

enum class LineEnding {
    LF,
    CRLF
};

struct EditorTab {
    int id{0};
    QString title;
    QString filePath;
    QString canonicalPath;
    QString content;       // Always LF-normalized to match TextArea
    QString savedContent;  // Always LF-normalized
    bool dirty{false};
    bool existsOnDisk{false};
    bool isBinary{false};
    bool readOnly{false};
    bool externallyModified{false};
    bool externallyDeleted{false};
    TextEncoding encoding{TextEncoding::Utf8};
    LineEnding lineEnding{LineEnding::LF};
    qint64 diskMtimeMs{0};
    qint64 diskSize{0};
    int cursorPosition{0};
    double scrollY{0.0};
    QString recoveryKey;
};

class EditorBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int activeTabIndex READ activeTabIndex NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeFilePath READ activeFilePath NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeContent READ activeContent NOTIFY activeContentChanged)
    Q_PROPERTY(bool activeDirty READ activeDirty NOTIFY tabsChanged)
    Q_PROPERTY(bool activeReadOnly READ activeReadOnly NOTIFY activeTabChanged)
    Q_PROPERTY(bool activeBinary READ activeBinary NOTIFY activeTabChanged)
    Q_PROPERTY(bool activeExternalModified READ activeExternalModified NOTIFY tabsChanged)
    Q_PROPERTY(bool activeExternalDeleted READ activeExternalDeleted NOTIFY tabsChanged)
    Q_PROPERTY(QString activeEncodingLabel READ activeEncodingLabel NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeLineEndingLabel READ activeLineEndingLabel NOTIFY activeTabChanged)
    Q_PROPERTY(int activeCursorPosition READ activeCursorPosition NOTIFY activeTabChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY themeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusMessageChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QVariantList whatsNewEntries READ whatsNewEntries CONSTANT)
    Q_PROPERTY(bool recoveryAvailable READ recoveryAvailable NOTIFY recoveryChanged)
    Q_PROPERTY(int recoveryCount READ recoveryCount NOTIFY recoveryChanged)

public:
    static constexpr qint64 kMaxFileBytes = 16LL * 1024LL * 1024LL; // 16 MiB safety cap

    explicit EditorBridge(QObject* parent = nullptr);
    ~EditorBridge() override = default;

    [[nodiscard]] QVariantList tabs() const;
    [[nodiscard]] int activeTabIndex() const noexcept { return m_activeTabIndex; }
    [[nodiscard]] QString activeTitle() const;
    [[nodiscard]] QString activeFilePath() const;
    [[nodiscard]] QString activeContent() const;
    [[nodiscard]] bool activeDirty() const;
    [[nodiscard]] bool activeReadOnly() const;
    [[nodiscard]] bool activeBinary() const;
    [[nodiscard]] bool activeExternalModified() const;
    [[nodiscard]] bool activeExternalDeleted() const;
    [[nodiscard]] QString activeEncodingLabel() const;
    [[nodiscard]] QString activeLineEndingLabel() const;
    [[nodiscard]] int activeCursorPosition() const;
    [[nodiscard]] int fontSize() const noexcept { return m_fontSize; }
    [[nodiscard]] int accentIndex() const noexcept { return m_accentIndex; }
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }
    [[nodiscard]] QString statusMessage() const noexcept { return m_statusMessage; }
    [[nodiscard]] bool statusIsError() const noexcept { return m_statusIsError; }
    [[nodiscard]] QString appVersion() const;
    [[nodiscard]] QVariantList whatsNewEntries() const;

public slots:
    void loadThemeConfig();

    void setFontSize(int size);

    Q_INVOKABLE int newTab();
    Q_INVOKABLE bool openFile(const QString& filePath);
    Q_INVOKABLE void openFileDialog();
    Q_INVOKABLE bool saveCurrent();
    Q_INVOKABLE bool saveCurrentAs(const QString& filePath);
    Q_INVOKABLE void saveAsDialog();
    Q_INVOKABLE void switchTab(int index);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void forceCloseTab(int index);
    Q_INVOKABLE bool saveAndCloseTab(int index);
    Q_INVOKABLE bool isTabDirty(int index) const;
    Q_INVOKABLE bool hasDirtyTabs() const;
    Q_INVOKABLE int firstDirtyTabIndex() const;
    Q_INVOKABLE void updateActiveContent(const QString& text);
    Q_INVOKABLE void setActiveCursorPosition(int pos);
    Q_INVOKABLE void reloadActiveFile();
    Q_INVOKABLE void dismissExternalChange();
    Q_INVOKABLE void setActiveLineEnding(const QString& ending);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE int countOccurrences(const QString& query, bool caseSensitive) const;
    Q_INVOKABLE int findNext(const QString& query, int fromPos, bool backward, bool caseSensitive) const;
    Q_INVOKABLE int replaceAll(const QString& query, const QString& replacement, bool caseSensitive);

    // Chooser hook (used by Part D shared QML chooser)
    Q_INVOKABLE void enableQmlChooser(bool enabled);
    Q_INVOKABLE bool openFileWithFallback();
    Q_INVOKABLE bool saveAsWithFallback();
    Q_INVOKABLE QString activeStartDir() const;
    Q_INVOKABLE QString activeSuggestedSavePath() const;
    Q_INVOKABLE int pendingSaveTabId() const noexcept { return m_pendingSaveTabId; }
    Q_INVOKABLE bool completeSaveChooser(const QString& filePath);
    [[nodiscard]] bool recoveryAvailable() const noexcept { return !m_pendingRecoveries.empty(); }
    [[nodiscard]] int recoveryCount() const noexcept { return static_cast<int>(m_pendingRecoveries.size()); }
    Q_INVOKABLE void flushRecoveryNow();
    Q_INVOKABLE int restoreRecoveryTabs();
    Q_INVOKABLE void discardRecoveryTabs();

signals:
    void tabsChanged();
    void activeTabChanged();
    void activeContentChanged();
    void fontSizeChanged();
    void themeChanged();
    void statusMessageChanged();
    void closeConfirmationRequested(int index, const QString& title);
    void externalChangeDetected(int index, const QString& title, bool deleted);
    void showOpenChooserRequested(const QString& startDir);
    void showSaveChooserRequested(const QString& startPath);
    void recoveryChanged();

private:
    void setStatus(const QString& msg, bool isError = false);
    int findTabIndexById(int tabId) const;
    void watchTabPath(const QString& path);
    void unwatchUnusedPaths();
    void onWatchedFileChanged(const QString& path);
    void scheduleRecoverySave();
    void removeRecoveryForTab(EditorTab& tab);
    static QByteArray encodeForSave(const QString& lfText, TextEncoding enc, LineEnding eol);
    static bool writeFileAtomically(const QString& filePath, const QByteArray& bytes, QString& errOut);

    std::vector<EditorTab> m_tabs;
    int m_activeTabIndex{-1};
    int m_nextTabId{1};
    int m_fontSize{13};
    int m_accentIndex{0};
    bool m_darkMode{true};
    QString m_statusMessage;
    bool m_statusIsError{false};
    bool m_useQmlChooser{false};
    int m_pendingSaveTabId{-1};
    QFileSystemWatcher m_settingsWatcher;
    QFileSystemWatcher m_fileWatcher;
    QTimer m_recoveryTimer;
    std::vector<RecoveryRecord> m_pendingRecoveries;
};

} // namespace tinexus::editor
