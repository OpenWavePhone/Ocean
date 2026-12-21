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

public:
    explicit CallController(Radio *radio, QObject *parent = nullptr);

    QString state() const;
    QString number() const;
    int seconds() const;

    Q_INVOKABLE void answer();
    Q_INVOKABLE void hangUp();
    Q_INVOKABLE void sendTone(const QString &tone);
    Q_INVOKABLE void redial(const QString &number);

signals:
    void callChanged();
    void secondsChanged();

private:
    struct Call {
        QString state;
        QString number;
        QElapsedTimer answered;
    };

    void sync();
    void update();
    QString current() const;

    Radio *m_radio;
    QMap<QString, Call> m_calls;
    QString m_state;
    QString m_number;
    QString m_current;
    QTimer m_tick;
    int m_seconds = 0;
};
