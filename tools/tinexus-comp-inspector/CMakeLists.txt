# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexus-comp-inspector
    main.cpp
)

target_link_libraries(tinexus-comp-inspector PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

install(TARGETS tinexus-comp-inspector
    RUNTIME DESTINATION bin
)
