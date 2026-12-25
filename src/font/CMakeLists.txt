add_library(khostty_font STATIC
    font_metrics.h
    glyph_atlas.h
    glyph_atlas.cpp
    sprite_renderer.h
    sprite_renderer.cpp
    font_engine.h
    font_engine.cpp
)
set_target_properties(khostty_font PROPERTIES AUTOMOC OFF)

target_include_directories(khostty_font PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(khostty_font
    PUBLIC
        Qt6::Core
        Qt6::Gui
        PkgConfig::LIBGHOSTTY_VT
    PRIVATE
        PkgConfig::FONTCONFIG
        PkgConfig::FREETYPE
        PkgConfig::HARFBUZZ
)

if(BUILD_TESTING AND TARGET Qt6::Test)
    add_executable(test_font_engine "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/test_font_engine.cpp")
    target_link_libraries(test_font_engine PRIVATE khostty_font Qt6::Test)
    add_test(NAME test_font_engine COMMAND test_font_engine)
    set_tests_properties(test_font_engine PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
