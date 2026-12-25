cmake_minimum_required(VERSION 3.25)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

project(khostty VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(ECM 6.0.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECMakeSettings)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBGHOSTTY_VT REQUIRED IMPORTED_TARGET GLOBAL libghostty-vt)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET GLOBAL fontconfig)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET GLOBAL freetype2)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET GLOBAL harfbuzz)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Quick
    QuickControls2
    ShaderTools
    DBus
)

find_package(KF6 6.0 REQUIRED COMPONENTS
    Config
    ColorScheme
    CoreAddons
    I18n
    Notifications
    OPTIONAL_COMPONENTS
    WindowSystem
)

foreach(_mod vt font render config model qml)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/${_mod}/CMakeLists.txt")
        add_subdirectory("src/${_mod}")
    endif()
endforeach()

add_executable(khostty
    src/main.cpp
)

target_link_libraries(khostty PRIVATE
    khostty_qml
    khostty_render
    khostty_font
    khostty_model
    khostty_config
    khostty_vt
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Quick
    Qt6::QuickControls2
    KF6::CoreAddons
    KF6::I18n
)

if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/bench/bench_perf_power.cpp")
    add_executable(bench_perf_power
        tests/bench/bench_perf_power.cpp
    )
    target_link_libraries(bench_perf_power PRIVATE
        khostty_qml
        khostty_render
        khostty_font
        khostty_model
        khostty_config
        khostty_vt
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Quick
        Qt6::QuickControls2
        KF6::ConfigCore
        KF6::CoreAddons
        KF6::I18n
    )
endif()

include(GNUInstallDirs)
install(TARGETS khostty RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dist/linux/com.github.khostty.desktop")
    install(FILES "dist/linux/com.github.khostty.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dist/linux/com.github.khostty.notifyrc")
    install(FILES "dist/linux/com.github.khostty.notifyrc"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/knotifications6")
endif()
