# SPDX-License-Identifier: GPL-2.0-or-later
find_package(Qt6 REQUIRED COMPONENTS
    Core
    DBus
    Gui
    Quick
    Qml
)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(VTERM QUIET IMPORTED_TARGET vterm)
endif()

if(VTERM_FOUND)
    message(STATUS "tinexus-terminal: Found system libvterm via pkg-config")
else()
    message(STATUS "tinexus-terminal: libvterm not found on system, falling back to pinned FetchContent (v0.3.3)...")
    include(FetchContent)
    FetchContent_Declare(
        vterm
        GIT_REPOSITORY https://github.com/neovim/libvterm.git
        GIT_TAG v0.3.3
        GIT_SHALLOW TRUE
    )
    FetchContent_Populate(vterm)

    set(VTERM_SOURCES
        "${vterm_SOURCE_DIR}/src/encoding.c"
        "${vterm_SOURCE_DIR}/src/keyboard.c"
        "${vterm_SOURCE_DIR}/src/mouse.c"
        "${vterm_SOURCE_DIR}/src/parser.c"
        "${vterm_SOURCE_DIR}/src/pen.c"
        "${vterm_SOURCE_DIR}/src/rect.c"
        "${vterm_SOURCE_DIR}/src/screen.c"
        "${vterm_SOURCE_DIR}/src/state.c"
        "${vterm_SOURCE_DIR}/src/unicode.c"
        "${vterm_SOURCE_DIR}/src/vterm.c"
    )
    add_library(vterm STATIC ${VTERM_SOURCES})
    target_include_directories(vterm SYSTEM PUBLIC "${vterm_SOURCE_DIR}/include")

    # Needs -std=c99
    set_target_properties(vterm PROPERTIES C_STANDARD 99)
endif()

add_executable(tinexus-terminal
    main.cpp
    pty_process.cpp
    TerminalEmulator.cpp
    TerminalBridge.cpp
    TerminalBridge.hpp
    TerminalCanvas.cpp
    TerminalCanvas.hpp
)

target_include_directories(tinexus-terminal PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(tinexus-terminal PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
)

if(VTERM_FOUND)
    target_link_libraries(tinexus-terminal PRIVATE PkgConfig::VTERM)
else()
    target_link_libraries(tinexus-terminal PRIVATE vterm)
endif()

install(TARGETS tinexus-terminal RUNTIME DESTINATION bin)

add_executable(test-terminal-pty-e2e
    ${CMAKE_SOURCE_DIR}/tools/test_terminal_pty_e2e.cpp
    pty_process.cpp
    TerminalEmulator.cpp
)
target_include_directories(test-terminal-pty-e2e PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(test-terminal-pty-e2e PRIVATE
    tinexus-sdk
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)
if(VTERM_FOUND)
    target_link_libraries(test-terminal-pty-e2e PRIVATE PkgConfig::VTERM)
else()
    target_link_libraries(test-terminal-pty-e2e PRIVATE vterm)
endif()

add_executable(unit_test_terminal_emulator
    test_terminal_emulator.cpp
    TerminalEmulator.cpp
    pty_process.cpp
)
target_include_directories(unit_test_terminal_emulator PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(unit_test_terminal_emulator PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)
if(VTERM_FOUND)
    target_link_libraries(unit_test_terminal_emulator PRIVATE PkgConfig::VTERM)
else()
    target_link_libraries(unit_test_terminal_emulator PRIVATE vterm)
endif()
set_target_properties(unit_test_terminal_emulator PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME unit_test_terminal_emulator COMMAND unit_test_terminal_emulator)
