#include "OrientationSensor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

namespace {
const QString service = QStringLiteral("net.hadess.SensorProxy");
const QString path = QStringLiteral("/net/hadess/SensorProxy");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString orientationKey = QStringLiteral("AccelerometerOrientation");
}

OrientationSensor::OrientationSensor(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    auto *watcher = new QDBusServiceWatcher(service, bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &OrientationSensor::claim);
    bus.connect(service, path, properties, QStringLiteral("PropertiesChanged"), this,
                SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
    claim();
}

void OrientationSensor::claim()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.asyncCall(QDBusMessage::createMethodCall(service, path, service, QStringLiteral("ClaimAccelerometer")));
    QDBusMessage get = QDBusMessage::createMethodCall(service, path, properties, QStringLiteral("Get"));
    get << service << orientationKey;
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(get), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        if (!reply.isError())
            apply(reply.value().variant().toString());
        call->deleteLater();
    });
}

void OrientationSensor::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                          const QStringList &)
{
    if (interface == service && changed.contains(orientationKey))
        apply(changed.value(orientationKey).toString());
}

void OrientationSensor::apply(const QString &orientation)
{
    int angle = m_angle;
    if (orientation == QLatin1String("normal"))
        angle = 0;
    else if (orientation == QLatin1String("right-up"))
        angle = 90;
    else if (orientation == QLatin1String("left-up"))
        angle = -90;
    if (angle == m_angle)
        return;
    m_angle = angle;
    emit angleChanged();
}
