#ifndef PEERLATENCYSERVICE_H
#define PEERLATENCYSERVICE_H

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

/**
 * @brief Samples peer round-trip times off the UI thread.
 *
 * `PeerLatency::representative()` is arithmetic, but the samples come from
 * libtorrent: `get_peer_info()` locks and copies every connected peer of the
 * first torrents in the session. Doing that in the FLTK timer put a library
 * lock in the path of every repaint, so it runs here instead, with the same
 * shape as the public-IP lookup: a worker does the work and the number comes
 * back through Fl::awake().
 *
 * Unlike a download or an HTTP request, one sample is bounded local work with
 * no wait of its own, so the thread is owned here and joined in the
 * destructor. That is what guarantees the session cannot be destroyed under a
 * sample that is still reading it; a transfer would instead be registered with
 * WorkerRegistry and cancelled, because joining one could block the close.
 */
class PeerLatencyService {
public:
    // Runs on the UI thread with the sample in milliseconds, or -1 when no peer
    // has a round-trip time yet.
    using Deliver = std::function<void(int)>;
    // Blocking sample. The flag asks it to give up between torrents.
    using Sampler = std::function<int(const std::atomic<bool>& cancel)>;

    PeerLatencyService(Deliver deliver, Sampler sampler);
    ~PeerLatencyService();

    PeerLatencyService(const PeerLatencyService&) = delete;
    PeerLatencyService& operator=(const PeerLatencyService&) = delete;

    // Starts a sample. Returns false when one is already running, which is the
    // normal answer for a timer that fires faster than a large peer list takes
    // to walk.
    bool refresh();

    bool busy() const;

private:
    struct Shared {
        Deliver deliver;
        std::atomic<bool> alive{true};
    };

    struct Delivery {
        std::shared_ptr<Shared> shared;
        int milliseconds = -1;
    };

    static void deliverOnUiThread(void* data);

    Deliver m_deliver;
    Sampler m_sampler;
    std::shared_ptr<Shared> m_shared;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_busy{false};
    // Joined by the destructor, and reused for the next sample. The callback
    // reads the session, so it may never outlive the object that owns it.
    std::thread m_thread;
};

#endif // PEERLATENCYSERVICE_H
