#pragma once

#include "../OceanPhone/Radio.h"

#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

class CallController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY callChanged)
    Q_PROPERTY(QString number READ number NOTIFY callChanged)
    Q_PROPERTY(int seconds READ seconds NOTIFY secondsChanged)
    Q_PROPERTY(bool audioReady READ audioReady NOTIFY audioChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY audioChanged)
    Q_PROPERTY(bool speakerReady READ speakerReady NOTIFY audioChanged)
    Q_PROPERTY(bool speaker READ speaker NOTIFY audioChanged)

public:
    explicit CallController(Radio *radio, QObject *parent = nullptr);

    QString state() const;
    QString number() const;
    int seconds() const;
    bool audioReady() const;
    bool muted() const;
    bool speakerReady() const;
    bool speaker() const;

    Q_INVOKABLE void answer();
    Q_INVOKABLE void hangUp();
    Q_INVOKABLE void sendTone(const QString &tone);
    Q_INVOKABLE void redial(const QString &number);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void toggleSpeaker();

signals:
    void callChanged();
    void secondsChanged();
    void audioChanged();
    /* The incoming call was answered or declined here, whether or not the network knows yet. */
    void handled();

private:
    struct Call {
        QString state;
        QString number;
        QElapsedTimer answered;
    };

    void sync();
    void update();
    void route();
    QString current() const;

    Radio *m_radio;
    QMap<QString, Call> m_calls;
    QString m_state;
    QString m_number;
    QString m_current;
    QTimer m_tick;
    int m_seconds = 0;
    QString m_requestedMode;
    QString m_audio;
    bool m_muted = false;
    QString m_output;
    bool m_speakerReady = false;
    bool m_unmuting = false;
};
