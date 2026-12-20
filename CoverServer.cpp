#include "CoverServer.h"

#include <QFile>
#include <QImageReader>
#include <QtWaylandCompositor/QWaylandCompositor>
#include <algorithm>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int maximumPictureWidth = 600;
constexpr int maximumPictureHeight = 1000;
constexpr int headlineLength = 120;
constexpr int detailLength = 300;
constexpr int styles = 4;
constexpr int lineCount = 12;

QImage readPixels(int fd, int width, int height)
{
    struct stat status {};
    if (width <= 0 || height <= 0 || width > maximumPictureWidth || height > maximumPictureHeight
        || fstat(fd, &status) != 0 || !S_ISREG(status.st_mode)
        || status.st_size < off_t(width) * height * 4)
        return {};
    QImage image(width, height, QImage::Format_RGB32);
    if (image.isNull())
        return {};
    const size_t row = size_t(width) * 4;
    for (int line = 0; line < height; ++line) {
        if (pread(fd, image.scanLine(line), row, off_t(line) * off_t(row)) != ssize_t(row))
            return {};
        auto *pixels = reinterpret_cast<QRgb *>(image.scanLine(line));
        for (int column = 0; column < width; ++column)
            pixels[column] |= 0xff000000u;
    }
    return image;
}
}

CoverPictures &CoverPictures::instance()
{
    static CoverPictures pictures;
    return pictures;
}

quint64 CoverPictures::add(const QImage &image)
{
    const QMutexLocker lock(&m_mutex);
    m_images.insert(++m_serial, image);
    return m_serial;
}

void CoverPictures::remove(quint64 serial)
{
    const QMutexLocker lock(&m_mutex);
    m_images.remove(serial);
}

QImage CoverPictures::image(quint64 serial) const
{
    const QMutexLocker lock(&m_mutex);
    return m_images.value(serial);
}

CoverPictureProvider::CoverPictureProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage CoverPictureProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    Q_UNUSED(requestedSize);
    const QImage image = CoverPictures::instance().image(id.toULongLong());
    if (size)
        *size = image.size();
    return image;
}

CoverServer::CoverServer() = default;

CoverServer::~CoverServer() = default;

void CoverServer::initialize()
{
    QWaylandCompositorExtensionTemplate::initialize();
    auto *compositor = static_cast<QWaylandCompositor *>(extensionContainer());
    if (compositor)
        init(compositor->display(), 1);
}

QColor CoverServer::legible(const QColor &color)
{
    if (!color.isValid())
        return color;
    const float hue = std::max(0.0f, color.hslHueF());
    return QColor::fromHslF(hue, std::min(color.hslSaturationF(), 0.85f), std::min(color.lightnessF(), 0.46f));
}

QColor CoverServer::accentFor(const QUrl &icon)
{
    const auto cached = m_accents.constFind(icon);
    if (cached != m_accents.constEnd())
        return *cached;
    QString path = icon.isLocalFile() ? icon.toLocalFile() : icon.path();
    if (icon.scheme() == QStringLiteral("qrc") && QFile::exists(QLatin1Char(':') + path))
        path.prepend(QLatin1Char(':'));
    QImageReader reader(path);
    reader.setScaledSize(QSize(32, 32));
    const QImage image = reader.read().convertToFormat(QImage::Format_ARGB32);
    double red = 0, green = 0, blue = 0, total = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            const double weight = pixel.alphaF() * (0.05 + pixel.hsvSaturationF() * pixel.valueF());
            red += weight * pixel.redF();
            green += weight * pixel.greenF();
            blue += weight * pixel.blueF();
            total += weight;
        }
    }
    const QColor accent = total > 0 ? legible(QColor::fromRgbF(red / total, green / total, blue / total))
                                    : QColor(QStringLiteral("#4c565c"));
    m_accents.insert(icon, accent);
    return accent;
}

QVariantMap CoverServer::cover(QWaylandSurface *surface) const
{
    for (auto it = m_objects.crbegin(); it != m_objects.crend(); ++it) {
        if (surface && (*it)->surface() == surface)
            return (*it)->content();
    }
    return {};
}

void CoverServer::refresh(QWaylandSurface *surface)
{
    for (CoverObject *object : std::as_const(m_objects)) {
        if (surface && object->surface() == surface)
            object->send_refresh();
    }
}

void CoverServer::publish(CoverObject *object)
{
    if (object->surface())
        emit coverChanged(object->surface());
}

void CoverServer::forget(CoverObject *object)
{
    QWaylandSurface *surface = object->surface();
    m_objects.removeAll(object);
    if (surface)
        emit coverChanged(surface);
}

void CoverServer::openwave_cover_manager_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

void CoverServer::openwave_cover_manager_v1_get_cover(Resource *resource, uint32_t id, wl_resource *surface)
{
    QWaylandSurface *target = QWaylandSurface::fromResource(surface);
    if (target && (!target->client() || target->client()->client() != resource->client()))
        target = nullptr;
    m_objects.append(new CoverObject(this, target, resource->client(), id,
                                     wl_resource_get_version(resource->handle)));
}

CoverObject::CoverObject(CoverServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id, int version)
    : QtWaylandServer::openwave_cover_v1(client, id, version), m_server(server), m_surface(surface)
{
}

CoverObject::~CoverObject()
{
    CoverPictures::instance().remove(m_picture);
}

QWaylandSurface *CoverObject::surface() const
{
    return m_surface;
}

QVariantMap CoverObject::content() const
{
    QVariantMap map{{QStringLiteral("style"), m_current.style == 3 ? QStringLiteral("list")
                         : m_current.style == 2 ? QStringLiteral("page")
                         : m_current.style == 1 && m_picture ? QStringLiteral("picture") : QStringLiteral("tinted")},
                    {QStringLiteral("lines"), m_current.lines},
                    {QStringLiteral("headline"), m_current.headline},
                    {QStringLiteral("detail"), m_current.detail}};
    if (m_current.accent.isValid())
        map.insert(QStringLiteral("accent"), m_current.accent.name());
    if (m_picture)
        map.insert(QStringLiteral("picture"), QStringLiteral("image://covers/%1").arg(m_picture));
    return map;
}

void CoverObject::openwave_cover_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

void CoverObject::openwave_cover_v1_destroy_resource(Resource *)
{
    if (m_server)
        m_server->forget(this);
    delete this;
}

void CoverObject::openwave_cover_v1_set_style(Resource *, uint32_t style)
{
    if (style < styles)
        m_pending.style = style;
}

void CoverObject::openwave_cover_v1_set_text(Resource *, const QString &headline, const QString &detail)
{
    m_pending.headline = headline.left(headlineLength);
    m_pending.detail = detail.left(detailLength);
}

void CoverObject::openwave_cover_v1_set_accent(Resource *, uint32_t argb)
{
    m_pending.accent = argb ? CoverServer::legible(QColor::fromRgb(argb)) : QColor();
}

void CoverObject::openwave_cover_v1_set_picture(Resource *, int32_t pixels, int32_t width, int32_t height)
{
    m_pending.picture = readPixels(pixels, width, height);
    m_pending.pictureChanged = true;
    close(pixels);
}

void CoverObject::openwave_cover_v1_unset_picture(Resource *)
{
    m_pending.picture = QImage();
    m_pending.pictureChanged = true;
}

void CoverObject::openwave_cover_v1_clear_lines(Resource *)
{
    m_pending.lines.clear();
}

void CoverObject::openwave_cover_v1_add_line(Resource *, const QString &text, const QString &value, uint32_t marker)
{
    if (m_pending.lines.size() >= lineCount)
        return;
    m_pending.lines.append(QVariantMap{
        {QStringLiteral("text"), text.left(headlineLength)},
        {QStringLiteral("value"), value.left(headlineLength)},
        {QStringLiteral("marker"), marker == 1 ? QStringLiteral("folder")
             : marker == 2 ? QStringLiteral("file") : QString()}});
}

void CoverObject::openwave_cover_v1_commit(Resource *)
{
    if (m_pending.pictureChanged) {
        CoverPictures::instance().remove(m_picture);
        m_picture = m_pending.picture.isNull() ? 0 : CoverPictures::instance().add(m_pending.picture);
        m_pending.pictureChanged = false;
    }
    m_current = m_pending;
    m_current.picture = QImage();
    m_pending.picture = QImage();
    if (m_server)
        m_server->publish(this);
}
