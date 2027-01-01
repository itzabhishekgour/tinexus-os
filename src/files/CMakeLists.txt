# SPDX-License-Identifier: GPL-2.0-or-later
include_directories(${CMAKE_SOURCE_DIR}/src/ui_helpers/include)
cmake_minimum_required(VERSION 3.28)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Quick
    Qml
    Svg
    DBus
    WaylandClient
    Test
)
find_package(LayerShellQt QUIET)

set(TINEXUS_FILES_COMMON_SOURCES
    FilesBridge.cpp
    FilesBridge.hpp
    DesktopLayoutStore.cpp
    DesktopLayoutStore.hpp
    FileEntryListModel.cpp
    FileEntryListModel.hpp
    TagManager.cpp
    trash_manager.cpp
    file_model.cpp
    column_view_model.cpp
    file_operations.cpp
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

add_library(tinexus_files_core STATIC
    ${TINEXUS_FILES_COMMON_SOURCES}
)
target_include_directories(tinexus_files_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)
target_link_libraries(tinexus_files_core PUBLIC
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
)

add_executable(tinexus-files
    main.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_link_libraries(tinexus-files PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::WaylandClient
)
set_target_properties(tinexus-files PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
install(TARGETS tinexus-files RUNTIME DESTINATION bin)
install(FILES data/whats-new.json DESTINATION share/tinexus/files)

add_executable(tinexus-desktop
    desktop_main.cpp
    DesktopBlurClient.cpp
    DesktopBlurClient.hpp
    DesktopMenuOverlay.cpp
    DesktopMenuOverlay.hpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_include_directories(tinexus-desktop PRIVATE
    ${CMAKE_SOURCE_DIR}/src/ipcd/include
)
target_link_libraries(tinexus-desktop PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::WaylandClient
)
if(LayerShellQt_FOUND)
    target_link_libraries(tinexus-desktop PRIVATE LayerShellQt::Interface)
    target_compile_definitions(tinexus-desktop PRIVATE TINEXUS_HAS_LAYER_SHELL)
endif()
set_target_properties(tinexus-desktop PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
install(TARGETS tinexus-desktop RUNTIME DESTINATION bin)

add_executable(test-files-live
    test_files_live.cpp
)
target_link_libraries(test-files-live PRIVATE tinexus_files_core)
set_target_properties(test-files-live PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-live COMMAND test-files-live)

# ── Sort & Tag Suite: Sort-by-column + Tag apply/persist ──────────────────
add_executable(test-files-sort-tag
    test_files_sort_tag.cpp
)
target_link_libraries(test-files-sort-tag PRIVATE tinexus_files_core)
set_target_properties(test-files-sort-tag PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-sort-tag COMMAND test-files-sort-tag)

# ── Async Engine Suite: Async Streaming File Engine & Non-Blocking GUI ─────
add_executable(test-files-async test_files_async.cpp)
target_link_libraries(test-files-async PRIVATE tinexus_files_core)
set_target_properties(test-files-async PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-async COMMAND test-files-async)

# ── Conflict Resolution Suite: Interactive Conflict Resolution & Modal Dialog ─────
add_executable(test-files-conflict test_files_conflict.cpp)
target_link_libraries(test-files-conflict PRIVATE tinexus_files_core)
set_target_properties(test-files-conflict PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-conflict COMMAND test-files-conflict)

# ── Search & Address Bar Suite: Instant Search & Interactive Address Bar ─────────────
add_executable(test-files-search test_files_search.cpp)
target_link_libraries(test-files-search PRIVATE tinexus_files_core)
set_target_properties(test-files-search PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-search COMMAND test-files-search)

# ── Multi-Tab Navigation Suite: Multi-Tab Navigation ─────────────────────────────────
add_executable(test-files-tabs test_files_tabs.cpp)
target_link_libraries(test-files-tabs PRIVATE tinexus_files_core)
set_target_properties(test-files-tabs PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-tabs COMMAND test-files-tabs)

# ── Search Filters & Batch Ops Suite: Multi-Select & Batch Operations ──────────────────────
add_executable(test-files-multiselect test_files_multiselect.cpp)
target_link_libraries(test-files-multiselect PRIVATE tinexus_files_core)
set_target_properties(test-files-multiselect PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-multiselect COMMAND test-files-multiselect)

# ── inotify Live Watcher Suite: inotify Live File Watcher ────────────────────────────
add_executable(test-files-watcher test_files_watcher.cpp)
target_link_libraries(test-files-watcher PRIVATE tinexus_files_core)
set_target_properties(test-files-watcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-watcher COMMAND test-files-watcher)

# ── Files Shortcuts Suite: Keyboard Shortcuts Verification ──────────────────────
add_executable(test-files-shortcuts test_files_shortcuts.cpp)
target_link_libraries(test-files-shortcuts PRIVATE tinexus_files_core)
set_target_properties(test-files-shortcuts PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-shortcuts COMMAND test-files-shortcuts)

# ── Data-Loss Safety Suite: Data-Loss Safety Verification ─────────────────────
add_executable(test-files-dataloss test_files_dataloss.cpp)
target_link_libraries(test-files-dataloss PRIVATE tinexus_files_core)
set_target_properties(test-files-dataloss PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-dataloss COMMAND test-files-dataloss)

# ── Model & Sorting Suite: QAbstractListModel, Sorting, View Memory, Shortcuts ──
add_executable(test-files-views-model
    test_files_views_model.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-views-model PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-views-model PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-views-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-views-model COMMAND test-files-views-model)

# ── File Operations & Undo Suite: Inline Rename, Duplicate, Undo, Clear Errors ──
add_executable(test-files-ops-undo
    test_files_ops_undo.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-ops-undo PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-ops-undo PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-ops-undo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-ops-undo COMMAND test-files-ops-undo)

# ── Drag & Drop Suite: Drag & Drop, Modifiers, Spring-Loaded, Trash & Undo ─
add_executable(test-files-dnd
    test_files_dnd.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-dnd PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILES_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-dnd PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-dnd PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-dnd COMMAND test-files-dnd)

# ── Desktop Icons Suite: Desktop Icons Layer (~/Desktop) & Bidirectional DnD ─
add_executable(test_files_desktop
    test_files_desktop.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test_files_desktop PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_DESKTOP_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/DesktopWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test_files_desktop PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test_files_desktop PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test_files_desktop COMMAND test_files_desktop)

# ── Data-Loss Regression Suite: C-1..C-7, H-1, H-2, H-3, H-4, H-18 ───────────
add_executable(test-files-dataloss-fixes
    test_files_dataloss_fixes.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-dataloss-fixes PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_COMMON_QML_DIR="${CMAKE_SOURCE_DIR}/src/common/qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-dataloss-fixes PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-dataloss-fixes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-dataloss-fixes COMMAND test-files-dataloss-fixes)

# ── Wave-2 Regression Suite: H-20, C-8, C-9, H-19, H-21, unreadable, Column View, Gallery ─
add_executable(test-files-wave2-fixes
    test_files_wave2_fixes.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-wave2-fixes PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILES_ABOUT_QML="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesAboutWindow.qml"
    TINEXUS_FILES_WHATS_NEW="${CMAKE_CURRENT_SOURCE_DIR}/data/whats-new.json"
    TINEXUS_COMMON_QML_DIR="${CMAKE_SOURCE_DIR}/src/common/qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-wave2-fixes PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-wave2-fixes PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-wave2-fixes COMMAND test-files-wave2-fixes)

# ── Search Filters & Batch Ops Suite: Filters, Permissions, Symlinks, Async Thumbs, 10k+ ───
add_executable(test-files-features
    test_files_features.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-features PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-features PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-features PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-features COMMAND test-files-features)

# ── Safety Batch 1 Suite: Per-op conflicts, injection, symlinks, rollback, FIFO ─
add_executable(test-files-safety-batch1
    test_files_safety_batch1.cpp
    AsyncThumbnailProvider.hpp
)
target_link_libraries(test-files-safety-batch1 PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Test
)
set_target_properties(test-files-safety-batch1 PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-safety-batch1 COMMAND test-files-safety-batch1)

# ── Polish Audit Suite: Path bar, Tag clear, Multi-select, Dialog nav, This Computer ─
add_executable(test-files-polish-audit
    test_files_polish_audit.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-polish-audit PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-polish-audit PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-polish-audit PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-polish-audit COMMAND test-files-polish-audit)

# ── Marquee Selection & Sidebar Suite: Real mouse drag, clip/clamp, resize, toggle, tooltips ─
add_executable(test-files-marquee-sidebar
    test_files_marquee_sidebar.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-files-marquee-sidebar PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-files-marquee-sidebar PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-files-marquee-sidebar PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-marquee-sidebar COMMAND test-files-marquee-sidebar)

# ── Archive Preflight Suite: fail-closed listing, pipe draining, 7z support ───
add_executable(test-files-archive-preflight
    test_files_archive_preflight.cpp
)
target_link_libraries(test-files-archive-preflight PRIVATE
    tinexus_files_core
    Qt6::Core
)
set_target_properties(test-files-archive-preflight PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test-files-archive-preflight COMMAND test-files-archive-preflight)



