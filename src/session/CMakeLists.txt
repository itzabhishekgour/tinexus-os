add_executable(tinexus-session
    main.cpp
    env_bootstrap.cpp
    autostart_parser.cpp
    session_manager.cpp
    sleep_inhibitor.cpp
)

target_include_directories(tinexus-session PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

find_package(PkgConfig QUIET)
pkg_check_modules(SYSTEMD QUIET libsystemd)

target_link_libraries(tinexus-session PRIVATE
    tinexus_common
    tinexus_warnings
    tinexus_sanitizers
    systemd
)

install(TARGETS tinexus-session RUNTIME DESTINATION bin)
