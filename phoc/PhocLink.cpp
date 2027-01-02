#include "PhocLink.h"

#include "Clipboard.h"
#include "qwayland-input-method-unstable-v2.h"
#include "qwayland-phosh-private.h"
#include "qwayland-security-context-v1.h"
#include "qwayland-virtual-keyboard-unstable-v1.h"
#include "qwayland-wlr-foreign-toplevel-management-unstable-v1.h"
#include "qwayland-wlr-layer-shell-unstable-v1.h"
#include "qwayland-wlr-output-management-unstable-v1.h"
#include "qwayland-wlr-screencopy-unstable-v1.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QJSEngine>
#include <QQuickWindow>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QTransform>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <algorithm>
#include <fcntl.h>
#include <functional>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

// A file in memory that is shared with phoc.
int memoryFile(const char *name, const void *content, size_t size)
{
    const int file = memfd_create(name, MFD_CLOEXEC);
    if (file < 0)
        return -1;
    if (ftruncate(file, off_t(size)) || (content && pwrite(file, content, size, 0) != ssize_t(size))) {
        close(file);
        return -1;
    }
    return file;
}

wl_buffer *sharedBuffer(wl_shm *shm, int file, int width, int height, int stride, uint32_t format)
{
    wl_shm_pool *pool = wl_shm_create_pool(shm, file, stride * height);
    wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride, format);
    wl_shm_pool_destroy(pool);
    return buffer;
}

// Receives one picture and deletes itself.
class Frame final : public QtWayland::zwlr_screencopy_frame_v1
{
public:
    using Done = std::function<void(const QImage &)>;

    Frame(struct ::zwlr_screencopy_frame_v1 *object, wl_shm *shm, Done done)
        : QtWayland::zwlr_screencopy_frame_v1(object), m_shm(shm), m_done(std::move(done)) {}

private:
    ~Frame() override
    {
        destroy();
        if (m_buffer)
            wl_buffer_destroy(m_buffer);
        if (m_memory)
            munmap(m_memory, size_t(m_stride) * size_t(m_height));
    }

    void finish(const QImage &image)
    {
        const Done done = std::move(m_done);
        delete this;
        done(image);
    }

    void zwlr_screencopy_frame_v1_buffer(uint32_t format, uint32_t width, uint32_t height, uint32_t stride) override
    {
        if (m_buffer)
            return;
        switch (format) {
        case WL_SHM_FORMAT_ARGB8888: m_format = QImage::Format_ARGB32_Premultiplied; break;
        case WL_SHM_FORMAT_XRGB8888: m_format = QImage::Format_RGB32; break;
        case WL_SHM_FORMAT_ABGR8888: m_format = QImage::Format_RGBA8888_Premultiplied; break;
        case WL_SHM_FORMAT_XBGR8888: m_format = QImage::Format_RGBX8888; break;
        default: break;
        }
        if (m_format == QImage::Format_Invalid || !width || !height || width > 16384 || height > 16384
            || stride < width * 4 || stride > 16384 * 4) {
            qWarning() << "phoc offered a picture that can't be read, format" << Qt::hex << format;
            finish({});
            return;
        }
        m_width = int(width);
        m_height = int(height);
        m_stride = int(stride);
        const size_t size = size_t(stride) * height;
        const int file = memoryFile("ocean-picture", nullptr, size);
        void *memory = file < 0 ? MAP_FAILED : mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
        if (memory == MAP_FAILED) {
            if (file >= 0)
                close(file);
            finish({});
            return;
        }
        m_memory = memory;
        m_buffer = sharedBuffer(m_shm, file, m_width, m_height, m_stride, format);
        close(file);
        copy(m_buffer);
    }

    void zwlr_screencopy_frame_v1_flags(uint32_t flags) override { m_flipped = flags & flags_y_invert; }

    void zwlr_screencopy_frame_v1_ready(uint32_t, uint32_t, uint32_t) override
    {
        const QImage shared(static_cast<const uchar *>(m_memory), m_width, m_height, m_stride, m_format);
        finish(m_flipped ? shared.flipped(Qt::Vertical) : shared.copy());
    }

    void zwlr_screencopy_frame_v1_failed() override { finish({}); }

    wl_shm *m_shm;
    Done m_done;
    wl_buffer *m_buffer = nullptr;
    void *m_memory = nullptr;
    int m_width = 0;
    int m_height = 0;
    int m_stride = 0;
    QImage::Format m_format = QImage::Format_Invalid;
    bool m_flipped = false;
};

// The role of the shell's own window.
class ShellSurface final : public QtWaylandClient::QWaylandShellSurface, public QtWayland::zwlr_layer_surface_v1
{
public:
    ShellSurface(struct ::zwlr_layer_surface_v1 *object, QtWaylandClient::QWaylandWindow *window, bool keyboard)
        : QtWaylandClient::QWaylandShellSurface(window), QtWayland::zwlr_layer_surface_v1(object)
    {
        set_size(0, 0);
        set_anchor(anchor_top | anchor_bottom | anchor_left | anchor_right);
        // Over the reserved room as well.
        set_exclusive_zone(-1);
        setKeyboard(keyboard);
    }
    ~ShellSurface() override { destroy(); }

    void setKeyboard(bool wanted)
    {
        set_keyboard_interactivity(wanted ? keyboard_interactivity_exclusive : keyboard_interactivity_none);
    }

    void applyConfigure() override
    {
        if (m_serial == m_applied)
            return;
        m_applied = m_serial;
        m_configured = true;
        ack_configure(m_serial);
        if (!m_size.isEmpty())
            resizeFromApplyConfigure(m_size);
        window()->updateExposure();
    }

    bool isExposed() const override { return m_configured; }

private:
    void zwlr_layer_surface_v1_configure(uint32_t serial, uint32_t width, uint32_t height) override
    {
        m_serial = serial;
        m_size = QSize(int(width), int(height));
        if (m_configured)
            window()->applyConfigureWhenPossible();
        else
            applyConfigure();
    }

    // The screen went away. Starting again is the only way to get a new surface.
    void zwlr_layer_surface_v1_closed() override
    {
        qCritical() << "phoc closed the shell's window";
        QCoreApplication::exit(1);
    }

    QSize m_size;
    uint32_t m_serial = 0;
    uint32_t m_applied = UINT32_MAX;
    bool m_configured = false;
};

class Shell final : public QtWaylandClient::QWaylandShellIntegrationTemplate<Shell>,
                    public QtWayland::zwlr_layer_shell_v1
{
public:
    Shell() : QtWaylandClient::QWaylandShellIntegrationTemplate<Shell>(4) {}

    QtWaylandClient::QWaylandShellSurface *createShellSurface(QtWaylandClient::QWaylandWindow *window) override
    {
        if (!isActive())
            return nullptr;
        surface = new ShellSurface(get_layer_surface(window->wlSurface(), nullptr, layer_overlay,
                                                     QStringLiteral("ocean")), window, keyboard);
        return surface;
    }

    QPointer<ShellSurface> surface;
    bool keyboard = true;
};

// An invisible line at an edge of the screen. Windows keep away from it.
class Edge final : public QtWayland::zwlr_layer_surface_v1
{
public:
    Edge(QtWayland::zwlr_layer_shell_v1 *shell, wl_compositor *compositor, wl_shm *shm, wl_output *output, bool top)
        : m_shm(shm), m_surface(wl_compositor_create_surface(compositor))
    {
        wl_region *nothing = wl_compositor_create_region(compositor);
        wl_surface_set_input_region(m_surface, nothing);
        wl_region_destroy(nothing);
        init(shell->get_layer_surface(m_surface, output, QtWayland::zwlr_layer_shell_v1::layer_top,
                                      QStringLiteral("ocean-edge")));
        set_size(0, 1);
        set_anchor((top ? anchor_top : anchor_bottom) | anchor_left | anchor_right);
        wl_surface_commit(m_surface);
    }

    ~Edge() override
    {
        destroy();
        wl_surface_destroy(m_surface);
        if (m_buffer)
            wl_buffer_destroy(m_buffer);
    }

    void reserve(int height)
    {
        if (m_height == height)
            return;
        m_height = height;
        set_exclusive_zone(height);
        wl_surface_commit(m_surface);
    }

private:
    void zwlr_layer_surface_v1_configure(uint32_t serial, uint32_t, uint32_t) override
    {
        ack_configure(serial);
        if (!m_buffer) {
            const uint32_t transparent = 0;
            const int file = memoryFile("ocean-edge", &transparent, sizeof transparent);
            if (file < 0)
                return;
            m_buffer = sharedBuffer(m_shm, file, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
            close(file);
            wl_surface_attach(m_surface, m_buffer, 0, 0);
        }
        wl_surface_commit(m_surface);
    }

    wl_shm *m_shm;
    wl_surface *m_surface;
    wl_buffer *m_buffer = nullptr;
    int m_height = 0;
};

class SideButtons final : public QtWayland::phosh_private_keyboard_event
{
public:
    SideButtons(struct ::phosh_private_keyboard_event *object, std::function<void(int, bool)> pressed)
        : QtWayland::phosh_private_keyboard_event(object), m_pressed(std::move(pressed))
    {
        for (auto it = m_names.cbegin(); it != m_names.cend(); ++it)
            grab_accelerator_request(it.key());
    }
    ~SideButtons() override { destroy(); }

private:
    void phosh_private_keyboard_event_grab_success_event(const QString &name, uint32_t action) override
    {
        m_actions.insert(action, m_names.value(name));
    }
    void phosh_private_keyboard_event_grab_failed_event(const QString &name, uint32_t error) override
    {
        qWarning().noquote() << "phoc doesn't give the shell the key" << name << "- error" << error;
    }
    void phosh_private_keyboard_event_accelerator_activated_event(uint32_t action, uint32_t) override
    {
        report(action, true);
    }
    void phosh_private_keyboard_event_accelerator_released_event(uint32_t action, uint32_t) override
    {
        report(action, false);
    }
    void report(uint32_t action, bool pressed)
    {
        if (const int key = m_actions.value(action))
            m_pressed(key, pressed);
    }

    // F6 to F8 stand for them on a computer's keyboard. phoc needs a patch to give those to the shell.
    const QHash<QString, int> m_names{
        {QStringLiteral("XF86PowerOff"), Qt::Key_PowerOff}, {QStringLiteral("XF86AudioRaiseVolume"), Qt::Key_VolumeUp},
        {QStringLiteral("XF86AudioLowerVolume"), Qt::Key_VolumeDown},
        {QStringLiteral("F8"), Qt::Key_F8}, {QStringLiteral("F7"), Qt::Key_F7}, {QStringLiteral("F6"), Qt::Key_F6}};
    QHash<uint32_t, int> m_actions;
    std::function<void(int, bool)> m_pressed;
};

class TextField final : public QtWayland::zwp_input_method_v2
{
public:
    using Changed = std::function<void(bool, bool, bool, bool)>;

    TextField(struct ::zwp_input_method_v2 *object, Changed changed)
        : QtWayland::zwp_input_method_v2(object), m_changed(std::move(changed)) {}
    ~TextField() override { destroy(); }

    void send(const QString &text)
    {
        if (!m_active)
            return;
        commit_string(text);
        commit(m_serial);
    }
    void sendPreedit(const QString &text)
    {
        if (!m_active)
            return;
        const int end = int(text.toUtf8().size());
        set_preedit_string(text, end, end);
        commit(m_serial);
    }
    void sendDelete(int before, int after)
    {
        if (!m_active || (before <= 0 && after <= 0))
            return;
        // The protocol counts bytes, Qt counts UTF-16 units.
        const QString left = QString::fromUtf8(m_text.left(m_cursor));
        const QString right = QString::fromUtf8(m_text.mid(m_cursor));
        delete_surrounding_text(uint32_t(left.right(qMax(0, before)).toUtf8().size()),
                                uint32_t(right.left(qMax(0, after)).toUtf8().size()));
        commit(m_serial);
    }

private:
    void zwp_input_method_v2_activate() override
    {
        m_pending = m_tapped = true;
        m_hint = m_purpose = 0;
        m_text.clear();
        m_cursor = 0;
    }
    void zwp_input_method_v2_deactivate() override { m_pending = false; }
    void zwp_input_method_v2_surrounding_text(const QString &text, uint32_t cursor, uint32_t) override
    {
        m_text = text.toUtf8();
        m_cursor = int(qMin<qsizetype>(cursor, m_text.size()));
    }
    void zwp_input_method_v2_content_type(uint32_t hint, uint32_t purpose) override
    {
        m_hint = hint;
        m_purpose = purpose;
    }
    void zwp_input_method_v2_done() override
    {
        // Numbers from the text input protocol, version 3.
        enum { Digits = 2, Number = 3, Phone = 4, Password = 8, Pin = 9, HiddenText = 0x40, SensitiveData = 0x80 };
        ++m_serial;
        const bool wasActive = std::exchange(m_active, m_pending);
        const bool numeric = m_purpose == Digits || m_purpose == Number || m_purpose == Phone || m_purpose == Pin;
        const bool secret = m_purpose == Password || m_purpose == Pin || (m_hint & (HiddenText | SensitiveData));
        // Typing changes the state as well. That must not bring back a keyboard that was hidden.
        if (std::exchange(m_tapped, false) || wasActive != m_active)
            m_changed(m_active, m_active && numeric, m_active && secret, m_active && m_purpose == Phone);
    }
    void zwp_input_method_v2_unavailable() override
    {
        qWarning() << "phoc already has an on-screen keyboard; Ocean's can't write into applications";
        m_active = m_pending = false;
        m_changed(false, false, false, false);
    }

    Changed m_changed;
    QByteArray m_text;
    int m_cursor = 0;
    uint32_t m_serial = 0;
    uint32_t m_hint = 0;
    uint32_t m_purpose = 0;
    bool m_pending = false;
    bool m_active = false;
    bool m_tapped = false;
};

// Turns the screen. Wayland counts quarter turns to the left.
class ScreenTurner final : public QtWayland::zwlr_output_manager_v1
{
public:
    explicit ScreenTurner(std::function<void()> turned) : m_turned(std::move(turned)) {}

    int angle() const { return degrees(m_transform - m_upright); }
    // Against the panel itself, which may be built in on its side.
    int panelAngle() const { return degrees(m_transform); }

    void turn(int angle)
    {
        // The third bit stands for a mirrored picture.
        m_wanted = (m_upright & 4) | ((m_upright + (angle > 0 ? 3 : angle < 0 ? 1 : 0)) & 3);
        apply();
    }

private:
    struct Head final : public QtWayland::zwlr_output_head_v1
    {
        explicit Head(struct ::zwlr_output_head_v1 *object) : QtWayland::zwlr_output_head_v1(object) {}
        ~Head() override { ::zwlr_output_head_v1_destroy(object()); }

        void zwlr_output_head_v1_name(const QString &value) override { name = value; }
        // Never release a mode in newer versions of the protocol: wlroots counts on it when it tells the current one.
        void zwlr_output_head_v1_mode(struct ::zwlr_output_mode_v1 *mode) override { ::zwlr_output_mode_v1_destroy(mode); }
        void zwlr_output_head_v1_enabled(int32_t value) override { enabled = value; }
        void zwlr_output_head_v1_transform(int32_t value) override { transform = value; }
        void zwlr_output_head_v1_finished() override { finished = true; }

        QString name;
        int transform = WL_OUTPUT_TRANSFORM_NORMAL;
        bool enabled = false;
        bool finished = false;
    };

    struct Request final : public QtWayland::zwlr_output_configuration_v1
    {
        Request(struct ::zwlr_output_configuration_v1 *object, ScreenTurner *turner)
            : QtWayland::zwlr_output_configuration_v1(object), turner(turner) {}
        ~Request() override { destroy(); }

        // These delete the request, so nothing may follow.
        void zwlr_output_configuration_v1_succeeded() override { turner->answered(true); }
        void zwlr_output_configuration_v1_failed() override { turner->answered(false); }
        // Something else about the screens changed at the same moment.
        void zwlr_output_configuration_v1_cancelled() override { turner->answered(true); }

        ScreenTurner *turner;
    };

    static int degrees(int transform)
    {
        constexpr int turns[] = {0, -90, 180, 90};
        return turns[transform & 3];
    }

    // The screen that the shell's window is on.
    Head *head() const
    {
        const QScreen *screen = QGuiApplication::primaryScreen();
        Head *first = nullptr;
        for (const auto &head : m_heads) {
            if (!head->enabled)
                continue;
            if (screen && head->name == screen->name())
                return head.get();
            if (!first)
                first = head.get();
        }
        return first;
    }

    // phoc starts with the screen upright, and leaves it turned when only the shell starts again. So the first shell
    // that sees it makes a note, which is gone after the phone's next start.
    static int upright(int transform)
    {
        QFile note(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/ocean-upright"));
        if (note.open(QIODevice::ReadOnly)) {
            bool ok = false;
            const int noted = note.readAll().toInt(&ok);
            return ok ? noted & 7 : transform;
        }
        if (!note.open(QIODevice::WriteOnly) || note.write(QByteArray::number(transform)) < 1)
            qWarning().noquote() << "Can't note how the screen is turned:" << note.errorString();
        return transform;
    }

    void zwlr_output_manager_v1_head(struct ::zwlr_output_head_v1 *object) override
    {
        m_heads.push_back(std::make_unique<Head>(object));
    }

    void zwlr_output_manager_v1_done(uint32_t serial) override
    {
        m_serial = serial;
        m_heads.erase(std::remove_if(m_heads.begin(), m_heads.end(), [](const auto &head) { return head->finished; }),
                      m_heads.end());
        const Head *shown = head();
        if (!shown)
            return;
        const int before = angle();
        m_transform = shown->transform;
        if (!std::exchange(m_known, true)) {
            m_upright = upright(m_transform);
            m_wanted = m_transform;
        }
        if (angle() != before)
            m_turned();
        apply();
    }

    void apply()
    {
        const Head *shown = head();
        if (m_request || !shown || m_wanted == shown->transform)
            return;
        m_request = std::make_unique<Request>(create_configuration(m_serial), this);
        // Whatever isn't mentioned about a screen stays, but every screen has to be mentioned.
        for (const auto &head : m_heads) {
            if (!head->enabled) {
                m_request->disable_head(head->object());
                continue;
            }
            auto *settings = m_request->enable_head(head->object());
            if (head.get() == shown)
                zwlr_output_configuration_head_v1_set_transform(settings, m_wanted);
            zwlr_output_configuration_head_v1_destroy(settings);
        }
        m_request->apply();
    }

    void answered(bool possible)
    {
        m_request.reset();
        if (!possible) {
            qWarning() << "phoc can't turn the screen";
            m_wanted = m_transform;
        }
        // It may have to turn further in the meantime, or back.
        apply();
    }

    std::function<void()> m_turned;
    std::vector<std::unique_ptr<Head>> m_heads;
    std::unique_ptr<Request> m_request;
    uint32_t m_serial = 0;
    int m_wanted = 0;
    int m_transform = 0;
    int m_upright = 0;
    bool m_known = false;
};

struct SpecialKey {
    int key;
    uint32_t code; // from linux/input-event-codes.h
    const char *symbol;
};
constexpr SpecialKey specialKeys[] = {
    {Qt::Key_Escape, 1, "Escape"}, {Qt::Key_Backspace, 14, "BackSpace"}, {Qt::Key_Tab, 15, "Tab"},
    {Qt::Key_Return, 28, "Return"}, {Qt::Key_Home, 102, "Home"}, {Qt::Key_Up, 103, "Up"},
    {Qt::Key_Left, 105, "Left"}, {Qt::Key_Right, 106, "Right"}, {Qt::Key_End, 107, "End"},
    {Qt::Key_Down, 108, "Down"}, {Qt::Key_Delete, 111, "Delete"}, {Qt::Key_Back, 158, "XF86Back"}};

class SpecialKeys final : public QtWayland::zwp_virtual_keyboard_v1
{
public:
    explicit SpecialKeys(struct ::zwp_virtual_keyboard_v1 *object) : QtWayland::zwp_virtual_keyboard_v1(object)
    {
        QByteArray codes, symbols;
        for (const SpecialKey &special : specialKeys) {
            const QByteArray name = "<I" + QByteArray::number(special.code + 8) + '>';
            codes += name + " = " + QByteArray::number(special.code + 8) + ";\n";
            symbols += "key " + name + " { [ " + special.symbol + " ] };\n";
        }
        // Complete in itself, without files from the system's keyboard data.
        const QByteArray map = "xkb_keymap {\nxkb_keycodes \"ocean\" {\nminimum = 8;\nmaximum = 255;\n" + codes
            + "};\nxkb_types \"ocean\" {\ntype \"ONE_LEVEL\" {\nmodifiers = none;\nlevel_name[Level1] = \"Any\";\n};\n};\n"
              "xkb_compatibility \"ocean\" {\ninterpret Any+AnyOf(all) {\naction = NoAction();\n};\n};\n"
              "xkb_symbols \"ocean\" {\n" + symbols + "};\n};\n";
        const int file = memoryFile("ocean-keys", map.constData(), size_t(map.size()) + 1);
        if (file < 0)
            return;
        keymap(WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, file, uint32_t(map.size()) + 1);
        close(file);
        m_ready = true;
    }
    ~SpecialKeys() override { destroy(); }

    void press(int wanted)
    {
        for (const SpecialKey &special : specialKeys) {
            if (special.key != (wanted == Qt::Key_Enter ? int(Qt::Key_Return) : wanted) || !m_ready)
                continue;
            const auto time = uint32_t(QDateTime::currentMSecsSinceEpoch());
            key(time, special.code, WL_KEYBOARD_KEY_STATE_PRESSED);
            key(time, special.code, WL_KEYBOARD_KEY_STATE_RELEASED);
            return;
        }
    }

private:
    bool m_ready = false;
};

}

struct PhocToplevel::Handle final : public QtWayland::zwlr_foreign_toplevel_handle_v1
{
    Handle(struct ::zwlr_foreign_toplevel_handle_v1 *object, PhocToplevel *window, wl_seat *seat,
           std::function<void()> opened)
        : QtWayland::zwlr_foreign_toplevel_handle_v1(object), window(window), seat(seat), opened(std::move(opened)) {}
    ~Handle() override { destroy(); }

    void zwlr_foreign_toplevel_handle_v1_title(const QString &title) override { nextTitle = title; }
    void zwlr_foreign_toplevel_handle_v1_app_id(const QString &appId) override { nextAppId = appId; }
    void zwlr_foreign_toplevel_handle_v1_parent(struct ::zwlr_foreign_toplevel_handle_v1 *parent) override
    {
        dialog = parent != nullptr;
    }
    void zwlr_foreign_toplevel_handle_v1_state(wl_array *states) override
    {
        activated = minimized = fullscreen = false;
        const auto *values = static_cast<const uint32_t *>(states->data);
        for (size_t i = 0; i < states->size / sizeof *values; ++i) {
            activated |= values[i] == state_activated;
            minimized |= values[i] == state_minimized;
            fullscreen |= values[i] == state_fullscreen;
        }
    }
    void zwlr_foreign_toplevel_handle_v1_done() override
    {
        const bool renamed = window->m_appId != nextAppId, retitled = window->m_title != nextTitle;
        const bool changed = window->m_activated != activated || window->m_minimized != minimized
            || window->m_fullscreen != fullscreen;
        window->m_appId = nextAppId;
        window->m_title = nextTitle;
        window->m_activated = activated;
        window->m_minimized = minimized;
        window->m_fullscreen = fullscreen;
        // phoc keeps a dialog with its application's window.
        if (opened && !dialog)
            std::exchange(opened, {})();
        if (renamed)
            emit window->appIdChanged();
        if (retitled)
            emit window->titleChanged();
        if (changed)
            emit window->stateChanged();
    }
    void zwlr_foreign_toplevel_handle_v1_closed() override
    {
        emit window->closed();
        window->deleteLater();
    }

    PhocToplevel *window;
    wl_seat *seat;
    std::function<void()> opened;
    QString nextTitle, nextAppId;
    bool activated = false, minimized = false, fullscreen = false, dialog = false;
};

PhocToplevel::PhocToplevel() = default;
PhocToplevel::~PhocToplevel() = default;

void PhocToplevel::activate()
{
    if (m_minimized)
        m_handle->unset_minimized();
    m_handle->activate(m_handle->seat);
}

struct PhocLink::Private final : public QtWayland::zwlr_foreign_toplevel_manager_v1
{
    explicit Private(PhocLink *link) : link(link) {}
    ~Private() override
    {
        if (applicationSocketAlive >= 0)
            close(applicationSocketAlive);
    }

    static void announced(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
    {
        auto *self = static_cast<Private *>(data);
        const QLatin1StringView which(interface);
        const auto is = [which](const wl_interface *known) { return which == QLatin1StringView(known->name); };
        if (is(&wl_shm_interface))
            self->shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
        else if (is(QtWayland::zwlr_layer_shell_v1::interface()))
            self->layers.init(registry, int(name), int(qMin(version, 3u)));
        else if (is(QtWayland::phosh_private::interface()) && version >= 7)
            self->phosh.init(registry, int(name), int(qMin(version, 8u)));
        else if (is(QtWayland::zwlr_screencopy_manager_v1::interface()))
            self->screen.init(registry, int(name), 1);
        else if (is(QtWayland::wp_security_context_manager_v1::interface()))
            self->security.init(registry, int(name), 1);
        else if (is(QtWayland::zwp_input_method_manager_v2::interface()))
            self->inputMethods.init(registry, int(name), 1);
        else if (is(QtWayland::zwp_virtual_keyboard_manager_v1::interface()))
            self->virtualKeyboards.init(registry, int(name), 1);
        else if (is(QtWayland::ext_data_control_manager_v1::interface()))
            self->copies = static_cast<::ext_data_control_manager_v1 *>(
                wl_registry_bind(registry, name, QtWayland::ext_data_control_manager_v1::interface(), 1));
        else if (is(QtWayland::zwlr_output_manager_v1::interface()))
            self->turner.init(registry, int(name), 1);
        else if (is(QtWayland::zwlr_foreign_toplevel_manager_v1::interface()) && version >= 3)
            self->init(registry, int(name), 3);
    }
    static void removed(void *, wl_registry *, uint32_t) {}

    void zwlr_foreign_toplevel_manager_v1_toplevel(struct ::zwlr_foreign_toplevel_handle_v1 *object) override
    {
        auto *window = new PhocToplevel;
        window->setParent(link);
        window->m_handle = std::make_unique<PhocToplevel::Handle>(object, window, seat,
                                                                  [this, window] { emit link->windowOpened(window); });
    }

    void deliver(const QJSValue &done, const QImage &image) const
    {
        QJSEngine *engine = qjsEngine(link);
        if (!engine || !done.isCallable())
            return;
        const QJSValue result = done.call({engine->toScriptValue(image)});
        if (result.isError())
            qWarning().noquote() << "Ocean picture:" << result.toString();
    }

    PhocLink *link;
    wl_seat *seat = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    QtWayland::zwlr_layer_shell_v1 layers;
    QtWayland::phosh_private phosh;
    QtWayland::zwlr_screencopy_manager_v1 screen;
    QtWayland::wp_security_context_manager_v1 security;
    QtWayland::zwp_input_method_manager_v2 inputMethods;
    QtWayland::zwp_virtual_keyboard_manager_v1 virtualKeyboards;
    ScreenTurner turner{[this] { emit link->angleChanged(); }};
    Shell shell;
    QPointer<QQuickWindow> window;
    QTimer fieldLeft;
    std::unique_ptr<Edge> top, bottom;
    std::unique_ptr<SideButtons> buttons;
    std::unique_ptr<TextField> field;
    std::unique_ptr<SpecialKeys> keys;
    struct ::ext_data_control_manager_v1 *copies = nullptr;
    std::unique_ptr<Clipboard> clipboard;
    int applicationSocketAlive = -1;
    bool up = false;
};

PhocLink::PhocLink(QObject *parent)
    : QObject(parent), d(std::make_unique<Private>(this))
{
}

PhocLink::~PhocLink() = default;

QString PhocLink::start()
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland || !wayland->display())
        return QStringLiteral("not in a Wayland session");
    d->seat = wayland->seat();
    d->compositor = wayland->compositor();
    static const wl_registry_listener listener{Private::announced, Private::removed};
    wl_registry *registry = wl_display_get_registry(wayland->display());
    wl_registry_add_listener(registry, &listener, d.get());
    wl_display_roundtrip(wayland->display());

    QStringList missing;
    const auto need = [&missing](bool there, const char *what) {
        if (!there)
            missing.append(QLatin1String(what));
    };
    need(d->seat && d->compositor && d->shm, "a seat and shared memory");
    need(d->layers.isInitialized(), "zwlr_layer_shell_v1");
    need(d->phosh.isInitialized(), "phosh_private version 7");
    need(d->isInitialized(), "zwlr_foreign_toplevel_manager_v1 version 3");
    need(d->screen.isInitialized(), "zwlr_screencopy_manager_v1");
    need(d->security.isInitialized(), "wp_security_context_manager_v1");
    need(d->inputMethods.isInitialized(), "zwp_input_method_manager_v2");
    need(d->virtualKeyboards.isInitialized(), "zwp_virtual_keyboard_manager_v1");
    need(d->turner.isInitialized(), "zwlr_output_manager_v1");
    need(d->copies, "ext_data_control_manager_v1");
    if (!missing.isEmpty())
        return QStringLiteral("the Wayland session doesn't offer ") + missing.join(QStringLiteral(", "));

    d->buttons = std::make_unique<SideButtons>(d->phosh.get_keyboard_event(),
                                               [this](int key, bool pressed) { emit phoneKey(key, pressed); });
    d->field = std::make_unique<TextField>(d->inputMethods.get_input_method(d->seat),
        [this](bool active, bool numeric, bool secret, bool phone) {
            if (!active) {
                d->fieldLeft.start();
                return;
            }
            d->fieldLeft.stop();
            emit textFieldChanged(true, numeric, secret, phone);
        });
    // A field that is tapped again goes off and on, and the keyboard shouldn't flicker.
    d->fieldLeft.setSingleShot(true);
    d->fieldLeft.setInterval(50);
    connect(&d->fieldLeft, &QTimer::timeout, this, [this] { emit textFieldChanged(false, false, false, false); });
    d->keys = std::make_unique<SpecialKeys>(d->virtualKeyboards.create_virtual_keyboard(d->seat));
    d->clipboard = std::make_unique<Clipboard>(wayland->display(), d->copies, d->seat);
    // The shell starts with the screen as it is, so wait for phoc to describe it.
    wl_display_roundtrip(wayland->display());
    return {};
}

void PhocLink::keepClipboard()
{
    if (d->clipboard)
        d->clipboard->keep();
}

QObjectList PhocLink::windows() const
{
    QObjectList list;
    for (auto *window : findChildren<PhocToplevel *>(Qt::FindDirectChildrenOnly)) {
        // The others follow with windowOpened().
        if (!window->m_handle->opened)
            list.append(window);
    }
    return list;
}

QString PhocLink::openApplicationSocket(const QString &name)
{
    const QByteArray path = QFile::encodeName(qEnvironmentVariable("XDG_RUNTIME_DIR") + u'/' + name);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof address.sun_path))
        return QStringLiteral("the socket's path is too long");
    memcpy(address.sun_path, path.constData(), size_t(path.size()));
    const auto *where = reinterpret_cast<const sockaddr *>(&address);

    // A shell that crashed leaves its socket file behind. Take the name over only if nobody answers there any more.
    struct stat old{};
    if (!lstat(path.constData(), &old)) {
        const int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        const bool answers = probe >= 0 && !::connect(probe, where, sizeof address);
        if (probe >= 0)
            close(probe);
        if (answers || !S_ISSOCK(old.st_mode) || old.st_uid != getuid() || unlink(path.constData()))
            return QStringLiteral("%1 is in use").arg(QFile::decodeName(path));
    }
    const int listening = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    int alive[2] = {-1, -1};
    if (listening < 0 || bind(listening, where, sizeof address) || listen(listening, 128) || pipe2(alive, O_CLOEXEC)) {
        const QString reason = qt_error_string(errno);
        if (listening >= 0)
            close(listening);
        return reason;
    }
    // phoc accepts the connections, until the other end of the pipe closes together with this process.
    QtWayland::wp_security_context_v1 context(d->security.create_listener(listening, alive[0]));
    context.set_sandbox_engine(QStringLiteral("org.openwave"));
    context.commit();
    context.destroy();
    close(listening);
    close(alive[0]);
    d->applicationSocketAlive = alive[1];
    // Wait until phoc has it, because applications may connect as soon as this returns.
    wl_display_roundtrip(qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display());
    return {};
}

bool PhocLink::attach(QQuickWindow *window)
{
    QSurfaceFormat format = window->format();
    format.setAlphaBufferSize(8);
    window->setFormat(format);
    window->create();
    auto *platform = dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
    if (!platform || !d->shell.initialize(platform->display()))
        return false;
    platform->setShellIntegration(&d->shell);
    d->window = window;
    window->installEventFilter(this);
    auto *screen = window->screen()->nativeInterface<QNativeInterface::QWaylandScreen>();
    wl_output *output = screen ? screen->output() : nullptr;
    d->top = std::make_unique<Edge>(&d->layers, d->compositor, d->shm, output, true);
    d->bottom = std::make_unique<Edge>(&d->layers, d->compositor, d->shm, output, false);
    connect(window, &QQuickWindow::frameSwapped, this, [this] {
        if (d->up)
            return;
        d->up = true;
        d->phosh.set_shell_state(QtWayland::phosh_private::shell_state_up);
    }, Qt::QueuedConnection);
    return true;
}

qreal PhocLink::windowScale() const
{
    return d->window ? d->window->devicePixelRatio() : 1;
}

int PhocLink::angle() const
{
    return d->turner.angle();
}

void PhocLink::setAnimations(bool wanted)
{
    // phoc looks at GSettings for this, which are in a file of its own. See openwave-phoc.service.
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/phoc/glib-2.0/settings");
    QDir().mkpath(folder);
    QSaveFile file(folder + QStringLiteral("/keyfile"));
    const bool written = file.open(QIODevice::WriteOnly)
        && file.write(QByteArrayLiteral("[org/gnome/desktop/interface]\nenable-animations=") + (wanted ? "true\n" : "false\n")) > 0 && file.commit();
    if (!written)
        qWarning().noquote() << "Ocean can't tell phoc about animations:" << file.errorString();
}

void PhocLink::turn(int angle)
{
    d->turner.turn(angle);
}

bool PhocLink::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::DevicePixelRatioChange)
        emit windowScaleChanged();
    return QObject::eventFilter(watched, event);
}

void PhocLink::setTouchAreas(bool everywhere, const QVariantList &areas)
{
    if (!d->window)
        return;
    QRegion region;
    if (!everywhere) {
        for (const QVariant &area : areas)
            region += area.toRectF().toAlignedRect();
        // An empty mask would mean the whole window.
        if (region.isEmpty())
            region = QRect(0, 0, 1, 1);
    }
    if (region == d->window->mask())
        return;
    d->window->setMask(region);
    d->window->update();
}

void PhocLink::setKeyboardFocus(bool wanted)
{
    if (d->shell.keyboard == wanted)
        return;
    d->shell.keyboard = wanted;
    if (!d->shell.surface)
        return;
    d->shell.surface->setKeyboard(wanted);
    if (d->window)
        d->window->update();
}

void PhocLink::reserve(int top, int bottom)
{
    if (d->top)
        d->top->reserve(top);
    if (d->bottom)
        d->bottom->reserve(bottom);
}

void PhocLink::takePicture(PhocToplevel *window, int maxWidth, int maxHeight, const QJSValue &done)
{
    if (!window || maxWidth <= 0 || maxHeight <= 0) {
        d->deliver(done, {});
        return;
    }
    new Frame(d->phosh.get_thumbnail(window->m_handle->object(), uint32_t(maxWidth), uint32_t(maxHeight)), d->shm,
              [this, done](const QImage &image) { d->deliver(done, image); });
}

void PhocLink::takeScreenshot(const QJSValue &done)
{
    auto *screen = d->window ? d->window->screen()->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    if (!screen) {
        d->deliver(done, {});
        return;
    }
    // phoc gives the picture the way it lies on the panel.
    new Frame(d->screen.capture_output(0, screen->output()), d->shm, [this, done](const QImage &image) {
        const int angle = d->turner.panelAngle();
        d->deliver(done, angle && !image.isNull() ? image.transformed(QTransform().rotate(-angle)) : image);
    });
}

void PhocLink::commitText(const QString &text)
{
    if (d->field)
        d->field->send(text);
}

void PhocLink::preeditText(const QString &text)
{
    if (d->field)
        d->field->sendPreedit(text);
}

void PhocLink::deleteText(int before, int after)
{
    if (d->field)
        d->field->sendDelete(before, after);
}

void PhocLink::pressKey(int key)
{
    if (d->keys)
        d->keys->press(key);
}
