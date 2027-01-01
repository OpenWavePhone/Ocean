#pragma once
#include <QHash>
#include <QList>
#include <QMargins>
#include <QPoint>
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
    Q_PROPERTY(QVariantList panels READ panels NOTIFY panelsChanged)
    Q_PROPERTY(QRect panelArea READ panelArea WRITE setPanelArea NOTIFY panelAreaChanged)
    Q_PROPERTY(bool acceptsPanels READ acceptsPanels WRITE setAcceptsPanels NOTIFY acceptsPanelsChanged)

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
    QVariantList panels() const;
    QRect panelArea() const { return m_panelArea; }
    void setPanelArea(const QRect &area);
    bool acceptsPanels() const { return m_acceptsPanels; }
    void setAcceptsPanels(bool accepts);

    void surfaceChanged();
    void forget(LayerSurface *surface);
    void admitted(LayerSurface *surface);
    void remember(const QString &key, const QPoint &position) { m_positions.insert(key, position); }

signals:
    void outputSizeChanged();
    void surfacesChanged();
    void trustedExecutablesChanged();
    void insetsChanged();
    void panelsChanged();
    void panelAreaChanged();
    void acceptsPanelsChanged();
    void panelRequested(LayerSurface *panel, int processId);

protected:
    void zwlr_layer_shell_v1_get_layer_surface(Resource *resource, uint32_t id, wl_resource *surface,
                                               wl_resource *output, uint32_t layer,
                                               const QString &nameSpace) override;
    void zwlr_layer_shell_v1_destroy(Resource *resource) override;

private:
    bool trusts(wl_client *client) const;
    void recomputeInsets();
    void refreshAll();

    QSize m_outputSize;
    QStringList m_trusted;
    QList<LayerSurface *> m_surfaces;
    QList<LayerSurface *> m_waiting;
    QList<LayerSurface *> m_panels;
    QHash<QString, QPoint> m_positions;
    QMargins m_insets;
    QRect m_panelArea;
    bool m_acceptsPanels = false;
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
    Q_PROPERTY(bool panel READ isPanel CONSTANT)
    Q_PROPERTY(QString owner READ owner NOTIFY changed)
    Q_PROPERTY(int scale READ scale NOTIFY changed)

public:
    LayerSurface(LayerShellServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id,
                 int version, uint32_t layer, const QString &nameSpace);

    QWaylandSurface *surface() const { return m_surface; }
    int layer() const { return int(m_current.layer); }
    QString nameSpace() const { return m_namespace; }
    QRect geometry() const { return m_geometry; }
    bool mapped() const { return m_mapped; }
    int keyboardInteractivity() const { return m_panel ? 0 : int(m_current.keyboard); }
    int exclusiveZone() const { return m_current.zone; }
    QMargins contribution() const;
    bool alive() const { return !m_denied; }

    void deny();
    void refresh();

    bool isPanel() const { return m_panel; }
    QString owner() const { return m_owner; }
    int scale() const { return m_scale; }
    wl_client *peer() const { return m_client; }
    void hold();
    Q_INVOKABLE void admit(const QString &owner, int scale);
    Q_INVOKABLE void refuse();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void moveTo(qreal x, qreal y);
    void restore(const QPoint &position);
    QString positionKey() const { return m_owner + QLatin1Char('\n') + m_namespace; }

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
    QRect placePanel(QSize *configure) const;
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
    QMargins m_counted; // what the server last took into account
    wl_client *m_client = nullptr;
    bool m_panel = false;
    bool m_held = false;
    bool m_moved = false;
    QPoint m_position;
    QString m_owner;
    int m_scale = 1;
};

Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(LayerShellServer)
