# Tinexus Files Upgrade Status (`tinexus-files`)

Branch: `feature/files-upgrade`

## Phase 1 — Layout, Icons, Resizing & Data-Loss Safety
- **Status:** Complete & verified (`aa72830`, `1a10ca7`)
- **Summary:** Split `FilesWindow.qml` into modular QML components, replaced all legacy icons with the 86-SVG `tinexus-file-icons` set via `FileIconProvider` (`image://fileicon/`), fixed responsive resizing at `720x480` / `860x540` / maximized and `100%` / `125%` / `150%` DPI scaling, fixed `Kind` classification (`Text`, `Spreadsheet`, etc.), eliminated search banner duplication & sidebar clipping, and enforced `O_CREAT | O_EXCL` safety + confirmation modals across all destructive entry points.

## Phase 2 — Virtualized `QAbstractListModel`, Sorting, View Memory, Selection & Shortcuts
- **Status:** Complete & verified (`11/11` tests passing, `QML_WARNINGS=0`)
- **Summary:**
  - Added `FileEntryListModel` (`QAbstractListModel` with explicit named roles, `count`, `get()`, `indexOfPath()`, `pathAt()`, incremental `dataChanged` on tag/inotify updates) in `src/files/FileEntryListModel.{hpp,cpp}` and migrated List, Grid, and Gallery views + rubber-band selection to bind directly to `bridge.fileModel`.
  - Unified entry building (`FilesBridge::buildEntryRecord`) and sorting (`sort_entry_records`), fixing `Modified` (numeric `modifiedMs`), `Size` (numeric `sizeBytes`), and `Kind` sorting while preserving directories-first order.
  - Implemented persistent per-folder view & sort memory (`$XDG_CONFIG_HOME/tinexus/files_folder_views.json`) using atomic write (`.tmp` + `fsync` + `rename`) while preserving independent per-tab state (`TAB-3`).
  - Added `jumpToPrefix()` type-to-jump with viewport overlay badge, Column View keyboard arrow navigation (`navigateColumnKeyboard`), `Home`/`End`/`PageUp`/`PageDown`, and `Shift+Delete` permanent-delete confirmation shortcut.
  - Added `test-phase2-views-model` gate (`11/11` test binaries passing).

## Phase 3 — Inline Rename, New File/Folder, Duplicate, Undo, Full Context Menus & Clear Errors
- **Status:** Complete & verified (`12/12` tests passing, `QML_WARNINGS=0`)
- **Summary:**
  - Added shared `InlineRenameField.qml` overlay gated by active view (`viewActive`) and deferred focus across List, Grid, Column, and Gallery views (`F2` and Context Menu `Rename`, plus inline rename right after Context Menu `New File`).
  - Added `duplicateItem()` / `duplicateSelected()` (`Ctrl+D` + context menu `Duplicate`) with non-overwriting sibling naming (`copy`, `copy (2)`).
  - Implemented `UndoEntry` stack (`canUndo`, `undoLabel`, `undoLastAction()`, `Ctrl+Z`, and Context Menu `Undo`) covering Rename, Move, Copy/Duplicate, and recoverable Trash restore (recording actual collision-resolved trash filename via `TrashManager::move_to_trash(..., out_trashed_path)`).
  - Added `restoreSelected()` for Trash Multi-Select context menu and updated `FilesContextMenu.qml` across Empty Area (Normal & Trash), Single File/Folder, Multi-Select, and Trash Single/Multi states.
  - Mapped `errno` / `std::error_code` failures (permission denied, disk full, read-only, device removed/I/O, already exists) to `operationError` with dismissable `Operation Error Banner` in `FilesTabBar.qml`.
  - Fixed kernel `inotify` stale watch-descriptor filtering (`event->wd != m_watchDescriptor`) in `FilesBridge::onInotifyEvent()`.
  - Added `test-phase3-ops-undo` gate (`12/12` test binaries passing).

## Phase 4 — Drag & Drop (a: Compositor, b: File Manager, c: Desktop Icons)
- **4a (Compositor `tinexus-comp`):** Complete (`tinexus-comp` compiled, `test_window_state_machine` & `test-tier1-gate --headless` + headless Wayland startup passed)
  - Wired `m_seat->events.request_start_drag` (`wlr_seat_validate_pointer_grab_serial` + `wlr_seat_start_pointer_drag`) and `m_seat->events.start_drag` in `src/comp/backend/wlroots_backend.cpp`.
  - Mounted client `wlr_drag_icon` surfaces on top `m_drag_icons_tree` inside `m_overlay_scene->tree`, tracking cursor position in `process_cursor_motion()`.
  - Updated `FocusManager::pick_surface()` and `is_point_blocked_by_overlay()` to ignore `m_drag_icons_tree`, and yielded implicit pointer grab in `FocusManager::update_grabbed_pointer_motion()` while `m_seat->drag != nullptr` so cross-window / desktop drag enter/motion/drop events route accurately.
- **4b (File Manager `tinexus-files` DnD):** Complete & verified (`13/13` tests passing, `QML_WARNINGS=0`)
  - Implemented Wayland external/internal drag initiation (`FilesBridge::beginExternalDrag` using `QDrag`, `text/uri-list` + `application/x-tinexus-paths`, custom SVG + multi-item count pill preview) and shared transfer worker (`startTransferWorker`).
  - Added volume detection (`areSameVolume` via `stat.st_dev` / `QStorageInfo`), self/descendant drop protection (`isPathOrDescendant`), same-parent guard, Ctrl=Copy / Shift=Move overrides, and Trash drop + Undo batching (`resolveDropAction`, `canDropUrls`, `performDrop`).
  - Aligned `TrashManager::get_trash_dir()` and `FilesBridge::trashFilesPath()` on `XDG_DATA_HOME`.
  - Created unified `src/files/qml/FolderDropTarget.qml` wired into Grid, List, Column, Gallery views, Sidebar favorites/devices/Trash, Breadcrumb segments, and viewport background (`FilesWindow.qml`) with edge auto-scroll, hover highlight / not-allowed badge, and `750ms` spring-loaded folder navigation.
  - Refactored `src/files/CMakeLists.txt` to compile `tinexus_files_core` once and fixed QML `Row` anchor warning in `FilesModals.qml`.
  - Added `test-phase4-dnd` gate (`13/13` test binaries passing).
- **4c (Desktop `~/Desktop` Layer `tinexus-desktop`):** Complete & verified (`14/14` tests passing, `QML_WARNINGS=0`)
  - Created `src/files/desktop_main.cpp` (`tinexus-desktop`) and `src/files/qml/DesktopWindow.qml` binding `~/Desktop` onto `LayerShellQt::Window::LayerBottom` (above wallpaper `LayerBackground`, below normal windows, TopBar, and Dock, with `KeyboardInteractivityOnDemand`).
  - Added `desktopMode` + `openNewWindow()` + `.desktop` (`gio launch`) support in `FilesBridge.{hpp,cpp}` so opening folders on the Desktop launches a new `tinexus-files` window while keeping `tinexus-desktop` pinned to `~/Desktop`.
  - Wired bidirectional Wayland DnD (`tinexus-files` <-> `~/Desktop`), folder drop targets, marquee selection, inline rename (`F2`), permanent delete confirmation guard, context menu, and live `inotify` updates.
  - Added `data/systemd/tinexus-desktop.service`, updated `data/systemd/90-tinexus.preset`, `src/session/main.cpp` (`launch_component("desktop")`), and ISO/release build scripts (`tools/update_system_iso.sh`, `tools/build_release_binaries.sh`).
  - Added `test-phase4c-desktop` gate (`14/14` test binaries passing).

## Phase 5 — Search Filters, Properties, Async Thumbnails, Favorites, Mount/Eject, Scale & Polish
- **Status:** Complete & verified (`15/15` test binaries passing, `QML_WARNINGS=0`)
- **Summary:**
  - Replaced duplicate inline thumbnail providers with shared `AsyncThumbnailProvider` (`src/files/AsyncThumbnailProvider.hpp`, `QQuickAsyncImageProvider` on `QThreadPool::globalInstance()` with 256-entry RAM `QCache` and disk cache at `$XDG_CACHE_HOME/tinexus/thumbnails/<sha256>.png`) supporting image decode plus PDF (`pdftoppm`) and video (`ffmpegthumbnailer` / `ffmpeg`) thumbnails; wired `image://thumb/` in `FileVectorIcon.qml` and registered `FileThumbnailProvider` in `main.cpp`, `desktop_main.cpp`, and all QML test gates.
  - Added search filters (`searchTypeFilter`, `searchSizeFilter`, `searchDateFilter`, `hasActiveSearchFilters`, filter chips in `FilesTabBar.qml`) executed on the background search worker thread (`clearSearch()` resets filters cleanly).
  - Upgraded Properties / Get Info (`FilesModals.qml` + `FilesBridge::getFileDetails()`, `setPermissions()`, async `computeFolderSizeAsync()`) with symlink target inspection, live recursive folder sizing, and interactive POSIX `rwx` permission chips; added QuickLook fit/100% zoom and PDF/video thumbnail preview.
  - Added persistent custom Favorites (`$XDG_CONFIG_HOME/tinexus/files_favorites.json` via `atomic_write_bytes`) with add/remove/reorder controls in `FilesSidebar.qml` and `FilesContextMenu.qml`.
  - Added async unmounted removable storage scanning (`lsblk -J`) + 1-click `udisksctl mount` in `FilesSidebar.qml`, `Open With` default application persistence into `$XDG_CONFIG_HOME/mimeapps.list` (`openWithApp(..., setAsDefault)`), `Copy Path` (single & multi-select), `Open in New Window` (`Ctrl+N`), `QDir::System` support for dangling symlinks, and `rebuildColumnsData()` gating for fast `10,500`-item directory loads (`~205-278 ms`).
  - Added `test-phase5-features` gate (`15/15` test binaries passing, `QML_WARNINGS=0`).


