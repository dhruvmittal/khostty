find_package(Qt6 6.5 REQUIRED COMPONENTS GuiPrivate)

add_library(khostty_render STATIC
    render_types.h
    key_map.h
    key_map.cpp
    window_rhi_context.h
    window_rhi_context.cpp
    terminal_render_node.h
    terminal_render_node.cpp
    terminal_item.h
    terminal_item.cpp
)

qt_add_shaders(khostty_render "khostty_render_shaders"
    PREFIX
        "/khostty/shaders"
    BASE
        "shaders"
    FILES
        "shaders/cell_bg.vert"
        "shaders/cell_bg.frag"
        "shaders/cell_text.vert"
        "shaders/cell_text.frag"
)

target_include_directories(khostty_render PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(khostty_render PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::GuiPrivate
    Qt6::Quick
    Qt6::ShaderTools
    khostty_vt
    khostty_font
)

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_rhi_render "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/test_rhi_render.cpp")
        target_link_libraries(test_rhi_render PRIVATE khostty_render Qt6::Test)
        add_test(NAME test_rhi_render COMMAND test_rhi_render)
        set_tests_properties(test_rhi_render PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
