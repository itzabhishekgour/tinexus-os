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
    message(STATUS "tinexus-terminal: libvterm not found on system, falling back to FetchContent...")
    include(FetchContent)
    FetchContent_Declare(
        vterm
        GIT_REPOSITORY https://github.com/neovim/libvterm.git
        GIT_TAG nvim
    )
    FetchContent_Populate(vterm)
    
    file(GLOB VTERM_SOURCES "${vterm_SOURCE_DIR}/src/*.c")
    add_library(vterm STATIC ${VTERM_SOURCES})
    target_include_directories(vterm PUBLIC "${vterm_SOURCE_DIR}/include")
    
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
