#ifndef PUBLICIPSERVICE_H
#define PUBLICIPSERVICE_H

#include <atomic>
#include <functional>
#include <memory>
#include <string>

/**
 * @brief Asks one HTTPS service for the public address, off the UI thread, and
 *        hands the answer back to it.
 *
 * The address is only ever shown, never used, so the call is a convenience that
 * must never cost the user a working window: the transfer runs on a registered
 * worker and the answer reaches the UI through Fl::awake(), the same hop every
 * other background flow in this tree uses.
 *
 * `refresh()` is the whole interface the status bar needs. It does nothing when
 * a fetch is already in flight, so the timer that calls it cannot pile requests
 * up, and it does nothing after the owner is gone. The fetcher is injectable so
 * a test can prove the scheduling and the delivery without a network.
 */
class PublicIpService {
public:
    // Runs on the UI thread.
    using Deliver = std::function<void(std::string, std::string)>;
    // Blocking fetch. The flag asks it to give up; the default implementation
    // passes it to HttpClient as the stop check.
    using Fetcher = std::function<void(const std::atomic<bool>& cancel,
                                       std::string& ip,
                                       std::string& country)>;

    // A null fetcher means the real ipinfo.io request.
    explicit PublicIpService(Deliver deliver, Fetcher fetcher = nullptr);
    ~PublicIpService();

    PublicIpService(const PublicIpService&) = delete;
    PublicIpService& operator=(const PublicIpService&) = delete;

    // Starts a fetch. Returns false when one is already running, which is the
    // normal answer for a timer that fires faster than the network.
    bool refresh();

    bool busy() const;

private:
    struct Shared {
        Deliver deliver;
        std::atomic<bool> alive{true};
        std::atomic<bool> busy{false};
    };

    // Carried to the UI thread; freed by the handler whether the owner is still
    // there or not.
    struct Delivery {
        std::shared_ptr<Shared> shared;
        std::string ip;
        std::string country;
    };

    static void deliverOnUiThread(void* data);

    Fetcher m_fetcher;
    std::shared_ptr<Shared> m_shared;
    // Shared with the worker registry, so the end of the run stops the transfer
    // instead of waiting for its timeout.
    std::shared_ptr<std::atomic<bool>> m_cancel;
};

#endif // PUBLICIPSERVICE_H
