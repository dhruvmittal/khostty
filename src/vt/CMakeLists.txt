add_library(khostty_vt STATIC
    transport.h
    pty_manager.h
    pty_manager.cpp
    url_scanner.h
    url_scanner.cpp
    terminal_session.h
    terminal_session.cpp
)

target_include_directories(khostty_vt PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(khostty_vt PUBLIC
    PkgConfig::LIBGHOSTTY_VT
    Qt6::Core
)

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_terminal_session "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/test_terminal_session.cpp")
        target_link_libraries(test_terminal_session PRIVATE khostty_vt Qt6::Test)
        add_test(NAME test_terminal_session COMMAND test_terminal_session)
        set_tests_properties(test_terminal_session PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
