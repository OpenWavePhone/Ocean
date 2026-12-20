#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

class CallController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY callChanged)
    Q_PROPERTY(QString number READ number NOTIFY callChanged)
    Q_PROPERTY(int seconds READ seconds NOTIFY secondsChanged)

public:
    explicit CallController(const QDBusConnection &bus, QObject *parent = nullptr);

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

private slots:
    void serviceChanged();
    void modemAdded();
    void callAdded(const QDBusMessage &message);
    void callRemoved(const QDBusMessage &message);
    void propertyChanged(const QDBusMessage &message);

private:
    struct Call {
        QString state;
        QString number;
        QString raw;
        QElapsedTimer answered;
    };

    void reload();
    void add(const QString &path, const QVariantMap &properties);
    void update();
    QString current() const;
    void ask(const QString &path, const QString &interface, const QString &method,
             const QVariantList &arguments,
             const std::function<void(const QDBusMessage &)> &done = {});

    QDBusConnection m_bus;
    QMap<QString, Call> m_calls;
    QString m_modem;
    QString m_state;
    QString m_number;
    QString m_current;
    QTimer m_tick;
    int m_seconds = 0;
    quint64 m_generation = 0;
};
