#include "Clipboard.h"

#include <QDeadlineTimer>
#include <QDebug>
#include <QHash>
#include <QStringList>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <utility>

namespace {
constexpr int MostKinds = 24;
constexpr qsizetype MostBytes = 32 * 1024 * 1024;
// appd lets an application go on for 10 seconds after it has left the screen.
constexpr int ReadPatience = 5000, WritePatience = 10000;

// Waits for the other side, until the time is over or the shell ends
bool ready(int file, short what, const QDeadlineTimer &until, const std::atomic<bool> &over)
{
    while (!over && !until.hasExpired()) {
        pollfd one{file, what, 0};
        const int count = poll(&one, 1, int(qMin<qint64>(until.remainingTime(), 200)));
        if (count > 0)
            return true;
        if (count < 0 && errno != EINTR)
            return false;
    }
    return false;
}

// Empty if something went wrong, because half a copy is worse than none
QByteArray readAll(int file, qsizetype most, const QDeadlineTimer &until, const std::atomic<bool> &over)
{
    QByteArray bytes;
    char piece[16384];
    while (ready(file, POLLIN, until, over)) {
        const ssize_t count = read(file, piece, sizeof piece);
        if (!count)
            return bytes;
        if (count < 0 && errno != EINTR && errno != EAGAIN)
            return {};
        if (count > 0)
            bytes.append(piece, count);
        if (bytes.size() > most)
            return {};
    }
    return {};
}

void writeAll(int file, const QByteArray &bytes, const std::atomic<bool> &over)
{
    // Whoever pastes may close its end early, and that must not end the shell.
    sigset_t broken;
    sigemptyset(&broken);
    sigaddset(&broken, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &broken, nullptr);
    fcntl(file, F_SETFL, fcntl(file, F_GETFL) | O_NONBLOCK);
    const QDeadlineTimer until(WritePatience);
    for (qsizetype done = 0; done < bytes.size() && ready(file, POLLOUT, until, over);) {
        const ssize_t count = write(file, bytes.constData() + done, size_t(bytes.size() - done));
        if (count < 0 && errno != EINTR && errno != EAGAIN)
            break;
        if (count > 0)
            done += count;
    }
}
}

class Clipboard::Offer final : public QtWayland::ext_data_control_offer_v1
{
public:
    using QtWayland::ext_data_control_offer_v1::ext_data_control_offer_v1;
    ~Offer() override { destroy(); }
    static Offer *of(struct ::ext_data_control_offer_v1 *object)
    {
        return object ? static_cast<Offer *>(fromObject(object)) : nullptr;
    }

    QStringList kinds;

private:
    void ext_data_control_offer_v1_offer(const QString &kind) override { kinds.append(kind); }
};

class Clipboard::Source final : public QtWayland::ext_data_control_source_v1
{
public:
    Source(Clipboard *clipboard, QHash<QString, QByteArray> content)
        : QtWayland::ext_data_control_source_v1(ext_data_control_manager_v1_create_data_source(clipboard->m_answering)),
          m_clipboard(clipboard), m_content(std::move(content))
    {
        for (auto it = m_content.cbegin(); it != m_content.cend(); ++it)
            offer(it.key());
    }
    ~Source() override { destroy(); }

private:
    void ext_data_control_source_v1_send(const QString &kind, int32_t file) override
    {
        const auto write = [file, bytes = m_content.value(kind), &over = m_clipboard->m_over] {
            writeAll(file, bytes, over);
            close(file);
        };
        // Somebody who doesn't read must not keep the others waiting.
        if (!m_clipboard->m_threads.tryStart(write))
            close(file);
    }
    // Something else has been copied.
    void ext_data_control_source_v1_cancelled() override
    {
        m_clipboard->m_source = nullptr;
        delete this;
    }

    Clipboard *m_clipboard;
    QHash<QString, QByteArray> m_content;
};

Clipboard::Clipboard(wl_display *display, struct ::ext_data_control_manager_v1 *manager, wl_seat *seat)
    : m_display(display), m_manager(manager),
      m_answering(static_cast<struct ::ext_data_control_manager_v1 *>(wl_proxy_create_wrapper(manager))),
      m_questions(wl_display_create_queue(display)), m_wake(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))
{
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_answering), m_questions);
    QtWayland::ext_data_control_device_v1::init(m_manager.get_data_device(seat));
    m_threads.setMaxThreadCount(8);
    m_thread = std::thread(&Clipboard::answer, this);
}

Clipboard::~Clipboard()
{
    m_over = true;
    eventfd_write(m_wake, 1);
    m_thread.join();
    m_threads.waitForDone();
    delete m_source.load();
    m_offer.reset();
    destroy();
    wl_proxy_wrapper_destroy(m_answering);
    wl_event_queue_destroy(m_questions);
    m_manager.destroy();
    close(m_wake);
}

void Clipboard::answer()
{
    pollfd both[] = {{wl_display_get_fd(m_display), POLLIN, 0}, {m_wake, POLLIN, 0}};
    while (!m_over) {
        if (!wl_display_prepare_read_queue(m_display, m_questions)) {
            if (poll(both, 2, -1) > 0 && both[0].revents && !m_over)
                wl_display_read_events(m_display);
            else
                wl_display_cancel_read(m_display);
        }
        // The connection has ended, and Qt ends the shell.
        if (wl_display_dispatch_queue_pending(m_display, m_questions) < 0)
            return;
    }
}

void Clipboard::ext_data_control_device_v1_data_offer(struct ::ext_data_control_offer_v1 *offer)
{
    // It belongs to the selection that follows right away.
    new Offer(offer);
}

void Clipboard::ext_data_control_device_v1_selection(struct ::ext_data_control_offer_v1 *offer)
{
    m_offer.reset(Offer::of(offer));
    ++m_turn;
}

void Clipboard::ext_data_control_device_v1_primary_selection(struct ::ext_data_control_offer_v1 *offer)
{
    delete Offer::of(offer);
}

void Clipboard::keep()
{
    if (m_source || !m_offer || m_kept == m_turn)
        return;
    m_kept = m_turn;
    struct Part { QString kind; int file; };
    QList<Part> parts;
    for (const QString &kind : std::as_const(m_offer->kinds).first(qMin<qsizetype>(m_offer->kinds.size(), MostKinds))) {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC))
            break;
        m_offer->receive(kind, ends[1]);
        close(ends[1]);
        parts.append({kind, ends[0]});
    }
    m_threads.start([this, parts, turn = m_turn] {
        const QDeadlineTimer until(ReadPatience);
        QHash<QString, QByteArray> content;
        qsizetype left = MostBytes;
        for (const Part &part : parts) {
            const QByteArray bytes = readAll(part.file, left, until, m_over);
            close(part.file);
            left -= bytes.size();
            if (!bytes.isEmpty())
                content.insert(part.kind, bytes);
        }
        QMetaObject::invokeMethod(this, [this, content, turn] {
            if (content.isEmpty() || turn != m_turn)
                return;
            // What it is stays out of the log.
            qInfo() << "Ocean keeps what was copied," << content.size() << "kinds";
            auto *source = new Source(this, content);
            m_source = source;
            set_selection(source->object());
        }, Qt::QueuedConnection);
    });
}
