# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-screenshot
    main.cpp
)

target_include_directories(tinexus-screenshot PRIVATE
    ${CMAKE_SOURCE_DIR}/src/common/include
)

find_package(PkgConfig QUIET)
pkg_check_modules(SYSTEMD QUIET libsystemd)

target_link_libraries(tinexus-screenshot PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

if(SYSTEMD_FOUND)
    target_compile_definitions(tinexus-screenshot PRIVATE TINEXUS_HAVE_SDBUS=1)
    target_include_directories(tinexus-screenshot PRIVATE ${SYSTEMD_INCLUDE_DIRS})
    target_link_libraries(tinexus-screenshot PRIVATE ${SYSTEMD_LIBRARIES})
endif()

install(TARGETS tinexus-screenshot RUNTIME DESTINATION bin)
