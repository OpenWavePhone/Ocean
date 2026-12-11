#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class OrientationSensor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int angle READ angle NOTIFY angleChanged)

public:
    explicit OrientationSensor(QObject *parent = nullptr);

    int angle() const { return m_angle; }

signals:
    void angleChanged();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated);

private:
    void claim();
    void apply(const QString &orientation);

    int m_angle = 0;
};
