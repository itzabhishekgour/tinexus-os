// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <vector>

namespace tinexus::chooser {

struct ChooserFilter {
    QString label;
    QStringList patterns; // glob patterns, e.g. "*.png", "*"
};

struct ChooserEntry {
    QString name;
    QString path;
    bool isDir{false};
    bool isHidden{false};
    bool isSymlink{false};
    bool isReadable{true};
    qint64 size{0};
    qint64 modifiedMs{0};
    QString sizeText;
    QString dateText;
    QString iconName;
};

class ChooserEntryModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        IsDirRole,
        IsHiddenRole,
        IsSymlinkRole,
        IsReadableRole,
        SizeTextRole,
        DateTextRole,
        IconNameRole,
        SelectedRole
    };

    explicit ChooserEntryModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(std::vector<ChooserEntry> entries, const QSet<QString>& selected);
    void updateSelection(const QSet<QString>& selected);
    const ChooserEntry* entryAt(int row) const;
    int count() const noexcept { return static_cast<int>(m_entries.size()); }

private:
    std::vector<ChooserEntry> m_entries;
    QSet<QString> m_selected;
};

// Read-only browsing/selecting/save-target chooser bridge.
// Intentionally exposes NO delete, move, rename, or trash operations.
class FileChooserBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY configChanged)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY configChanged)
    Q_PROPERTY(QString acceptLabel READ acceptLabel WRITE setAcceptLabel NOTIFY configChanged)
    Q_PROPERTY(QString currentDir READ currentDir NOTIFY directoryChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY directoryChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY directoryChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY configChanged)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY configChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY configChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY configChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY directoryChanged)
    Q_PROPERTY(QString saveFileName READ saveFileName WRITE setSaveFileName NOTIFY selectionChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorChanged)
    Q_PROPERTY(bool overwriteConfirmOpen READ overwriteConfirmOpen NOTIFY overwriteConfirmChanged)
    Q_PROPERTY(QString pendingOverwritePath READ pendingOverwritePath NOTIFY overwriteConfirmChanged)
    Q_PROPERTY(QVariantList sidebarPlaces READ sidebarPlaces CONSTANT)
    Q_PROPERTY(QVariantList filters READ filters NOTIFY configChanged)
    Q_PROPERTY(int activeFilterIndex READ activeFilterIndex WRITE setActiveFilterIndex NOTIFY configChanged)
    Q_PROPERTY(int entryCount READ entryCount NOTIFY directoryChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(QObject* entryModel READ entryModel CONSTANT)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY themeChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY themeChanged)

public:
    explicit FileChooserBridge(QObject* parent = nullptr);
    ~FileChooserBridge() override = default;

    [[nodiscard]] QString mode() const noexcept { return m_mode; }
    [[nodiscard]] QString title() const noexcept { return m_title; }
    [[nodiscard]] QString acceptLabel() const noexcept { return m_acceptLabel; }
    [[nodiscard]] QString currentDir() const noexcept { return m_currentDir; }
    [[nodiscard]] bool canGoUp() const;
    [[nodiscard]] bool canGoBack() const noexcept { return !m_history.isEmpty(); }
    [[nodiscard]] bool showHidden() const noexcept { return m_showHidden; }
    [[nodiscard]] QString viewMode() const noexcept { return m_viewMode; }
    [[nodiscard]] QString sortBy() const noexcept { return m_sortBy; }
    [[nodiscard]] bool sortDescending() const noexcept { return m_sortDescending; }
    [[nodiscard]] QString searchText() const noexcept { return m_searchText; }
    [[nodiscard]] QString saveFileName() const noexcept { return m_saveFileName; }
    [[nodiscard]] QString errorText() const noexcept { return m_errorText; }
    [[nodiscard]] bool overwriteConfirmOpen() const noexcept { return m_overwriteConfirmOpen; }
    [[nodiscard]] QString pendingOverwritePath() const noexcept { return m_pendingOverwritePath; }
    [[nodiscard]] QVariantList sidebarPlaces() const;
    [[nodiscard]] QVariantList filters() const;
    [[nodiscard]] int activeFilterIndex() const noexcept { return m_activeFilterIndex; }
    [[nodiscard]] int entryCount() const noexcept { return m_model.count(); }
    [[nodiscard]] int selectedCount() const noexcept { return static_cast<int>(m_selectedPaths.size()); }
    [[nodiscard]] QStringList selectedPaths() const;
    [[nodiscard]] QStringList selectedUris() const;
    [[nodiscard]] QString activeFilterLabel() const;
    [[nodiscard]] QObject* entryModel() { return &m_model; }
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }
    [[nodiscard]] int accentIndex() const noexcept { return m_accentIndex; }

    void setMode(const QString& mode);
    void setTitle(const QString& title);
    void setAcceptLabel(const QString& label);
    void setShowHidden(bool show);
    void setViewMode(const QString& mode);
    void setSortBy(const QString& field);
    void setSortDescending(bool desc);
    void setSearchText(const QString& text);
    void setSaveFileName(const QString& name);
    void setActiveFilterIndex(int index);

    // Programmatic setup (used by Editor, Photos, Settings, and Portal backend)
    Q_INVOKABLE void configureOpen(const QString& title, const QString& startDir,
                                   const QString& qtFilterString, bool multiple = false);
    Q_INVOKABLE void configureFolder(const QString& title, const QString& startDir);
    Q_INVOKABLE void configureSave(const QString& title, const QString& suggestedPath,
                                   const QString& qtFilterString);
    void setRawFilters(const QList<ChooserFilter>& filters, int activeIdx = 0);

    // Navigation & selection
    Q_INVOKABLE bool navigateTo(const QString& path);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void selectIndex(int row, bool toggle = false);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void activateIndex(int row);
    Q_INVOKABLE void accept();
    Q_INVOKABLE void confirmOverwrite();
    Q_INVOKABLE void cancelOverwrite();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE int indexOfPath(const QString& path) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;

public slots:
    void loadThemeConfig();

signals:
    void configChanged();
    void directoryChanged();
    void selectionChanged();
    void errorChanged();
    void overwriteConfirmChanged();
    void themeChanged();
    void accepted(const QStringList& paths);
    void cancelled();

private:
    void reloadDirectory();
    void setError(const QString& msg);
    static QString formatSize(qint64 bytes);
    static QString iconForEntry(const QString& name, bool isDir);
    static QList<ChooserFilter> parseQtFilters(const QString& qtFilterString);
    bool matchesActiveFilter(const QString& fileName) const;

    QString m_mode{QStringLiteral("open")}; // open | multi | folder | save
    QString m_title{QStringLiteral("Open File")};
    QString m_acceptLabel{QStringLiteral("Open")};
    QString m_currentDir;
    QStringList m_history;
    bool m_showHidden{false};
    QString m_viewMode{QStringLiteral("list")}; // grid | list
    QString m_sortBy{QStringLiteral("name")};   // name | size | date
    bool m_sortDescending{false};
    QString m_searchText;
    QString m_saveFileName;
    QString m_errorText;
    bool m_overwriteConfirmOpen{false};
    QString m_pendingOverwritePath;
    QList<ChooserFilter> m_filters;
    int m_activeFilterIndex{0};
    QSet<QString> m_selectedPaths;
    ChooserEntryModel m_model;
    bool m_darkMode{true};
    int m_accentIndex{0};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::chooser
