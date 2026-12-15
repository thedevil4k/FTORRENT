#include "TorrentManager.h"
#include <algorithm>
#include <iostream>
#include <libtorrent/hex.hpp>
#include <chrono>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include "SystemUtils.h"
#include "SettingsManager.h"
#include "PeerLatencyService.h"
#include "PublicIpService.h"

TorrentManager::TorrentManager()
    : m_session(std::make_unique<TorrentSession>())
    , m_initialized(false)
    , m_running(false)
    , m_publicIp("")
    , m_countryCode("")
    // The first check happens at once: pretend the last one is old.
    , m_lastIpCheck(std::chrono::steady_clock::now() - std::chrono::hours(1)) {

    // The answer arrives on the UI thread: the service posts it with
    // Fl::awake(), and only this callback writes the fields below. The old
    // lambda ran on the fetching thread and called the stats callback from
    // there, which is a UI touch from a worker.
    std::shared_ptr<bool> alive = m_alive;
    m_publicIpService = std::make_unique<PublicIpService>(
        [this, alive](std::string ip, std::string country) {
            if (!alive || !*alive) return;
            {
                std::lock_guard<std::mutex> lock(m_ipMutex);
                m_publicIp = std::move(ip);
                m_countryCode = std::move(country);
            }
            notifyStatsUpdated();
        });

    // The sample itself is libtorrent work, not arithmetic: get_peer_info()
    // locks and copies the peer list. It runs on this service's own thread and
    // is joined by its destructor, before the session it reads is destroyed.
    m_peerLatencyService = std::make_unique<PeerLatencyService>(
        [this, alive](int milliseconds) {
            if (!alive || !*alive) return;
            m_peerLatency.store(milliseconds);
            notifyStatsUpdated();
        },
        [this, alive](const std::atomic<bool>& cancel) {
            if (!alive || !*alive || cancel.load()) return -1;
            return samplePeerRtt();
        });
}

TorrentManager::~TorrentManager() {
    shutdown();
}

bool TorrentManager::initialize() {
    if (m_initialized.load()) {
        return true;
    }

    if (!m_session->initialize()) {
        notifyError("Failed to initialize torrent session");
        return false;
    }

    m_session->setErrorCallback(
        [this](const std::string& error) { notifyError(error); });

    m_running.store(true);
    m_initialized.store(true);

    // Get number of hardware threads for info
    size_t numThreads =
        std::max(2u, std::min(8u, std::thread::hardware_concurrency()));
    std::cout << "TorrentManager initialized (using " << numThreads
              << " CPU cores available)" << std::endl;

    // Load resident torrents (persistence)
    m_session->loadResidentTorrents();

    return true;
}

void TorrentManager::shutdown() {
    if (!m_initialized.load()) {
        return;
    }

    // Signal shutdown
    m_running.store(false);
    if (m_alive) *m_alive = false;
    // Stops a lookup that is still out instead of letting it answer into a
    // manager that is going away. The registry joins the thread at exit.
    m_publicIpService.reset();
    // Joined here, before the session below is destroyed: a sample still
    // reading the peer list must finish first.
    m_peerLatencyService.reset();

    // Clear torrents
    {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);
        m_torrents.clear();
    }

    if (m_session) {
        m_session->shutdown();
    }

    m_initialized.store(false);
    std::cout << "TorrentManager shutdown complete" << std::endl;
}

// Async operations for non-blocking UI
std::future<bool>
TorrentManager::addTorrentFileAsync(const std::string& torrentFile,
                                    const std::string& savePath,
                                    const std::vector<int>& file_priorities) {
    // For now, execute synchronously but return as future
    auto promise = std::make_shared<std::promise<bool>>();
    auto future = promise->get_future();

    bool result = addTorrentFile(torrentFile, savePath, file_priorities);
    promise->set_value(result);

    return future;
}

std::future<bool>
TorrentManager::addMagnetLinkAsync(const std::string& magnetLink,
                                   const std::string& savePath,
                                   const std::vector<int>& file_priorities) {
    // For now, execute synchronously but return as future
    auto promise = std::make_shared<std::promise<bool>>();
    auto future = promise->get_future();

    bool result = addMagnetLink(magnetLink, savePath, file_priorities);
    promise->set_value(result);

    return future;
}

// Synchronous operations
bool TorrentManager::addTorrentFile(const std::string& torrentFile,
                                    const std::string& savePath,
                                    const std::vector<int>& file_priorities) {
    if (!m_initialized.load()) {
        notifyError("Session not initialized");
        return false;
    }

    bool success =
        m_session->addTorrentFile(torrentFile, savePath, file_priorities);

    if (success) {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);
        syncTorrentsInternal();
    }

    return success;
}

bool TorrentManager::addMagnetLink(const std::string& magnetLink,
                                   const std::string& savePath,
                                   const std::vector<int>& file_priorities) {
    if (!m_initialized.load()) {
        notifyError("Session not initialized");
        return false;
    }

    bool success =
        m_session->addMagnetLink(magnetLink, savePath, file_priorities);

    if (success) {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);
        syncTorrentsInternal();
    }

    return success;
}

void TorrentManager::removeTorrent(const std::string& hash, bool deleteFiles) {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    auto it = std::find_if(m_torrents.begin(), m_torrents.end(),
                           [&hash](const std::unique_ptr<TorrentItem>& item) {
                               return item && item->getHash() == hash;
                           });

    if (it == m_torrents.end()) {
        return;
    }

    // Keep handle for removal
    lt::torrent_handle handle = (*it)->getHandle();

    // Remove from session
    m_session->removeTorrent(handle, deleteFiles);
    m_session->removeResumeData(hash);

    // Notify before erasing while pointer is still valid
    notifyTorrentRemoved(hash);

    // Remove from our list (this deletes the object)
    m_torrents.erase(it);
}

void TorrentManager::pauseTorrent(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    auto* torrent = findTorrentInternal(hash);
    if (torrent) {
        m_session->pauseTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::resumeTorrent(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    auto* torrent = findTorrentInternal(hash);
    if (torrent) {
        m_session->resumeTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::pauseAll() {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    for (auto& torrent : m_torrents) {
        m_session->pauseTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::resumeAll() {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    for (auto& torrent : m_torrents) {
        m_session->resumeTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::setRateLimits(int downloadKBps, int uploadKBps) {
    if (m_session) {
        m_session->setRateLimits(downloadKBps, uploadKBps);
    }
}

void TorrentManager::setRamMode(int mode) {
    if (m_session) {
        m_session->setRamMode(mode);
    }
}

TorrentItem* TorrentManager::getTorrent(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    return findTorrentInternal(hash);
}

const TorrentItem* TorrentManager::getTorrent(const std::string& hash) const {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    return findTorrentInternal(hash);
}

std::vector<TorrentItem*> TorrentManager::getAllTorrents() {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    std::vector<TorrentItem*> result;
    result.reserve(m_torrents.size());

    for (auto& torrent : m_torrents) {
        result.push_back(torrent.get());
    }

    return result;
}

std::vector<const TorrentItem*> TorrentManager::getAllTorrents() const {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    std::vector<const TorrentItem*> result;
    result.reserve(m_torrents.size());

    for (const auto& torrent : m_torrents) {
        result.push_back(torrent.get());
    }

    return result;
}

int TorrentManager::getTorrentCount() const {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    return static_cast<int>(m_torrents.size());
}

int TorrentManager::getTotalDownloadRate() const {
    return m_lastDownloadRate.load();
}

int TorrentManager::getTotalUploadRate() const {
    return m_lastUploadRate.load();
}

int TorrentManager::getActiveTorrentsCount() const {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    return std::count_if(m_torrents.begin(), m_torrents.end(),
                         [](const std::unique_ptr<TorrentItem>& item) {
                             auto state = item->getState();
                             return state == TorrentItem::State::Downloading ||
                                    state == TorrentItem::State::Seeding;
                         });
}

std::string TorrentManager::getSessionStats() const {
    if (!m_initialized.load()) {
        return "Session not initialized";
    }
    return m_session->getSessionStats();
}

int TorrentManager::samplePeerRtt() const {
    if (!m_initialized.load()) {
        return -1;
    }
    return m_session->samplePeerRtt();
}

void TorrentManager::requestPeerLatencySample() {
    if (!m_initialized.load() || !m_peerLatencyService) return;
    m_peerLatencyService->refresh();
}

int TorrentManager::getPeerLatency() const {
    return m_peerLatency.load();
}

std::string TorrentManager::getPublicIp() const {
    std::lock_guard<std::mutex> lock(m_ipMutex);
    return m_publicIp;
}

std::string TorrentManager::getCountryCode() const {
    std::lock_guard<std::mutex> lock(m_ipMutex);
    return m_countryCode;
}

void TorrentManager::update() {
    if (!m_initialized.load()) {
        return;
    }

    // Process alerts from libtorrent
    m_session->processAlerts();

    // Sync and update torrents
    {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);

        // Sync with libtorrent session
        syncTorrentsInternal();

        // Update all torrent items once, and take the totals from the same
        // status snapshot instead of asking every handle again for the status
        // bar.
        int totalDown = 0;
        int totalUp = 0;
        for (auto& torrent : m_torrents) {
            torrent->update();
            totalDown += torrent->getDownloadRate();
            totalUp += torrent->getUploadRate();
            notifyTorrentUpdated(torrent.get());
        }
        m_lastDownloadRate.store(totalDown);
        m_lastUploadRate.store(totalUp);
    }

    // IP Address Check (every 15 minutes)
    // Skipped entirely when the public IP display is disabled in Preferences,
    // so we never contact the external service at all.
    auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::minutes>(now - m_lastIpCheck)
                .count() >= 15 &&
        SettingsManager::instance().getShowPublicIp()) {
        m_lastIpCheck = now;
        // The HTTPS request is not part of this timer: refresh() hands it to a
        // worker and returns at once. A fetch that is still out makes this a
        // no-op, so a slow answer cannot pile requests up.
        if (m_publicIpService) m_publicIpService->refresh();
    }

    // Periodic resume data saving (every 30 seconds)
    static auto lastSave = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - lastSave >
        std::chrono::seconds(30)) {
        m_session->triggerSaveResumeData();
        lastSave = std::chrono::steady_clock::now();
    }

    // Notify UI about updates (outside lock to prevent deadlock)
    notifyStatsUpdated();
}

void TorrentManager::processAlerts() {
    if (!m_initialized.load()) {
        return;
    }
    m_session->processAlerts();
}

// Callback setters (thread-safe)
void TorrentManager::setOnTorrentAdded(TorrentAddedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentAdded = callback;
}

void TorrentManager::setOnTorrentRemoved(TorrentRemovedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentRemoved = callback;
}

void TorrentManager::setOnTorrentUpdated(TorrentUpdatedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentUpdated = callback;
}

void TorrentManager::setOnStatsUpdated(StatsUpdatedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onStatsUpdated = callback;
}

void TorrentManager::setOnError(ErrorCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onError = callback;
}

// ====================
// PRIVATE METHODS
// ====================

void TorrentManager::syncTorrentsInternal() {
    // IMPORTANT: Caller must hold m_torrentsMutex

    if (!m_initialized.load()) {
        return;
    }

    auto handles = m_session->getTorrents();

    // One hash per handle, once. The old nested find_if compared every item
    // with every handle on every tick, which is quadratic in the number of
    // torrents; this is linear.
    std::unordered_map<std::string, lt::torrent_handle> byHash;
    byHash.reserve(handles.size());
    for (const auto& handle : handles) {
        if (!handle.is_valid()) continue;
        byHash[TorrentItem::toHex(handle.info_hashes().v1)] = handle;
    }

    // 1. Remove the items the session no longer has.
    std::unordered_set<std::string> known;
    known.reserve(m_torrents.size());
    for (auto it = m_torrents.begin(); it != m_torrents.end();) {
        if (!*it) {
            it = m_torrents.erase(it);
            continue;
        }
        const std::string hash = (*it)->getHash();
        if (byHash.find(hash) == byHash.end()) {
            notifyTorrentRemoved(hash);
            it = m_torrents.erase(it);
        } else {
            known.insert(hash);
            ++it;
        }
    }

    // 2. Add the handles no item represents yet.
    for (const auto& [hash, handle] : byHash) {
        if (known.count(hash) != 0) continue;
        auto newTorrent = std::make_unique<TorrentItem>(handle);
        TorrentItem* ptr = newTorrent.get();
        m_torrents.push_back(std::move(newTorrent));
        notifyTorrentAdded(ptr);
    }
}

TorrentItem* TorrentManager::findTorrentInternal(const std::string& hash) {
    // IMPORTANT: Caller must hold m_torrentsMutex

    auto it = std::find_if(m_torrents.begin(), m_torrents.end(),
                           [&hash](const std::unique_ptr<TorrentItem>& item) {
                               return item->getHash() == hash;
                           });

    return it != m_torrents.end() ? it->get() : nullptr;
}

const TorrentItem*
TorrentManager::findTorrentInternal(const std::string& hash) const {
    // IMPORTANT: Caller must hold m_torrentsMutex

    auto it = std::find_if(m_torrents.begin(), m_torrents.end(),
                           [&hash](const std::unique_ptr<TorrentItem>& item) {
                               return item->getHash() == hash;
                           });

    return it != m_torrents.end() ? it->get() : nullptr;
}

void TorrentManager::notifyTorrentAdded(TorrentItem* item) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    if (m_onTorrentAdded) {
        m_onTorrentAdded(item);
    }
}

void TorrentManager::notifyTorrentRemoved(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    if (m_onTorrentRemoved) {
        m_onTorrentRemoved(hash);
    }
}

void TorrentManager::notifyTorrentUpdated(TorrentItem* item) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    if (m_onTorrentUpdated) {
        m_onTorrentUpdated(item);
    }
}

void TorrentManager::notifyStatsUpdated() {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    if (m_onStatsUpdated) {
        m_onStatsUpdated();
    }
}

void TorrentManager::notifyError(const std::string& error) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    if (m_onError) {
        m_onError(error);
    }
    std::cerr << "TorrentManager Error: " << error << std::endl;
}
