add_library(khostty_config STATIC
    khostty_config.h
    khostty_config.cpp
    color_scheme.h
    color_scheme.cpp
    action_registry.h
    action_registry.cpp
)

target_include_directories(khostty_config PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(khostty_config PUBLIC
    Qt6::Core
    Qt6::Gui
    KF6::ConfigCore
    KF6::ColorScheme
    KF6::I18n
)

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_config_actions
            "${CMAKE_SOURCE_DIR}/tests/test_config_actions.cpp"
        )
        target_link_libraries(test_config_actions PRIVATE
            khostty_config
            Qt6::Test
        )
        add_test(NAME test_config_actions COMMAND test_config_actions)
        set_tests_properties(test_config_actions PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
    endif()
endif()
