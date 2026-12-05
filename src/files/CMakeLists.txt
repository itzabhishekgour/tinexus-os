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

add_executable(tinexus-desktop
    desktop_main.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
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

# ── Phase 1 Gate Test: Sort-by-column + Tag apply/persist ──────────────────
add_executable(test-phase1-sort-tag
    test_phase1_sort_tag.cpp
)
target_link_libraries(test-phase1-sort-tag PRIVATE tinexus_files_core)
set_target_properties(test-phase1-sort-tag PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 2A Gate Test: Async Streaming File Engine & Non-Blocking GUI ─────
add_executable(test-phase2-async test_phase2_async.cpp)
target_link_libraries(test-phase2-async PRIVATE tinexus_files_core)
set_target_properties(test-phase2-async PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 2B Gate Test: Interactive Conflict Resolution & Modal Dialog ─────
add_executable(test-phase2b-conflict test_phase2b_conflict.cpp)
target_link_libraries(test-phase2b-conflict PRIVATE tinexus_files_core)
set_target_properties(test-phase2b-conflict PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 3 Gate Test: Instant Search & Interactive Address Bar ─────────────
add_executable(test-phase3-search test_phase3_search.cpp)
target_link_libraries(test-phase3-search PRIVATE tinexus_files_core)
set_target_properties(test-phase3-search PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 4 Gate Test: Multi-Tab Navigation ─────────────────────────────────
add_executable(test-phase4-tabs test_phase4_tabs.cpp)
target_link_libraries(test-phase4-tabs PRIVATE tinexus_files_core)
set_target_properties(test-phase4-tabs PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 5 Gate Test: Multi-Select & Batch Operations ──────────────────────
add_executable(test-phase5-multiselect test_phase5_multiselect.cpp)
target_link_libraries(test-phase5-multiselect PRIVATE tinexus_files_core)
set_target_properties(test-phase5-multiselect PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 6 Gate Test: inotify Live File Watcher ────────────────────────────
add_executable(test-phase6-watcher test_phase6_watcher.cpp)
target_link_libraries(test-phase6-watcher PRIVATE tinexus_files_core)
set_target_properties(test-phase6-watcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 7 Gate Test: Keyboard Shortcuts Verification ──────────────────────
add_executable(test-phase7-shortcuts test_phase7_shortcuts.cpp)
target_link_libraries(test-phase7-shortcuts PRIVATE tinexus_files_core)
set_target_properties(test-phase7-shortcuts PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 0.5 Gate Test: Data-Loss Safety Verification ─────────────────────
add_executable(test-phase05-dataloss test_phase05_dataloss.cpp)
target_link_libraries(test-phase05-dataloss PRIVATE tinexus_files_core)
set_target_properties(test-phase05-dataloss PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 2 Upgrade Gate Test: QAbstractListModel, Sorting, View Memory, Shortcuts ──
add_executable(test-phase2-views-model
    test_phase2_views_model.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-phase2-views-model PRIVATE TINEXUS_DEV_BUILD)
target_link_libraries(test-phase2-views-model PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-phase2-views-model PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 3 Upgrade Gate Test: Inline Rename, Duplicate, Undo, Clear Errors ──
add_executable(test-phase3-ops-undo
    test_phase3_ops_undo.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-phase3-ops-undo PRIVATE TINEXUS_DEV_BUILD)
target_link_libraries(test-phase3-ops-undo PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-phase3-ops-undo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 4B Gate Test: Drag & Drop, Modifiers, Spring-Loaded, Trash & Undo ─
add_executable(test-phase4-dnd
    test_phase4_dnd.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-phase4-dnd PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILES_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-phase4-dnd PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-phase4-dnd PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 4C Gate Test: Desktop Icons Layer (~/Desktop) & Bidirectional DnD ─
add_executable(test-phase4c-desktop
    test_phase4c_desktop.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-phase4c-desktop PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_DESKTOP_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/DesktopWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-phase4c-desktop PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-phase4c-desktop PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ── Phase 5 Gate Test: Filters, Permissions, Symlinks, Async Thumbs, 10k+ ───
add_executable(test-phase5-features
    test_phase5_features.cpp
    FileIconProvider.hpp
    AsyncThumbnailProvider.hpp
)
target_compile_definitions(test-phase5-features PRIVATE
    TINEXUS_DEV_BUILD
    TINEXUS_FILES_QML_MAIN="${CMAKE_CURRENT_SOURCE_DIR}/qml/FilesWindow.qml"
    TINEXUS_FILE_ICONS_DIR="${CMAKE_SOURCE_DIR}/assets/icons/tinexus-file-icons"
)
target_link_libraries(test-phase5-features PRIVATE
    tinexus_files_core
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::Test
)
set_target_properties(test-phase5-features PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")



