#include "../../CallController.h"
#include "../../../OceanPhone/tests/FakeRadio.h"

#include <QSignalSpy>
#include <QTest>

#include <memory>

class CallControllerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void incomingAnsweredAndEnded();
    void declined();
    void outgoing();
    void callAlreadyPresent();
    void withheldNumber();
    void tonesOnlyWhileActive();
    void redial();
    void serviceGone();
    void audioFollowsTheCall();
    void muteNeedsAnActiveCall();
    void noAudioDevice();
    void ringtoneMode();
    void speakerButton();
    void speakerNeedsAnEarpiece();
    void handledAtOnce();

private:
    void settle();
    std::unique_ptr<FakeRadio> m_radio;
    std::unique_ptr<CallController> m_calls;
};

void CallControllerTest::init()
{
    m_radio = std::make_unique<FakeRadio>();
    m_calls = std::make_unique<CallController>(m_radio.get());
}

void CallControllerTest::cleanup()
{
    m_calls.reset();
    m_radio.reset();
}

void CallControllerTest::settle()
{
    QTest::qWait(200);
}

void CallControllerTest::incomingAnsweredAndEnded()
{
    m_radio->start();
    settle();
    QCOMPARE(m_calls->state(), QString());
    m_radio->setCall(QStringLiteral("incoming"), QStringLiteral("5551234567"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    QVERIFY(m_calls->number().endsWith(QStringLiteral("4567")));
    const QString number = m_calls->number();
    m_calls->answer();
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    QTRY_VERIFY_WITH_TIMEOUT(m_calls->seconds() >= 1, 3000);
    m_calls->hangUp();
    QTRY_COMPARE(m_calls->state(), QString());
    QCOMPARE(m_calls->number(), number);
    QCOMPARE(m_radio->log, (QStringList{QStringLiteral("answer"), QStringLiteral("end")}));
}

void CallControllerTest::declined()
{
    m_radio->start();
    m_radio->setCall(QStringLiteral("incoming"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    m_calls->hangUp();
    QTRY_COMPARE(m_calls->state(), QString());
    QCOMPARE(m_radio->log, QStringList{QStringLiteral("end")});
}

void CallControllerTest::outgoing()
{
    m_radio->start();
    m_radio->setCall(QStringLiteral("dialing"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("calling"));
    m_radio->setCall(QStringLiteral("alerting"));
    settle();
    QCOMPARE(m_calls->state(), QStringLiteral("calling"));
    m_calls->answer();
    m_radio->setCall(QStringLiteral("active"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    m_radio->setCall(QStringLiteral("held"));
    settle();
    QCOMPARE(m_calls->state(), QStringLiteral("active"));
    QVERIFY(m_radio->log.isEmpty());
}

void CallControllerTest::callAlreadyPresent()
{
    m_radio->start(QStringLiteral("incoming"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
}

void CallControllerTest::withheldNumber()
{
    m_radio->start();
    m_radio->setCall(QStringLiteral("incoming"), QStringLiteral(""));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    QCOMPARE(m_calls->number(), QString());
}

void CallControllerTest::tonesOnlyWhileActive()
{
    m_radio->start();
    m_radio->setCall(QStringLiteral("incoming"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    m_calls->sendTone(QStringLiteral("1"));
    m_radio->setCall(QStringLiteral("active"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    m_calls->sendTone(QStringLiteral("5"));
    m_calls->sendTone(QStringLiteral("x"));
    m_calls->sendTone(QStringLiteral("#"));
    QTRY_COMPARE(m_radio->log, (QStringList{QStringLiteral("tone 5"), QStringLiteral("tone #")}));
}

void CallControllerTest::redial()
{
    m_radio->start();
    settle();
    m_calls->redial(QStringLiteral("+1 555 123 4567"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("calling"));
    QVERIFY(m_radio->log.contains(QStringLiteral("dial +15551234567")));
    m_calls->redial(QStringLiteral("123"));
    settle();
    QVERIFY(!m_radio->log.contains(QStringLiteral("dial 123")));
}

void CallControllerTest::serviceGone()
{
    m_radio->start(QStringLiteral("active"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    m_radio->stop();
    QTRY_COMPARE(m_calls->state(), QString());
}

void CallControllerTest::audioFollowsTheCall()
{
    m_radio->start();
    m_radio->startAudio();
    settle();
    QVERIFY(m_calls->audioReady());
    QVERIFY(!m_calls->muted());
    m_radio->setCall(QStringLiteral("incoming"), QStringLiteral("5551234567"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    settle();
    QVERIFY(!m_radio->log.contains(QStringLiteral("mode in_call")));
    m_calls->answer();
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    QTRY_VERIFY(m_radio->log.contains(QStringLiteral("mode in_call")));
    QCOMPARE(m_radio->log.count(QStringLiteral("mode in_call")), 1);
    QSignalSpy changes(m_calls.get(), &CallController::audioChanged);
    m_calls->toggleMute();
    QTRY_VERIFY(m_calls->muted());
    QVERIFY(m_radio->log.contains(QStringLiteral("mute 1")));
    QVERIFY(!changes.isEmpty());
    m_calls->toggleMute();
    QTRY_VERIFY(!m_calls->muted());
    QVERIFY(m_radio->log.contains(QStringLiteral("mute 0")));
    m_calls->toggleMute();
    QTRY_VERIFY(m_calls->muted());
    m_calls->hangUp();
    QTRY_COMPARE(m_calls->state(), QString());
    QTRY_VERIFY(m_radio->log.contains(QStringLiteral("mode normal")));
    QTRY_VERIFY(!m_calls->muted());
    QCOMPARE(m_radio->log.count(QStringLiteral("mode normal")), 1);
}

void CallControllerTest::muteNeedsAnActiveCall()
{
    m_radio->start();
    m_radio->startAudio();
    settle();
    m_calls->toggleMute();
    settle();
    QVERIFY(!m_calls->muted());
    QVERIFY(!m_radio->log.contains(QStringLiteral("mute 1")));
    m_radio->setCall(QStringLiteral("incoming"), QStringLiteral("5551234567"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    m_calls->toggleMute();
    settle();
    QVERIFY(!m_radio->log.contains(QStringLiteral("mute 1")));
}

void CallControllerTest::noAudioDevice()
{
    m_radio->start(QStringLiteral("active"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    QVERIFY(!m_calls->audioReady());
    m_calls->toggleMute();
    settle();
    QVERIFY(!m_calls->muted());
    QVERIFY(m_radio->log.filter(QStringLiteral("mode")).isEmpty());
    QVERIFY(m_radio->log.filter(QStringLiteral("mute")).isEmpty());
}

void CallControllerTest::ringtoneMode()
{
    m_radio->start();
    m_radio->startAudio();
    settle();
    m_radio->setCall(QStringLiteral("incoming"));
    QTRY_VERIFY(m_radio->log.contains(QStringLiteral("mode ringtone")));
    m_radio->setCall(QString());
    QTRY_VERIFY(m_radio->log.contains(QStringLiteral("mode normal")));
    QCOMPARE(m_radio->log, (QStringList{QStringLiteral("mode ringtone"), QStringLiteral("mode normal")}));
}

void CallControllerTest::speakerButton()
{
    m_radio->start();
    m_radio->startAudio({QStringLiteral("speaker"), QStringLiteral("earpiece")});
    QVERIFY(m_calls->speakerReady());
    m_calls->toggleSpeaker();
    settle();
    QVERIFY(m_radio->log.isEmpty());
    m_radio->setCall(QStringLiteral("active"));
    QTRY_VERIFY(!m_calls->speaker());
    QSignalSpy changes(m_calls.get(), &CallController::audioChanged);
    m_calls->toggleSpeaker();
    QTRY_VERIFY(m_calls->speaker());
    QCOMPARE(changes.count(), 1);
    m_calls->toggleSpeaker();
    QTRY_VERIFY(!m_calls->speaker());
    QCOMPARE(m_radio->log, (QStringList{QStringLiteral("mode in_call"), QStringLiteral("output speaker"),
                                        QStringLiteral("output earpiece")}));
}

void CallControllerTest::speakerNeedsAnEarpiece()
{
    m_radio->start(QStringLiteral("active"));
    m_radio->startAudio({QStringLiteral("speaker")});
    settle();
    QVERIFY(!m_calls->speakerReady());
    m_calls->toggleSpeaker();
    settle();
    QVERIFY(m_radio->log.filter(QStringLiteral("output")).isEmpty());
}

void CallControllerTest::handledAtOnce()
{
    QSignalSpy handled(m_calls.get(), &CallController::handled);
    m_radio->start();
    m_calls->answer();
    m_calls->hangUp();
    QCOMPARE(handled.count(), 0);
    m_radio->setCall(QStringLiteral("incoming"));
    m_calls->answer();
    QCOMPARE(handled.count(), 1);
    QCOMPARE(m_calls->state(), QStringLiteral("incoming"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    m_calls->hangUp();
    QCOMPARE(handled.count(), 2);
}

QTEST_GUILESS_MAIN(CallControllerTest)

#include "tst_callcontroller.moc"
