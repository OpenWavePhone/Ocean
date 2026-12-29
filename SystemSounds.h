#pragma once

#include "../OceanPhone/Ringer.h"

#include <QObject>
#include <QString>

/* Asks audiod to play what is in /System/Sounds. Never waits for it. */
class SystemSounds final : public QObject, public RingPlayer
{
    Q_OBJECT

public:
    explicit SystemSounds(QObject *parent = nullptr);

    /* "ui/lock" or "notification/Default" */
    Q_INVOKABLE void play(const QString &sound);
    void startRinging() override;
    void stopRinging() override;

private:
    void call(const QString &method, const QString &sound = QString());

    bool m_ringing = false;
};
