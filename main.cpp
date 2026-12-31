#include <QGuiApplication>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QDebug>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QTimer>
#include <OpenWave/FontManager.h>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "AppController.h"
#include "CallController.h"
#include "../OceanPhone/HalfRadio.h"
#include "DisplayBackend.h"
#include "PhocLink.h"
#include "WindowPicture.h"
#include "DropletInput.h"
#include "DropletBridge.h"
#include <QtPlugin>
#include <memory>
#include "LockController.h"
#include "PowerController.h"
#include "PhoneKeys.h"
#include "PlaybackVolume.h"
#include "OrientationSensor.h"
#include "Screenshots.h"
#include "SystemSounds.h"
#include "AppearanceApplier.h"
#include "UninstallController.h"
#include "PageEdgeColor.h"
#include "CoverServer.h"
#include "FractionalScale.h"
#include "InputMethodServer.h"
#include "LayerShellServer.h"
#include "PanelPermission.h"
#include <OpenWave/QuickMenuBackend.h>
#include "QuickMenuSystem.h"
#include "PortalFileChooserBackend.h"
#include "../OceanFiles/FilesBackend.h"
#include <OpenWave/TimeBackend.h>
#include <OpenWave/WallpaperClient.h>
#include <OpenWave/PromptRendererBackend.h>

Q_IMPORT_PLUGIN(DropletInputContextPlugin)

namespace {
class OceanInputProbe final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const auto *window = qobject_cast<QQuickWindow *>(watched);
            const qreal devicePixelRatio = window ? window->devicePixelRatio() : 1.0;
            qInfo().noquote() << "OCEAN_QA pointer"
                              << (event->type() == QEvent::MouseButtonPress ? "press" : "release")
                              << "position=" << mouse->position()
                              << "devicePixelRatio=" << devicePixelRatio
                              << "physicalPosition=" << mouse->position() * devicePixelRatio
                              << "window=" << watched->objectName();
        }
        return false;
    }
};
}

namespace {
// The QEMU test boots attach a USB absolute tablet. Qt's evdev mouse backend has
// to be told which event node it is, or it reads the absolute axes as relative
// motion and the cursor races across the screen. Only boots that ask for it on
// the kernel command line are affected; an explicit override is left alone.
void configureQemuTabletPointer()
{
    if (qEnvironmentVariableIsSet("QT_QPA_EVDEV_MOUSE_PARAMETERS"))
        return;
    QFile commandLine(QStringLiteral("/proc/cmdline"));
    if (!commandLine.open(QIODevice::ReadOnly)
        || !(QStringLiteral(" ") + QString::fromLocal8Bit(commandLine.readAll()).trimmed() + QStringLiteral(" "))
               .contains(QStringLiteral(" OPENWAVE_QEMU_POINTER=1 ")))
        return;
    const QStringList events = QDir(QStringLiteral("/sys/class/input")).entryList({QStringLiteral("event[0-9]*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &event : events) {
        QFile name(QStringLiteral("/sys/class/input/%1/device/name").arg(event));
        if (!name.open(QIODevice::ReadOnly) || !QString::fromLocal8Bit(name.readAll()).contains(QStringLiteral("QEMU USB Tablet")))
            continue;
        const QString node = QStringLiteral("/dev/input/") + event;
        if (!QFileInfo::exists(node))
            continue;
        qputenv("QT_QPA_EVDEV_MOUSE_PARAMETERS", (node + QStringLiteral(":abs")).toLocal8Bit());
        qInfo().noquote() << "Using QEMU absolute pointer at" << node;
        return;
    }
}

void configureDisplayMode()
{
    QFile commandLine(QStringLiteral("/proc/cmdline"));
    if (!commandLine.open(QIODevice::ReadOnly))
        return;
    static const QRegularExpression requested(QStringLiteral("(?:^|\\s)OPENWAVE_DISPLAY_MODE=([1-9][0-9]{2,3}x[1-9][0-9]{2,3})(?=\\s|$)"));
    const QString mode = requested.match(QString::fromLocal8Bit(commandLine.readAll())).captured(1);
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    QFile source(qEnvironmentVariable("QT_QPA_EGLFS_KMS_CONFIG"));
    if (mode.isEmpty() || runtime.isEmpty() || !source.open(QIODevice::ReadOnly))
        return;
    QJsonObject config = QJsonDocument::fromJson(source.readAll()).object();
    QJsonArray outputs = config.value(QStringLiteral("outputs")).toArray();
    if (outputs.isEmpty())
        return;
    for (qsizetype i = 0; i < outputs.size(); ++i) {
        QJsonObject output = outputs.at(i).toObject();
        output.insert(QStringLiteral("mode"), mode);
        outputs.replace(i, output);
    }
    config.insert(QStringLiteral("outputs"), outputs);
    QFile target(runtime + QStringLiteral("/openwave-kms.json"));
    const QByteArray document = QJsonDocument(config).toJson();
    if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate) || target.write(document) != document.size())
        return;
    target.close();
    qputenv("QT_QPA_EGLFS_KMS_CONFIG", target.fileName().toLocal8Bit());
}
}

int main(int argc, char *argv[])
{
    configureQemuTabletPointer();
    configureDisplayMode();
    if (!DisplayBackend::apply())
        return 1;
    DropletInput::selectInputMethod();
    QGuiApplication app(argc, argv);
    DropletInput::restoreEnvironment();
    const bool qaGraphicsDiagnostics = qEnvironmentVariable("OPENWAVE_QA_GRAPHICS") == QStringLiteral("1");
    if (qaGraphicsDiagnostics)
        qInfo().noquote() << "OCEAN_QA qpa-platform=" << QGuiApplication::platformName();
    OpenWave::FontManager::initialize();
    QCoreApplication::setApplicationName(QStringLiteral("Ocean Launcher"));
    QCoreApplication::setOrganizationName(QStringLiteral("OpenWave"));

    AppController controller;
    LockController lockController;
    HalfRadio radio;
    CallController callController(&radio);
    SystemSounds systemSounds;
    Ringer ringer(&radio, &systemSounds);
    QObject::connect(&callController, &CallController::handled, &ringer, &Ringer::silence);
    PowerController powerController;
    PanelPermission panelPermission(controller.applications());
    UninstallController uninstallController(&controller);
    QuickMenuBackend quickMenuBackend;
    QuickMenuSystem::shared()->attach(&quickMenuBackend);
    FilesBackend portalFilesBackend;
    PortalFileChooserBackend portalBackend;
    if (!portalFilesBackend.rootPath().isEmpty()) {
        const QString android = portalFilesBackend.rootPath() + QStringLiteral("/AndroidData");
        portalBackend.setBrokeredFolder(android);
        portalFilesBackend.setExternalFolder(android,
            [&portalBackend] { return portalBackend.canListFolders(); },
            [&portalBackend](const QString &path, QVariantList *entries) {
                return portalBackend.listFolder(path, entries);
            });
    }
    PromptRendererBackend promptBackend;
    TimeBackend timeBackend;
    WallpaperClient wallpaper;
    AppearanceApplier appearanceApplier;
    DropletBridge dropletBridge;
    PhoneKeys phoneKeys;
    phoneKeys.setHardwarePowerKeyEnabled(!PhoneKeys::hasAcpiPowerButton());
    app.installEventFilter(&phoneKeys);
    const QString applicationSocket = DisplayBackend::socketName(QProcessEnvironment::systemEnvironment());
    std::unique_ptr<PhocLink> phoc;
    if (DisplayBackend::onPhoc()) {
        phoc = std::make_unique<PhocLink>();
        QString problem = phoc->start();
        if (problem.isEmpty())
            problem = phoc->openApplicationSocket(applicationSocket);
        if (!problem.isEmpty()) {
            qCritical().noquote() << "Ocean on phoc:" << problem;
            return 1;
        }
        QObject::connect(phoc.get(), &PhocLink::phoneKey, &phoneKeys, &PhoneKeys::handle);
    }
    Screenshots screenshots;
    OrientationSensor orientationSensor;
    PlaybackVolume playbackVolume;
    QObject::connect(&playbackVolume, &PlaybackVolume::adjusted, &quickMenuBackend, &QuickMenuBackend::refresh);
    QQmlApplicationEngine engine;
    qmlRegisterType<PageEdgeColor>("OpenWave.Shell", 1, 0, "PageEdgeColor");
    engine.addImageProvider(QStringLiteral("covers"), new CoverPictureProvider);
    qmlRegisterType<CoverServerQuickExtension>("OpenWave.Shell", 1, 0, "CoverServer");
    qmlRegisterType<FractionalScaleManagerQuickExtension>("OpenWave.Shell", 1, 0, "FractionalScaleManager");
    qmlRegisterType<InputMethodServerQuickExtension>("OpenWave.Shell", 1, 0, "InputMethodServer");
    qmlRegisterType<LayerShellServerQuickExtension>("OpenWave.Shell", 1, 0, "LayerShellServer");
    qmlRegisterUncreatableType<LayerSurface>("OpenWave.Shell", 1, 0, "LayerSurface", QStringLiteral("created by the layer shell"));
    qmlRegisterType<QWaylandViewporterQuickExtension>("OpenWave.Shell", 1, 0, "Viewporter");
    qmlRegisterType<WindowPicture>("OpenWave.Shell", 1, 0, "WindowPicture");
    engine.rootContext()->setContextProperty(QStringLiteral("Wallpaper"), &wallpaper);
    engine.rootContext()->setContextProperty(QStringLiteral("AppearanceApplier"), &appearanceApplier);
    engine.rootContext()->setContextProperty(QStringLiteral("qaGraphicsDiagnostics"), qaGraphicsDiagnostics);
    const QString qaWallpaperOverride = qaGraphicsDiagnostics
        ? qEnvironmentVariable("OPENWAVE_QA_WALLPAPER_IMAGE") : QString();
    engine.rootContext()->setContextProperty(QStringLiteral("qaWallpaperImageOverride"),
                                              qaWallpaperOverride);
    engine.setInitialProperties({
        {QStringLiteral("appController"), QVariant::fromValue(&controller)},
        // With phoc, Ocean's own Wayland socket is only for its on-screen keyboard.
        {QStringLiteral("waylandSocket"), phoc ? QStringLiteral("wayland-ocean") : applicationSocket},
        {QStringLiteral("phoc"), QVariant::fromValue(phoc.get())},
        {QStringLiteral("dropletInput"), QVariant::fromValue(DropletInput::instance())},
        {QStringLiteral("dropletBridge"), QVariant::fromValue(&dropletBridge)},
        {QStringLiteral("lockController"), QVariant::fromValue(&lockController)},
        {QStringLiteral("callController"), QVariant::fromValue(&callController)},
        {QStringLiteral("powerController"), QVariant::fromValue(&powerController)},
        {QStringLiteral("panelPermission"), QVariant::fromValue(&panelPermission)},
        {QStringLiteral("phoneKeys"), QVariant::fromValue(&phoneKeys)},
        {QStringLiteral("screenshots"), QVariant::fromValue(&screenshots)},
        {QStringLiteral("orientationSensor"), QVariant::fromValue(&orientationSensor)},
        {QStringLiteral("playbackVolume"), QVariant::fromValue(&playbackVolume)},
        {QStringLiteral("systemSounds"), QVariant::fromValue(&systemSounds)},
        {QStringLiteral("ringer"), QVariant::fromValue(&ringer)},
        {QStringLiteral("uninstallController"), QVariant::fromValue(&uninstallController)},
        {QStringLiteral("quickMenuBackend"), QVariant::fromValue(&quickMenuBackend)},
        {QStringLiteral("portalBackend"), QVariant::fromValue(&portalBackend)},
        {QStringLiteral("promptBackend"), QVariant::fromValue(&promptBackend)},
        {QStringLiteral("portalFilesBackend"), QVariant::fromValue(&portalFilesBackend)},
        {QStringLiteral("timeBackend"), QVariant::fromValue(&timeBackend)},
        {QStringLiteral("resumeDrawer"), app.arguments().contains(QStringLiteral("--drawer"))},
        {QStringLiteral("startupError"), app.arguments().contains(QStringLiteral("--app-error"))
            ? QStringLiteral("Settings could not run. Please try again.") : QString()}
    });
    engine.addImageProvider(QStringLiteral("openwavegallery"),
        new PortalGalleryImageProvider(&portalBackend));
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &controller,
        [&controller](QObject *object, const QUrl &) {
            auto *window = qobject_cast<QQuickWindow *>(object);
            if (!window) return;
            QObject::connect(window, &QQuickWindow::frameSwapped, &controller, [&controller] {
                controller.setGraphicsReady(true);
            }, Qt::QueuedConnection);
            QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, &controller, [&controller] {
                controller.setGraphicsReady(false);
            }, Qt::QueuedConnection);
            QObject::connect(window, &QQuickWindow::sceneGraphError, &controller,
                [&controller](QQuickWindow::SceneGraphError, const QString &message) {
                    qCritical() << "Ocean graphics initialization failed:" << message;
                    controller.setGraphicsReady(false);
                });
        });
    if (phoc) {
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app, [&phoc](QObject *object, const QUrl &) {
            auto *window = qobject_cast<QQuickWindow *>(object);
            if (!window)
                return;
            if (!phoc->attach(window)) {
                qCritical() << "Ocean on phoc: the shell's window could not be placed over the others";
                QCoreApplication::exit(1);
                return;
            }
            window->show();
        });
    }
    if (qaGraphicsDiagnostics) {
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreated, &app,
            [&controller](QObject *object, const QUrl &url) {
                qInfo().noquote() << "OCEAN_QA qml-object-created url=" << url
                                  << "success=" << (object != nullptr);
                if (!object)
                    return;
                auto *window = qobject_cast<QQuickWindow *>(object);
                if (!window)
                    return;
                auto *probe = new OceanInputProbe(window);
                window->installEventFilter(probe);
                const auto reportWindow = [window, &controller] {
                    qInfo().noquote() << "OCEAN_QA window visible=" << window->isVisible()
                                      << "exposed=" << window->isExposed()
                                      << "size=" << window->size()
                                      << "apps=" << controller.installedApps().size()
                                      << "favorites=" << controller.favoriteApps().size()
                                      << "unpinned=" << controller.unpinnedApps().size();
                };
                QObject::connect(window, &QWindow::visibleChanged, window, reportWindow);
                QObject::connect(window, &QWindow::widthChanged, window, reportWindow);
                QObject::connect(window, &QWindow::heightChanged, window, reportWindow);
                QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window, [reportWindow] {
                    qInfo() << "OCEAN_QA scene-graph-initialized";
                    reportWindow();
                });
                QObject::connect(window, &QQuickWindow::frameSwapped, window, [window, reportWindow] {
                    static bool firstFrame = true;
                    if (!firstFrame)
                        return;
                    firstFrame = false;
                    qInfo() << "OCEAN_QA first-frame-swapped";
                    reportWindow();
                });
                QTimer::singleShot(1500, window, reportWindow);
            });
        QObject::connect(&controller, &AppController::registryChanged, &app, [&controller] {
            qInfo() << "OCEAN_QA application-model apps=" << controller.installedApps().size()
                    << "favorites=" << controller.favoriteApps().size()
                    << "unpinned=" << controller.unpinnedApps().size()
                    << "artwork=" << controller.appArtwork().size();
        });
    }
    engine.loadFromModule("OceanLauncher", "Main");

    return QGuiApplication::exec();
}
