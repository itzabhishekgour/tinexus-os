# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(tinexusctl
    main.cpp
)

target_link_libraries(tinexusctl PRIVATE
    tinexus_warnings
    tinexus_sanitizers
)

install(TARGETS tinexusctl
    RUNTIME DESTINATION bin
)
