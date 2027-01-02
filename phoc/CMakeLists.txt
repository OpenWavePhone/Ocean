# Ocean as the shell of phoc, a client of its Wayland session. A library of its own, because the shell itself is also a
# Wayland server, and the client's and the server's headers for the same protocols don't go together.
find_package(Qt6 6.10 REQUIRED COMPONENTS WaylandClient WaylandClientPrivate)
qt_add_library(ocean-phoc STATIC Clipboard.cpp Clipboard.h PhocLink.cpp PhocLink.h WindowPicture.cpp WindowPicture.h)
qt6_generate_wayland_protocol_client_sources(ocean-phoc
    FILES "${CMAKE_SYSROOT}/usr/share/wayland-protocols/staging/security-context/security-context-v1.xml"
          "${CMAKE_SYSROOT}/usr/share/wayland-protocols/staging/ext-data-control/ext-data-control-v1.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/../protocols/wlr-layer-shell-unstable-v1.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/phosh-private.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-screencopy-unstable-v1.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-output-management-unstable-v1.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/input-method-unstable-v2.xml"
          "${CMAKE_CURRENT_SOURCE_DIR}/protocols/virtual-keyboard-unstable-v1.xml")
# phosh-private hands out screencopy's frames, but its generated header doesn't declare them.
target_compile_options(ocean-phoc PRIVATE "SHELL:-include wayland-client-protocol.h"
    "SHELL:-include wayland-wlr-screencopy-unstable-v1-client-protocol.h")
target_include_directories(ocean-phoc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ocean-phoc PUBLIC Qt6::Quick PRIVATE Qt6::GuiPrivate Qt6::WaylandClient Qt6::WaylandClientPrivate)
