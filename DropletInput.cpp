#include "DropletInput.h"

#include <QCoreApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <optional>

namespace {
constexpr int ReleaseDelayMs = 150;
std::optional<QByteArray> previousModule;
std::optional<QByteArray> previousModules;

std::optional<QByteArray> environment(const char *name)
{
    if (!qEnvironmentVariableIsSet(name))
        return std::nullopt;
    return qgetenv(name);
}

void restore(const char *name, const std::optional<QByteArray> &value)
{
    if (value)
        qputenv(name, *value);
    else
        qunsetenv(name);
}
}

DropletInput *DropletInput::instance()
{
    static DropletInput *input = new DropletInput(QCoreApplication::instance());
    return input;
}

void DropletInput::selectInputMethod()
{
    previousModule = environment("QT_IM_MODULE");
    previousModules = environment("QT_IM_MODULES");
    qputenv("QT_IM_MODULE", "droplet");
    qunsetenv("QT_IM_MODULES");
}

void DropletInput::restoreEnvironment()
{
    restore("QT_IM_MODULE", previousModule);
    restore("QT_IM_MODULES", previousModules);
}

DropletInput::DropletInput(QObject *parent)
    : QObject(parent)
{
    m_release.setSingleShot(true);
    m_release.setInterval(ReleaseDelayMs);
    connect(&m_release, &QTimer::timeout, this, [this] {
        if (m_wanted && accepts())
            return;
        m_wanted = false;
        apply(false);
    });
}

QQuickItem *DropletInput::field() const
{
    return m_remote ? nullptr : qobject_cast<QQuickItem *>(m_focus.data());
}

Qt::InputMethodHints DropletInput::hints() const
{
    if (!m_remote)
        return m_hints;
    Qt::InputMethodHints hints = Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText;
    if (m_remotePhone)
        hints |= Qt::ImhDialableCharactersOnly;
    else if (m_remoteNumeric)
        hints |= Qt::ImhDigitsOnly;
    if (m_remoteSecret)
        hints |= Qt::ImhHiddenText | Qt::ImhSensitiveData;
    return hints;
}

void DropletInput::setRemoteField(bool active, bool numeric, bool secret, bool phone)
{
    if (!active) {
        if (!m_remote)
            return;
        m_remote = false;
        m_wanted = false;
        apply(false);
        emit fieldChanged();
        return;
    }
    m_release.stop();
    const bool changed = !m_remote || m_remoteNumeric != numeric || m_remoteSecret != secret || m_remotePhone != phone;
    m_remote = true;
    m_remoteNumeric = numeric;
    m_remoteSecret = secret;
    m_remotePhone = phone;
    m_wanted = true;
    apply(true);
    if (changed)
        emit fieldChanged();
}

void DropletInput::setFocusObject(QObject *object)
{
    if (m_focus == object)
        return;
    m_focus = object;
    m_hadCursor = false;
    m_left = false;
    inspect();
    emit fieldChanged();
    emit cursorChanged();
    evaluate();
}

void DropletInput::update(Qt::InputMethodQueries queries)
{
    if (queries & (Qt::ImEnabled | Qt::ImHints | Qt::ImCursorRectangle)) {
        const bool numeric = m_numeric;
        const QRectF cursor = m_cursor;
        inspect();
        if (numeric != m_numeric)
            emit fieldChanged();
        if (cursor != m_cursor)
            emit cursorChanged();
    }
    if (queries & (Qt::ImEnabled | Qt::ImHints | Qt::ImSurroundingText | Qt::ImCursorPosition
                   | Qt::ImAnchorPosition))
        emit stateChanged();
    if (queries & (Qt::ImEnabled | Qt::ImCursorRectangle))
        evaluate();
}

void DropletInput::request(bool wanted)
{
    if (m_remote)
        return;
    m_wanted = wanted;
    if (!wanted) {
        m_release.stop();
        apply(false);
        return;
    }
    inspect();
    emit cursorChanged();
    evaluate();
}

void DropletInput::release()
{
    if (m_remote)
        return;
    m_wanted = false;
    if (m_open)
        m_release.start();
}

void DropletInput::commit(const QString &text)
{
    if (m_remote) {
        if (!text.isEmpty())
            emit remoteCommit(text);
        return;
    }
    if (!m_focus || text.isEmpty() || !accepts())
        return;
    QInputMethodEvent event;
    event.setCommitString(text);
    QCoreApplication::sendEvent(m_focus, &event);
}

void DropletInput::press(int key)
{
    if (m_remote) {
        emit remoteKey(key);
        return;
    }
    if (!m_focus || !accepts())
        return;
    QPointer<QObject> target = m_focus;
    QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &down);
    if (!target)
        return;
    QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &up);
}

QString DropletInput::surroundingText(int *cursor, int *anchor) const
{
    if (cursor)
        *cursor = 0;
    if (anchor)
        *anchor = 0;
    if (m_remote || !m_focus || !accepts())
        return QString();
    QInputMethodQueryEvent query(Qt::ImSurroundingText | Qt::ImCursorPosition | Qt::ImAnchorPosition);
    QCoreApplication::sendEvent(m_focus, &query);
    if (cursor)
        *cursor = query.value(Qt::ImCursorPosition).toInt();
    if (anchor)
        *anchor = query.value(Qt::ImAnchorPosition).toInt();
    return query.value(Qt::ImSurroundingText).toString();
}

void DropletInput::preedit(const QString &text)
{
    if (m_remote) {
        emit remotePreedit(text);
        return;
    }
    if (!m_focus || !accepts())
        return;
    QList<QInputMethodEvent::Attribute> attributes;
    attributes.append(QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, text.size(), 1));
    QInputMethodEvent event(text, attributes);
    QCoreApplication::sendEvent(m_focus, &event);
}

void DropletInput::deleteSurrounding(int index, int length)
{
    if (m_remote) {
        if (length > 0)
            emit remoteDelete(qBound(0, -index, length), qMax(0, index + length));
        return;
    }
    if (!m_focus || length <= 0 || !accepts())
        return;
    QInputMethodEvent event;
    event.setCommitString(QString(), index, length);
    QCoreApplication::sendEvent(m_focus, &event);
}

void DropletInput::dismiss()
{
    if (!m_remote) {
        request(false);
        return;
    }
    setRemoteField(false, false, false);
    emit remoteDismissed();
}

void DropletInput::setKeyboardRect(const QRectF &rect)
{
    if (m_keyboard == rect)
        return;
    m_keyboard = rect;
    emit keyboardRectChanged();
}

bool DropletInput::accepts() const
{
    if (!m_focus || m_left)
        return false;
    QInputMethodQueryEvent query(Qt::ImEnabled);
    QCoreApplication::sendEvent(m_focus, &query);
    return query.value(Qt::ImEnabled).toBool();
}

void DropletInput::inspect()
{
    if (!m_focus) {
        m_numeric = false;
        m_hints = Qt::ImhNone;
        m_cursor = QRectF();
        return;
    }
    QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImHints | Qt::ImCursorRectangle);
    QCoreApplication::sendEvent(m_focus, &query);
    if (!query.value(Qt::ImEnabled).toBool())
        return;
    const auto hints = Qt::InputMethodHints(query.value(Qt::ImHints).toInt());
    m_hints = hints;
    m_numeric = hints & (Qt::ImhDigitsOnly | Qt::ImhFormattedNumbersOnly
                         | Qt::ImhDialableCharactersOnly | Qt::ImhPreferNumbers);
    const QRectF cursor = query.value(Qt::ImCursorRectangle).toRectF();
    m_left = cursor.isNull() && m_hadCursor;
    if (m_left)
        return;
    m_hadCursor = m_hadCursor || !cursor.isNull();
    m_cursor = cursor;
}

void DropletInput::evaluate()
{
    if (m_remote)
        return;
    if (accepts()) {
        if (!m_wanted)
            return;
        m_release.stop();
        apply(true);
    } else if (m_open || m_wanted) {
        m_release.start();
    }
}

void DropletInput::apply(bool open)
{
    if (m_open == open)
        return;
    m_open = open;
    emit openChanged();
}

DropletInputContext::DropletInputContext()
{
    auto *input = DropletInput::instance();
    connect(input, &DropletInput::openChanged, this, [this] {
        emitKeyboardRectChanged();
        emitInputPanelVisibleChanged();
    });
    connect(input, &DropletInput::keyboardRectChanged, this, [this] { emitKeyboardRectChanged(); });
}

void DropletInputContext::setFocusObject(QObject *object)
{
    DropletInput::instance()->setFocusObject(object);
}

void DropletInputContext::update(Qt::InputMethodQueries queries)
{
    DropletInput::instance()->update(queries);
}

void DropletInputContext::showInputPanel()
{
    DropletInput::instance()->request(true);
}

void DropletInputContext::hideInputPanel()
{
    DropletInput::instance()->release();
}

bool DropletInputContext::isInputPanelVisible() const
{
    return DropletInput::instance()->isOpen();
}

QRectF DropletInputContext::keyboardRect() const
{
    return DropletInput::instance()->keyboardRect();
}

QPlatformInputContext *DropletInputContextPlugin::create(const QString &key, const QStringList &)
{
    return key.compare(QStringLiteral("droplet"), Qt::CaseInsensitive) == 0 ? new DropletInputContext : nullptr;
}
