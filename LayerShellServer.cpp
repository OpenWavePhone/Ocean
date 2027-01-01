#include "LayerShellServer.h"
#include <QByteArray>
#include <QDebug>
#include <QtWaylandCompositor/QWaylandCompositor>
#include <algorithm>
#include <unistd.h>
#include <wayland-server-core.h>

namespace {

constexpr uint32_t AnchorTop = 1;
constexpr uint32_t AnchorBottom = 2;
constexpr uint32_t AnchorLeft = 4;
constexpr uint32_t AnchorRight = 8;
constexpr uint32_t AnchorAll = AnchorTop | AnchorBottom | AnchorLeft | AnchorRight;
constexpr uint32_t LayerOverlay = 3;
constexpr uint32_t KeyboardOnDemand = 2;
constexpr int PanelsPerClient = 2;
constexpr int PanelsAtMost = 8;
constexpr qreal PanelWidthLimit = 0.85;
constexpr qreal PanelHeightLimit = 0.5;
constexpr int PanelSmallest = 64;

QStringList defaultTrusted()
{
    const QByteArray configured = qgetenv("OPENWAVE_OVERLAY_TRUSTED");
    if (!configured.isEmpty())
        return QString::fromUtf8(configured).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    return { QStringLiteral("/System/Services/com.openwave.keyboard/bin/openwave-keyboard") };
}

uint32_t edgeFor(uint32_t anchor, uint32_t explicitEdge)
{
    if (explicitEdge)
        return explicitEdge;
    switch (anchor) {
    case AnchorTop:
    case AnchorTop | AnchorLeft | AnchorRight:
        return AnchorTop;
    case AnchorBottom:
    case AnchorBottom | AnchorLeft | AnchorRight:
        return AnchorBottom;
    case AnchorLeft:
    case AnchorLeft | AnchorTop | AnchorBottom:
        return AnchorLeft;
    case AnchorRight:
    case AnchorRight | AnchorTop | AnchorBottom:
        return AnchorRight;
    default:
        return 0;
    }
}

}

LayerShellServer::LayerShellServer()
    : m_trusted(defaultTrusted())
{
}

LayerShellServer::~LayerShellServer() = default;

void LayerShellServer::initialize()
{
    QWaylandCompositorExtensionTemplate::initialize();
    auto *compositor = static_cast<QWaylandCompositor *>(extensionContainer());
    if (!compositor)
        return;
    init(compositor->display(), 5);
}

void LayerShellServer::setOutputSize(const QSize &size)
{
    if (size == m_outputSize)
        return;
    m_outputSize = size;
    emit outputSizeChanged();
    refreshAll();
    recomputeInsets();
}

void LayerShellServer::refreshAll()
{
    const QList<LayerSurface *> all = m_surfaces + m_panels;
    for (LayerSurface *surface : all)
        surface->refresh();
}

QVariantList LayerShellServer::panels() const
{
    QVariantList list;
    list.reserve(m_panels.size());
    for (LayerSurface *surface : m_panels)
        list.append(QVariant::fromValue(static_cast<QObject *>(surface)));
    return list;
}

void LayerShellServer::setPanelArea(const QRect &area)
{
    if (area == m_panelArea)
        return;
    m_panelArea = area;
    emit panelAreaChanged();
    refreshAll();
}

void LayerShellServer::setAcceptsPanels(bool accepts)
{
    if (accepts == m_acceptsPanels)
        return;
    m_acceptsPanels = accepts;
    emit acceptsPanelsChanged();
}

void LayerShellServer::admitted(LayerSurface *surface)
{
    if (!m_waiting.removeOne(surface))
        return;
    m_panels.append(surface);
    const auto position = m_positions.constFind(surface->positionKey());
    if (position != m_positions.constEnd())
        surface->restore(position.value());
    surface->refresh();
    emit panelsChanged();
}

QVariantList LayerShellServer::surfaces() const
{
    QVariantList list;
    list.reserve(m_surfaces.size());
    for (LayerSurface *surface : m_surfaces)
        list.append(QVariant::fromValue(static_cast<QObject *>(surface)));
    return list;
}

void LayerShellServer::setTrustedExecutables(const QStringList &list)
{
    if (list == m_trusted)
        return;
    m_trusted = list;
    emit trustedExecutablesChanged();
}

bool LayerShellServer::trusts(wl_client *client) const
{
    pid_t pid = 0;
    uid_t uid = 0;
    gid_t gid = 0;
    wl_client_get_credentials(client, &pid, &uid, &gid);
    if (pid <= 0)
        return false;
    char target[4096];
    const QByteArray link = QByteArrayLiteral("/proc/") + QByteArray::number(qlonglong(pid)) + QByteArrayLiteral("/exe");
    const ssize_t length = ::readlink(link.constData(), target, sizeof(target) - 1);
    if (length <= 0)
        return false;
    const QString executable = QString::fromLocal8Bit(target, int(length));
    return m_trusted.contains(executable);
}

void LayerShellServer::surfaceChanged()
{
    recomputeInsets();
}

void LayerShellServer::forget(LayerSurface *surface)
{
    m_waiting.removeOne(surface);
    if (m_panels.removeOne(surface))
        emit panelsChanged();
    if (m_surfaces.removeOne(surface)) {
        emit surfacesChanged();
        recomputeInsets();
        refreshAll();
    }
}

void LayerShellServer::recomputeInsets()
{
    QMargins total;
    for (LayerSurface *surface : std::as_const(m_surfaces)) {
        const QMargins part = surface->contribution();
        total += part;
    }
    if (total == m_insets)
        return;
    m_insets = total;
    emit insetsChanged();
    refreshAll();
}

void LayerShellServer::zwlr_layer_shell_v1_get_layer_surface(Resource *resource, uint32_t id, wl_resource *surface,
                                                             wl_resource *, uint32_t layer,
                                                             const QString &nameSpace)
{
    if (layer > LayerOverlay) {
        wl_resource_post_error(resource->handle, error_invalid_layer, "unknown layer %u", layer);
        return;
    }
    QWaylandSurface *target = QWaylandSurface::fromResource(surface);
    if (!target)
        return;
    if (target->hasContent()) {
        wl_resource_post_error(resource->handle, error_already_constructed,
                               "the surface already has a buffer attached");
        return;
    }
    const QList<LayerSurface *> present = m_surfaces + m_waiting + m_panels;
    for (LayerSurface *existing : present) {
        if (existing->surface() == target) {
            wl_resource_post_error(resource->handle, error_already_constructed,
                                   "the surface already has a layer surface");
            return;
        }
    }

    auto *created = new LayerSurface(this, target, resource->client(), id,
                                     wl_resource_get_version(resource->handle), layer, nameSpace);
    if (trusts(resource->client())) {
        m_surfaces.append(created);
        emit surfacesChanged();
        return;
    }
    const auto own = std::count_if(present.cbegin(), present.cend(), [resource](LayerSurface *existing) {
        return existing->peer() == resource->client();
    });
    if (!m_acceptsPanels || own >= PanelsPerClient || m_waiting.size() + m_panels.size() >= PanelsAtMost) {
        qWarning() << "Layer shell: refusing an untrusted client for namespace" << nameSpace;
        created->deny();
        return;
    }
    pid_t pid = 0;
    uid_t uid = 0;
    gid_t gid = 0;
    wl_client_get_credentials(resource->client(), &pid, &uid, &gid);
    created->hold();
    m_waiting.append(created);
    emit panelRequested(created, int(pid));
}

void LayerShellServer::zwlr_layer_shell_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

LayerSurface::LayerSurface(LayerShellServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id,
                           int version, uint32_t layer, const QString &nameSpace)
    : QtWaylandServer::zwlr_layer_surface_v1(client, int(id), version)
    , m_server(server)
    , m_surface(surface)
    , m_namespace(nameSpace)
    , m_client(client)
{
    m_pending.layer = layer;
    m_current.layer = layer;
    connect(surface, &QWaylandSurface::redraw, this, &LayerSurface::commit);
    connect(surface, &QObject::destroyed, this, &LayerSurface::surfaceGone);
}

void LayerSurface::deny()
{
    m_denied = true;
    if (m_surface)
        disconnect(m_surface, &QWaylandSurface::redraw, this, &LayerSurface::commit);
    send_closed();
}

void LayerSurface::hold()
{
    m_panel = true;
    m_held = true;
}

void LayerSurface::admit(const QString &owner, int scale)
{
    if (!m_held || m_denied || !m_server || owner.isEmpty())
        return;
    m_held = false;
    m_owner = owner;
    m_scale = std::clamp(scale, 1, 3);
    m_server->admitted(this);
}

void LayerSurface::refuse()
{
    if (!m_held || m_denied)
        return;
    deny();
    if (m_server)
        m_server->forget(this);
}

void LayerSurface::dismiss()
{
    if (!m_panel || m_held || m_denied)
        return;
    deny();
    m_mapped = false;
    emit changed();
    if (m_server)
        m_server->forget(this);
}

void LayerSurface::restore(const QPoint &position)
{
    m_moved = true;
    m_position = position;
}

void LayerSurface::moveTo(qreal x, qreal y)
{
    if (!m_panel || m_held || m_denied || !m_server)
        return;
    restore(QPoint(qRound(x), qRound(y)));
    refresh();
    m_position = m_geometry.topLeft();
    m_server->remember(positionKey(), m_position);
}

QMargins LayerSurface::contribution() const
{
    QMargins result;
    if (m_panel || !m_mapped || m_current.zone <= 0)
        return result;
    const uint32_t edge = edgeFor(m_current.anchor, m_current.edge);
    switch (edge) {
    case AnchorTop:
        result.setTop(m_current.zone + m_current.margin.top());
        break;
    case AnchorBottom:
        result.setBottom(m_current.zone + m_current.margin.bottom());
        break;
    case AnchorLeft:
        result.setLeft(m_current.zone + m_current.margin.left());
        break;
    case AnchorRight:
        result.setRight(m_current.zone + m_current.margin.right());
        break;
    default:
        break;
    }
    return result;
}

QRect LayerSurface::area() const
{
    const QSize output = m_server ? m_server->outputSize() : QSize();
    QRect full(QPoint(0, 0), output);
    if (m_current.zone == 0 && m_server)
        return full.marginsRemoved(m_server->insets());
    return full;
}

QRect LayerSurface::placePanel(QSize *configure) const
{
    const QSize output = m_server ? m_server->outputSize() : QSize();
    QRect box = QRect(QPoint(0, 0), output);
    if (m_server) {
        box = box.marginsRemoved(m_server->insets());
        const QRect allowed = box.intersected(m_server->panelArea());
        if (!allowed.isEmpty())
            box = allowed;
    }
    const State &s = m_current;
    const int shorter = std::min(output.width(), output.height());
    const int widest = std::max(1, std::min(box.width(), qRound(shorter * PanelWidthLimit)));
    const int tallest = std::max(1, std::min(box.height(), qRound(shorter * PanelHeightLimit)));
    const int width = s.width == 0 ? widest
        : int(std::clamp<qint64>(qint64(s.width) * m_scale, std::min(PanelSmallest, widest), widest));
    const int height = s.height == 0 ? tallest
        : int(std::clamp<qint64>(qint64(s.height) * m_scale, std::min(PanelSmallest, tallest), tallest));

    const bool left = s.anchor & AnchorLeft;
    const bool right = s.anchor & AnchorRight;
    const bool top = s.anchor & AnchorTop;
    const bool bottom = s.anchor & AnchorBottom;
    int x = box.left() + (box.width() - width) / 2;
    int y = box.top() + (box.height() - height) / 2;
    if (left && !right)
        x = box.left() + s.margin.left() * m_scale;
    else if (right && !left)
        x = box.right() + 1 - width - s.margin.right() * m_scale;
    if (top && !bottom)
        y = box.top() + s.margin.top() * m_scale;
    else if (bottom && !top)
        y = box.bottom() + 1 - height - s.margin.bottom() * m_scale;
    if (m_moved) {
        x = m_position.x();
        y = m_position.y();
    }
    x = std::clamp(x, box.left(), std::max(box.left(), box.right() + 1 - width));
    y = std::clamp(y, box.top(), std::max(box.top(), box.bottom() + 1 - height));

    if (configure)
        *configure = QSize(std::max(1, width / m_scale), std::max(1, height / m_scale));
    return QRect(x, y, width, height);
}

QRect LayerSurface::place(QSize *configure) const
{
    if (m_panel)
        return placePanel(configure);
    const QRect box = area();
    const State &s = m_current;
    const bool left = s.anchor & AnchorLeft;
    const bool right = s.anchor & AnchorRight;
    const bool top = s.anchor & AnchorTop;
    const bool bottom = s.anchor & AnchorBottom;

    int width = int(s.width);
    int height = int(s.height);
    if (width == 0)
        width = box.width() - s.margin.left() - s.margin.right();
    if (height == 0)
        height = box.height() - s.margin.top() - s.margin.bottom();
    width = std::max(width, 0);
    height = std::max(height, 0);

    int x = 0;
    if (left && right)
        x = box.left() + s.margin.left() + (box.width() - s.margin.left() - s.margin.right() - width) / 2;
    else if (left)
        x = box.left() + s.margin.left();
    else if (right)
        x = box.right() + 1 - width - s.margin.right();
    else
        x = box.left() + (box.width() - width) / 2;

    int y = 0;
    if (top && bottom)
        y = box.top() + s.margin.top() + (box.height() - s.margin.top() - s.margin.bottom() - height) / 2;
    else if (top)
        y = box.top() + s.margin.top();
    else if (bottom)
        y = box.bottom() + 1 - height - s.margin.bottom();
    else
        y = box.top() + (box.height() - height) / 2;

    if (configure)
        *configure = QSize(width, height);
    return QRect(x, y, width, height);
}

bool LayerSurface::validate(const State &state, Resource *resource)
{
    if (state.width == 0 && !((state.anchor & AnchorLeft) && (state.anchor & AnchorRight))) {
        wl_resource_post_error(resource->handle, error_invalid_size,
                               "width 0 needs the surface anchored to both left and right");
        return false;
    }
    if (state.height == 0 && !((state.anchor & AnchorTop) && (state.anchor & AnchorBottom))) {
        wl_resource_post_error(resource->handle, error_invalid_size,
                               "height 0 needs the surface anchored to both top and bottom");
        return false;
    }
    return true;
}

void LayerSurface::sendConfigure(const QSize &size)
{
    m_sent = size;
    send_configure(++m_serial, uint32_t(size.width()), uint32_t(size.height()));
}

void LayerSurface::commit()
{
    if (m_denied || !m_surface || !m_server)
        return;
    Resource *resource = this->resource();
    if (!resource)
        return;

    m_committed = true;
    m_current = m_pending;
    if (!validate(m_current, resource))
        return;

    const bool content = m_surface->hasContent();
    if (content && m_stage != Acknowledged) {
        wl_resource_post_error(resource->handle, error_invalid_surface_state,
                               "a buffer was attached before the first configure was acknowledged");
        return;
    }
    if (!content && m_mapped)
        m_stage = Initial;

    refresh();
}

void LayerSurface::refresh()
{
    if (m_denied || m_held || !m_server || !m_committed)
        return;

    const QRect oldGeometry = m_geometry;
    const bool oldMapped = m_mapped;

    const QSize output = m_server->outputSize();
    QSize configure;
    m_geometry = place(&configure);

    if (output.isValid() && !output.isEmpty()) {
        const bool content = m_surface && m_surface->hasContent();
        if (m_stage == Initial && !content) {
            sendConfigure(configure);
            m_stage = ConfigureSent;
        } else if (m_stage != Initial && configure != m_sent) {
            sendConfigure(configure);
        }
    }

    m_mapped = m_stage == Acknowledged && m_surface && m_surface->hasContent();

    if (oldGeometry != m_geometry || oldMapped != m_mapped)
        emit changed();
    // commit() has already taken over the new values, so this can't be compared with what was there at the start.
    const QMargins wanted = contribution();
    if (wanted != m_counted) {
        m_counted = wanted;
        m_server->surfaceChanged();
    }
}

void LayerSurface::surfaceGone()
{
    m_surface = nullptr;
    m_mapped = false;
    if (m_server)
        m_server->forget(this);
    emit changed();
}

void LayerSurface::zwlr_layer_surface_v1_set_size(Resource *, uint32_t width, uint32_t height)
{
    m_pending.width = width;
    m_pending.height = height;
}

void LayerSurface::zwlr_layer_surface_v1_set_anchor(Resource *resource, uint32_t anchor)
{
    if (anchor & ~AnchorAll) {
        wl_resource_post_error(resource->handle, error_invalid_anchor, "invalid anchor %u", anchor);
        return;
    }
    m_pending.anchor = anchor;
}

void LayerSurface::zwlr_layer_surface_v1_set_exclusive_zone(Resource *, int32_t zone)
{
    m_pending.zone = zone;
}

void LayerSurface::zwlr_layer_surface_v1_set_margin(Resource *, int32_t top, int32_t right, int32_t bottom, int32_t left)
{
    m_pending.margin = QMargins(left, top, right, bottom);
}

void LayerSurface::zwlr_layer_surface_v1_set_keyboard_interactivity(Resource *resource, uint32_t mode)
{
    if (mode > KeyboardOnDemand) {
        wl_resource_post_error(resource->handle, error_invalid_keyboard_interactivity,
                               "invalid keyboard interactivity %u", mode);
        return;
    }
    m_pending.keyboard = mode;
}

void LayerSurface::zwlr_layer_surface_v1_get_popup(Resource *, wl_resource *)
{
}

void LayerSurface::zwlr_layer_surface_v1_ack_configure(Resource *, uint32_t serial)
{
    if (m_stage == ConfigureSent && serial != 0 && serial <= m_serial)
        m_stage = Acknowledged;
}

void LayerSurface::zwlr_layer_surface_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

void LayerSurface::zwlr_layer_surface_v1_set_layer(Resource *, uint32_t layer)
{
    if (layer <= LayerOverlay)
        m_pending.layer = layer;
}

void LayerSurface::zwlr_layer_surface_v1_set_exclusive_edge(Resource *resource, uint32_t edge)
{
    const bool single = edge == AnchorTop || edge == AnchorBottom || edge == AnchorLeft || edge == AnchorRight;
    if (edge != 0 && !single) {
        wl_resource_post_error(resource->handle, error_invalid_exclusive_edge, "invalid exclusive edge %u", edge);
        return;
    }
    m_pending.edge = edge;
}

void LayerSurface::zwlr_layer_surface_v1_destroy_resource(Resource *)
{
    m_mapped = false;
    if (m_server)
        m_server->forget(this);
    deleteLater();
}
