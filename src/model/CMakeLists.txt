add_library(khostty_model STATIC
    worklane_model.h
    worklane_model.cpp
    workspace_model.h
    workspace_model.cpp
    sidebar_model.h
    sidebar_model.cpp
)

target_include_directories(khostty_model PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(khostty_model PUBLIC
    Qt6::Core
    khostty_vt
    khostty_config
)

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_worklane_model
            "${CMAKE_SOURCE_DIR}/tests/test_worklane_model.cpp"
        )
        target_link_libraries(test_worklane_model PRIVATE
            khostty_model
            Qt6::Test
        )
        add_test(NAME test_worklane_model COMMAND test_worklane_model)
        set_tests_properties(test_worklane_model PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
    endif()
endif()
