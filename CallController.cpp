#include "CallController.h"

#include "../OceanPhone/DialNumber.h"

namespace {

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

CallController::CallController(Radio *radio, QObject *parent)
    : QObject(parent), m_radio(radio)
{
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &CallController::update);
    connect(m_radio, &Radio::changed, this, &CallController::sync);
    sync();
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

bool CallController::audioReady() const
{
    return !m_radio->state().audio.isEmpty();
}

bool CallController::muted() const
{
    return m_radio->state().micMuted;
}

/* A choice needs two: on a device with only a loudspeaker the button stays grey. */
bool CallController::speakerReady() const
{
    const QStringList &outputs = m_radio->state().audioOutputs;
    return outputs.contains(QStringLiteral("speaker")) && outputs.contains(QStringLiteral("earpiece"));
}

bool CallController::speaker() const
{
    return m_radio->state().audioOutput == QStringLiteral("speaker");
}

void CallController::toggleSpeaker()
{
    if (!speakerReady() || m_state != QStringLiteral("active"))
        return;
    m_radio->control(m_radio->state().audio, QStringLiteral("set_output"),
                     {{QStringLiteral("output"), speaker() ? QStringLiteral("earpiece") : QStringLiteral("speaker")}});
}

void CallController::toggleMute()
{
    const Radio::State &state = m_radio->state();
    if (state.audio.isEmpty() || m_state != QStringLiteral("active"))
        return;
    m_radio->control(state.audio, QStringLiteral("set_mic_mute"), {{QStringLiteral("muted"), !state.micMuted}});
}

void CallController::answer()
{
    if (m_state != QStringLiteral("incoming"))
        return;
    m_radio->control(m_current, QStringLiteral("answer"));
    emit handled();
}

void CallController::hangUp()
{
    if (m_current.isEmpty())
        return;
    m_radio->control(m_current, QStringLiteral("hangup"));
    emit handled();
}

void CallController::sendTone(const QString &tone)
{
    if (m_state != QStringLiteral("active") || tone.size() != 1
        || !QStringLiteral("0123456789*#").contains(tone))
        return;
    m_radio->control(m_radio->state().modem, QStringLiteral("send_tones"), {{QStringLiteral("tones"), tone}});
}

void CallController::redial(const QString &number)
{
    const QString modem = m_radio->state().modem;
    if (!m_calls.isEmpty() || modem.isEmpty())
        return;
    QString digits = number;
    digits.remove(QLatin1Char(' '));
    if (!digits.isEmpty())
        m_radio->control(modem, QStringLiteral("dial"), {{QStringLiteral("number"), digits}});
}

void CallController::sync()
{
    QMap<QString, Call> calls;
    for (const Radio::Call &seen : m_radio->state().calls) {
        Call call = m_calls.value(seen.id);
        call.state = seen.status;
        call.number = DialNumber::format(seen.number);
        if (call.state == QStringLiteral("active") && !call.answered.isValid())
            call.answered.start();
        calls.insert(seen.id, call);
    }
    m_calls = calls;
    update();
    route();
}

void CallController::route()
{
    const Radio::State &state = m_radio->state();
    const bool ready = !state.audio.isEmpty();
    if (ready != !m_audio.isEmpty() || state.micMuted != m_muted || state.audio != m_audio
        || state.audioOutput != m_output || speakerReady() != m_speakerReady) {
        if (state.audio != m_audio)
            m_requestedMode.clear();
        m_audio = state.audio;
        m_muted = state.micMuted;
        m_output = state.audioOutput;
        m_speakerReady = speakerReady();
        emit audioChanged();
    }
    if (!ready)
        return;
    const QString wanted = m_state == QStringLiteral("incoming") ? QStringLiteral("ringtone")
        : m_state.isEmpty() ? QStringLiteral("normal") : QStringLiteral("in_call");
    if (!state.micMuted)
        m_unmuting = false;
    if (wanted != QStringLiteral("in_call") && state.micMuted && !m_unmuting) {
        m_unmuting = true;
        m_radio->control(state.audio, QStringLiteral("set_mic_mute"), {{QStringLiteral("muted"), false}});
    }
    if (wanted == m_requestedMode || (m_requestedMode.isEmpty() && state.audioMode == wanted))
        return;
    m_requestedMode = wanted;
    m_radio->control(state.audio, QStringLiteral("set_mode"), {{QStringLiteral("mode"), wanted}});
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
