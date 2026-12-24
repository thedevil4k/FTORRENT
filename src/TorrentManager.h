#ifndef TORRENTMANAGER_H
#define TORRENTMANAGER_H

#include "TorrentSession.h"
#include "TorrentItem.h"
#include "QueuePolicy.h"
#include <vector>
#include <memory>
#include <functional>
#include <string>
#include <mutex>
#include <atomic>
#include <future>

class PeerLatencyService;
class PublicIpService;

/**
 * @brief Thread-safe torrent manager with stable architecture
 *
 * This class provides a thread-safe interface between libtorrent and the UI.
 * Features:
 * - Thread-safe operations with mutex protection
 * - Async API support with std::future
 * - Callbacks to UI for state changes
 * - libtorrent handles internal multi-threading for network/disk I/O
 */
class TorrentManager {
public:
    // Callback types
    using TorrentAddedCallback = std::function<void(TorrentItem*)>;
    using TorrentRemovedCallback = std::function<void(const std::string& hash)>;
    using TorrentUpdatedCallback = std::function<void(TorrentItem*)>;
    using StatsUpdatedCallback = std::function<void()>;
    using ErrorCallback = std::function<void(const std::string& error)>;

    TorrentManager();
    ~TorrentManager();

    // Initialization
    bool initialize();
    void shutdown();
    bool isInitialized() const { return m_initialized.load(); }

    // Torrent operations (all thread-safe)
    std::future<bool> addTorrentFileAsync(
        const std::string& torrentFile, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    std::future<bool> addMagnetLinkAsync(
        const std::string& magnetLink, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    bool addTorrentFile(
        const std::string& torrentFile, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    bool addMagnetLink(
        const std::string& magnetLink, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    void removeTorrent(const std::string& hash, bool deleteFiles = false);
    void pauseTorrent(const std::string& hash);
    void resumeTorrent(const std::string& hash);
    void pauseAll();
    void resumeAll();

    // Network limits
    void setRateLimits(int downloadKBps, int uploadKBps);
    void setRamMode(int mode);
    // Applies the queue limits to the running session and keeps the copy the
    // seed-limit check on each tick uses. Called at startup and when the user
    // saves Preferences.
    void applyQueueSettings(const QueuePolicy::Settings& settings);

    // Torrent queries (thread-safe with mutex locking)
    TorrentItem* getTorrent(const std::string& hash);
    const TorrentItem* getTorrent(const std::string& hash) const;
    std::vector<TorrentItem*> getAllTorrents();
    std::vector<const TorrentItem*> getAllTorrents() const;
    int getTorrentCount() const;

    // Statistics (thread-safe)
    int getTotalDownloadRate() const;
    int getTotalUploadRate() const;
    int getActiveTorrentsCount() const;
    // Median peer round-trip time in ms, or -1 when no peer has one. The
    // sampler thread asks this first; when it has no answer it falls back to a
    // payload-free TCP connect so the status bar still shows a latency.
    int samplePeerRtt() const;

    // Starts one sample on the manager's own sampler thread; the answer comes
    // back through notifyStatsUpdated(). A sample already in flight makes this
    // a no-op, so the timer cannot pile them up.
    void requestPeerLatencySample();
    // Last sampled number: peer median when available, otherwise the network
    // fallback. -1 only when neither could be measured.
    int getPeerLatency() const;

    // IP and Country
    std::string getPublicIp() const;
    std::string getCountryCode() const;

    // Update - called from UI thread timer (thread-safe)
    void update();
    void processAlerts();

    // Asks the engine for the status of every torrent that changed since the
    // previous request. The answer arrives through processAlerts() and is
    // applied by the next update(), so this never waits for it.
    void requestTorrentUpdates();

    // Callbacks (called from UI thread)
    void setOnTorrentAdded(TorrentAddedCallback callback);
    void setOnTorrentRemoved(TorrentRemovedCallback callback);
    void setOnTorrentUpdated(TorrentUpdatedCallback callback);
    void setOnStatsUpdated(StatsUpdatedCallback callback);
    void setOnError(ErrorCallback callback);

private:
    // Core data
    std::unique_ptr<TorrentSession> m_session;
    std::vector<std::unique_ptr<TorrentItem>> m_torrents;
    std::atomic<bool> m_initialized;
    std::atomic<bool> m_running;

    // IP and Country
    std::string m_publicIp;
    std::string m_countryCode;
    mutable std::mutex m_ipMutex;

    std::chrono::steady_clock::time_point m_lastIpCheck;

    // False once the manager is shutting down: the public-IP fetch runs on its
    // own thread and must not touch this object after that.
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    // The lookup runs on its own worker; this object only schedules it and
    // receives the answer on the UI thread.
    std::unique_ptr<PublicIpService> m_publicIpService;

    // The peer sample reads libtorrent's session, so the thread lives here and
    // is joined before the session is torn down. Declared after the session,
    // destroyed before it.
    std::unique_ptr<PeerLatencyService> m_peerLatencyService;
    std::atomic<int> m_peerLatency{-1};

    // Totals from the last update()'s single status snapshot. The status bar
    // reads them instead of iterating every handle again, twice.
    std::atomic<int> m_lastDownloadRate{0};
    std::atomic<int> m_lastUploadRate{0};

    // Thread synchronization
    mutable std::mutex m_torrentsMutex;
    mutable std::mutex m_callbacksMutex;

    // The statuses the engine reported since the last update(), waiting to be
    // applied. Its own mutex: the engine's callback runs inside processAlerts()
    // and must not need the torrents lock to be free.
    std::vector<lt::torrent_status> m_pendingUpdates;
    mutable std::mutex m_pendingMutex;

    // The queue settings in force. Guarded by m_torrentsMutex because
    // update() reads it while enforcing the seed limits.
    QueuePolicy::Settings m_queueSettings;

    // Callbacks (protected by m_callbacksMutex)
    TorrentAddedCallback m_onTorrentAdded;
    TorrentRemovedCallback m_onTorrentRemoved;
    TorrentUpdatedCallback m_onTorrentUpdated;
    StatsUpdatedCallback m_onStatsUpdated;
    ErrorCallback m_onError;

    // Helper methods (require mutex to be held by caller)
    void syncTorrentsInternal();
    void applyPendingUpdates();
    // Pauses seeds that reached the ratio or time limit, so the next queued
    // seed can take the slot. Caller holds m_torrentsMutex.
    void enforceSeedLimits();
    TorrentItem* findTorrentInternal(const std::string& hash);
    const TorrentItem* findTorrentInternal(const std::string& hash) const;

    // Thread-safe notification methods
    void notifyTorrentAdded(TorrentItem* item);
    void notifyTorrentRemoved(const std::string& hash);
    void notifyTorrentUpdated(TorrentItem* item);
    void notifyStatsUpdated();
    void notifyError(const std::string& error);
};

#endif // TORRENTMANAGER_H
