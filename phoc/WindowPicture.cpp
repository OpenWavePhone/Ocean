#include "WindowPicture.h"

#include <QQuickWindow>
#include <QSGImageNode>

WindowPicture::WindowPicture(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void WindowPicture::setImage(const QImage &image)
{
    if (m_image.isNull() && image.isNull())
        return;
    m_image = image;
    m_changed = true;
    update();
    emit imageChanged();
}

QSGNode *WindowPicture::updatePaintNode(QSGNode *node, UpdatePaintNodeData *)
{
    auto *picture = static_cast<QSGImageNode *>(node);
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete picture;
        m_changed = false;
        return nullptr;
    }
    if (!picture) {
        picture = window()->createImageNode();
        picture->setOwnsTexture(true);
        picture->setFiltering(QSGTexture::Linear);
        m_changed = true;
    }
    if (m_changed) {
        picture->setTexture(window()->createTextureFromImage(m_image));
        m_changed = false;
    }
    picture->setSourceRect(QRectF(QPointF(), QSizeF(picture->texture()->textureSize())));
    picture->setRect(boundingRect());
    return picture;
}
