#pragma once

#include <QList>
#include <QPair>
#include <QProcessEnvironment>
#include <QString>

// Where the compositor draws, chosen with OPENWAVE_DISPLAY_BACKEND. This only sets up Qt's platform plugin for the
// compositor's own output; clients see the same Wayland session whichever is used.
namespace DisplayBackend {

struct Plan {
    // Empty when the environment is left as it is.
    QString name;
    QList<QPair<QString, QString>> environment;
    // Set when no usable backend exists; the session must not start.
    QString error;
};

// The name of the session's socket in XDG_RUNTIME_DIR: OPENWAVE_WAYLAND_SOCKET, or wayland-0. Empty if the
// configured value is not a plain file name.
QString socketName(const QProcessEnvironment &environment);

// `root` is prefixed to /sys, /dev and library directories, for tests.
Plan plan(const QProcessEnvironment &environment, const QString &root = {});

// Applies the plan to this process, before QGuiApplication is created. False, after logging why, when the session
// cannot start.
bool apply();

// Whether phoc draws the applications' windows and this process is only its shell. After apply().
bool onPhoc();

}
