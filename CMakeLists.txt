cmake_minimum_required(VERSION 3.21)
project(prbell LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(LayerShellQt REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate WaylandClient Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB prbell_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM prbell_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(prbell_core STATIC ${prbell_sources})
target_include_directories(prbell_core PUBLIC src)
target_link_libraries(prbell_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_link_libraries(prbell_core PRIVATE Qt6::GuiPrivate Qt6::WaylandClient Wayland::Client)
qt6_generate_wayland_protocol_client_sources(prbell_core PRIVATE_CODE FILES
  ${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprland-focus-grab-v1.xml)
target_compile_options(prbell_core PUBLIC -Wall -Wextra)

add_executable(prbell src/main.cpp src/resources.qrc)
target_link_libraries(prbell PRIVATE prbell_core LayerShellQt::Interface)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(prbell_tests tests/prbell_tests.cpp src/resources.qrc)
target_link_libraries(prbell_tests PRIVATE prbell_core Qt6::Test)
add_test(NAME prbell_tests COMMAND prbell_tests)
set_tests_properties(prbell_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS prbell RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/prbell.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/prbell.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE protocols/hyprland-focus-grab-v1.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/prbell)

# Test the installed app's D-Bus protocol without touching the actual tray.
add_executable(tray_tests tests/tray_tests.cpp)
target_link_libraries(tray_tests PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
target_compile_options(tray_tests PRIVATE -Wall -Wextra)
add_dependencies(tray_tests prbell)
add_test(NAME tray_tests COMMAND dbus-run-session -- $<TARGET_FILE:tray_tests>)
set_tests_properties(tray_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PRBELL_PRIVATE_BUS=1")
