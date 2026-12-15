#include "PeerLatencyService.h"

#include <FL/Fl.H>

#include <memory>
#include <utility>

PeerLatencyService::PeerLatencyService(Deliver deliver, Sampler sampler)
    : m_deliver(std::move(deliver))
    , m_sampler(std::move(sampler))
    , m_shared(std::make_shared<Shared>()) {
    m_shared->deliver = m_deliver;
}

PeerLatencyService::~PeerLatencyService() {
    m_shared->alive.store(false);
    m_cancel.store(true);
    // Bounded: the sampler only reads what libtorrent already has, so this wait
    // is one walk of a capped peer list. It is what keeps the session alive
    // until the last sample is done with it.
    if (m_thread.joinable()) m_thread.join();
}

bool PeerLatencyService::refresh() {
    // UI thread only. A sample sets the flag false as its last step, so a
    // non-busy service means the thread is finished or about to be; joining
    // here reuses one thread per sample instead of keeping a joinable handle.
    // The flag is raised only after the join, or the finishing sample could
    // clear the new one.
    if (m_busy.load()) return false;
    if (m_thread.joinable()) m_thread.join();
    m_busy.store(true);

    std::shared_ptr<Shared> shared = m_shared;
    Sampler sampler = m_sampler;
    m_thread = std::thread([shared, sampler, this]() {
        const int milliseconds = sampler(m_cancel);
        m_busy.store(false);
        if (m_cancel.load() || !shared->alive.load()) return;

        // -1 is a real answer: no peer has a round-trip time yet, and the
        // status bar shows "-- ms" instead of inventing a zero.
        auto* delivery = new Delivery{shared, milliseconds};
        Fl::awake(&PeerLatencyService::deliverOnUiThread, delivery);
    });
    return true;
}

bool PeerLatencyService::busy() const {
    return m_busy.load();
}

void PeerLatencyService::deliverOnUiThread(void* data) {
    std::unique_ptr<Delivery> delivery(static_cast<Delivery*>(data));
    if (!delivery || !delivery->shared->alive.load()) return;
    if (delivery->shared->deliver) {
        delivery->shared->deliver(delivery->milliseconds);
    }
}
