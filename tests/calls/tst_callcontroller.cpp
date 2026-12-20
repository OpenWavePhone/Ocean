#include "../../CallController.h"

#include <QProcess>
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

private:
    void start(const QString &options = QStringLiteral("{}"));
    void stop();
    void tell(const QString &command);
    QByteArray report();
    void settle();
    std::unique_ptr<QProcess> m_fake;
    std::unique_ptr<CallController> m_calls;
};

void CallControllerTest::init()
{
    m_calls = std::make_unique<CallController>(QDBusConnection::sessionBus());
}

void CallControllerTest::cleanup()
{
    m_calls.reset();
    stop();
}

void CallControllerTest::start(const QString &options)
{
    m_fake = std::make_unique<QProcess>();
    m_fake->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_fake->start(QStringLiteral(PYTHON), {QStringLiteral("-B"), QStringLiteral(FAKE_OFONO), options});
    QVERIFY(m_fake->waitForReadyRead(5000));
    QCOMPARE(m_fake->readLine().trimmed(), QByteArray("ready"));
}

void CallControllerTest::stop()
{
    if (!m_fake)
        return;
    m_fake->closeWriteChannel();
    QVERIFY(m_fake->waitForFinished(5000));
    m_fake.reset();
}

void CallControllerTest::tell(const QString &command)
{
    m_fake->write(command.toUtf8() + '\n');
    QVERIFY(m_fake->waitForReadyRead(5000));
    QCOMPARE(m_fake->readLine().trimmed(), QByteArray("ok"));
}

QByteArray CallControllerTest::report()
{
    m_fake->write("report\n");
    return m_fake->waitForReadyRead(5000) ? m_fake->readLine().trimmed() : QByteArray();
}

void CallControllerTest::settle()
{
    QTest::qWait(200);
}

void CallControllerTest::incomingAnsweredAndEnded()
{
    start();
    settle();
    QCOMPARE(m_calls->state(), QString());
    tell(QStringLiteral("{\"call\": \"incoming\", \"line\": \"5551234567\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    QVERIFY(m_calls->number().endsWith(QStringLiteral("4567")));
    const QString number = m_calls->number();
    m_calls->answer();
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    QTRY_VERIFY_WITH_TIMEOUT(m_calls->seconds() >= 1, 3000);
    m_calls->hangUp();
    QTRY_COMPARE(m_calls->state(), QString());
    QCOMPARE(m_calls->number(), number);
    QCOMPARE(report(), QByteArray("[\"answer\", \"end\"]"));
}

void CallControllerTest::declined()
{
    start();
    tell(QStringLiteral("{\"call\": \"incoming\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    m_calls->hangUp();
    QTRY_COMPARE(m_calls->state(), QString());
    QCOMPARE(report(), QByteArray("[\"end\"]"));
}

void CallControllerTest::outgoing()
{
    start();
    tell(QStringLiteral("{\"call\": \"dialing\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("calling"));
    tell(QStringLiteral("{\"call\": \"alerting\"}"));
    settle();
    QCOMPARE(m_calls->state(), QStringLiteral("calling"));
    m_calls->answer();
    tell(QStringLiteral("{\"call\": \"active\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    tell(QStringLiteral("{\"call\": \"held\"}"));
    settle();
    QCOMPARE(m_calls->state(), QStringLiteral("active"));
    QCOMPARE(report(), QByteArray("[]"));
}

void CallControllerTest::callAlreadyPresent()
{
    start(QStringLiteral("{\"call\": \"incoming\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
}

void CallControllerTest::withheldNumber()
{
    start();
    tell(QStringLiteral("{\"call\": \"incoming\", \"line\": \"withheld\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    QCOMPARE(m_calls->number(), QString());
}

void CallControllerTest::tonesOnlyWhileActive()
{
    start();
    tell(QStringLiteral("{\"call\": \"incoming\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("incoming"));
    m_calls->sendTone(QStringLiteral("1"));
    tell(QStringLiteral("{\"call\": \"active\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    m_calls->sendTone(QStringLiteral("5"));
    m_calls->sendTone(QStringLiteral("x"));
    m_calls->sendTone(QStringLiteral("#"));
    QTRY_COMPARE(report(), QByteArray("[\"tone 5\", \"tone #\"]"));
}

void CallControllerTest::redial()
{
    start();
    settle();
    m_calls->redial(QStringLiteral("+1 555 123 4567"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("calling"));
    QVERIFY(report().contains("dial +15551234567"));
    m_calls->redial(QStringLiteral("123"));
    settle();
    QVERIFY(!report().contains("dial 123\""));
}

void CallControllerTest::serviceGone()
{
    start(QStringLiteral("{\"call\": \"active\"}"));
    QTRY_COMPARE(m_calls->state(), QStringLiteral("active"));
    stop();
    QTRY_COMPARE(m_calls->state(), QString());
}

QTEST_GUILESS_MAIN(CallControllerTest)

#include "tst_callcontroller.moc"
