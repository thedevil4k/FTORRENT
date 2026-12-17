#ifndef TORRENTSESSION_H
#define TORRENTSESSION_H

#include <libtorrent/session.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/ip_filter.hpp>
#include "ResumeDataWriter.h"

#include <libtorrent/magnet_uri.hpp>
#include <atomic>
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
    bool addTorrentFile(const std::string& torrentFile,
                        const std::string& savePath,
                        const std::vector<int>& file_priorities = {});
    // file_priorities is applied once the metadata arrives. It must list every
    // file of the torrent in order (1 = download, 0 = skip); empty means all.
    // Kept defaulted so existing callers compile unchanged on every platform.
    bool addMagnetLink(const std::string& magnetLink,
                       const std::string& savePath,
                       const std::vector<int>& file_priorities = {});
    void removeTorrent(const lt::torrent_handle& handle,
                       bool deleteFiles = false);
    void pauseTorrent(const lt::torrent_handle& handle);
    void resumeTorrent(const lt::torrent_handle& handle);

    // Rate limiting
    void setRateLimits(int downloadKBps, int uploadKBps);
    void setRamMode(int mode);

    // Persistence
    void triggerSaveResumeData();
    void loadResidentTorrents();
    void removeResumeData(const std::string& hash);

    // Information getters
    std::vector<lt::torrent_handle> getTorrents() const;
    std::string getSessionStats() const;
    // The settings the running session actually holds, for tests and
    // diagnostics. Empty when the session is not initialized.
    lt::settings_pack getSessionSettings() const;
    // The IP filter the running session actually holds, for tests and
    // diagnostics. Empty when the session is not initialized.
    lt::ip_filter getSessionIpFilter() const;
    // Median round-trip time of connected peers, in milliseconds; -1 when no
    // peer has an RTT yet. Bounded by PeerLatency's sample limits.
    int samplePeerRtt() const;

    // Process alerts
    void processAlerts();

    // Callbacks
    void setErrorCallback(ErrorCallback cb) { m_errorCallback = cb; }

private:
    std::unique_ptr<lt::session> m_session;
    // Read from the peer-latency worker as well as the UI thread; the flag is
    // what tells both of them whether the session below is usable.
    std::atomic<bool> m_initialized;
    ErrorCallback m_errorCallback;
    // Declared last, so it stops and joins before the session it describes is
    // destroyed.
    ResumeDataWriter m_resumeWriter;

    void setupSessionSettings();
    void writeResumeData(const lt::save_resume_data_alert* rd);
    std::string getResumeDataPath() const;
};

#endif // TORRENTSESSION_H
