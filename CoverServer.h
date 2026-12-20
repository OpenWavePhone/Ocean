#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPointer>
#include <QQuickImageProvider>
#include <QUrl>
#include <QVariantMap>
#include <QtWaylandCompositor/QWaylandCompositorExtensionTemplate>
#include <QtWaylandCompositor/QWaylandQuickExtension>
#include <QtWaylandCompositor/QWaylandSurface>
#include <memory>

#include "qwayland-server-openwave-cover-v1.h"

class CoverPictures
{
public:
    static CoverPictures &instance();
    quint64 add(const QImage &image);
    void remove(quint64 serial);
    QImage image(quint64 serial) const;

private:
    mutable QMutex m_mutex;
    QHash<quint64, QImage> m_images;
    quint64 m_serial = 0;
};

class CoverPictureProvider : public QQuickImageProvider
{
public:
    CoverPictureProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

class CoverObject;

class CoverServer : public QWaylandCompositorExtensionTemplate<CoverServer>,
                    public QtWaylandServer::openwave_cover_manager_v1
{
    Q_OBJECT

public:
    CoverServer();
    ~CoverServer() override;
    void initialize() override;

    Q_INVOKABLE QVariantMap cover(QWaylandSurface *surface) const;
    Q_INVOKABLE QColor accentFor(const QUrl &icon);
    Q_INVOKABLE void refresh(QWaylandSurface *surface);
    static QColor legible(const QColor &color);

    void publish(CoverObject *object);
    void forget(CoverObject *object);

signals:
    void coverChanged(QWaylandSurface *surface);

protected:
    void openwave_cover_manager_v1_destroy(Resource *resource) override;
    void openwave_cover_manager_v1_get_cover(Resource *resource, uint32_t id, wl_resource *surface) override;

private:
    QList<CoverObject *> m_objects;
    QHash<QUrl, QColor> m_accents;
};

class CoverObject : public QtWaylandServer::openwave_cover_v1
{
public:
    CoverObject(CoverServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id, int version);
    ~CoverObject() override;

    QWaylandSurface *surface() const;
    QVariantMap content() const;

protected:
    void openwave_cover_v1_destroy(Resource *resource) override;
    void openwave_cover_v1_destroy_resource(Resource *resource) override;
    void openwave_cover_v1_set_style(Resource *resource, uint32_t style) override;
    void openwave_cover_v1_set_text(Resource *resource, const QString &headline, const QString &detail) override;
    void openwave_cover_v1_set_accent(Resource *resource, uint32_t argb) override;
    void openwave_cover_v1_set_picture(Resource *resource, int32_t pixels, int32_t width, int32_t height) override;
    void openwave_cover_v1_unset_picture(Resource *resource) override;
    void openwave_cover_v1_clear_lines(Resource *resource) override;
    void openwave_cover_v1_add_line(Resource *resource, const QString &text, const QString &value, uint32_t marker) override;
    void openwave_cover_v1_commit(Resource *resource) override;

private:
    struct State {
        uint32_t style = 0;
        QString headline;
        QString detail;
        QColor accent;
        QImage picture;
        bool pictureChanged = false;
        QVariantList lines;
    };

    QPointer<CoverServer> m_server;
    QPointer<QWaylandSurface> m_surface;
    State m_pending;
    State m_current;
    quint64 m_picture = 0;
};

Q_COMPOSITOR_DECLARE_QUICK_EXTENSION_CLASS(CoverServer)
