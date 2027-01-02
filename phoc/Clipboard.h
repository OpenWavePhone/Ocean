#pragma once

#include "qwayland-ext-data-control-v1.h"

#include <QObject>
#include <QThreadPool>
#include <atomic>
#include <memory>
#include <thread>

// What has been copied. An application gives it away itself when somebody pastes, which it can't do any more while it sleeps
// or after it has ended. So the shell takes a copy when the application leaves the screen, and gives it away from then on.
// It answers in a thread of its own, because the shell's text fields ask for the copy too, and the main thread stands still
// until they have it.
class Clipboard final : public QObject, private QtWayland::ext_data_control_device_v1
{
public:
    Clipboard(wl_display *display, struct ::ext_data_control_manager_v1 *manager, wl_seat *seat);
    ~Clipboard() override;

    void keep();

private:
    class Offer;
    class Source;

    void ext_data_control_device_v1_data_offer(struct ::ext_data_control_offer_v1 *offer) override;
    void ext_data_control_device_v1_selection(struct ::ext_data_control_offer_v1 *offer) override;
    void ext_data_control_device_v1_primary_selection(struct ::ext_data_control_offer_v1 *offer) override;

    void answer();

    wl_display *m_display;
    QtWayland::ext_data_control_manager_v1 m_manager;
    // The same manager, but what it creates gets its events in the answering thread.
    struct ::ext_data_control_manager_v1 *m_answering;
    wl_event_queue *m_questions;
    int m_wake;
    std::unique_ptr<Offer> m_offer;
    // Set as long as the copy is the shell's own. The answering thread clears it.
    std::atomic<Source *> m_source = nullptr;
    // Counts what has been copied, so that an old copy never replaces something newer.
    int m_turn = 0;
    int m_kept = -1;
    std::atomic<bool> m_over = false;
    QThreadPool m_threads;
    std::thread m_thread;
};
