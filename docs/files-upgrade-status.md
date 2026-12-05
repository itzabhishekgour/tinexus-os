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
