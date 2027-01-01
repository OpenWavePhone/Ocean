#include "LayerShellServer.h"
#include <QtTest>
#include <QtWaylandCompositor/QWaylandCompositor>
#include <cstring>
#include <memory>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#define namespace nameSpace
#include "layer-shell-client.h"
#undef namespace

struct Panel {
    wl_surface *surface = nullptr;
    zwlr_layer_surface_v1 *layer = nullptr;
    wl_buffer *buffer = nullptr;
    int configures = 0;
    int width = 0;
    int height = 0;
    bool closed = false;
};

class Client
{
public:
    static inline QWaylandCompositor *server = nullptr;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    zwlr_layer_shell_v1 *shell = nullptr;
    std::vector<std::unique_ptr<Panel>> panels;

    explicit Client(const char *socket)
    {
        display = wl_display_connect(socket);
        if (!display)
            return;
        static const wl_registry_listener listener = {
            [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
                auto *self = static_cast<Client *>(data);
                if (!std::strcmp(interface, "wl_compositor"))
                    self->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, 4));
                else if (!std::strcmp(interface, "wl_shm"))
                    self->shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
                else if (!std::strcmp(interface, "zwlr_layer_shell_v1"))
                    self->shell = static_cast<zwlr_layer_shell_v1 *>(
                        wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, std::min(version, 4u)));
            },
            [](void *, wl_registry *, uint32_t) {}
        };
        registry = wl_display_get_registry(display);
        wl_registry_add_listener(registry, &listener, this);
        pump();
    }

    ~Client()
    {
        if (display)
            wl_display_disconnect(display);
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }

    void pump()
    {
        for (int i = 0; i < 8; ++i) {
            wl_display_flush(display);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            if (server)
                server->processWaylandEvents();
            while (wl_display_prepare_read(display) != 0)
                wl_display_dispatch_pending(display);
            pollfd ready { wl_display_get_fd(display), POLLIN, 0 };
            if (poll(&ready, 1, 2) > 0)
                wl_display_read_events(display);
            else
                wl_display_cancel_read(display);
            wl_display_dispatch_pending(display);
        }
    }

    Panel *create(uint32_t width, uint32_t height, uint32_t anchor, const char *name = "timer",
                  int margin = 0, int zone = 0, uint32_t keyboard = 0)
    {
        static const zwlr_layer_surface_v1_listener listener = {
            [](void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t width, uint32_t height) {
                auto *panel = static_cast<Panel *>(data);
                ++panel->configures;
                panel->width = int(width);
                panel->height = int(height);
                zwlr_layer_surface_v1_ack_configure(layer, serial);
            },
            [](void *data, zwlr_layer_surface_v1 *) { static_cast<Panel *>(data)->closed = true; }
        };
        panels.push_back(std::make_unique<Panel>());
        Panel *panel = panels.back().get();
        panel->surface = wl_compositor_create_surface(compositor);
        panel->layer = zwlr_layer_shell_v1_get_layer_surface(shell, panel->surface, nullptr,
                                                             ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, name);
        zwlr_layer_surface_v1_add_listener(panel->layer, &listener, panel);
        zwlr_layer_surface_v1_set_size(panel->layer, width, height);
        zwlr_layer_surface_v1_set_anchor(panel->layer, anchor);
        zwlr_layer_surface_v1_set_margin(panel->layer, margin, margin, margin, margin);
        zwlr_layer_surface_v1_set_exclusive_zone(panel->layer, zone);
        zwlr_layer_surface_v1_set_keyboard_interactivity(panel->layer, keyboard);
        wl_surface_commit(panel->surface);
        pump();
        return panel;
    }

    void draw(Panel *panel)
    {
        QVERIFY(panel->width > 0 && panel->height > 0);
        const int stride = panel->width * 4;
        const int size = stride * panel->height;
        const int fd = memfd_create("panel", MFD_CLOEXEC);
        QVERIFY(fd >= 0 && ftruncate(fd, size) == 0);
        wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
        panel->buffer = wl_shm_pool_create_buffer(pool, 0, panel->width, panel->height, stride, WL_SHM_FORMAT_ARGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
        wl_surface_attach(panel->surface, panel->buffer, 0, 0);
        wl_surface_commit(panel->surface);
        pump();
    }
};

class PanelTests : public QObject
{
    Q_OBJECT

    static constexpr uint32_t Top = 1, Bottom = 2, Left = 4, Right = 8;
    QTemporaryDir m_runtime;
    std::unique_ptr<QWaylandCompositor> m_compositor;
    std::unique_ptr<LayerShellServer> m_server;
    std::unique_ptr<Client> m_client;
    QList<QPointer<LayerSurface>> m_requests;
    QList<int> m_pids;

    static QObject *first(const QVariantList &list) { return list.value(0).value<QObject *>(); }
    LayerSurface *panelAt(int index) const
    {
        return qobject_cast<LayerSurface *>(m_server->panels().value(index).value<QObject *>());
    }
    LayerSurface *admitted(Panel *panel, const QString &owner = QStringLiteral("com.example.timer"), int scale = 1)
    {
        LayerSurface *request = m_requests.last();
        request->admit(owner, scale);
        m_client->pump();
        m_client->draw(panel);
        return request;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_runtime.isValid());
        qputenv("XDG_RUNTIME_DIR", m_runtime.path().toUtf8());
    }

    void init()
    {
        static int number = 0;
        const QByteArray socket = "panels-" + QByteArray::number(++number);
        m_compositor = std::make_unique<QWaylandCompositor>();
        m_compositor->setSocketName(socket);
        m_server = std::make_unique<LayerShellServer>();
        m_server->setExtensionContainer(m_compositor.get());
        m_compositor->create();
        Client::server = m_compositor.get();
        m_server->initialize();
        m_server->setOutputSize(QSize(768, 1366));
        m_server->setPanelArea(QRect(12, 78, 744, 1232));
        m_server->setAcceptsPanels(true);
        m_requests.clear();
        m_pids.clear();
        connect(m_server.get(), &LayerShellServer::panelRequested, this, [this](LayerSurface *panel, int pid) {
            m_requests.append(panel);
            m_pids.append(pid);
        });
        m_client = std::make_unique<Client>(socket.constData());
        QVERIFY(m_client->display && m_client->compositor && m_client->shm && m_client->shell);
    }

    void cleanup()
    {
        m_client.reset();
        m_server.reset();
        Client::server = nullptr;
        m_compositor.reset();
    }

    void refusesPanelsUnlessTheShellAcceptsThem()
    {
        m_server->setAcceptsPanels(false);
        Panel *panel = m_client->create(200, 100, Top);
        QVERIFY(panel->closed);
        QCOMPARE(panel->configures, 0);
        QVERIFY(m_requests.isEmpty());
        QVERIFY(m_server->panels().isEmpty());
    }

    void holdsAPanelUntilItIsAdmitted()
    {
        Panel *panel = m_client->create(200, 100, Top);
        QCOMPARE(m_requests.size(), 1);
        QCOMPARE(m_pids.first(), int(getpid()));
        QCOMPARE(panel->configures, 0);
        QVERIFY(!panel->closed);
        QVERIFY(m_server->panels().isEmpty());
        LayerSurface *surface = admitted(panel);
        QCOMPARE(panel->configures, 1);
        QCOMPARE(QSize(panel->width, panel->height), QSize(200, 100));
        QCOMPARE(m_server->panels().size(), 1);
        QVERIFY(m_server->surfaces().isEmpty());
        QVERIFY(surface->mapped());
        QCOMPARE(surface->owner(), QStringLiteral("com.example.timer"));
        QCOMPARE(surface->geometry(), QRect(284, 78, 200, 100));
    }

    void refusingClosesThePanel()
    {
        Panel *panel = m_client->create(200, 100, Top);
        m_requests.last()->refuse();
        m_client->pump();
        QVERIFY(panel->closed);
        QVERIFY(m_server->panels().isEmpty());
    }

    void keepsPanelsSmallAndOutOfTheWay()
    {
        Panel *wide = m_client->create(0, 4000, Top | Left | Right, "wide", 0, 400, 1);
        LayerSurface *surface = admitted(wide);
        QCOMPARE(QSize(wide->width, wide->height), QSize(653, 384));
        QCOMPARE(surface->keyboardInteractivity(), 0);
        QCOMPARE(m_server->insets(), QMargins());
        QVERIFY(QRect(12, 78, 744, 1232).contains(surface->geometry()));
        Panel *tiny = m_client->create(2, 2, Bottom | Right, "tiny", 20);
        LayerSurface *corner = admitted(tiny);
        QCOMPARE(QSize(tiny->width, tiny->height), QSize(64, 64));
        QCOMPARE(corner->geometry(), QRect(756 - 20 - 64, 1310 - 20 - 64, 64, 64));
        Panel *third = m_client->create(100, 100, Top, "third");
        QVERIFY(third->closed);
        QCOMPARE(m_requests.size(), 2);
    }

    void movesOnlyInsideItsAreaAndStaysThere()
    {
        Panel *panel = m_client->create(200, 100, Top);
        LayerSurface *surface = admitted(panel);
        surface->moveTo(-500, -500);
        QCOMPARE(surface->geometry().topLeft(), QPoint(12, 78));
        surface->moveTo(5000, 5000);
        QCOMPARE(surface->geometry(), QRect(756 - 200, 1310 - 100, 200, 100));
        surface->moveTo(100, 500);
        QCOMPARE(surface->geometry().topLeft(), QPoint(100, 500));
        QCOMPARE(panel->configures, 1);
        zwlr_layer_surface_v1_destroy(panel->layer);
        wl_surface_destroy(panel->surface);
        m_client->pump();
        QVERIFY(m_server->panels().isEmpty());
        Panel *again = m_client->create(200, 100, Top);
        QCOMPARE(admitted(again)->geometry().topLeft(), QPoint(100, 500));
    }

    void dismissingClosesThePanel()
    {
        Panel *panel = m_client->create(200, 100, Top);
        admitted(panel)->dismiss();
        m_client->pump();
        QVERIFY(panel->closed);
        QVERIFY(m_server->panels().isEmpty());
    }

    void followsTheApplicationScale()
    {
        Panel *panel = m_client->create(150, 80, Top);
        LayerSurface *surface = admitted(panel, QStringLiteral("com.example.timer"), 2);
        QCOMPARE(QSize(panel->width, panel->height), QSize(150, 80));
        QCOMPARE(surface->geometry().size(), QSize(300, 160));
    }

    void staysSmallAfterRotation()
    {
        Panel *panel = m_client->create(0, 4000, Top | Left | Right);
        LayerSurface *surface = admitted(panel);
        m_server->setPanelArea(QRect(12, 78, 1342, 626));
        m_server->setOutputSize(QSize(1366, 768));
        m_client->pump();
        QCOMPARE(QSize(panel->width, panel->height), QSize(653, 384));
        QVERIFY(QRect(12, 78, 1342, 626).contains(surface->geometry()));
    }

    void leavesTheKeyboardAsItWas()
    {
        m_server->setTrustedExecutables({ QCoreApplication::applicationFilePath() });
        m_client->create(0, 300, Bottom | Left | Right, "keyboard", 0, 300);
        QVERIFY(m_requests.isEmpty());
        QCOMPARE(m_server->surfaces().size(), 1);
        QVERIFY(m_server->panels().isEmpty());
        Panel *keyboard = m_client->panels.back().get();
        QCOMPARE(QSize(keyboard->width, keyboard->height), QSize(768, 300));
        m_client->draw(keyboard);
        QCOMPARE(m_server->exclusiveBottom(), 300);
        QVERIFY(first(m_server->surfaces()));
    }

    void followsTheKeyboardsHeight()
    {
        m_server->setTrustedExecutables({ QCoreApplication::applicationFilePath() });
        Panel *keyboard = m_client->create(0, 300, Bottom | Left | Right, "keyboard", 0, 300);
        m_client->draw(keyboard);
        QCOMPARE(m_server->exclusiveBottom(), 300);
        for (const int height : { 200, 250, 0 }) {
            zwlr_layer_surface_v1_set_exclusive_zone(keyboard->layer, height);
            wl_surface_commit(keyboard->surface);
            m_client->pump();
            QCOMPARE(m_server->exclusiveBottom(), height);
        }
    }

    void movesPanelsAboveTheKeyboard()
    {
        Panel *panel = m_client->create(200, 100, Bottom);
        LayerSurface *surface = admitted(panel);
        QCOMPARE(surface->geometry().bottom(), 1309);
        m_server->setTrustedExecutables({ QCoreApplication::applicationFilePath() });
        Panel *keyboard = m_client->create(0, 300, Bottom | Left | Right, "keyboard", 0, 300);
        m_client->draw(keyboard);
        QCOMPARE(surface->geometry().bottom(), 1366 - 300 - 1);
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    PanelTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_panels.moc"
