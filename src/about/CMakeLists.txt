# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.28)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    DBus
    Gui
    Quick
    Qml
    Svg
    WaylandClient
)
find_package(Qt6 COMPONENTS Test QUIET)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

add_executable(tinexus-about
    main.cpp
    AboutBridge.cpp
    AboutBridge.hpp
    SystemProbe.hpp
)

target_include_directories(tinexus-about PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)

target_link_libraries(tinexus-about PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
    Qt6::WaylandClient
)

set_target_properties(tinexus-about PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

install(TARGETS tinexus-about RUNTIME DESTINATION bin)

add_executable(test-tinexus-about-live
    test_about_live.cpp
    AboutBridge.cpp
    AboutBridge.hpp
    SystemProbe.hpp
)

target_include_directories(test-tinexus-about-live PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)

target_link_libraries(test-tinexus-about-live PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::Svg
)
if(TARGET Qt6::Test)
    target_link_libraries(test-tinexus-about-live PRIVATE Qt6::Test)
    target_compile_definitions(test-tinexus-about-live PRIVATE HAVE_QT_TEST=1)
endif()

set_target_properties(test-tinexus-about-live PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test_tinexus_about_live COMMAND test-tinexus-about-live)

add_executable(test-about-system-probe
    ${CMAKE_SOURCE_DIR}/tests/unit/test_about_system_probe.cpp
)
target_include_directories(test-about-system-probe PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(test-about-system-probe PRIVATE
    tinexus_warnings
)
set_target_properties(test-about-system-probe PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test_about_system_probe COMMAND test-about-system-probe)

add_executable(test-gpu-info-cache
    ${CMAKE_SOURCE_DIR}/tests/unit/test_gpu_info_cache.cpp
)
target_include_directories(test-gpu-info-cache PRIVATE
    ${CMAKE_SOURCE_DIR}/src/common/include
    ${CMAKE_SOURCE_DIR}/src/ui_helpers/include
)
target_link_libraries(test-gpu-info-cache PRIVATE
    tinexus_common
    tinexus_warnings
    Qt6::Core
)
set_target_properties(test-gpu-info-cache PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_test(NAME test_gpu_info_cache COMMAND test-gpu-info-cache)
