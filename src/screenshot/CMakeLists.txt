# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-screenshot
    main.cpp
)

target_include_directories(tinexus-screenshot PRIVATE
    ${CMAKE_SOURCE_DIR}/src/common/include
)

target_link_libraries(tinexus-screenshot PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)

install(TARGETS tinexus-screenshot RUNTIME DESTINATION bin)
