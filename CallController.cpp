#include "CallController.h"

#include "../OceanPhone/DialNumber.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDebug>

namespace {

const QString Service = QStringLiteral("org.ofono");
const QString Manager = QStringLiteral("org.ofono.Manager");
const QString Calls = QStringLiteral("org.ofono.VoiceCallManager");
const QString VoiceCall = QStringLiteral("org.ofono.VoiceCall");

struct Entry {
    QString path;
    QVariantMap properties;
};

QList<Entry> entries(const QDBusMessage &reply)
{
    QList<Entry> list;
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return list;
    const QDBusArgument argument = reply.arguments().constFirst().value<QDBusArgument>();
    argument.beginArray();
    while (!argument.atEnd()) {
        QDBusObjectPath path;
        QVariantMap properties;
        argument.beginStructure();
        argument >> path >> properties;
        argument.endStructure();
        list.append({path.path(), properties});
    }
    argument.endArray();
    return list;
}

int rank(const QString &state)
{
    if (state == QStringLiteral("active"))
        return 5;
    if (state == QStringLiteral("dialing") || state == QStringLiteral("alerting"))
        return 4;
    if (state == QStringLiteral("held"))
        return 3;
    if (state == QStringLiteral("incoming"))
        return 2;
    if (state == QStringLiteral("waiting"))
        return 1;
    return 0;
}

QString shown(const QString &state)
{
    switch (rank(state)) {
    case 5:
    case 3:
        return QStringLiteral("active");
    case 4:
        return QStringLiteral("calling");
    case 2:
    case 1:
        return QStringLiteral("incoming");
    default:
        return QString();
    }
}

}

CallController::CallController(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_bus(bus)
{
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &CallController::update);
    auto *watcher = new QDBusServiceWatcher(Service, m_bus,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged,
            this, &CallController::serviceChanged);
    m_bus.connect(Service, QString(), Manager, QStringLiteral("ModemAdded"),
                  this, SLOT(modemAdded()));
    m_bus.connect(Service, QString(), Calls, QStringLiteral("CallAdded"),
                  this, SLOT(callAdded(QDBusMessage)));
    m_bus.connect(Service, QString(), Calls, QStringLiteral("CallRemoved"),
                  this, SLOT(callRemoved(QDBusMessage)));
    m_bus.connect(Service, QString(), VoiceCall, QStringLiteral("PropertyChanged"),
                  this, SLOT(propertyChanged(QDBusMessage)));
    reload();
}

QString CallController::state() const
{
    return m_state;
}

QString CallController::number() const
{
    return m_number;
}

int CallController::seconds() const
{
    return m_seconds;
}

void CallController::answer()
{
    if (m_state == QStringLiteral("incoming"))
        ask(m_current, VoiceCall, QStringLiteral("Answer"), {});
}

void CallController::hangUp()
{
    if (!m_current.isEmpty())
        ask(m_current, VoiceCall, QStringLiteral("Hangup"), {});
}

void CallController::sendTone(const QString &tone)
{
    if (m_state != QStringLiteral("active") || tone.size() != 1
        || !QStringLiteral("0123456789*#").contains(tone))
        return;
    ask(m_modem, Calls, QStringLiteral("SendTones"), {tone});
}

void CallController::redial(const QString &number)
{
    if (!m_calls.isEmpty() || m_modem.isEmpty())
        return;
    QString digits = number;
    digits.remove(QLatin1Char(' '));
    if (!digits.isEmpty())
        ask(m_modem, Calls, QStringLiteral("Dial"), {digits, QString()});
}

void CallController::serviceChanged()
{
    ++m_generation;
    m_calls.clear();
    m_modem.clear();
    update();
    reload();
}

void CallController::modemAdded()
{
    reload();
}

void CallController::reload()
{
    ask(QStringLiteral("/"), Manager, QStringLiteral("GetModems"), {},
        [this](const QDBusMessage &reply) {
            for (const Entry &modem : entries(reply)) {
                if (m_modem.isEmpty())
                    m_modem = modem.path;
                ask(modem.path, Calls, QStringLiteral("GetCalls"), {},
                    [this](const QDBusMessage &calls) {
                        for (const Entry &call : entries(calls))
                            add(call.path, call.properties);
                        update();
                    });
            }
        });
}

void CallController::add(const QString &path, const QVariantMap &properties)
{
    Call &call = m_calls[path];
    call.state = properties.value(QStringLiteral("State")).toString();
    call.raw = properties.value(QStringLiteral("LineIdentification")).toString();
    if (call.raw == QStringLiteral("withheld"))
        call.raw.clear();
    call.number = DialNumber::format(call.raw);
    if (call.state == QStringLiteral("active") && !call.answered.isValid())
        call.answered.start();
}

void CallController::callAdded(const QDBusMessage &message)
{
    if (message.arguments().size() != 2)
        return;
    m_modem = message.path();
    QVariantMap properties;
    message.arguments().at(1).value<QDBusArgument>() >> properties;
    add(message.arguments().at(0).value<QDBusObjectPath>().path(), properties);
    update();
}

void CallController::callRemoved(const QDBusMessage &message)
{
    if (message.arguments().size() != 1)
        return;
    m_calls.remove(message.arguments().at(0).value<QDBusObjectPath>().path());
    update();
}

void CallController::propertyChanged(const QDBusMessage &message)
{
    const auto call = m_calls.find(message.path());
    if (call == m_calls.end() || message.arguments().size() != 2)
        return;
    const QString name = message.arguments().at(0).toString();
    const QString value = message.arguments().at(1).value<QDBusVariant>().variant().toString();
    if (name == QStringLiteral("State")) {
        call->state = value;
        if (value == QStringLiteral("active") && !call->answered.isValid())
            call->answered.start();
    } else if (name == QStringLiteral("LineIdentification")) {
        call->raw = value == QStringLiteral("withheld") ? QString() : value;
        call->number = DialNumber::format(call->raw);
    } else {
        return;
    }
    update();
}

QString CallController::current() const
{
    QString best;
    int score = 0;
    for (auto call = m_calls.cbegin(); call != m_calls.cend(); ++call) {
        const int value = rank(call->state);
        if (value > score) {
            score = value;
            best = call.key();
        }
    }
    return best;
}

void CallController::update()
{
    const QString path = current();
    const Call call = m_calls.value(path);
    const QString state = shown(call.state);
    m_current = path;

    const int seconds = call.answered.isValid() ? int(call.answered.elapsed() / 1000) : 0;
    if (state == QStringLiteral("active")) {
        if (!m_tick.isActive())
            m_tick.start();
    } else {
        m_tick.stop();
    }
    if (!state.isEmpty() && seconds != m_seconds) {
        m_seconds = seconds;
        emit secondsChanged();
    }

    const QString number = state.isEmpty() ? m_number : call.number;
    if (state == m_state && number == m_number)
        return;
    m_state = state;
    m_number = number;
    emit callChanged();
}

void CallController::ask(const QString &path, const QString &interface, const QString &method,
                         const QVariantList &arguments,
                         const std::function<void(const QDBusMessage &)> &done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(Service, path, interface, method);
    message.setArguments(arguments);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, done, method, generation = m_generation](QDBusPendingCallWatcher *finished) {
                finished->deleteLater();
                if (generation != m_generation)
                    return;
                const QDBusMessage reply = finished->reply();
                if (reply.type() == QDBusMessage::ErrorMessage
                    && method != QStringLiteral("GetCalls") && method != QStringLiteral("GetModems"))
                    qWarning() << "Ocean call request failed:" << method << reply.errorName();
                if (done)
                    done(reply);
            });
}
