#include "SystemSounds.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDebug>

namespace {
const QString service = QStringLiteral("org.openwave.Audio");
}

SystemSounds::SystemSounds(QObject *parent)
    : QObject(parent)
{
    // audiod restarts together with the sound server. A phone that was ringing goes on.
    auto *watcher = new QDBusServiceWatcher(service, QDBusConnection::systemBus(),
                                            QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        if (m_ringing)
            call(QStringLiteral("StartRinging"));
    });
}

void SystemSounds::play(const QString &sound)
{
    call(QStringLiteral("PlaySound"), sound);
}

void SystemSounds::startRinging()
{
    m_ringing = true;
    call(QStringLiteral("StartRinging"));
}

void SystemSounds::stopRinging()
{
    m_ringing = false;
    call(QStringLiteral("StopRinging"));
}

void SystemSounds::call(const QString &method, const QString &sound)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service, QStringLiteral("/org/openwave/Audio"),
                                                          QStringLiteral("org.openwave.Audio1"), method);
    message.setAutoStartService(false);
    if (!sound.isEmpty())
        message << sound;
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [method, sound](QDBusPendingCallWatcher *reply) {
        const QDBusPendingReply<> answer = *reply;
        if (answer.isError())
            qWarning().noquote() << "Sound request failed:" << method << sound << answer.error().message();
        reply->deleteLater();
    });
}
