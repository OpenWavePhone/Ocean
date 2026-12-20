#include <QtTest>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <memory>
#include "Overlay.h"

class OverlayClientTests : public QObject
{
    Q_OBJECT

    QProcess *m_compositor = nullptr;
    QQmlEngine m_engine;
    std::unique_ptr<QObject> m_object;

    QString ask(const QByteArray &command)
    {
        m_compositor->write(command + '\n');
        if (!m_compositor->canReadLine() && !m_compositor->waitForReadyRead(2000))
            return {};
        return QString::fromUtf8(m_compositor->readLine()).trimmed();
    }
    Overlay *overlay() const { return qobject_cast<Overlay *>(m_object.get()); }

public:
    explicit OverlayClientTests(QProcess *compositor) : m_compositor(compositor) {}

private slots:
    void init()
    {
        QCOMPARE(ask("allow").section(u' ', 0, 1), QStringLiteral("panels 0"));
        qunsetenv("FAKE_PERMISSION_DENIED");
        QQmlComponent component(&m_engine);
        component.setData(R"(import QtQuick
import OpenWave.Overlay
Overlay {
    edge: Overlay.TopRight
    Rectangle { width: 200; height: 80; color: "red" }
})", QUrl(QStringLiteral("memory:/Panel.qml")));
        QTRY_VERIFY2(!component.isLoading(), qPrintable(component.errorString()));
        m_object.reset(component.create());
        QVERIFY2(overlay(), qPrintable(component.errorString()));
        QCOMPARE(overlay()->state(), Overlay::Hidden);
    }

    void cleanup()
    {
        m_object.reset();
        QTRY_COMPARE(ask("allow"), QStringLiteral("panels 0"));
    }

    void showsAndHidesAPanel()
    {
        overlay()->setShown(true);
        QCOMPARE(overlay()->state(), Overlay::Requesting);
        QTRY_COMPARE(overlay()->state(), Overlay::Shown);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 1 540,94,200,80,1"));
        overlay()->setShown(false);
        QCOMPARE(overlay()->state(), Overlay::Hidden);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 0"));
        overlay()->setShown(true);
        QTRY_COMPARE(overlay()->state(), Overlay::Shown);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 1 540,94,200,80,1"));
    }

    void followsItsContentAndEdge()
    {
        overlay()->setShown(true);
        QTRY_COMPARE(overlay()->state(), Overlay::Shown);
        overlay()->content()->setWidth(300);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 1 440,94,300,80,1"));
        overlay()->setEdge(Overlay::BottomLeft);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 1 28,1214,300,80,1"));
    }

    void shrinksContentThatIsTooLarge()
    {
        overlay()->content()->setWidth(1306);
        overlay()->setShown(true);
        QTRY_COMPARE(overlay()->state(), Overlay::Shown);
        QTRY_COMPARE(ask("list").section(u',', 2, 3), QStringLiteral("653,80"));
        QTRY_COMPARE(overlay()->content()->scale(), 0.5);
        QCOMPARE(overlay()->content()->y(), 20.0);
    }

    void reportsWhenTheUserClosesIt()
    {
        QSignalSpy dismissed(overlay(), &Overlay::dismissed);
        overlay()->setShown(true);
        QTRY_COMPARE(overlay()->state(), Overlay::Shown);
        QTRY_COMPARE(ask("list"), QStringLiteral("panels 1 540,94,200,80,1"));
        QCOMPARE(ask("dismiss"), QStringLiteral("panels 0"));
        QTRY_COMPARE(dismissed.size(), 1);
        QVERIFY(!overlay()->shown());
        QCOMPARE(overlay()->state(), Overlay::Hidden);
    }

    void reportsWhenTheShellRefuses()
    {
        QSignalSpy denied(overlay(), &Overlay::denied);
        ask("refuse");
        overlay()->setShown(true);
        QTRY_COMPARE(denied.size(), 1);
        QVERIFY(!overlay()->shown());
        QCOMPARE(overlay()->state(), Overlay::Denied);
    }

    void doesNotAskTheShellWithoutPermission()
    {
        QSignalSpy denied(overlay(), &Overlay::denied);
        qputenv("FAKE_PERMISSION_DENIED", "1");
        overlay()->setShown(true);
        QTRY_COMPARE(denied.size(), 1);
        QCOMPARE(overlay()->state(), Overlay::Denied);
        QCOMPARE(ask("list"), QStringLiteral("panels 0"));
    }
};

int main(int argc, char **argv)
{
    const QByteArray compositorBinary = argv[1];
    QTemporaryDir runtime;
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    QProcess compositor;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    compositor.setProcessEnvironment(environment);
    compositor.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    const QString loader = qEnvironmentVariable("TEST_LOADER");
    if (loader.isEmpty())
        compositor.start(QString::fromUtf8(compositorBinary), { QStringLiteral("overlay-test") });
    else
        compositor.start(loader, { QString::fromUtf8(compositorBinary), QStringLiteral("overlay-test") });
    if (!compositor.waitForReadyRead(10000) || compositor.readLine().trimmed() != "ready")
        return 1;
    qputenv("WAYLAND_DISPLAY", "overlay-test");
    qputenv("QT_QPA_PLATFORM", "wayland");
    QGuiApplication app(argc, argv);
    OverlayClientTests tests(&compositor);
    QStringList arguments { app.arguments().first() };
    arguments += app.arguments().mid(2);
    const int result = QTest::qExec(&tests, arguments);
    compositor.closeWriteChannel();
    compositor.waitForFinished(3000);
    return result;
}

#include "tst_overlay_client.moc"
