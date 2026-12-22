#ifndef TORRENTSESSION_H
#define TORRENTSESSION_H

#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/ip_filter.hpp>
#include "ResumeDataWriter.h"
#include "QueuePolicy.h"

#include <libtorrent/magnet_uri.hpp>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <memory>

#include <functional>

namespace lt = libtorrent;

class TorrentSession {
public:
    using ErrorCallback = std::function<void(const std::string&)>;

    TorrentSession();
    ~TorrentSession();

    // Session management
    bool initialize();
    void shutdown();

    // Torrent operations
    bool addTorrentFile(
        const std::string& torrentFile, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    // file_priorities is applied once the metadata arrives. It must list every
    // file of the torrent in order (1 = download, 0 = skip); empty means all.
    // Kept defaulted so existing callers compile unchanged on every platform.
    bool addMagnetLink(
        const std::string& magnetLink, const std::string& savePath,
        const std::vector<int>& file_priorities = {},
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal,
        bool startPaused = false);
    void removeTorrent(const lt::torrent_handle& handle,
                       bool deleteFiles = false);
    void pauseTorrent(const lt::torrent_handle& handle);
    void resumeTorrent(const lt::torrent_handle& handle);

    // Rate limiting
    void setRateLimits(int downloadKBps, int uploadKBps);
    void setRamMode(int mode);
    // Applies the queue keys (active limits, seed limits, auto-manage interval)
    // to the running session. Called at startup and when Preferences is saved.
    void applyQueueSettings(const QueuePolicy::Settings& settings);

    // Persistence
    void triggerSaveResumeData();
    void loadResidentTorrents();
    void removeResumeData(const std::string& hash);

    // Information getters
    std::vector<lt::torrent_handle> getTorrents() const;
    // The settings the running session actually holds, for tests and
    // diagnostics. Empty when the session is not initialized.
    lt::settings_pack getSessionSettings() const;
    // The IP filter the running session actually holds, for tests and
    // diagnostics. Empty when the session is not initialized.
    lt::ip_filter getSessionIpFilter() const;
    // Median round-trip time of connected peers, in milliseconds; -1 when no
    // peer has an RTT yet. Bounded by PeerLatency's sample limits.
    int samplePeerRtt() const;
    // The queue priority the torrent was added with, or Normal for one that
    // came from resume data. Lets the manager reapply it on resume.
    QueuePolicy::Priority priorityOf(const std::string& hash);

    // Process alerts
    void processAlerts();

    // Asks libtorrent to post one state_update_alert carrying the status of
    // every torrent that changed since the previous request. This is the
    // event-driven replacement for calling status() on every handle: the
    // snapshot is built on libtorrent's own thread, and the alert arrives
    // through processAlerts() like any other.
    void requestTorrentUpdates();

    // Callbacks
    void setErrorCallback(ErrorCallback cb) { m_errorCallback = cb; }
    // One torrent_status per torrent libtorrent reported as changed. Called
    // from processAlerts(), on the thread that runs it.
    using TorrentStatusCallback =
        std::function<void(const std::vector<lt::torrent_status>&)>;
    void setTorrentStatusCallback(TorrentStatusCallback cb) {
        m_statusCallback = std::move(cb);
    }

private:
    std::unique_ptr<lt::session> m_session;
    struct PendingAdd {
        QueuePolicy::Priority priority = QueuePolicy::Priority::Normal;
        bool startPaused = false;
    };
    // Priority chosen when adding each torrent, keyed by v1 info hash. The
    // handle only exists on libtorrent's thread once the add is accepted, so
    // the choice waits here until add_torrent_alert can place the torrent in
    // the queue. Entries are erased when the alert is seen.
    std::mutex m_addPrioritiesMutex;
    std::map<std::string, PendingAdd> m_addPriorities;
    // Priorities of the torrents currently in the session, for the manager to
    // reapply when an explicit resume puts one back in the queue.
    std::map<std::string, QueuePolicy::Priority> m_priorities;
    // Read from the peer-latency worker as well as the UI thread; the flag is
    // what tells both of them whether the session below is usable.
    std::atomic<bool> m_initialized;
    ErrorCallback m_errorCallback;
    TorrentStatusCallback m_statusCallback;
    // Declared last, so it stops and joins before the session it describes is
    // destroyed.
    ResumeDataWriter m_resumeWriter;

    void setupSessionSettings();
    void writeResumeData(const lt::save_resume_data_alert* rd);
    std::string getResumeDataPath() const;
};

#endif // TORRENTSESSION_H
