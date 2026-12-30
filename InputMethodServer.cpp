#include "InputMethodServer.h"
#include <QFile>
#include "DropletInput.h"
#include <QtWaylandCompositor/QWaylandCompositor>
#include <QDebug>
#include <wayland-server-protocol.h>

namespace {
constexpr uint32_t PurposeNormal = 0;
constexpr uint32_t PurposeDigits = 2;
constexpr uint32_t PurposeNumber = 3;
constexpr uint32_t PurposePhone = 4;
constexpr uint32_t PurposeUrl = 5;
constexpr uint32_t PurposeEmail = 6;
constexpr uint32_t PurposePassword = 8;
constexpr uint32_t HintAutoCompletion = 0x1;
constexpr uint32_t HintAutoCorrection = 0x2;
constexpr uint32_t HintAutoCapitalization = 0x4;
constexpr uint32_t HintLowercase = 0x8;
constexpr uint32_t HintUppercase = 0x10;
constexpr uint32_t HintHiddenText = 0x40;
constexpr uint32_t HintSensitiveData = 0x80;
constexpr uint32_t HintLatin = 0x100;
constexpr uint32_t HintMultiline = 0x200;
constexpr uint32_t KeyPressed = 1;
constexpr uint32_t HideKey = 0xff69; // XKB_KEY_Cancel, from the hide key of openwave-keyboard

uint32_t purposeFor(Qt::InputMethodHints hints)
{
    if (hints & Qt::ImhHiddenText)
        return PurposePassword;
    if (hints & Qt::ImhDigitsOnly)
        return PurposeDigits;
    if (hints & Qt::ImhFormattedNumbersOnly)
        return PurposeNumber;
    if (hints & Qt::ImhDialableCharactersOnly)
        return PurposePhone;
    if (hints & Qt::ImhUrlCharactersOnly)
        return PurposeUrl;
    if (hints & Qt::ImhEmailCharactersOnly)
        return PurposeEmail;
    return PurposeNormal;
}

uint32_t hintsFor(Qt::InputMethodHints hints)
{
    uint32_t result = 0;
    if (!(hints & Qt::ImhNoPredictiveText))
        result |= HintAutoCompletion | HintAutoCorrection;
    if (!(hints & Qt::ImhNoAutoUppercase))
        result |= HintAutoCapitalization;
    if (hints & Qt::ImhLowercaseOnly)
        result |= HintLowercase;
    if (hints & Qt::ImhUppercaseOnly)
        result |= HintUppercase;
    if (hints & Qt::ImhHiddenText)
        result |= HintHiddenText;
    if (hints & Qt::ImhSensitiveData)
        result |= HintSensitiveData;
    if (hints & Qt::ImhLatinOnly)
        result |= HintLatin;
    if (hints & Qt::ImhMultiLine)
        result |= HintMultiline;
    return result;
}

int byteOffset(const QString &text, int characters)
{
    return text.left(characters).toUtf8().size();
}

int characterOffset(const QByteArray &utf8, int bytes)
{
    return QString::fromUtf8(utf8.left(bytes)).size();
}

int qtKeyFor(uint32_t sym)
{
    switch (sym) {
    case 0xff08: return Qt::Key_Backspace;
    case 0xff09: return Qt::Key_Tab;
    case 0xff0d:
    case 0xff8d: return Qt::Key_Return;
    case 0xff1b: return Qt::Key_Escape;
    case 0xff50: return Qt::Key_Home;
    case 0xff51: return Qt::Key_Left;
    case 0xff52: return Qt::Key_Up;
    case 0xff53: return Qt::Key_Right;
    case 0xff54: return Qt::Key_Down;
    case 0xff55: return Qt::Key_PageUp;
    case 0xff56: return Qt::Key_PageDown;
    case 0xff57: return Qt::Key_End;
    case 0xff63: return Qt::Key_Insert;
    case 0xffff: return Qt::Key_Delete;
    default: return 0;
    }
}

QString textFor(uint32_t sym)
{
    if ((sym >= 0x20 && sym <= 0x7e) || (sym >= 0xa0 && sym <= 0xff))
        return QString(QChar(char16_t(sym)));
    if (sym >= 0x01000100 && sym <= 0x0110ffff) {
        const char32_t codePoint = char32_t(sym - 0x01000000);
        return QString::fromUcs4(&codePoint, 1);
    }
    return QString();
}
}

class InputMethodContext : public QtWaylandServer::zwp_input_method_context_v1
{
public:
    InputMethodContext(InputMethodServer *server, wl_client *client, int version)
        : zwp_input_method_context_v1(client, 0, version), m_server(server) {}

    wl_resource *handle() const { return resource()->handle; }

    void sendState(quint32 serial)
    {
        DropletInput *input = m_server->input();
        const Qt::InputMethodHints hints = input->hints();
        send_content_type(hintsFor(hints), purposeFor(hints));
        int cursor = 0;
        int anchor = 0;
        const QString text = input->surroundingText(&cursor, &anchor);
        send_surrounding_text(text, uint32_t(byteOffset(text, cursor)), uint32_t(byteOffset(text, anchor)));
        send_commit_state(serial);
    }

    void sendReset() { send_reset(); }
    void retire() { m_retired = true; }
    bool usable() const { return !m_retired && m_server; }

protected:
    void zwp_input_method_context_v1_destroy(Resource *resource) override { wl_resource_destroy(resource->handle); }

    void zwp_input_method_context_v1_destroy_resource(Resource *) override
    {
        if (m_server)
            m_server->forgetContext(this);
        delete this;
    }

    void zwp_input_method_context_v1_commit_string(Resource *, uint32_t, const QString &text) override
    {
        if (usable())
            m_server->input()->commit(text);
    }

    void zwp_input_method_context_v1_preedit_string(Resource *, uint32_t, const QString &text, const QString &) override
    {
        if (usable())
            m_server->input()->preedit(text);
    }

    void zwp_input_method_context_v1_delete_surrounding_text(Resource *, int32_t index, uint32_t length) override
    {
        if (!usable())
            return;
        DropletInput *input = m_server->input();
        if (input->isRemote()) {
            input->deleteSurrounding(index, int(length));
            return;
        }
        int cursor = 0;
        const QString text = input->surroundingText(&cursor, nullptr);
        const QByteArray utf8 = text.toUtf8();
        const int origin = byteOffset(text, cursor);
        const int start = qBound(0, origin + index, int(utf8.size()));
        const int end = qBound(start, start + int(length), int(utf8.size()));
        const int first = characterOffset(utf8, start);
        const int last = characterOffset(utf8, end);
        input->deleteSurrounding(first - cursor, last - first);
    }

    void zwp_input_method_context_v1_keysym(Resource *, uint32_t, uint32_t, uint32_t sym, uint32_t state, uint32_t) override
    {
        if (!usable() || state != KeyPressed)
            return;
        if (sym == HideKey) {
            m_server->input()->dismiss();
            return;
        }
        if (const int key = qtKeyFor(sym)) {
            m_server->input()->press(key);
            return;
        }
        const QString text = textFor(sym);
        if (!text.isEmpty())
            m_server->input()->commit(text);
    }

    void zwp_input_method_context_v1_grab_keyboard(Resource *resource, uint32_t keyboard) override
    {
        wl_resource *inert = wl_resource_create(resource->client(), &wl_keyboard_interface,
                                                wl_resource_get_version(resource->handle), keyboard);
        if (inert)
            wl_resource_set_implementation(inert, nullptr, nullptr, nullptr);
    }

private:
    QPointer<InputMethodServer> m_server;
    bool m_retired = false;
};

class InputPanelSurface : public QtWaylandServer::zwp_input_panel_surface_v1
{
public:
    InputPanelSurface(InputMethodServer *server, QWaylandSurface *surface, wl_client *client, uint32_t id, int version)
        : zwp_input_panel_surface_v1(client, int(id), version), m_server(server), m_surface(surface) {}

    QWaylandSurface *surface() const { return m_surface; }

protected:
    void zwp_input_panel_surface_v1_set_toplevel(Resource *, wl_resource *, uint32_t) override { publish(); }
    void zwp_input_panel_surface_v1_set_overlay_panel(Resource *) override { publish(); }

    void zwp_input_panel_surface_v1_destroy_resource(Resource *) override
    {
        if (m_server)
            m_server->forgetPanel(this);
        delete this;
    }

private:
    void publish()
    {
        if (m_server && m_surface)
            m_server->setPanelSurface(m_surface);
    }

    QPointer<InputMethodServer> m_server;
    QPointer<QWaylandSurface> m_surface;
};

class InputPanelGlobal : public QtWaylandServer::zwp_input_panel_v1
{
public:
    explicit InputPanelGlobal(InputMethodServer *server) : m_server(server) {}

protected:
    void zwp_input_panel_v1_get_input_panel_surface(Resource *resource, uint32_t id, wl_resource *surface) override
    {
        QWaylandSurface *target = QWaylandSurface::fromResource(surface);
        new InputPanelSurface(m_server, target, resource->client(), id, wl_resource_get_version(resource->handle));
    }

private:
    InputMethodServer *m_server;
};

InputMethodServer::InputMethodServer() = default;

InputMethodServer::~InputMethodServer()
{
    delete m_panel;
}

void InputMethodServer::initialize()
{
    QWaylandCompositorExtensionTemplate::initialize();
    auto *compositor = static_cast<QWaylandCompositor *>(extensionContainer());
    if (!compositor)
        return;
    init(compositor->display(), 1);
    m_panel = new InputPanelGlobal(this);
    m_panel->init(compositor->display(), 1);
    m_input = DropletInput::instance();
    connect(m_input, &DropletInput::openChanged, this, &InputMethodServer::synchronize);
    connect(m_input, &DropletInput::fieldChanged, this, &InputMethodServer::synchronize);
    connect(m_input, &DropletInput::stateChanged, this, &InputMethodServer::synchronize);
}

void InputMethodServer::zwp_input_method_v1_bind_resource(Resource *resource)
{
    if (m_method) {
        qInfo() << "Ocean ignored a second input method client";
        return;
    }
    m_method = resource;
    qInfo() << "Ocean input method client connected";
    emit connectedChanged();
    synchronize();
}

void InputMethodServer::zwp_input_method_v1_destroy_resource(Resource *resource)
{
    if (resource != m_method)
        return;
    m_method = nullptr;
    m_context = nullptr;
    m_lastField = nullptr;
    qInfo() << "Ocean input method client disconnected";
    emit activeChanged();
    emit connectedChanged();
}

void InputMethodServer::forgetContext(InputMethodContext *context)
{
    if (m_context != context)
        return;
    m_context = nullptr;
    emit activeChanged();
}

void InputMethodServer::forgetPanel(InputPanelSurface *panel)
{
    if (m_panelSurface && panel->surface() == m_panelSurface) {
        m_panelSurface = nullptr;
        emit panelSurfaceChanged();
    }
}

void InputMethodServer::setPanelSurface(QWaylandSurface *surface)
{
    if (m_panelSurface == surface)
        return;
    m_panelSurface = surface;
    emit panelSurfaceChanged();
}

void InputMethodServer::synchronize()
{
    if (!m_input)
        return;
    const bool wanted = m_method && m_input->isOpen();
    if (wanted && !m_context) {
        activate();
    } else if (!wanted && m_context) {
        deactivate();
    } else if (m_context) {
        QObject *field = m_input->field();
        if (field != m_lastField) {
            m_lastField = field;
            m_context->sendReset();
        }
        sendState();
    }
}

void InputMethodServer::activate()
{
    m_context = new InputMethodContext(this, m_method->client(), wl_resource_get_version(m_method->handle));
    m_lastField = m_input->field();
    send_activate(m_method->handle, m_context->handle());
    sendState();
    emit activeChanged();
}

void InputMethodServer::deactivate()
{
    InputMethodContext *context = m_context;
    context->retire();
    m_context = nullptr;
    m_lastField = nullptr;
    send_deactivate(m_method->handle, context->handle());
    emit activeChanged();
}

void InputMethodServer::sendState()
{
    if (m_context)
        m_context->sendState(++m_serial);
}

void InputMethodServer::publishState(qreal hue, qreal saturation, qreal width, qreal height, bool reduceMotion)
{
    const QString runtime = QString::fromUtf8(qgetenv("XDG_RUNTIME_DIR"));
    if (runtime.isEmpty())
        return;
    QFile file(runtime + QStringLiteral("/openwave-keyboard-accent"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(QByteArray::number(hue, 'f', 4) + ' ' + QByteArray::number(saturation, 'f', 4) + ' '
               + QByteArray::number(width, 'f', 1) + ' ' + QByteArray::number(height, 'f', 1) + ' ' + (reduceMotion ? '1' : '0') + '\n');
}
