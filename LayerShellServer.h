#pragma once
#include <QList>
#include <QMargins>
#include <QPointer>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtWaylandCompositor/QWaylandCompositorExtensionTemplate>
#include <QtWaylandCompositor/QWaylandQuickExtension>
#include <QtWaylandCompositor/QWaylandSurface>
#include "qwayland-server-wlr-layer-shell-unstable-v1.h"

class LayerSurface;

class LayerShellServer : public QWaylandCompositorExtensionTemplate<LayerShellServer>,
                         public QtWaylandServer::zwlr_layer_shell_v1
{
    Q_OBJECT
    Q_PROPERTY(QSize outputSize READ outputSize WRITE setOutputSize NOTIFY outputSizeChanged)
    Q_PROPERTY(QVariantList surfaces READ surfaces NOTIFY surfacesChanged)
    Q_PROPERTY(QStringList trustedExecutables READ trustedExecutables WRITE setTrustedExecutables NOTIFY trustedExecutablesChanged)
    Q_PROPERTY(int exclusiveTop READ exclusiveTop NOTIFY insetsChanged)
    Q_PROPERTY(int exclusiveRight READ exclusiveRight NOTIFY insetsChanged)
    Q_PROPERTY(int exclusiveBottom READ exclusiveBottom NOTIFY insetsChanged)
    Q_PROPERTY(int exclusiveLeft READ exclusiveLeft NOTIFY insetsChanged)

public:
    LayerShellServer();
    ~LayerShellServer() override;
    void initialize() override;

    QSize outputSize() const { return m_outputSize; }
    void setOutputSize(const QSize &size);
    QVariantList surfaces() const;
    QStringList trustedExecutables() const { return m_trusted; }
    void setTrustedExecutables(const QStringList &list);
    int exclusiveTop() const { return m_insets.top(); }
    int exclusiveRight() const { return m_insets.right(); }
    int exclusiveBottom() const { return m_insets.bottom(); }
    int exclusiveLeft() const { return m_insets.left(); }
    QMargins insets() const { return m_insets; }

    void surfaceChanged();
    void forget(LayerSurface *surface);

signals:
    void outputSizeChanged();
    void surfacesChanged();
    void trustedExecutablesChanged();
    void insetsChanged();

protected:
    void zwlr_layer_shell_v1_get_layer_surface(Resource *resource, uint32_t id, wl_resource *surface,
                                               wl_resource *output, uint32_t layer,
                                               const QString &nameSpace) override;
    void zwlr_layer_shell_v1_destroy(Resource *resource) override;

private:
    bool trusts(wl_client *client) const;
    void recomputeInsets();

    QSize m_outputSize;
    QStringList m_trusted;
    QList<LayerSurface *> m_surfaces;
    QMargins m_insets;
};

class LayerSurface : public QObject, public QtWaylandServer::zwlr_layer_surface_v1
{
    Q_OBJECT
    Q_PROPERTY(QWaylandSurface *surface READ surface CONSTANT)
    Q_PROPERTY(int layer READ layer NOTIFY changed)
    Q_PROPERTY(QString nameSpace READ nameSpace CONSTANT)
    Q_PROPERTY(QRect geometry READ geometry NOTIFY changed)
    Q_PROPERTY(bool mapped READ mapped NOTIFY changed)
    Q_PROPERTY(int keyboardInteractivity READ keyboardInteractivity NOTIFY changed)
    Q_PROPERTY(int exclusiveZone READ exclusiveZone NOTIFY changed)

public:
    LayerSurface(LayerShellServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id,
                 int version, uint32_t layer, const QString &nameSpace);

    QWaylandSurface *surface() const { return m_surface; }
    int layer() const { return int(m_current.layer); }
    QString nameSpace() const { return m_namespace; }
    QRect geometry() const { return m_geometry; }
    bool mapped() const { return m_mapped; }
    int keyboardInteractivity() const { return int(m_current.keyboard); }
    int exclusiveZone() const { return m_current.zone; }
    QMargins contribution() const;
    bool alive() const { return !m_denied; }

    void deny();
    void refresh();

signals:
    void changed();

protected:
    void zwlr_layer_surface_v1_set_size(Resource *resource, uint32_t width, uint32_t height) override;
    void zwlr_layer_surface_v1_set_anchor(Resource *resource, uint32_t anchor) override;
    void zwlr_layer_surface_v1_set_exclusive_zone(Resource *resource, int32_t zone) override;
    void zwlr_layer_surface_v1_set_margin(Resource *resource, int32_t top, int32_t right, int32_t bottom, int32_t left) override;
    void zwlr_layer_surface_v1_set_keyboard_interactivity(Resource *resource, uint32_t mode) override;
    void zwlr_layer_surface_v1_get_popup(Resource *resource, wl_resource *popup) override;
    void zwlr_layer_surface_v1_ack_configure(Resource *resource, uint32_t serial) override;
    void zwlr_layer_surface_v1_destroy(Resource *resource) override;
    void zwlr_layer_surface_v1_set_layer(Resource *resource, uint32_t layer) override;
    void zwlr_layer_surface_v1_set_exclusive_edge(Resource *resource, uint32_t edge) override;
    void zwlr_layer_surface_v1_destroy_resource(Resource *resource) override;

private:
    struct State {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t anchor = 0;
        int32_t zone = 0;
        QMargins margin;
        uint32_t keyboard = 0;
        uint32_t layer = 0;
        uint32_t edge = 0;
    };
    enum Stage { Initial, ConfigureSent, Acknowledged };

    void commit();
    void surfaceGone();
    QRect area() const;
    QRect place(QSize *configure) const;
    bool validate(const State &state, Resource *resource);
    void sendConfigure(const QSize &size);

    QPointer<LayerShellServer> m_server;
    QPointer<QWaylandSurface> m_surface;
    QString m_namespace;
    State m_pending;
    State m_current;
    Stage m_stage = Initial;
    bool m_committed = false;
    bool m_denied = false;
    bool m_mapped = false;
    quint32 m_serial = 0;
    QSize m_sent;
    QRect m_geometry;
};

Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(LayerShellServer)
