// Backend selection against made-up /sys, /dev and runtime directories.
#include "../../DisplayBackend.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>

static void check(bool okay, const char *what)
{
    if (!okay) {
        std::fprintf(stderr, "FAIL %s\n", what);
        std::exit(1);
    }
}

static void put(const QString &path, const QByteArray &contents)
{
    check(QDir().mkpath(QFileInfo(path).path()), "create a directory");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size(), "write a file");
}

static QString value(const DisplayBackend::Plan &plan, const char *name)
{
    for (const auto &[key, content] : plan.environment)
        if (key == QLatin1String(name))
            return content;
    return {};
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir empty, board, phone, runtime;
    put(board.path() + "/sys/class/drm/card0-DSI-1/status", "connected\n");
    put(board.path() + "/dev/dri/renderD128", "");
    put(runtime.path() + "/wayland-0", "");

    QProcessEnvironment environment;
    environment.insert("XDG_RUNTIME_DIR", runtime.path());

    auto plan = DisplayBackend::plan(environment, board.path());
    check(plan.error.isEmpty() && plan.environment.isEmpty(), "unset leaves the environment alone");
    check(DisplayBackend::socketName(environment) == "wayland-0", "default socket name");

    environment.insert("OPENWAVE_DISPLAY_BACKEND", "auto");
    plan = DisplayBackend::plan(environment, board.path());
    check(plan.name == "drm" && value(plan, "QT_QPA_PLATFORM") == "eglfs"
          && value(plan, "QT_QPA_EGLFS_INTEGRATION") == "eglfs_kms", "a connected DRM output gives drm");

    plan = DisplayBackend::plan(environment, empty.path());
    check(!plan.error.isEmpty() && plan.environment.isEmpty(), "no display fails instead of going headless");

    put(phone.path() + "/sys/class/input/event0/device/properties", "0\n");
    put(phone.path() + "/sys/class/input/event1/device/properties", "1\n");
    put(phone.path() + "/sys/class/input/event3/device/properties", "2\n");
    put(phone.path() + "/system/lib64/libhwc2_compat_layer.so", "");
    plan = DisplayBackend::plan(environment, phone.path());
    check(!plan.error.isEmpty() && plan.environment.isEmpty(), "android is refused without libhybris in front");
    environment.insert("LD_LIBRARY_PATH", "/usr/lib64/hybris");
    plan = DisplayBackend::plan(environment, phone.path());
    check(plan.name == "android" && plan.error.isEmpty() && value(plan, "QT_QPA_PLATFORM") == "hwcomposer"
          && value(plan, "QT_QPA_FORCE_HWC2") == "1", "an Android composer client gives android");
    check(value(plan, "QT_QPA_GENERIC_PLUGINS") == "evdevtouch:/dev/input/event3,evdevkeyboard",
          "the touchscreen is found, and the buttons are read");
    environment.insert("QT_QPA_GENERIC_PLUGINS", "evdevtouch:/dev/input/event7");
    check(value(DisplayBackend::plan(environment, phone.path()), "QT_QPA_GENERIC_PLUGINS").isEmpty(),
          "a configured touchscreen is kept");
    environment.remove("QT_QPA_GENERIC_PLUGINS");
    put(phone.path() + "/sys/class/input/event3/device/properties", "0\n");
    check(value(DisplayBackend::plan(environment, phone.path()), "QT_QPA_GENERIC_PLUGINS") == "evdevkeyboard",
          "the buttons work without a touchscreen");
    put(phone.path() + "/sys/class/input/event3/device/properties", "2\n");
    environment.insert("HYBRIS_LD_LIBRARY_PATH", "/elsewhere");
    check(!DisplayBackend::plan(environment, phone.path()).error.isEmpty(), "the configured Android path is used");
    environment.remove("HYBRIS_LD_LIBRARY_PATH");
    environment.insert("OPENWAVE_DISPLAY_BACKEND", "android");
    check(!DisplayBackend::plan(environment, empty.path()).error.isEmpty(), "android without a composer client fails");
    environment.remove("LD_LIBRARY_PATH");
    environment.insert("OPENWAVE_DISPLAY_BACKEND", "auto");

    environment.insert("WAYLAND_DISPLAY", "wayland-0");
    plan = DisplayBackend::plan(environment, board.path());
    check(plan.name == "nested" && value(plan, "QT_QPA_PLATFORM") == "wayland", "a parent session gives nested");
    check(value(plan, "OPENWAVE_WAYLAND_SOCKET") == "wayland-openwave", "nested does not take the parent's socket");
    plan = DisplayBackend::plan(environment, empty.path());
    check(value(plan, "QT_QUICK_BACKEND") == "software", "no render node gives software rendering");

    environment.insert("OPENWAVE_WAYLAND_SOCKET", "wayland-0");
    check(!DisplayBackend::plan(environment, board.path()).error.isEmpty(), "an explicit clash is refused");

    environment.insert("OPENWAVE_DISPLAY_BACKEND", "phoc");
    check(!DisplayBackend::plan(environment, board.path()).error.isEmpty(), "phoc's own socket is not for applications");
    environment.insert("WAYLAND_DISPLAY", "wayland-phoc");
    check(!DisplayBackend::plan(environment, board.path()).error.isEmpty(), "phoc has to be running");
    put(runtime.path() + "/wayland-phoc", "");
    plan = DisplayBackend::plan(environment, board.path());
    check(plan.name == "phoc" && plan.error.isEmpty() && value(plan, "QT_QPA_PLATFORM") == "wayland"
          && value(plan, "QT_WAYLAND_CLIENT_BUFFER_INTEGRATION") == "wayland-egl"
          && value(plan, "OPENWAVE_WAYLAND_SOCKET").isEmpty(), "phoc draws, and applications keep their socket");

    environment.insert("OPENWAVE_WAYLAND_SOCKET", "wayland-5");
    environment.insert("OPENWAVE_DISPLAY_BACKEND", "headless");
    plan = DisplayBackend::plan(environment, board.path());
    check(value(plan, "QT_QPA_PLATFORM") == "offscreen" && value(plan, "QT_QUICK_BACKEND") == "software", "headless");
    check(DisplayBackend::socketName(environment) == "wayland-5", "configured socket name");

    environment.insert("OPENWAVE_DISPLAY_BACKEND", "hwcomposer");
    check(!DisplayBackend::plan(environment, board.path()).error.isEmpty(), "unknown backend is refused");
    environment.remove("OPENWAVE_DISPLAY_BACKEND");
    for (const char *bad : {"", ".", "..", "a/b"}) {
        environment.insert("OPENWAVE_WAYLAND_SOCKET", bad);
        check(DisplayBackend::socketName(environment).isEmpty(), "bad socket name");
        check(!DisplayBackend::plan(environment, board.path()).error.isEmpty(), "bad socket name is refused");
    }
    std::puts("PASS display backend selection");
    return 0;
}
