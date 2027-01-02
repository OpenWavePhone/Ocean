#pragma once

#include <QImage>
#include <QQuickItem>

// A still picture, such as the last one of an application's window.
class WindowPicture : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY imageChanged)
    Q_PROPERTY(bool empty READ isEmpty NOTIFY imageChanged)
    Q_PROPERTY(QSize imageSize READ imageSize NOTIFY imageChanged)

public:
    explicit WindowPicture(QQuickItem *parent = nullptr);

    QImage image() const { return m_image; }
    void setImage(const QImage &image);
    bool isEmpty() const { return m_image.isNull(); }
    QSize imageSize() const { return m_image.size(); }
    Q_INVOKABLE void clear() { setImage({}); }
    Q_INVOKABLE bool saveToFile(const QString &path) const { return !m_image.isNull() && m_image.save(path); }

signals:
    void imageChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override;

private:
    QImage m_image;
    bool m_changed = false;
};
