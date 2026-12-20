#include "LayerShellServer.h"
#include <QGuiApplication>
#include <QSocketNotifier>
#include <QTextStream>
#include <QtWaylandCompositor/QWaylandCompositor>
#include <QtWaylandCompositor/QWaylandXdgShell>
#include <cstdio>
#include <unistd.h>

static void report(const QString &line)
{
    std::fputs(qPrintable(line + QLatin1Char('\n')), stdout);
    std::fflush(stdout);
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QWaylandCompositor compositor;
    compositor.setSocketName(app.arguments().value(1).toUtf8());
    LayerShellServer server;
    server.setExtensionContainer(&compositor);
    QWaylandXdgShell shell(&compositor);
    compositor.create();
    server.initialize();
    server.setOutputSize(QSize(768, 1366));
    server.setPanelArea(QRect(12, 78, 744, 1232));
    server.setAcceptsPanels(true);

    bool refuse = false;
    QObject::connect(&compositor, &QWaylandCompositor::surfaceCreated, &app, [](QWaylandSurface *surface) {
        QObject::connect(surface, &QWaylandSurface::redraw, surface, [surface] {
            surface->frameStarted();
            surface->sendFrameCallbacks();
        });
    });
    QObject::connect(&server, &LayerShellServer::panelRequested, &app, [&refuse](LayerSurface *panel, int) {
        QMetaObject::invokeMethod(panel, [panel, refuse] {
            if (refuse)
                panel->refuse();
            else
                panel->admit(QStringLiteral("com.example.timer"), 1);
        }, Qt::QueuedConnection);
    });
    const auto describe = [&server] {
        const QVariantList panels = server.panels();
        QString line = QStringLiteral("panels %1").arg(panels.size());
        for (const QVariant &value : panels) {
            const auto *panel = qobject_cast<LayerSurface *>(value.value<QObject *>());
            const QRect box = panel->geometry();
            line += QStringLiteral(" %1,%2,%3,%4,%5").arg(box.x()).arg(box.y()).arg(box.width())
                        .arg(box.height()).arg(panel->mapped() ? 1 : 0);
        }
        return line;
    };

    QByteArray pending;
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char buffer[256];
        const ssize_t length = ::read(STDIN_FILENO, buffer, sizeof(buffer));
        if (length <= 0) {
            app.quit();
            return;
        }
        pending.append(buffer, length);
        for (int end = pending.indexOf('\n'); end >= 0; end = pending.indexOf('\n')) {
            const QByteArray command = pending.left(end);
            pending.remove(0, end + 1);
            if (command == "refuse")
                refuse = true;
            else if (command == "allow")
                refuse = false;
            else if (command == "dismiss" && !server.panels().isEmpty())
                qobject_cast<LayerSurface *>(server.panels().first().value<QObject *>())->dismiss();
            report(describe());
        }
    });
    report(QStringLiteral("ready"));
    return app.exec();
}
