find_package(Qt6 REQUIRED COMPONENTS Test Quick WaylandClient WaylandClientPrivate GuiPrivate)
set(SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../userspace/sdk")
set(OVERLAY_DIR "${SDK_DIR}/libopenwave-overlay")
qt_add_executable(overlay-client-tests tst_overlay_client.cpp fake_permissions.cpp
    "${SDK_DIR}/libopenwave-permissions/PermissionClient.h"
    "${OVERLAY_DIR}/OverlaySurface.cpp" "${OVERLAY_DIR}/OverlaySurface.h")
qt_add_qml_module(overlay-client-tests URI OpenWave.Overlay VERSION 1.0
    SOURCES "${OVERLAY_DIR}/Overlay.cpp" "${OVERLAY_DIR}/Overlay.h")
qt6_generate_wayland_protocol_client_sources(overlay-client-tests
    FILES "${OVERLAY_DIR}/wlr-layer-shell-unstable-v1.xml")
target_compile_options(overlay-client-tests PRIVATE -include wayland-client-protocol.h)
target_include_directories(overlay-client-tests PRIVATE "${OVERLAY_DIR}" "${SDK_DIR}/libopenwave-permissions")
target_link_libraries(overlay-client-tests PRIVATE Qt6::Test Qt6::Quick Qt6::GuiPrivate Qt6::WaylandClientPrivate wayland-client)
add_test(NAME overlay-client COMMAND overlay-client-tests $<TARGET_FILE:panel-test-compositor>)
