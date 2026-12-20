cmake_minimum_required(VERSION 3.21)
project(PanelSurfaceTests LANGUAGES C CXX)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 REQUIRED COMPONENTS Test WaylandCompositor)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(PROTOCOL "${CMAKE_CURRENT_SOURCE_DIR}/../../protocols/wlr-layer-shell-unstable-v1.xml")
set(CLIENT_HEADER "${CMAKE_CURRENT_BINARY_DIR}/layer-shell-client.h")
add_custom_command(OUTPUT "${CLIENT_HEADER}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${PROTOCOL}" "${CLIENT_HEADER}"
    DEPENDS "${PROTOCOL}" VERBATIM)
add_library(panel-server STATIC ../../LayerShellServer.cpp ../../LayerShellServer.h)
target_include_directories(panel-server PUBLIC ../.. "${CMAKE_CURRENT_BINARY_DIR}")
qt6_generate_wayland_protocol_server_sources(panel-server FILES "${PROTOCOL}")
target_link_libraries(panel-server PUBLIC Qt6::WaylandCompositor wayland-server)

add_executable(panel-surface-tests tst_panels.cpp "${CLIENT_HEADER}")
target_link_libraries(panel-surface-tests PRIVATE panel-server Qt6::Test wayland-client)

add_executable(panel-test-compositor panel_compositor.cpp)
target_link_libraries(panel-test-compositor PRIVATE panel-server)

enable_testing()
add_subdirectory(client)
add_test(NAME panel-surfaces COMMAND panel-surface-tests)
