#include "DisplayBackend.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

// libhybris' EGL and OpenGL ES libraries, which have the names of Mesa's, are kept apart in this directory.
constexpr QLatin1StringView hybrisLibraries("/usr/lib64/hybris");

bool connectedDrmOutput(const QString &root)
{
    const QDir drm(root + QStringLiteral("/sys/class/drm"));
    const QStringList connectors = drm.entryList({QStringLiteral("card*-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &connector : connectors) {
        QFile status(drm.filePath(connector + QStringLiteral("/status")));
        if (status.open(QIODevice::ReadOnly) && status.readAll().trimmed() == "connected")
            return true;
    }
    return false;
}

bool renderNode(const QString &root)
{
    return !QDir(root + QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System).isEmpty();
}

// Android's half of the hardware composer client. It is built with the device's own Android version, so it speaks
// whichever HIDL or AIDL composer that device has.
bool composerClient(const QProcessEnvironment &environment, const QString &root)
{
    const QString path = environment.value(QStringLiteral("HYBRIS_LD_LIBRARY_PATH"),
        hybrisLibraries + QStringLiteral("/android:/system/lib64:/vendor/lib64:/odm/lib64"));
    const QStringList directories = path.split(u':', Qt::SkipEmptyParts);
    for (const QString &directory : directories)
        if (QFileInfo::exists(root + directory + QStringLiteral("/libhwc2_compat_layer.so")))
            return true;
    return false;
}

// The dynamic linker reads LD_LIBRARY_PATH only when a program starts, so the service has to set it.
bool startedWithHybris(const QProcessEnvironment &environment)
{
    return environment.value(QStringLiteral("LD_LIBRARY_PATH")).section(u':', 0, 0) == hybrisLibraries;
}

// The first input device that is touched directly, such as a touchscreen but not a touchpad.
QString touchscreen(const QString &root)
{
    const QDir input(root + QStringLiteral("/sys/class/input"));
    const QStringList events = input.entryList({QStringLiteral("event[0-9]*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &event : events) {
        QFile properties(input.filePath(event + QStringLiteral("/device/properties")));
        if (!properties.open(QIODevice::ReadOnly))
            continue;
        // Hexadecimal words, the lowest one last; INPUT_PROP_DIRECT is bit 1.
        const quint64 lowest = properties.readAll().trimmed().split(' ').last().toULongLong(nullptr, 16);
        if (lowest & 2)
            return QStringLiteral("/dev/input/") + event;
    }
    return {};
}

// The display of a Wayland session this compositor would be a window in, or an empty string.
QString parentDisplay(const QProcessEnvironment &environment)
{
    const QString display = environment.value(QStringLiteral("WAYLAND_DISPLAY"));
    if (display.isEmpty())
        return {};
    const QString path = display.startsWith(u'/')
        ? display : environment.value(QStringLiteral("XDG_RUNTIME_DIR")) + u'/' + display;
    return QFileInfo::exists(path) ? display : QString();
}

}

namespace DisplayBackend {

QString socketName(const QProcessEnvironment &environment)
{
    const QString name = environment.value(QStringLiteral("OPENWAVE_WAYLAND_SOCKET"), QStringLiteral("wayland-0"));
    // sockaddr_un holds 108 bytes, the runtime directory included.
    if (name.isEmpty() || name.size() > 64 || name.contains(u'/') || name == QLatin1String(".")
        || name == QLatin1String(".."))
        return {};
    return name;
}

Plan plan(const QProcessEnvironment &environment, const QString &root)
{
    Plan result;
    QString requested = environment.value(QStringLiteral("OPENWAVE_DISPLAY_BACKEND"));
    if (socketName(environment).isEmpty()) {
        result.error = QStringLiteral("OPENWAVE_WAYLAND_SOCKET is not a socket name");
        return result;
    }
    if (requested.isEmpty())
        return result;

    const QString parent = parentDisplay(environment);
    if (requested == QLatin1String("auto")) {
        if (!parent.isEmpty()) {
            requested = QStringLiteral("nested");
        } else if (connectedDrmOutput(root)) {
            requested = QStringLiteral("drm");
        } else if (composerClient(environment, root)) {
            requested = QStringLiteral("android");
        } else {
            // Never fall back to headless on its own: the session would look healthy on a dark screen.
            result.error = QStringLiteral("no Wayland session to nest in, no connected DRM display and no Android "
                                          "hardware composer client");
            return result;
        }
    }

    const auto set = [&result](const char *name, const QString &value) {
        result.environment.append({QString::fromLatin1(name), value});
    };
    result.name = requested;
    if (requested == QLatin1String("drm")) {
        set("QT_QPA_PLATFORM", QStringLiteral("eglfs"));
        set("QT_QPA_EGLFS_INTEGRATION", QStringLiteral("eglfs_kms"));
        return result;
    }
    if (requested == QLatin1String("android")) {
        if (!composerClient(environment, root)) {
            result.error = QStringLiteral("the android backend needs libhwc2_compat_layer.so in %1/android or in "
                                          "Android's library directories").arg(hybrisLibraries);
            return result;
        }
        if (!startedWithHybris(environment)) {
            result.error = QStringLiteral("the android backend needs the service to start with %1 first in "
                                          "LD_LIBRARY_PATH").arg(hybrisLibraries);
            return result;
        }
        set("QT_QPA_PLATFORM", QStringLiteral("hwcomposer"));
        // Talk to the device's composer service instead of loading its composer module into this process.
        set("QT_QPA_FORCE_HWC2", QStringLiteral("1"));
        // Not linux-dmabuf: Android's EGL gives no list of formats to offer clients.
        set("QT_WAYLAND_CLIENT_BUFFER_INTEGRATION", QStringLiteral("wayland-egl"));
        // The plugin reports the panel's real density, which Qt would turn into a scale made for desktops.
        if (!environment.contains(QStringLiteral("QT_ENABLE_HIGHDPI_SCALING")))
            set("QT_ENABLE_HIGHDPI_SCALING", QStringLiteral("0"));
        // Unlike eglfs, the plugin does not look for input devices itself. The keyboard reader also finds the
        // power and volume buttons.
        if (!environment.contains(QStringLiteral("QT_QPA_GENERIC_PLUGINS"))) {
            QStringList input{QStringLiteral("evdevkeyboard")};
            const QString touch = touchscreen(root);
            if (!touch.isEmpty())
                input.prepend(QStringLiteral("evdevtouch:") + touch);
            set("QT_QPA_GENERIC_PLUGINS", input.join(u','));
        }
        return result;
    }
    if (requested == QLatin1String("nested")) {
        if (parent.isEmpty()) {
            result.error = QStringLiteral("the nested backend needs a running Wayland session in WAYLAND_DISPLAY");
            return result;
        }
        if (QFileInfo(parent).fileName() == socketName(environment)) {
            if (environment.contains(QStringLiteral("OPENWAVE_WAYLAND_SOCKET"))) {
                result.error = QStringLiteral("OPENWAVE_WAYLAND_SOCKET names the parent session's socket");
                return result;
            }
            set("OPENWAVE_WAYLAND_SOCKET", QStringLiteral("wayland-openwave"));
        }
        set("QT_QPA_PLATFORM", QStringLiteral("wayland"));
    } else if (requested == QLatin1String("headless")) {
        set("QT_QPA_PLATFORM", QStringLiteral("offscreen"));
    } else {
        result.error = QStringLiteral("unknown OPENWAVE_DISPLAY_BACKEND '%1' (auto, drm, android, nested, headless)")
                           .arg(requested);
        return result;
    }
    if (requested == QLatin1String("headless") || !renderNode(root))
        set("QT_QUICK_BACKEND", QStringLiteral("software"));
    return result;
}

bool apply()
{
    const Plan chosen = plan(QProcessEnvironment::systemEnvironment());
    if (!chosen.error.isEmpty()) {
        qCritical().noquote() << "Ocean display backend:" << chosen.error;
        return false;
    }
    for (const auto &[name, value] : chosen.environment)
        qputenv(name.toLatin1().constData(), value.toLocal8Bit());
    // The dynamic linker has read it. Programs started from here must get the ordinary libraries.
    if (chosen.name == QLatin1String("android"))
        qunsetenv("LD_LIBRARY_PATH");
    if (!chosen.name.isEmpty())
        qInfo().noquote() << "Ocean display backend:" << chosen.name;
    return true;
}

}
