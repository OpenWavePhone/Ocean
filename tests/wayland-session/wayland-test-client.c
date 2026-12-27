/*
 * A plain Wayland client, using only libwayland-client and xdg-shell, for checking a compositor.
 *
 *   wayland-test-client globals         list and verify the required globals
 *   wayland-test-client window [N]      show a shared-memory window and animate it for N frames (default 30)
 *   wayland-test-client hold            show a window, print input events until killed or the connection ends
 *   wayland-test-client fullscreen      like hold, but fullscreen until the first click
 *   wayland-test-client bad-pool        create an empty shm pool; a protocol error must end only this client
 *   wayland-test-client bad-buffer      create a buffer that does not fit its pool; likewise
 *
 * Every result is a line on stdout, so that a test can follow along. Exit status 0 means success.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

struct buffer {
    struct wl_buffer *buffer;
    uint32_t *pixels;
    int busy;
    int releases;
};

static struct {
    struct wl_display *display;
    struct wl_compositor *compositor;
    struct wl_subcompositor *subcompositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_output *output;
    struct xdg_wm_base *wm_base;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    struct wl_touch *touch;
    struct wl_surface *surface;
    struct xdg_toplevel *toplevel;
    struct buffer buffers[2];
    int width, height, pending_width, pending_height;
    int configured, closed, frame_done, frames, fullscreen;
} client;

static void report(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void report(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    putchar('\n');
    fflush(stdout);
}

static void fail(const char *what)
{
    report("FAIL %s", what);
    exit(1);
}

/* ---- globals ---- */

static void ping(void *data, struct xdg_wm_base *base, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(base, serial);
}
static const struct xdg_wm_base_listener wm_base_listener = {ping};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities);
static void seat_name(void *data, struct wl_seat *seat, const char *name)
{
    (void)data;
    (void)seat;
    (void)name;
}
static const struct wl_seat_listener seat_listener = {seat_capabilities, seat_name};

static void output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y, int32_t width_mm,
                            int32_t height_mm, int32_t subpixel, const char *make, const char *model,
                            int32_t transform)
{
    (void)data; (void)output; (void)x; (void)y; (void)subpixel; (void)make; (void)model;
    report("output-geometry physical=%dx%d transform=%d", width_mm, height_mm, transform);
}
static void output_mode(void *data, struct wl_output *output, uint32_t flags, int32_t width, int32_t height,
                        int32_t refresh)
{
    (void)data; (void)output;
    if (flags & WL_OUTPUT_MODE_CURRENT) report("output-mode %dx%d refresh=%d", width, height, refresh);
}
static void output_done(void *data, struct wl_output *output) { (void)data; (void)output; }
static void output_scale(void *data, struct wl_output *output, int32_t factor)
{
    (void)data; (void)output;
    report("output-scale %d", factor);
}
static void output_name(void *data, struct wl_output *output, const char *name)
{
    (void)data; (void)output; (void)name;
}
static const struct wl_output_listener output_listener = {
    output_geometry, output_mode, output_done, output_scale, output_name, output_name};

static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    (void)data;
    report("global %s %u", interface, version);
    if (!strcmp(interface, wl_compositor_interface.name)) {
        client.compositor = wl_registry_bind(registry, name, &wl_compositor_interface, version < 4 ? version : 4);
    } else if (!strcmp(interface, wl_subcompositor_interface.name)) {
        client.subcompositor = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
    } else if (!strcmp(interface, wl_shm_interface.name)) {
        client.shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, wl_seat_interface.name)) {
        client.seat = wl_registry_bind(registry, name, &wl_seat_interface, version < 5 ? version : 5);
        wl_seat_add_listener(client.seat, &seat_listener, NULL);
    } else if (!strcmp(interface, wl_output_interface.name)) {
        client.output = wl_registry_bind(registry, name, &wl_output_interface, version < 2 ? version : 2);
        wl_output_add_listener(client.output, &output_listener, NULL);
    } else if (!strcmp(interface, xdg_wm_base_interface.name)) {
        client.wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(client.wm_base, &wm_base_listener, NULL);
    }
}
static void global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    (void)data; (void)registry; (void)name;
}
static const struct wl_registry_listener registry_listener = {global, global_remove};

/* ---- input ---- */

static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x,
                          wl_fixed_t y)
{
    (void)d; (void)p; (void)serial; (void)s;
    report("pointer-enter %d %d", wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s)
{
    (void)d; (void)p; (void)serial; (void)s;
    report("pointer-leave");
}
static void pointer_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
    (void)d; (void)p; (void)time;
    report("pointer-motion %d %d", wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void pointer_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button,
                           uint32_t state)
{
    (void)d; (void)p; (void)serial; (void)time;
    report("pointer-button %u %u", button, state);
    if (client.fullscreen && state == WL_POINTER_BUTTON_STATE_RELEASED) {
        client.fullscreen = 0;
        xdg_toplevel_unset_fullscreen(client.toplevel);
    }
}
static void pointer_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value)
{
    (void)d; (void)p; (void)time; (void)axis; (void)value;
}
static void pointer_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void pointer_axis_source(void *d, struct wl_pointer *p, uint32_t source) { (void)d; (void)p; (void)source; }
static void pointer_axis_stop(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis)
{
    (void)d; (void)p; (void)time; (void)axis;
}
static void pointer_axis_discrete(void *d, struct wl_pointer *p, uint32_t axis, int32_t discrete)
{
    (void)d; (void)p; (void)axis; (void)discrete;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave, .motion = pointer_motion, .button = pointer_button,
    .axis = pointer_axis, .frame = pointer_frame, .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop, .axis_discrete = pointer_axis_discrete};

static void keyboard_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size)
{
    (void)d; (void)k;
    close(fd);
    report("keyboard-keymap format=%u size=%u", format, size);
}
static void keyboard_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s,
                           struct wl_array *keys)
{
    (void)d; (void)k; (void)serial; (void)s; (void)keys;
    report("keyboard-enter");
}
static void keyboard_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s)
{
    (void)d; (void)k; (void)serial; (void)s;
    report("keyboard-leave");
}
static void keyboard_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t key,
                         uint32_t state)
{
    (void)d; (void)k; (void)serial; (void)time;
    report("keyboard-key %u %u", key, state);
}
static void keyboard_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t depressed,
                               uint32_t latched, uint32_t locked, uint32_t group)
{
    (void)d; (void)k; (void)serial; (void)depressed; (void)latched; (void)locked; (void)group;
}
static void keyboard_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay)
{
    (void)d; (void)k; (void)rate; (void)delay;
}
static const struct wl_keyboard_listener keyboard_listener = {
    keyboard_keymap, keyboard_enter, keyboard_leave, keyboard_key, keyboard_modifiers, keyboard_repeat};

static void touch_down(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, struct wl_surface *s,
                       int32_t id, wl_fixed_t x, wl_fixed_t y)
{
    (void)d; (void)t; (void)serial; (void)time; (void)s;
    report("touch-down %d %d %d", id, wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void touch_up(void *d, struct wl_touch *t, uint32_t serial, uint32_t time, int32_t id)
{
    (void)d; (void)t; (void)serial; (void)time;
    report("touch-up %d", id);
}
static void touch_motion(void *d, struct wl_touch *t, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y)
{
    (void)d; (void)t; (void)time;
    report("touch-motion %d %d %d", id, wl_fixed_to_int(x), wl_fixed_to_int(y));
}
static void touch_frame(void *d, struct wl_touch *t) { (void)d; (void)t; }
static void touch_cancel(void *d, struct wl_touch *t) { (void)d; (void)t; report("touch-cancel"); }
static const struct wl_touch_listener touch_listener = {
    .down = touch_down, .up = touch_up, .motion = touch_motion, .frame = touch_frame, .cancel = touch_cancel};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities)
{
    (void)data;
    report("seat pointer=%d keyboard=%d touch=%d", !!(capabilities & WL_SEAT_CAPABILITY_POINTER),
           !!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD), !!(capabilities & WL_SEAT_CAPABILITY_TOUCH));
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && !client.pointer) {
        client.pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(client.pointer, &pointer_listener, NULL);
    }
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && !client.keyboard) {
        client.keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(client.keyboard, &keyboard_listener, NULL);
    }
    if ((capabilities & WL_SEAT_CAPABILITY_TOUCH) && !client.touch) {
        client.touch = wl_seat_get_touch(seat);
        wl_touch_add_listener(client.touch, &touch_listener, NULL);
    }
}

/* ---- window ---- */

static void buffer_release(void *data, struct wl_buffer *wl_buffer)
{
    (void)wl_buffer;
    struct buffer *buffer = data;
    buffer->busy = 0;
    buffer->releases++;
}
static const struct wl_buffer_listener buffer_listener = {buffer_release};

static int shm_file(size_t size)
{
    int fd = memfd_create("wayland-test-client", MFD_CLOEXEC);
    if (fd >= 0 && ftruncate(fd, (off_t)size)) {
        close(fd);
        fd = -1;
    }
    return fd;
}

static void destroy_buffers(void)
{
    for (int i = 0; i < 2; ++i) {
        struct buffer *buffer = &client.buffers[i];
        if (buffer->buffer) {
            wl_buffer_destroy(buffer->buffer);
            munmap(buffer->pixels, (size_t)client.width * client.height * 4);
        }
        memset(buffer, 0, sizeof *buffer);
    }
}

static void create_buffers(int width, int height)
{
    destroy_buffers();
    client.width = width;
    client.height = height;
    const size_t size = (size_t)width * height * 4;
    for (int i = 0; i < 2; ++i) {
        const int fd = shm_file(size);
        if (fd < 0) fail("cannot create shared memory");
        void *pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (pixels == MAP_FAILED) fail("cannot map shared memory");
        struct wl_shm_pool *pool = wl_shm_create_pool(client.shm, fd, (int32_t)size);
        client.buffers[i].buffer =
            wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, WL_SHM_FORMAT_XRGB8888);
        client.buffers[i].pixels = pixels;
        wl_buffer_add_listener(client.buffers[i].buffer, &buffer_listener, &client.buffers[i]);
        wl_shm_pool_destroy(pool);
        close(fd);
    }
}

static void surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    (void)data;
    xdg_surface_ack_configure(surface, serial);
    client.configured = 1;
}
static const struct xdg_surface_listener surface_listener = {surface_configure};

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height,
                               struct wl_array *states)
{
    (void)data; (void)toplevel;
    int maximized = 0, activated = 0, fullscreen = 0;
    uint32_t *state;
    wl_array_for_each(state, states) {
        maximized |= *state == XDG_TOPLEVEL_STATE_MAXIMIZED;
        activated |= *state == XDG_TOPLEVEL_STATE_ACTIVATED;
        fullscreen |= *state == XDG_TOPLEVEL_STATE_FULLSCREEN;
    }
    report("configure %dx%d maximized=%d fullscreen=%d activated=%d", width, height, maximized, fullscreen,
           activated);
    client.pending_width = width;
    client.pending_height = height;
}
static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
    (void)data; (void)toplevel;
    report("close");
    client.closed = 1;
}
static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close};

static void frame_done(void *data, struct wl_callback *callback, uint32_t time);
static const struct wl_callback_listener frame_listener = {frame_done};
static void frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
    (void)data; (void)time;
    wl_callback_destroy(callback);
    client.frame_done = 1;
    client.frames++;
}

static void draw(uint32_t colour)
{
    const int width = client.pending_width > 0 ? client.pending_width : 320;
    const int height = client.pending_height > 0 ? client.pending_height : 480;
    if (width != client.width || height != client.height) create_buffers(width, height);
    struct buffer *buffer = client.buffers[0].busy ? &client.buffers[1] : &client.buffers[0];
    if (buffer->busy) return; /* Wait for a release. */
    for (size_t i = 0; i < (size_t)width * height; ++i) buffer->pixels[i] = colour;
    client.frame_done = 0;
    wl_callback_add_listener(wl_surface_frame(client.surface), &frame_listener, NULL);
    wl_surface_attach(client.surface, buffer->buffer, 0, 0);
    wl_surface_damage(client.surface, 0, 0, width, height);
    wl_surface_commit(client.surface);
    buffer->busy = 1;
}

static int64_t now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* Dispatch until *flag is set. Returns 0 on success, 1 on timeout, -1 when the connection failed. */
static int wait_for(const int *flag, int timeout_ms)
{
    const int64_t deadline = now_ms() + timeout_ms;
    while (!*flag) {
        if (wl_display_dispatch_pending(client.display) < 0) return -1;
        if (*flag) break;
        if (wl_display_flush(client.display) < 0 && errno != EAGAIN) return -1;
        const int64_t left = deadline - now_ms();
        if (left <= 0) return 1;
        struct pollfd wait = {wl_display_get_fd(client.display), POLLIN, 0};
        if (poll(&wait, 1, (int)left) <= 0) continue;
        if (wl_display_dispatch(client.display) < 0) return -1;
    }
    return 0;
}

static struct xdg_surface *open_window(const char *title)
{
    client.surface = wl_compositor_create_surface(client.compositor);
    struct xdg_surface *surface = xdg_wm_base_get_xdg_surface(client.wm_base, client.surface);
    xdg_surface_add_listener(surface, &surface_listener, NULL);
    struct xdg_toplevel *toplevel = client.toplevel = xdg_surface_get_toplevel(surface);
    xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
    xdg_toplevel_set_title(toplevel, title);
    xdg_toplevel_set_app_id(toplevel, "org.openwave.qa.wayland-test-client");
    wl_surface_commit(client.surface);
    if (wait_for(&client.configured, 30000)) fail("no configure event");
    report("configured");
    return surface;
}

static int expect_protocol_error(void)
{
    if (wl_display_roundtrip(client.display) >= 0) fail("the compositor accepted an invalid request");
    const struct wl_interface *interface = NULL;
    uint32_t object = 0;
    const int error = wl_display_get_error(client.display);
    const uint32_t code = error == EPROTO ? wl_display_get_protocol_error(client.display, &interface, &object) : 0;
    report("protocol-error errno=%d interface=%s code=%u", error, interface ? interface->name : "-", code);
    return error == EPROTO ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "globals";
    client.display = wl_display_connect(NULL);
    if (!client.display) fail("cannot connect to the Wayland display");
    report("connected");
    struct wl_registry *registry = wl_display_get_registry(client.display);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    if (wl_display_roundtrip(client.display) < 0 || wl_display_roundtrip(client.display) < 0) fail("roundtrip");
    if (!client.compositor || !client.subcompositor || !client.shm || !client.seat || !client.output
        || !client.wm_base)
        fail("a required global is missing");
    report("globals-ok");
    if (!strcmp(mode, "globals")) {
        wl_display_disconnect(client.display);
        return 0;
    }
    if (!strcmp(mode, "bad-pool")) {
        const int fd = shm_file(4096);
        wl_shm_create_pool(client.shm, fd, 0);
        return expect_protocol_error();
    }
    if (!strcmp(mode, "bad-buffer")) {
        const int fd = shm_file(4096);
        struct wl_shm_pool *pool = wl_shm_create_pool(client.shm, fd, 4096);
        wl_shm_pool_create_buffer(pool, 0, 4096, 4096, 16384, WL_SHM_FORMAT_XRGB8888);
        return expect_protocol_error();
    }

    const int fullscreen = !strcmp(mode, "fullscreen");
    const int hold = fullscreen || !strcmp(mode, "hold");
    if (!hold && strcmp(mode, "window")) fail("unknown mode");
    const int frames = argc > 2 ? atoi(argv[2]) : 30;
    struct xdg_surface *surface = open_window(hold ? "hold" : "window");
    draw(0xff2060c0);
    if (hold) {
        if (fullscreen) xdg_toplevel_set_fullscreen(client.toplevel, NULL);
        client.fullscreen = fullscreen;
        if (wait_for(&client.frame_done, 30000)) fail("no frame callback for the first buffer");
        report("presented %dx%d", client.width, client.height);
        while (!client.closed) {
            if (client.frame_done && (client.pending_width != client.width || client.pending_height != client.height)) {
                draw(0xff2060c0);
                report("resized %dx%d", client.width, client.height);
            }
            const int result = wait_for(&client.closed, 200);
            if (result < 0) {
                report("disconnected");
                return 0;
            }
        }
        return 0;
    }
    for (int i = 0; i < frames; ++i) {
        if (wait_for(&client.frame_done, 30000)) fail("no frame callback");
        draw(i & 1 ? 0xff2060c0 : 0xff20c060);
    }
    if (wait_for(&client.frame_done, 30000)) fail("no final frame callback");
    wl_display_roundtrip(client.display);
    const int releases = client.buffers[0].releases + client.buffers[1].releases;
    report("frames %d releases %d size %dx%d", client.frames, releases, client.width, client.height);
    if (releases < frames / 2) fail("buffers were not released");

    /* A subsurface, then destruction in the order the protocol asks for. */
    struct wl_surface *child = wl_compositor_create_surface(client.compositor);
    struct wl_subsurface *subsurface = wl_subcompositor_get_subsurface(client.subcompositor, child, client.surface);
    wl_subsurface_destroy(subsurface);
    wl_surface_destroy(child);
    xdg_toplevel_destroy(client.toplevel);
    xdg_surface_destroy(surface);
    wl_surface_destroy(client.surface);
    destroy_buffers();
    if (wl_display_roundtrip(client.display) < 0) fail("destroying the surface failed");
    report("destroyed");
    wl_display_disconnect(client.display);
    return 0;
}
