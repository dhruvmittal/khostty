cmake_minimum_required(VERSION 3.25)
project(khostty VERSION 0.1.2 LANGUAGES CXX)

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
    OpenGL
    OpenGLWidgets
    Quick
    QuickControls2
    ShaderTools
    DBus
)

find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)

find_package(KF6 6.0 REQUIRED COMPONENTS
    XmlGui
    Config
    ConfigWidgets
    ColorScheme
    CoreAddons
    I18n
    Notifications
    WidgetsAddons
    OPTIONAL_COMPONENTS
    WindowSystem
)

# Libghostty resolution:
# Requires GHOSTTY_PREFIX (provided by Nix, Arch PKGBUILD, or -DGHOSTTY_PREFIX=...).
if(NOT GHOSTTY_PREFIX AND DEFINED ENV{GHOSTTY_PREFIX})
    set(GHOSTTY_PREFIX "$ENV{GHOSTTY_PREFIX}")
endif()

if(GHOSTTY_PREFIX)
    set(GHOSTTY_INCLUDE_DIR "${GHOSTTY_PREFIX}/include")
    set(GHOSTTY_LIB_DIR "${GHOSTTY_PREFIX}/lib")
    find_library(GHOSTTY_LIBRARY
        NAMES ghostty-internal.so ghostty-internal libghostty.so ghostty
        PATHS "${GHOSTTY_LIB_DIR}"
        NO_DEFAULT_PATH
        REQUIRED
    )
    # ghostty-internal.so has SONAME libghostty.so; ensure the symlink exists for the runtime dynamic linker
    if(EXISTS "${GHOSTTY_LIB_DIR}/ghostty-internal.so" AND NOT EXISTS "${GHOSTTY_LIB_DIR}/libghostty.so")
        execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink "ghostty-internal.so" "${GHOSTTY_LIB_DIR}/libghostty.so")
    endif()
    add_library(Ghostty::Core UNKNOWN IMPORTED GLOBAL)
    set_target_properties(Ghostty::Core PROPERTIES
        IMPORTED_LOCATION "${GHOSTTY_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${GHOSTTY_INCLUDE_DIR}"
    )
else()
    message(FATAL_ERROR "GHOSTTY_PREFIX must be set (via nix develop, PKGBUILD, or -DGHOSTTY_PREFIX=/path/to/ghostty-prefix).")
endif()

add_library(khostty_lib OBJECT
    src/core/ghostty_core.cpp
    src/terminal/terminal_surface.cpp
    src/terminal/terminal_pane.cpp
    src/terminal/khostty_splitter.cpp
    src/terminal/worklane_separator.cpp
    src/terminal/worklane_view.cpp
    src/window/worklane_sidebar.cpp
    src/window/main_window.cpp
)

target_include_directories(khostty_lib PUBLIC
    src
    bridge
)

target_link_libraries(khostty_lib PUBLIC
    Ghostty::Core
    OpenGL::EGL
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    KF6::XmlGui
    KF6::ConfigCore
    KF6::ConfigWidgets
    KF6::ColorScheme
    KF6::CoreAddons
    KF6::I18n
    KF6::Notifications
    KF6::WidgetsAddons
)

if(TARGET KF6::WindowSystem)
    target_link_libraries(khostty_lib PUBLIC KF6::WindowSystem)
    target_compile_definitions(khostty_lib PUBLIC KHOSTTY_HAS_KWINDOWSYSTEM=1)
endif()

if(GHOSTTY_PREFIX)
    target_compile_definitions(khostty_lib PUBLIC GHOSTTY_PREFIX="${GHOSTTY_PREFIX}")
endif()

add_executable(khostty
    src/main.cpp
    resources/resources.qrc
)
target_link_libraries(khostty PRIVATE khostty_lib)

if(BUILD_TESTING)
    find_package(Qt6 6.5 QUIET COMPONENTS Test)
    if(Qt6Test_FOUND)
        add_executable(test_worklane tests/test_worklane.cpp)
        target_link_libraries(test_worklane PRIVATE khostty_lib Qt6::Test)
        add_test(NAME test_worklane COMMAND test_worklane)
        set_tests_properties(test_worklane PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()

foreach(_mod vt font render config model qml)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/${_mod}/CMakeLists.txt")
        add_subdirectory("src/${_mod}")
    endif()
endforeach()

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
