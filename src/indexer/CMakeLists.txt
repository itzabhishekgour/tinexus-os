# SPDX-License-Identifier: Apache-2.0
# Shared desktop-entry parser and RAM snapshot helpers used by tinexus-searchd and tests.
add_library(tinexus_indexer STATIC
    desktop_parser.cpp
    ram_snapshot.cpp
)

target_include_directories(tinexus_indexer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(tinexus_indexer PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
)
