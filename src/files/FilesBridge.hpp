// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesBridge.hpp — Qt6 Bridge for tinexus-files with Real Filesystem Backend
// ============================================================================
#pragma once

#include <QtCore/QObject>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QStringList>
#include <QtCore/QSocketNotifier>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <sys/inotify.h>
#include <unistd.h>
#include <vector>
#include <deque>
#include <thread>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <memory>
#include <stop_token>
#include <files/file_model.hpp>
#include <files/file_operations.hpp>
#include "DesktopLayoutStore.hpp"
#include "FileEntryListModel.hpp"
#include <unordered_map>

namespace tinexus::files {

class FilesBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString currentPath READ currentPath NOTIFY currentPathChanged)
    Q_PROPERTY(QString currentDirName READ currentDirName NOTIFY currentPathChanged)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)
    Q_PROPERTY(bool isInTrash READ isInTrash NOTIFY currentPathChanged)
    Q_PROPERTY(bool isThisComputer READ isThisComputer NOTIFY currentPathChanged)
    Q_PROPERTY(bool isSpecialPage READ isSpecialPage NOTIFY currentPathChanged)
    Q_PROPERTY(QVariantList systemDrives READ systemDrives NOTIFY sidebarLocationsChanged)
    Q_PROPERTY(int systemDriveCount READ systemDriveCount NOTIFY sidebarLocationsChanged)
    Q_PROPERTY(QVariantMap systemInfo READ systemInfo NOTIFY thisComputerDataChanged)
    Q_PROPERTY(QVariantList recentFiles READ recentFiles NOTIFY thisComputerDataChanged)
    Q_PROPERTY(bool isLoadingThisComputer READ isLoadingThisComputer NOTIFY thisComputerDataChanged)
    Q_PROPERTY(bool isLoadingDirectory READ isLoadingDirectory NOTIFY isLoadingDirectoryChanged)
    Q_PROPERTY(QString textPreviewContent READ textPreviewContent NOTIFY textPreviewChanged)
    Q_PROPERTY(QString textPreviewPath READ textPreviewPath NOTIFY textPreviewChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantList quickFolders READ quickFolders CONSTANT)
    Q_PROPERTY(QVariantList whatsNewEntries READ whatsNewEntries CONSTANT)
    Q_PROPERTY(QString osDisplayName READ osDisplayName CONSTANT)
    Q_PROPERTY(QString logoUrl READ logoUrl CONSTANT)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(QString qtRuntimeVersion READ qtRuntimeVersion CONSTANT)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY currentPathChanged)
    Q_PROPERTY(QVariantList sidebarLocations READ sidebarLocations NOTIFY sidebarLocationsChanged)
    Q_PROPERTY(QVariantList fileList READ fileList NOTIFY fileListChanged)
    Q_PROPERTY(int fileListRevision READ fileListRevision NOTIFY fileListRevisionChanged)
    Q_PROPERTY(tinexus::files::FileEntryListModel* fileModel READ fileModel CONSTANT)
    Q_PROPERTY(QVariantList columnsData READ columnsData NOTIFY columnsDataChanged)
    Q_PROPERTY(int columnsVersion READ columnsVersion NOTIFY columnsDataChanged)
    Q_PROPERTY(int columnCount READ columnCount NOTIFY columnsCountChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY navigationChanged)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY fileListChanged)
    Q_PROPERTY(QString freeSpaceStr READ freeSpaceStr NOTIFY currentPathChanged)
    Q_PROPERTY(int currentViewMode READ currentViewMode WRITE setViewMode NOTIFY viewModeChanged)
    // Multi-Select & Filters: Multi-Select Properties
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths WRITE setSelectedPaths NOTIFY selectedPathsChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectedPathsChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath WRITE selectItem NOTIFY selectedPathChanged)
    Q_PROPERTY(QString selectionLeadPath READ selectionLeadPath NOTIFY selectedPathsChanged)
    Q_PROPERTY(QVariantMap selectedItemDetails READ selectedItemDetails NOTIFY selectedPathChanged)
    Q_PROPERTY(bool hasClipboard READ hasClipboard NOTIFY clipboardChanged)
    Q_PROPERTY(int clipboardCount READ clipboardCount NOTIFY clipboardChanged)
    Q_PROPERTY(QString sortColumn READ sortColumn NOTIFY sortChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending NOTIFY sortChanged)
    Q_PROPERTY(bool showHiddenFiles READ showHiddenFiles WRITE setShowHiddenFiles NOTIFY showHiddenFilesChanged)
    // Tag revision counter — incremented on every tag mutation
    Q_PROPERTY(int tagRevision READ tagRevision NOTIFY tagDataChanged)

    // Phase 2A: Non-blocking Async File Operations & Telemetry
    Q_PROPERTY(bool isOperating READ isOperating NOTIFY operationStateChanged)
    Q_PROPERTY(double operationProgress READ operationProgress NOTIFY operationProgressChanged)
    Q_PROPERTY(qint64 bytesTransferred READ bytesTransferred NOTIFY operationProgressChanged)
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY operationProgressChanged)
    Q_PROPERTY(QString operationSpeedStr READ operationSpeedStr NOTIFY operationProgressChanged)
    Q_PROPERTY(QString currentOperationName READ currentOperationName NOTIFY operationStateChanged)
    // Multi-operation progress window properties (throttled ~10 Hz, visible after ~500 ms)
    Q_PROPERTY(QVariantList activeOperations READ activeOperations NOTIFY activeOperationsChanged)
    Q_PROPERTY(bool hasActiveOperations READ hasActiveOperations NOTIFY activeOperationsChanged)
    Q_PROPERTY(bool hasVisibleOperations READ hasVisibleOperations NOTIFY activeOperationsChanged)
    Q_PROPERTY(QVariantMap itemProgressMap READ itemProgressMap NOTIFY activeOperationsChanged)

    // Phase 2B: Conflict Dialog Properties
    Q_PROPERTY(bool conflictDialogVisible READ conflictDialogVisible NOTIFY conflictDialogVisibleChanged)
    Q_PROPERTY(QVariantMap conflictDetails READ conflictDetails NOTIFY conflictDetailsChanged)
    Q_PROPERTY(bool applyToAll READ applyToAll WRITE setApplyToAll NOTIFY applyToAllChanged)

    // Search & D-Bus: Instant Search & Interactive Address Bar
    Q_PROPERTY(bool isSearching READ isSearching NOTIFY searchStateChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(int searchResultCount READ searchResultCount NOTIFY searchResultsChanged)
    Q_PROPERTY(bool isSearchFinished READ isSearchFinished NOTIFY searchFinishedChanged)
    Q_PROPERTY(bool searchTruncated READ searchTruncated NOTIFY searchFinishedChanged)
    Q_PROPERTY(QString searchTypeFilter READ searchTypeFilter NOTIFY searchFiltersChanged)
    Q_PROPERTY(QString searchSizeFilter READ searchSizeFilter NOTIFY searchFiltersChanged)
    Q_PROPERTY(QString searchDateFilter READ searchDateFilter NOTIFY searchFiltersChanged)
    Q_PROPERTY(bool hasActiveSearchFilters READ hasActiveSearchFilters NOTIFY searchFiltersChanged)
    Q_PROPERTY(QString addressError READ addressError NOTIFY addressErrorChanged)
    Q_PROPERTY(QString operationError READ operationError NOTIFY operationErrorChanged)
    Q_PROPERTY(QString inlineRenamePath READ inlineRenamePath NOTIFY inlineRenamePathChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoStateChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY undoStateChanged)
    Q_PROPERTY(bool previewVisible READ previewVisible WRITE setPreviewVisible NOTIFY previewVisibleChanged)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth WRITE setSidebarWidth NOTIFY sidebarStateChanged)
    Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY sidebarStateChanged)

    // Tabs: Multi-Tab Navigation
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    Q_PROPERTY(int activeTabIndex READ activeTabIndex NOTIFY activeTabIndexChanged)
    Q_PROPERTY(int tabCount READ tabCount NOTIFY tabsChanged)
    Q_PROPERTY(bool isDragging READ isDragging NOTIFY isDraggingChanged)
    Q_PROPERTY(bool desktopMode READ desktopMode WRITE setDesktopMode NOTIFY desktopModeChanged)
    Q_PROPERTY(QVariantMap desktopPositions READ desktopPositions NOTIFY desktopPositionsChanged)
    Q_PROPERTY(int desktopLayoutVersion READ desktopLayoutVersion NOTIFY desktopPositionsChanged)
    Q_PROPERTY(QString computedFolderSizeStr READ computedFolderSizeStr NOTIFY folderSizeComputed)
    Q_PROPERTY(QString computedFolderSizePath READ computedFolderSizePath NOTIFY folderSizeComputed)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)

public:
    explicit FilesBridge(const QString& initialPath = QString(), QObject* parent = nullptr);
    ~FilesBridge() override;

    QString currentPath() const { return m_currentPath; }
    QString currentDirName() const;
    QString homePath() const;
    bool isInTrash() const;
    bool isThisComputer() const;
    bool isSpecialPage() const;
    QVariantList systemDrives() const;
    int systemDriveCount() const;
    QVariantMap systemInfo() const { return m_systemInfo; }
    QVariantList recentFiles() const { return m_recentFiles; }
    bool isLoadingThisComputer() const { return m_isLoadingThisComputer; }
    Q_INVOKABLE void refreshThisComputerAsync();
    bool isLoadingDirectory() const { return m_isLoadingDirectory; }
    QString textPreviewContent() const { return m_textPreviewContent; }
    QString textPreviewPath() const { return m_textPreviewPath; }
    Q_INVOKABLE void requestTextPreviewAsync(const QString& path, int maxBytes = 4096);
    QVariantList quickFolders() const;
    QVariantList whatsNewEntries() const;
    QString osDisplayName() const;
    QString logoUrl() const;
    QString appVersion() const;
    QString qtRuntimeVersion() const;
    Q_INVOKABLE void refreshSystemDrives();
    QVariantList breadcrumbs() const;
    QVariantList sidebarLocations() const;
    QVariantList fileList() const;
    int fileListRevision() const { return m_fileListRevision; }
    FileEntryListModel* fileModel() { return &m_fileModel; }
    QVariantList columnsData() const { return m_columnsData; }
    int columnsVersion() const { return m_columnsVersion; }
    int columnCount() const { return static_cast<int>(m_columnModels.size()); }
    Q_INVOKABLE QAbstractListModel* columnModelAt(int colIdx) const;
    Q_INVOKABLE QString columnPathAt(int colIdx) const;
    Q_INVOKABLE QVariantList columnItemsAt(int colIdx) const;
    bool canGoBack() const { return m_historyIndex > 0; }
    bool canGoForward() const { return m_historyIndex + 1 < static_cast<int>(m_history.size()); }
    int itemCount() const { return m_fileModel.count(); }
    QString freeSpaceStr() const;
    int currentViewMode() const { return m_viewMode; }
    void setViewMode(int mode);

    // Multi-Select & Filters: Multi-Select getters & setters
    QString selectedPath() const { return m_selectedPaths.isEmpty() ? QString() : m_selectedPaths.first(); }
    QString selectionLeadPath() const { return m_selectionLeadPath; }
    QStringList selectedPaths() const { return m_selectedPaths; }
    int selectedCount() const { return static_cast<int>(m_selectedPaths.size()); }
    Q_INVOKABLE void selectItem(const QString& path);
    Q_INVOKABLE void setSelectedPaths(const QStringList& paths);
    QVariantMap selectedItemDetails() const;
    bool hasClipboard() const;
    int clipboardCount() const;
    QString sortColumn() const { return m_sortColumn; }
    bool sortAscending() const { return m_sortAscending; }
    bool showHiddenFiles() const { return m_showHiddenFiles; }
    void setShowHiddenFiles(bool show);
    Q_INVOKABLE void toggleHiddenFiles();
    Q_INVOKABLE QString readTextPreview(const QString& path, int maxBytes = 16384) const;
    Q_INVOKABLE void openInTerminal(const QString& path);
    int tagRevision() const { return m_tagRevision; }

    // Phase 2A: Async telemetry getters
    bool isOperating() const { return m_isOperating; }
    double operationProgress() const { return m_operationProgress; }
    qint64 bytesTransferred() const { return m_bytesTransferred; }
    qint64 totalBytes() const { return m_totalBytes; }
    QString operationSpeedStr() const { return m_operationSpeedStr; }
    QString currentOperationName() const { return m_currentOperationName; }
    QVariantList activeOperations() const { return m_publishedOperations; }
    bool hasActiveOperations() const { return m_hasActiveOps; }
    bool hasVisibleOperations() const { return m_hasVisibleOps; }
    QVariantMap itemProgressMap() const { return m_publishedItemProgress; }
    Q_INVOKABLE double itemProgressFor(const QString& path) const;
    Q_INVOKABLE void cancelOperation(int opId);
    Q_INVOKABLE void cancelAllOperations();
    Q_INVOKABLE void quitWhenOperationsFinish();

    // Phase 2B: Conflict dialog getters
    bool conflictDialogVisible() const { return m_conflictDialogVisible; }
    QVariantMap conflictDetails() const { return m_conflictDetails; }
    bool applyToAll() const { return m_applyToAll; }
    void setApplyToAll(bool val);

    // Search & D-Bus: Instant Search & Address Bar getters
    bool isSearching() const { return m_isSearching; }
    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString& q);
    int searchResultCount() const { return static_cast<int>(m_searchEntries.size()); }
    bool isSearchFinished() const { return m_searchFinished; }
    bool searchTruncated() const { return m_searchTruncated; }

    Q_INVOKABLE void startSearch(const QString& query, bool recursive = true);
    Q_INVOKABLE void clearSearch();
    Q_INVOKABLE bool navigateToPath(const QString& rawPath);
    QString addressError() const { return m_addressError; }
    Q_INVOKABLE void clearAddressError();
    bool previewVisible() const { return m_previewVisible; }
    int sidebarWidth() const { return m_sidebarWidth; }
    Q_INVOKABLE void setSidebarWidth(int width);
    Q_INVOKABLE void resetSidebarWidth();
    bool sidebarCollapsed() const { return m_sidebarCollapsed; }
    Q_INVOKABLE void setSidebarCollapsed(bool collapsed);
    Q_INVOKABLE void toggleSidebar();
    Q_INVOKABLE bool isSidebarSectionCollapsed(const QString& section) const;
    Q_INVOKABLE void toggleSidebarSection(const QString& section);
    Q_INVOKABLE void setPreviewVisible(bool visible);
    Q_INVOKABLE void togglePreview();
    Q_INVOKABLE QVariantMap getOpenWithApps(const QString& path);
    Q_INVOKABLE bool openWithApp(const QString& path, const QString& execCmd,
                                 const QString& desktopFile = QString(), bool setAsDefault = false);

    // Tabs: Multi-Tab Navigation
    QVariantList tabs() const;
    int activeTabIndex() const { return m_activeTabIndex; }
    int tabCount() const { return static_cast<int>(m_tabs.size()); }

    Q_INVOKABLE int createTab(const QString& path = QString());
    Q_INVOKABLE bool closeTab(int index);
    Q_INVOKABLE void switchTab(int index);
    Q_INVOKABLE void duplicateTab(int index);
    bool desktopMode() const { return m_desktopMode; }
    void setDesktopMode(bool enabled);
    QVariantMap desktopPositions() const;
    int desktopLayoutVersion() const { return m_desktopLayoutVersion; }
    Q_INVOKABLE void setDesktopViewport(int width, int height);
    Q_INVOKABLE void setDesktopLayoutPath(const QString& path);
    Q_INVOKABLE void moveDesktopItem(const QString& path, int x, int y);
    Q_INVOKABLE void moveDesktopItems(const QStringList& paths, int dx, int dy);
    Q_INVOKABLE void cleanUpDesktop();
    Q_INVOKABLE void sortDesktopBy(const QString& column, bool ascending);
    Q_INVOKABLE QVariantMap desktopIconPosition(const QString& path) const;
    Q_INVOKABLE void navigateDesktopArrow(int dx, int dy, bool extendSelection = false);
    Q_INVOKABLE bool openNewWindow(const QString& path = QString());
    Q_INVOKABLE bool openSettingsAppearance();
    Q_INVOKABLE QVariantMap getMultiFileSummary(const QStringList& paths) const;

    Q_INVOKABLE void cancelCurrentOperation();

    // Phase 2B: Conflict resolution from UI or test harness
    Q_INVOKABLE void resolveConflict(int resolution, bool applyToAll = false);
    Q_INVOKABLE void setBatchConflictPolicy(int policy);

    Q_INVOKABLE void cd(const QString& path);
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void openItem(const QString& path, bool isDir);
    Q_INVOKABLE bool openSelected();
    Q_INVOKABLE bool openSelectedInNewTabs();
    Q_INVOKABLE bool extractSelectedArchives();
    Q_INVOKABLE bool areAllSelectedDirs() const;
    Q_INVOKABLE bool areAllSelectedArchives() const;
    Q_INVOKABLE bool areAllSelectedFavorites() const;
    Q_INVOKABLE bool addSelectedToFavorites();
    Q_INVOKABLE bool removeSelectedFromFavorites();
    Q_INVOKABLE void refresh();

    // Column View Hierarchy
    Q_INVOKABLE void selectColumnItem(int colIdx, int itemIdx);
    Q_INVOKABLE void openColumnItem(int colIdx, int itemIdx);
    Q_INVOKABLE int getColumnSelectedIndex(int colIdx) const;
    Q_INVOKABLE int activeColumnIndex() const { return m_activeColumnIndex; }
    Q_INVOKABLE void navigateColumnKeyboard(int dx, int dy);

    // Type-to-jump navigation
    Q_INVOKABLE int jumpToPrefix(const QString& prefix, bool cycleSameChar = false);
    Q_INVOKABLE QVariantMap entryAt(int row) const { return m_fileModel.get(row); }
    Q_INVOKABLE int entryIndexOfPath(const QString& path) const { return m_fileModel.indexOfPath(path); }
    Q_INVOKABLE QString entryPathAt(int row) const { return m_fileModel.pathAt(row); }

    // File operations & context actions
    Q_INVOKABLE bool createNewFolder(const QString& folderName);
    Q_INVOKABLE bool createNewFolderIn(const QString& parentDir, const QString& folderName);
    Q_INVOKABLE bool createNewFile(const QString& fileName);
    Q_INVOKABLE bool createNewFileIn(const QString& parentDir, const QString& fileName);
    Q_INVOKABLE bool renameItem(const QString& oldPath, const QString& newName);
    Q_INVOKABLE void beginInlineRename(const QString& path = QString());
    Q_INVOKABLE bool commitInlineRename(const QString& newName);
    Q_INVOKABLE void cancelInlineRename();
    Q_INVOKABLE bool moveItem(const QString& srcPath, const QString& destDir);
    // Phase 4B: Drag and Drop (cross-window, Wayland, same/cross-volume, Trash, Undo)
    bool isDragging() const { return m_isDragging; }
    Q_INVOKABLE bool isPathOrDescendant(const QString& candidateChild, const QString& potentialAncestor) const;
    Q_INVOKABLE bool areSameVolume(const QString& pathA, const QString& pathB) const;
    Q_INVOKABLE QStringList urlsToLocalPaths(const QList<QUrl>& urls) const;
    Q_INVOKABLE int resolveDropAction(const QStringList& sourcePaths, const QString& targetDir, int modifiers = -1) const;
    Q_INVOKABLE bool canDropUrls(const QList<QUrl>& urls, const QString& targetDir, int modifiers = -1) const;
    Q_INVOKABLE bool canDropPaths(const QStringList& sourcePaths, const QString& targetDir, int modifiers = -1) const;
    Q_INVOKABLE bool performDrop(const QList<QUrl>& urls, const QString& targetDir, int modifiers = -1, int explicitAction = -1);
    Q_INVOKABLE bool performDropPaths(const QStringList& sourcePaths, const QString& targetDir, int modifiers = -1, int explicitAction = -1);
    Q_INVOKABLE QString dropActionLabel(const QStringList& sourcePaths, const QString& targetDir, int modifiers = -1) const;
    Q_INVOKABLE int beginExternalDrag(const QStringList& paths, int initialModifiers = 0, QObject* sourceObj = nullptr);
    Q_INVOKABLE void scheduleExternalDrag(const QStringList& paths, int initialModifiers = 0, QObject* sourceObj = nullptr);
    Q_INVOKABLE void setDesktopDragOrigin(int x, int y);
    Q_INVOKABLE bool platformSupportsSystemDrag() const;
    Q_INVOKABLE bool deleteItem(const QString& path, bool confirmedPermanent = false);
    Q_INVOKABLE bool deleteSelected(bool confirmedPermanent = false);
    Q_INVOKABLE bool deletePathsPermanently(const QStringList& paths, bool confirmedPermanent = false);
    Q_INVOKABLE bool restoreItem(const QString& path);
    Q_INVOKABLE bool restoreSelected();
    Q_INVOKABLE bool emptyTrash(bool confirmed = false);
    Q_INVOKABLE bool duplicateItem(const QString& path);
    Q_INVOKABLE bool duplicateSelected();
    Q_INVOKABLE bool undoLastAction();
    QString operationError() const { return m_operationError; }
    Q_INVOKABLE void clearOperationError();
    QString inlineRenamePath() const { return m_inlineRenamePath; }
    bool canUndo() const { return !m_undoStack.empty(); }
    QString undoLabel() const;
    Q_INVOKABLE void copyItem(const QString& path);
    Q_INVOKABLE void copyItems(const QStringList& paths);
    Q_INVOKABLE void cutItem(const QString& path);
    Q_INVOKABLE void cutItems(const QStringList& paths);
    Q_INVOKABLE void copySelected();
    Q_INVOKABLE void cutSelected();
    Q_INVOKABLE void copyPath(const QString& path = QString());
    Q_INVOKABLE bool pasteItem(const QString& targetDir = QString());
    Q_INVOKABLE bool isArchiveFile(const QString& path) const;
    Q_INVOKABLE bool isInstallablePackage(const QString& path) const;
    Q_INVOKABLE bool openAppInstaller(const QString& path);
    Q_INVOKABLE bool openApplicationsPage();
    Q_INVOKABLE bool extractArchive(const QString& archivePath);
    Q_INVOKABLE bool compressItem(const QString& path);
    Q_INVOKABLE bool compressToZip(const QStringList& paths);
    Q_INVOKABLE QVariantList getFolderContents(const QString& folderPath);
    Q_INVOKABLE QVariantMap getFileDetails(const QString& path);

    // Multi-Select & Filters: Multi-Select Operations
    Q_INVOKABLE void toggleSelectItem(const QString& path);
    Q_INVOKABLE void selectRange(const QString& targetPath);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(const QString& path) const;
    Q_INVOKABLE void setTagOnSelected(const QString& tagName);

    // Sort-by-column
    Q_INVOKABLE void sortBy(const QString& column, bool ascending);

    // Tag apply
    Q_INVOKABLE void setTagOnItem(const QString& path, const QString& tagName);
    Q_INVOKABLE QString getTagForItem(const QString& path) const;
    Q_INVOKABLE bool ejectDevice(const QString& mountPath, const QString& deviceNode = QString());
    Q_INVOKABLE bool mountDevice(const QString& deviceNode);

    // Multi-Select & Filters: Search Filters, Favorites, Interactive Permissions, Folder Size
    QString searchTypeFilter() const { return m_searchTypeFilter; }
    QString searchSizeFilter() const { return m_searchSizeFilter; }
    QString searchDateFilter() const { return m_searchDateFilter; }
    bool hasActiveSearchFilters() const;
    Q_INVOKABLE void setSearchFilters(const QString& typeFilter, const QString& sizeFilter, const QString& dateFilter);
    Q_INVOKABLE void resetSearchFilters();

    Q_INVOKABLE bool isFavorite(const QString& path) const;
    Q_INVOKABLE bool addFavorite(const QString& path, const QString& label = QString());
    Q_INVOKABLE bool removeFavorite(const QString& path);
    Q_INVOKABLE bool moveFavorite(int fromIndex, int toIndex);
    Q_INVOKABLE bool moveFavoritePath(const QString& path, int delta);

    Q_INVOKABLE bool setPermissions(const QString& path,
                                      bool ownerRead, bool ownerWrite, bool ownerExec,
                                      bool groupRead, bool groupWrite, bool groupExec,
                                      bool otherRead, bool otherWrite, bool otherExec);
    Q_INVOKABLE void computeFolderSizeAsync(const QString& path);
    QString computedFolderSizeStr() const { return m_computedFolderSizeStr; }
    QString computedFolderSizePath() const { return m_computedFolderSizePath; }

    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }
    bool darkMode() const { return m_darkMode; }
    bool reducedMotion() const { return m_reducedMotion; }

public slots:
    void reloadAppearance();

signals:
    void appearanceChanged();
    void sidebarLocationsChanged();
    void thisComputerDataChanged();
    void currentPathChanged();
    void fileListChanged();
    void fileListRevisionChanged();
    void columnsDataChanged();
    void columnsCountChanged();
    void navigationChanged();
    void viewModeChanged();
    void selectedPathChanged();
    void selectedPathsChanged();
    void clipboardChanged();
    void sortChanged();
    void showHiddenFilesChanged();
    void tagDataChanged(); // fires on every tag mutation so QML bindings re-evaluate:

    // Phase 2A signals
    void operationStateChanged();
    void operationProgressChanged();
    void activeOperationsChanged();
    void operationCompleted(bool success, const QString& error);
    void allOperationsFinished();

    // Phase 2B signals
    void conflictDialogVisibleChanged();
    void conflictDetailsChanged();
    void applyToAllChanged();

    // Search signals
    void searchStateChanged();
    void searchQueryChanged();
    void searchResultsChanged();
    void searchFinishedChanged();
    void searchFinished(int totalFound);
    void searchFiltersChanged();
    void folderSizeComputed();
    void addressErrorChanged();
    void operationErrorChanged();
    void inlineRenamePathChanged();
    void undoStateChanged();
    void previewVisibleChanged();
    void sidebarStateChanged();

    // Tab signals
    void tabsChanged();
    void activeTabIndexChanged();
    void isDraggingChanged();
    void externalDragFinished(int dropAction);
    void desktopModeChanged();
    void desktopPositionsChanged();
    void isLoadingDirectoryChanged();
    void textPreviewChanged();

private:
    void loadDirectory(const QString& path, bool addToHistory = true, bool applyFolderMemory = true, bool preserveSelection = false);
    void rebuildColumnsData();
    std::vector<FileEntryRecord> getFolderEntryRecords(const QString& folderPath) const;
    void ensureColumnModelCount(int count);
    FileEntryRecord buildEntryRecord(const QFileInfo& info, const QString& relativePath = QString()) const;
    void loadFolderViewPrefs();
    void saveFolderViewPrefs() const;
    void recordCurrentFolderPref();
    void syncDesktopLayout(bool forceSave = false);
    QStringList currentEntryNames() const;
    void setOperationError(const QString& error);
    bool renameItemInternal(const QString& oldPath, const QString& newName, bool recordUndo);
    bool startTransferWorker(const std::vector<std::filesystem::path>& srcPaths,
                             const std::filesystem::path& destDirFs,
                             bool isMove,
                             const QString& opTitle = QString());
    QString trashFilesPath() const;

    struct UndoEntry {
        enum class Kind { Rename, Move, CopyCreated, Trash };
        Kind kind{Kind::Rename};
        QString label;
        QString oldPath;
        QString newPath;
        std::vector<std::pair<QString, QString>> movedPairs; // (currentPath, originalParentDir)
        QStringList createdPaths;
        QStringList trashNames;
    };
    void pushUndo(UndoEntry entry);

    // inotify Live Watcher: inotify Live File Watcher
    void watchDirectory(const QString& path);
    void unwatchDirectory();
    void onInotifyEvent();
    void flushInotifyEvents();

    int m_inotifyFd{-1};
    int m_watchDescriptor{-1};
    QSocketNotifier* m_inotifyNotifier{nullptr};
    QTimer m_inotifyDebounceTimer;
    struct PendingFsEvent {
        bool created{false};
        bool deleted{false};
        bool modified{false};
    };
    std::unordered_map<QString, PendingFsEvent> m_pendingFsEvents;
    bool m_pendingFsOverflow{false};
    bool m_pendingFsSelfRemoved{false};

    bool m_isLoadingDirectory{false};
    uint64_t m_loadGeneration{0};
    std::shared_ptr<std::atomic<bool>> m_loadStopFlag;

    QString m_textPreviewPath;
    QString m_textPreviewContent;
    uint64_t m_textPreviewGeneration{0};
    std::shared_ptr<std::atomic<bool>> m_textPreviewStopFlag;

    int m_fileListRevision{0};
    mutable int m_cachedSystemDriveCount{-1};

    QString m_currentPath;
    FileEntryListModel m_fileModel;
    std::vector<FileEntryRecord> m_dirEntries;
    std::vector<FileEntryRecord> m_searchEntries;
    QVariantList m_columnsData;
    std::vector<std::unique_ptr<FileEntryListModel>> m_columnModels;
    int m_activeColumnIndex{0};
    std::vector<QString> m_history;
    int m_historyIndex{-1};
    int m_viewMode{0}; // 0=Icons, 1=List, 2=Columns, 3=Gallery
    QStringList m_selectedPaths;
    QString m_selectionAnchorPath;
    QString m_selectionLeadPath;
    QStringList m_clipboardPaths;
    bool m_clipboardIsCut{false};
    int m_columnsVersion{0};

    // Sort state (sort configuration)
    QString m_sortColumn{QStringLiteral("name")};
    bool m_sortAscending{true};
    bool m_showHiddenFiles{false};
    SortCriteria m_sortCriteria{SortCriteria::Name};
    SortDirection m_sortDirection{SortDirection::Ascending};

    struct FolderViewPref {
        int viewMode{0};
        QString sortColumn{QStringLiteral("name")};
        bool sortAscending{true};
    };
    std::unordered_map<std::string, FolderViewPref> m_folderViewPrefs;

    // Tag revision counter (tag version) — incremented on every tag mutation
    int m_tagRevision{0};

    // Phase 2A: Multi-operation async worker manager & throttled telemetry state
    struct ActiveOpEntry {
        int id{0};
        QString kind; // "copy" | "move" | "extract" | "compress"
        QString title;
        QString destDir;
        QStringList sourcePaths;
        bool isCut{false};
        bool indeterminate{false};
        qint64 startedMs{0};
        bool visible{false};
        std::atomic<bool> finished{false};
        std::atomic<bool> cancelRequested{false};
        std::stop_source stopSource;
        std::jthread thread;

        std::mutex statsMu;
        double progress{0.0};
        qint64 bytesTransferred{0};
        qint64 totalBytes{0};
        double bytesPerSec{0.0};
        QString currentFile;
        int itemsDone{0};
        int itemsTotal{0};
        bool dirty{true};
        // Per-operation conflict policy (guarded by m_conflictMutex)
        BatchConflictPolicy batchConflictPolicy{BatchConflictPolicy::AskEach};
    };

    std::vector<std::shared_ptr<ActiveOpEntry>> m_activeOps;
    int m_nextOpId{1};
    QTimer m_opsPublishTimer;
    QVariantList m_publishedOperations;
    QVariantMap m_publishedItemProgress;
    bool m_hasActiveOps{false};
    bool m_hasVisibleOps{false};
    bool m_quitWhenOpsFinish{false};

    void publishOperationsSnapshot(bool force = false);
    void finalizeOperation(const std::shared_ptr<ActiveOpEntry>& op,
                           bool ok,
                           const QString& errMsg,
                           const QStringList& createdCopies,
                           const std::vector<std::pair<QString, QString>>& movedPairs,
                           const QStringList& cutSourcePaths);
    bool readSystemClipboard(QStringList& outPaths, bool& outIsCut) const;
    void writeSystemClipboard(const QStringList& paths, bool isCut);
    void clearSystemClipboardIfMatching(const QStringList& paths);
    bool isSourceInActiveMove(const QString& path) const;
    void reSortOpenColumnsInPlace();

    std::jthread m_workerThread;
    bool m_isOperating{false};
    double m_operationProgress{0.0};
    qint64 m_bytesTransferred{0};
    qint64 m_totalBytes{0};
    QString m_operationSpeedStr;
    QString m_currentOperationName;

    // Phase 2B: Per-operation conflict resolution queue (no cross-op clobbering)
    struct PendingConflict {
        std::shared_ptr<ActiveOpEntry> op;
        QVariantMap details;
        bool isTypeMismatch{false};
        bool resolved{false};
        ConflictResolution resolution{ConflictResolution::Skip};
        std::condition_variable_any cv;
    };
    std::mutex m_conflictMutex;
    std::deque<std::shared_ptr<PendingConflict>> m_conflictQueue;
    BatchConflictPolicy m_defaultBatchConflictPolicy{BatchConflictPolicy::AskEach};
    bool m_conflictDialogVisible{false};
    QVariantMap m_conflictDetails;
    bool m_applyToAll{false};
    void syncConflictDialogFromQueue();

    // Search & D-Bus: Background search worker & state (non-blocking cancel via stopFlag)
    std::shared_ptr<std::atomic<bool>> m_searchStopFlag;
    bool m_isSearching{false};
    bool m_searchFinished{true};
    bool m_searchTruncated{false};
    QString m_searchQuery;
    QString m_searchTypeFilter{QStringLiteral("all")};
    QString m_searchSizeFilter{QStringLiteral("any")};
    QString m_searchDateFilter{QStringLiteral("any")};
    uint64_t m_searchGeneration{0};
    std::shared_ptr<std::atomic<bool>> m_sizeStopFlag;
    uint64_t m_sizeGeneration{0};
    QString m_computedFolderSizePath;
    QString m_computedFolderSizeStr;
    QString m_addressError;
    QString m_operationError;
    QString m_inlineRenamePath;
    std::vector<UndoEntry> m_undoStack;
    bool m_previewVisible{false};

    // Tabs: Multi-Tab State
    struct TabInfo {
        int id{0};
        QString title;
        QString currentPath;
        std::vector<QString> history;
        int historyIndex{-1};
        int viewMode{0};
        QStringList selectedPaths;
        QString sortColumn{QStringLiteral("name")};
        bool sortAscending{true};
    };

    std::vector<TabInfo> m_tabs;
    int m_activeTabIndex{0};
    int m_nextTabId{0};
    bool m_isDragging{false};
    bool m_dragPending{false};
    bool m_desktopMode{false};
    DesktopLayoutStore m_desktopLayout;
    int m_desktopViewportW{1244};
    int m_desktopViewportH{560};
    int m_desktopLayoutVersion{0};
    bool m_desktopLayoutLoaded{false};
    int m_desktopDragOriginX{0};
    int m_desktopDragOriginY{0};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    bool m_darkMode{true};
    bool m_reducedMotion{false};
    QFileSystemWatcher m_settingsWatcher;
    QFileSystemWatcher m_mediaWatcher;
    QTimer m_storageDebounceTimer;
    QSocketNotifier* m_mountinfoNotifier{nullptr};
    int m_mountinfoFd{-1};

private slots:
    void onStorageMountsChanged();
    void onSystemClipboardChanged();

private:
    struct FavoriteEntry {
        QString label;
        QString path;
        QString iconName;
    };
    std::vector<FavoriteEntry> m_favorites;
    void loadFavorites();
    void saveFavorites() const;
    int m_sidebarWidth{204};
    bool m_sidebarCollapsed{false};
    QStringList m_collapsedSidebarSections;
    void loadSidebarState();
    void saveSidebarState() const;

    struct UnmountedVolume {
        QString label;
        QString deviceNode;
        QString sizeStr;
    };
    std::vector<UnmountedVolume> m_unmountedVolumes;
    void refreshUnmountedVolumesAsync();

    // Thread-safe lifetime guard for detached storage threads (C-9).
    struct StorageAliveGuard {
        std::mutex mu;
        FilesBridge* owner{nullptr};
    };
    std::shared_ptr<StorageAliveGuard> m_storageAlive{std::make_shared<StorageAliveGuard>()};
    std::atomic<bool> m_unmountedRefreshInFlight{false};
    std::atomic<bool> m_thisComputerRefreshInFlight{false};
    QVariantMap m_systemInfo;
    QVariantList m_recentFiles;
    bool m_isLoadingThisComputer{false};

    // Monotonic generation counter to drop stale worker callbacks after Cancel (H-21).
    std::atomic<uint64_t> m_opGeneration{0};

    void setupStorageMonitor();
};


} // namespace tinexus::files
