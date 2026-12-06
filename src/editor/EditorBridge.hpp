// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <vector>

namespace tinexus::editor {

struct EditorTab {
    int id{0};
    QString title;
    QString filePath;
    QString content;
    QString savedContent;
    bool dirty{false};
    int cursorPosition{0};
};

class EditorBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int activeTabIndex READ activeTabIndex NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeFilePath READ activeFilePath NOTIFY activeTabChanged)
    Q_PROPERTY(QString activeContent READ activeContent NOTIFY activeContentChanged)
    Q_PROPERTY(bool activeDirty READ activeDirty NOTIFY tabsChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY themeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY themeChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY themeChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    explicit EditorBridge(QObject* parent = nullptr);
    ~EditorBridge() override = default;

    [[nodiscard]] QVariantList tabs() const;
    [[nodiscard]] int activeTabIndex() const noexcept { return m_activeTabIndex; }
    [[nodiscard]] QString activeTitle() const;
    [[nodiscard]] QString activeFilePath() const;
    [[nodiscard]] QString activeContent() const;
    [[nodiscard]] bool activeDirty() const;
    [[nodiscard]] int fontSize() const noexcept { return m_fontSize; }
    [[nodiscard]] QString accentColor() const noexcept { return m_accentColor; }
    [[nodiscard]] int accentIndex() const noexcept { return m_accentIndex; }
    [[nodiscard]] QString accentBtnText() const noexcept { return m_accentBtnText; }
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }
    [[nodiscard]] QString statusMessage() const noexcept { return m_statusMessage; }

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
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();
    Q_INVOKABLE int countOccurrences(const QString& query, bool caseSensitive) const;
    Q_INVOKABLE int findNext(const QString& query, int fromPos, bool backward, bool caseSensitive) const;

signals:
    void tabsChanged();
    void activeTabChanged();
    void activeContentChanged();
    void fontSizeChanged();
    void themeChanged();
    void statusMessageChanged();
    void closeConfirmationRequested(int index, const QString& title);

private:
    void setStatus(const QString& msg);
    static bool writeFileAtomically(const QString& filePath, const QString& content, QString& errOut);

    std::vector<EditorTab> m_tabs;
    int m_activeTabIndex{-1};
    int m_nextTabId{1};
    int m_fontSize{13};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool m_darkMode{true};
    QString m_statusMessage;
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::editor
