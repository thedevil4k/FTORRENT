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
#include "NetworkLatency.h"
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
            // A failed probe must not turn a previously shown number into
            // "--"; keep the last known value until another measurement
            // replaces it. On a fresh start with no network the label stays
            // at "-- ms", which is still visible and honest.
            if (milliseconds >= 0) m_peerLatency.store(milliseconds);
            notifyStatsUpdated();
        },
        [this, alive](const std::atomic<bool>& cancel) {
            if (!alive || !*alive || cancel.load()) return -1;
            const int peerSample = samplePeerRtt();
            if (peerSample >= 0) return peerSample;
            if (cancel.load()) return -1;
            // With no connected peer there is no peer RTT to show. Fall back
            // to a payload-free TCP connect so the status bar still has a
            // number; the peer median wins whenever the swarm supplies one.
            return NetworkLatency::fallbackMs();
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

    // The session read the same values during initialize(); this copy is what
    // update() checks the seed limits against. Reloaded when Preferences is
    // saved so a changed limit applies without a restart.
    m_queueSettings = QueuePolicy::load();

    m_session->setErrorCallback(
        [this](const std::string& error) { notifyError(error); });

    // The engine hands its own snapshot over here, already built on its thread.
    // Only m_pendingMutex is taken: this callback runs inside processAlerts(),
    // which update() calls *before* taking the torrents lock, and a caller that
    // ever ran it with that lock held would deadlock against a non-recursive
    // mutex. A lock of its own makes the order impossible to get wrong.
    m_session->setTorrentStatusCallback(
        [this](const std::vector<lt::torrent_status>& statuses) {
            std::lock_guard<std::mutex> lock(m_pendingMutex);
            for (const lt::torrent_status& status : statuses) {
                m_pendingUpdates.push_back(status);
            }
        });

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
std::future<bool> TorrentManager::addTorrentFileAsync(
    const std::string& torrentFile, const std::string& savePath,
    const std::vector<int>& file_priorities, QueuePolicy::Priority priority,
    bool startPaused) {
    // For now, execute synchronously but return as future
    auto promise = std::make_shared<std::promise<bool>>();
    auto future = promise->get_future();

    bool result = addTorrentFile(torrentFile, savePath, file_priorities,
                                 priority, startPaused);
    promise->set_value(result);

    return future;
}

std::future<bool> TorrentManager::addMagnetLinkAsync(
    const std::string& magnetLink, const std::string& savePath,
    const std::vector<int>& file_priorities, QueuePolicy::Priority priority,
    bool startPaused) {
    // For now, execute synchronously but return as future
    auto promise = std::make_shared<std::promise<bool>>();
    auto future = promise->get_future();

    bool result = addMagnetLink(magnetLink, savePath, file_priorities, priority,
                                startPaused);
    promise->set_value(result);

    return future;
}

// Synchronous operations
bool TorrentManager::addTorrentFile(const std::string& torrentFile,
                                    const std::string& savePath,
                                    const std::vector<int>& file_priorities,
                                    QueuePolicy::Priority priority,
                                    bool startPaused) {
    if (!m_initialized.load()) {
        notifyError("Session not initialized");
        return false;
    }

    bool success = m_session->addTorrentFile(
        torrentFile, savePath, file_priorities, priority, startPaused);

    if (success) {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);
        syncTorrentsInternal();
    }

    return success;
}

bool TorrentManager::addMagnetLink(const std::string& magnetLink,
                                   const std::string& savePath,
                                   const std::vector<int>& file_priorities,
                                   QueuePolicy::Priority priority,
                                   bool startPaused) {
    if (!m_initialized.load()) {
        notifyError("Session not initialized");
        return false;
    }

    bool success = m_session->addMagnetLink(
        magnetLink, savePath, file_priorities, priority, startPaused);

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
        // Pausing is also what ends a seed-limit bypass: the next Resume is
        // judged by the limit again, as the guide promises.
        torrent->markUserPaused();
        m_session->pauseTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::resumeTorrent(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    auto* torrent = findTorrentInternal(hash);
    if (torrent) {
        // Resuming a seed the limit stopped is the user saying "keep seeding":
        // without this it would be paused again on the next tick.
        if (torrent->isSeedLimitReached()) torrent->allowSeedingPastLimit();
        torrent->markUserResumed();
        m_session->resumeTorrent(torrent->getHandle());
        // Let the queue know the priority was not forgotten while it was
        // paused or newly added with "Start download immediately" unchecked.
        QueuePolicy::applyPriority(torrent->getHandle(),
                                   torrent->getQueuePriority());
        torrent->update();
    }
}

void TorrentManager::pauseAll() {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    for (auto& torrent : m_torrents) {
        torrent->markUserPaused();
        m_session->pauseTorrent(torrent->getHandle());
        torrent->update();
    }
}

void TorrentManager::resumeAll() {
    std::lock_guard<std::mutex> lock(m_torrentsMutex);

    for (auto& torrent : m_torrents) {
        if (torrent->isSeedLimitReached()) torrent->allowSeedingPastLimit();
        torrent->markUserResumed();
        m_session->resumeTorrent(torrent->getHandle());
        QueuePolicy::applyPriority(torrent->getHandle(),
                                   torrent->getQueuePriority());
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

void TorrentManager::applyQueueSettings(const QueuePolicy::Settings& settings) {
    const QueuePolicy::Settings normalized = QueuePolicy::normalized(settings);
    if (m_session) m_session->applyQueueSettings(normalized);

    std::lock_guard<std::mutex> lock(m_torrentsMutex);
    m_queueSettings = normalized;
    for (auto& torrent : m_torrents) {
        if (!torrent || !torrent->isSeedLimitReached()) continue;
        // Raising or disabling the limit releases seeds that were stopped by
        // it. A seed at or above the new limit stays stopped; a seed the user
        // paused by hand has already cleared its Seed limit state.
        if (QueuePolicy::seedLimitReached(torrent->getSeedRatio(),
                                          torrent->getSeedSeconds(),
                                          normalized)) {
            continue;
        }
        torrent->clearSeedLimitState();
        m_session->resumeTorrent(torrent->getHandle());
        QueuePolicy::applyPriority(torrent->getHandle(),
                                   torrent->getQueuePriority());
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

    // Process alerts from libtorrent. The state_update_alert inside fills
    // m_pendingUpdates, which the block below applies.
    m_session->processAlerts();

    // Sync and update torrents
    {
        std::lock_guard<std::mutex> lock(m_torrentsMutex);

        // Sync with libtorrent session
        syncTorrentsInternal();

        // Apply what the engine reported, and take the totals from those same
        // statuses instead of asking every handle again for the status bar.
        int totalDown = 0;
        int totalUp = 0;
        applyPendingUpdates();
        enforceSeedLimits();
        for (auto& torrent : m_torrents) {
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

    // Ask for the next snapshot. It is built on libtorrent's thread and applied
    // by the following update(), so this tick never waits for it. Asking at the
    // end also means the request covers everything this tick just did (a
    // torrent added, paused or removed above).
    requestTorrentUpdates();
}

void TorrentManager::processAlerts() {
    if (!m_initialized.load()) {
        return;
    }
    m_session->processAlerts();
}

void TorrentManager::requestTorrentUpdates() {
    if (!m_initialized.load()) return;
    m_session->requestTorrentUpdates();
}

void TorrentManager::applyPendingUpdates() {
    // IMPORTANT: Caller must hold m_torrentsMutex

    // Swapped out under its own lock, so the engine's callback never waits on
    // the torrents lock and this function never holds two at once.
    std::vector<lt::torrent_status> pending;
    {
        std::lock_guard<std::mutex> lock(m_pendingMutex);
        pending.swap(m_pendingUpdates);
    }
    if (pending.empty()) return;

    // The statuses are matched by info hash for the same reason syncTorrents()
    // does: the handle in a torrent_status can be a copy libtorrent built on
    // its own thread, and comparing handles is not what makes two entries the
    // same torrent. The hash is computed once per torrent and never changes.
    std::unordered_map<std::string, const lt::torrent_status*> byHash;
    byHash.reserve(pending.size());
    for (const lt::torrent_status& status : pending) {
        byHash[TorrentItem::infoHashHex(status.info_hashes)] = &status;
    }

    for (auto& torrent : m_torrents) {
        if (!torrent) continue;
        const auto found = byHash.find(torrent->getHash());
        if (found != byHash.end() && found->second) {
            torrent->updateFromStatus(*found->second);
        } else {
            // Not in the snapshot: libtorrent only lists a torrent that
            // changed, so a torrent sitting idle (finished, paused, stopped)
            // is absent on purpose. Asking its handle here would rebuild the
            // per-torrent status this whole path exists to avoid, so it keeps
            // the last one it was given.
            //
            // One field would otherwise go stale: a torrent that just stopped
            // transferring is not updated once its rate reaches 0, so the last
            // non-zero rate would stay on screen forever. Anything that is not
            // reporting a transfer is showing nothing.
            torrent->clearRates();
        }
    }
}

void TorrentManager::enforceSeedLimits() {
    // IMPORTANT: Caller must hold m_torrentsMutex
    for (auto& item : m_torrents) {
        if (!item || !item->isValid()) continue;
        if (item->isUserPaused() || item->isSeedLimitReached() ||
            item->isSeedLimitBypassed()) {
            continue;
        }
        const TorrentItem::State state = item->getState();
        // A completed seed can also be Queued: libtorrent's own seed limit may
        // have paused it while keeping auto_managed, or the active-seed limit
        // did. Either way it has had enough if the user's limit says so.
        const bool completedSeed =
            state == TorrentItem::State::Seeding ||
            state == TorrentItem::State::Complete ||
            (state == TorrentItem::State::Queued && item->getProgress() >= 1.0);
        if (!completedSeed) continue;
        if (!QueuePolicy::seedLimitReached(item->getSeedRatio(),
                                           item->getSeedSeconds(),
                                           m_queueSettings)) {
            continue;
        }
        // Pause through the session, not the manager's public pauseTorrent(),
        // which would take the lock this tick already holds. Unsetting
        // auto_managed is what keeps libtorrent's queue from restarting it.
        try {
            m_session->pauseTorrent(item->getHandle());
            item->setSeedLimitReached(true);
        } catch (const std::exception&) {
            // The handle went stale between sync and this call (a removal in
            // progress). The next sync drops the row; do not let an exception
            // escape the FLTK timer and do not mark it as limit-stopped.
        }
    }
}

// Callback setters (thread-safe)
void TorrentManager::setOnTorrentAdded(TorrentAddedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentAdded = std::move(callback);
}

void TorrentManager::setOnTorrentRemoved(TorrentRemovedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentRemoved = std::move(callback);
}

void TorrentManager::setOnTorrentUpdated(TorrentUpdatedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onTorrentUpdated = std::move(callback);
}

void TorrentManager::setOnStatsUpdated(StatsUpdatedCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onStatsUpdated = std::move(callback);
}

void TorrentManager::setOnError(ErrorCallback callback) {
    std::lock_guard<std::mutex> lock(m_callbacksMutex);
    m_onError = std::move(callback);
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
        byHash[TorrentItem::infoHashHex(handle.info_hashes())] = handle;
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
        newTorrent->setQueuePriority(m_session->priorityOf(hash));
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
