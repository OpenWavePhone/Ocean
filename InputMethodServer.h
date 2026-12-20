#pragma once
#include <QPointer>
#include <QtWaylandCompositor/QWaylandCompositorExtensionTemplate>
#include <QtWaylandCompositor/QWaylandQuickExtension>
#include <QtWaylandCompositor/QWaylandSurface>
#include "qwayland-server-input-method-unstable-v1.h"

class DropletInput;
class InputMethodContext;
class InputPanelGlobal;
class InputPanelSurface;

class InputMethodServer : public QWaylandCompositorExtensionTemplate<InputMethodServer>,
                          public QtWaylandServer::zwp_input_method_v1
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QWaylandSurface *panelSurface READ panelSurface NOTIFY panelSurfaceChanged)

public:
    InputMethodServer();
    ~InputMethodServer() override;
    void initialize() override;

    bool connected() const { return m_method != nullptr; }
    bool active() const { return m_context != nullptr; }
    QWaylandSurface *panelSurface() const { return m_panelSurface; }

    Q_INVOKABLE void publishState(qreal hue, qreal saturation, qreal width, qreal height, bool reduceMotion);
    void setPanelSurface(QWaylandSurface *surface);
    void forgetContext(InputMethodContext *context);
    void forgetPanel(InputPanelSurface *panel);
    DropletInput *input() const { return m_input; }

signals:
    void connectedChanged();
    void activeChanged();
    void panelSurfaceChanged();

protected:
    void zwp_input_method_v1_bind_resource(Resource *resource) override;
    void zwp_input_method_v1_destroy_resource(Resource *resource) override;

private:
    void synchronize();
    void activate();
    void deactivate();
    void sendState();

    DropletInput *m_input = nullptr;
    InputPanelGlobal *m_panel = nullptr;
    Resource *m_method = nullptr;
    InputMethodContext *m_context = nullptr;
    QPointer<QWaylandSurface> m_panelSurface;
    quint32 m_serial = 0;
    QObject *m_lastField = nullptr;
};

Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(InputMethodServer)
