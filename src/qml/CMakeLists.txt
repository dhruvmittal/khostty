add_library(khostty_qml STATIC
    app_menu_watcher.h
    app_menu_watcher.cpp
    blur_helper.h
    blur_helper.cpp
    terminal_pane_item.h
    terminal_pane_item.cpp
    app_controller.h
    app_controller.cpp
    qml_types.h
    qml_types.cpp
)

qt_add_qml_module(khostty_qml
    URI Khostty
    VERSION 1.0
    NO_PLUGIN
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Khostty"
    QML_FILES
        MainWindow.qml
        WorklaneCanvas.qml
        PaneChrome.qml
        WorklaneSidebar.qml
        SearchOverlay.qml
        CommandPalette.qml
        PreferencesDialog.qml
        PasteConfirmDialog.qml
        AppContextMenu.qml
)

target_include_directories(khostty_qml PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(khostty_qml PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::DBus
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::I18n
    KF6::Notifications
    khostty_vt
    khostty_config
    khostty_model
    khostty_font
    khostty_render
)

if(TARGET KF6::WindowSystem)
    target_link_libraries(khostty_qml PUBLIC KF6::WindowSystem)
    target_compile_definitions(khostty_qml PRIVATE KHOSTTY_HAS_KWINDOWSYSTEM=1)
endif()

find_package(Qt6 6.5 QUIET COMPONENTS GuiPrivate)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
endif()
if(TARGET Qt6::GuiPrivate AND TARGET PkgConfig::WAYLAND_CLIENT)
    target_link_libraries(khostty_qml PRIVATE Qt6::GuiPrivate PkgConfig::WAYLAND_CLIENT)
    target_compile_definitions(khostty_qml PRIVATE KHOSTTY_HAS_WAYLAND_CLIENT=1)
endif()

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_qml_shell "${CMAKE_SOURCE_DIR}/tests/test_qml_shell.cpp")
        target_link_libraries(test_qml_shell PRIVATE khostty_qml Qt6::Test)
        if(TARGET KF6::WindowSystem)
            target_compile_definitions(test_qml_shell PRIVATE KHOSTTY_HAS_KWINDOWSYSTEM=1)
        endif()
        add_test(NAME test_qml_shell COMMAND test_qml_shell)
        set_tests_properties(test_qml_shell PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_CONTROLS_STYLE=Basic"
        )
    endif()
endif()
