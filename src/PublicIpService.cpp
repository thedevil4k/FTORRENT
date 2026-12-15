#include "PublicIpService.h"

#include "HttpClient.h"
#include "SystemUtils.h"
#include "Version.h"
#include "WorkerRegistry.h"

#include <FL/Fl.H>

#include <memory>
#include <utility>

namespace {

// The answer names the user's address, so it goes over HTTPS and the whole
// request is short: a slow answer is not worth a longer wait.
const int IP_TIMEOUT_SECONDS = 10;
const int IP_CONNECT_TIMEOUT_SECONDS = 5;

void fetchRealIp(const std::atomic<bool>& cancel, std::string& ip,
                 std::string& country) {
    const HttpClient::Response res = HttpClient::get(
        "https://ipinfo.io/json", Version::httpUserAgent(), IP_TIMEOUT_SECONDS,
        [&cancel]() { return cancel.load(); }, nullptr,
        IP_CONNECT_TIMEOUT_SECONDS, {}, /*followRedirects=*/false);
    if (res.ok) SystemUtils::parsePublicIpAnswer(res.body, ip, country);
}

} // namespace

PublicIpService::PublicIpService(Deliver deliver, Fetcher fetcher)
    : m_fetcher(fetcher ? std::move(fetcher) : Fetcher(fetchRealIp))
    , m_shared(std::make_shared<Shared>())
    , m_cancel(std::make_shared<std::atomic<bool>>(false)) {
    m_shared->deliver = std::move(deliver);
}

PublicIpService::~PublicIpService() {
    // The worker holds Shared, never this object, so it can outlive the owner
    // safely: it sees the flag, drops the answer and ends before the registry's
    // join. Nothing here waits, so closing the window never stalls on a
    // transfer that is still connecting.
    m_shared->alive.store(false);
    m_cancel->store(true);
}

bool PublicIpService::refresh() {
    if (m_shared->busy.exchange(true)) return false;

    std::shared_ptr<Shared> shared = m_shared;
    std::shared_ptr<std::atomic<bool>> cancel = m_cancel;
    Fetcher fetcher = m_fetcher;
    WorkerRegistry::instance().start(cancel, [shared, cancel, fetcher]() {
        std::string ip;
        std::string country;
        fetcher(*cancel, ip, country);
        shared->busy.store(false);

        // A cancelled fetch has no answer to give. The owner may also be gone,
        // in which case waking the UI would be a call into a window that no
        // longer exists.
        if (cancel->load() || !shared->alive.load()) return;
        if (ip.empty() && country.empty()) return;

        auto* delivery = new Delivery{shared, std::move(ip),
                                      std::move(country)};
        Fl::awake(&PublicIpService::deliverOnUiThread, delivery);
    });
    return true;
}

bool PublicIpService::busy() const {
    return m_shared->busy.load();
}

void PublicIpService::deliverOnUiThread(void* data) {
    std::unique_ptr<Delivery> delivery(static_cast<Delivery*>(data));
    if (!delivery || !delivery->shared->alive.load()) return;
    if (delivery->shared->deliver) {
        delivery->shared->deliver(std::move(delivery->ip),
                                  std::move(delivery->country));
    }
}
