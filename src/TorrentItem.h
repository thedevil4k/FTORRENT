#ifndef TORRENTITEM_H
#define TORRENTITEM_H

#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_status.hpp>
#include "QueuePolicy.h"
#include "SecurityTypes.h"
#include <string>
#include <cstdint>
#include <mutex>
#include <vector>

namespace lt = libtorrent;

/**
 * @brief Representa un torrent individual con toda su información
 *
 * Esta clase encapsula el estado y la información de un torrent,
 * proporcionando una interfaz simplificada para acceder a sus datos.
 */
class TorrentItem {
public:
    enum class State {
        Queued,
        Checking,
        Downloading,
        Seeding,
        Paused,
        Error,
        Complete
    };

    TorrentItem(const lt::torrent_handle& handle);

    // Update torrent information
    void update();

    // Applies one status the engine already captured.
    //
    // status() is the expensive half of update(): it makes libtorrent build a
    // full torrent_status for this handle on the calling thread. The engine
    // hands its updates over in a state_update_alert, which carries one
    // torrent_status per torrent that changed, so the manager can apply those
    // instead of asking every handle again. This only copies fields, so it
    // takes the item's own lock and never calls libtorrent.
    void updateFromStatus(const lt::torrent_status& status);

    // Zeroes the transfer rates, keeping everything else.
    //
    // libtorrent only reports a torrent as changed while its rate is non-zero
    // (torrent::second_tick calls state_updated() only when the low-pass rate
    // is above 0), so the last status a stopped torrent sent can carry the
    // rate it had a moment before it stopped. Without this, a torrent that
    // finished or lost its peers would show a frozen rate forever.
    void clearRates();

    // Getters - Basic Info
    std::string getName() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_name;
    }
    std::string getSavePath() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_savePath;
    }
    std::string getHash() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_hash;
    }
    State getState() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_state;
    }
    std::string getStateString() const; // Implemented in cpp

    // Getters - Size Info
    int64_t getTotalSize() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_totalSize;
    }
    int64_t getDownloaded() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_downloaded;
    }
    int64_t getUploaded() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_uploaded;
    }
    double getProgress() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_progress;
    }

    // Getters - Speed Info
    int getDownloadRate() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_downloadRate;
    }
    int getUploadRate() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_uploadRate;
    }

    // Getters - Peer Info
    int getNumPeers() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_numPeers;
    }
    int getNumSeeds() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_numSeeds;
    }

    // Getters - Time Info
    int getETA() const; // in seconds, impl in cpp needs lock? It accesses
                        // members, so yes.
    std::string getETAString() const;
    int64_t getAddedTime() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_addedTime;
    }
    int64_t getCompletedTime() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_completedTime;
    }

    // Getters - Ratio
    double getRatio() const;
    // Ratio and active-seed seconds used by the seed limits: both survive a
    // pause/resume, unlike getRatio()'s per-session upload counter. The ratio
    // uses libtorrent's own denominator rule (at least the wanted size), so the
    // hard stop and libtorrent's share_ratio_limit agree on "reached".
    double getSeedRatio() const;
    int64_t getSeedSeconds() const;

    // Seed limit state. setSeedLimitReached() is called by the manager after it
    // paused the seed; allowSeedingPastLimit() is called when the user resumes
    // it and means "keep seeding beyond the limit until paused again".
    bool isSeedLimitReached() const;
    bool isSeedLimitBypassed() const;
    void setSeedLimitReached(bool reached);
    void allowSeedingPastLimit();
    // An explicit Pause re-arms the limit: the bypass ends and the row no
    // longer says Seed limit, so the next Resume is judged by the limit again.
    void clearSeedLimitState();
    // A pause the user asked for. It wins over the status current until the
    // engine applies the pause, so the manager cannot mistake that tick for an
    // active seed and flag it as Seed limit again.
    bool isUserPaused() const;
    void markUserPaused();
    void markUserResumed();

    // The queue priority chosen when the torrent was added. It is reapplied
    // when an explicit pause/resume puts the torrent back in the queue.
    QueuePolicy::Priority getQueuePriority() const;
    void setQueuePriority(QueuePolicy::Priority priority);

    // Handle access - returns safe handle copy
    lt::torrent_handle getHandle() { return m_handle; }
    const lt::torrent_handle getHandle() const { return m_handle; }
    bool isValid() const { return m_handle.is_valid(); }

    // Data structures for detailed info
    struct TrackerInfo {
        std::string url;
        std::string status;
        std::string message;
    };

    struct PeerInfo {
        std::string ip;
        std::string client;
        int downloadRate;
        int uploadRate;
        double progress;
        std::string flags;
        // What the network monitor needs beyond the Details list.
        int port = 0;
        bool outgoing = false;  // We opened the connection
        bool encrypted = false; // The peer link is encrypted
    };

    struct FileInfo {
        std::string name;
        std::string path; // Path relative to the save path, with folders
        int64_t size;
        double progress;
        bool complete; // Every byte of this file is on disk
        int priority;
        int fileIndex = -1; // libtorrent index, pad files keep their gaps
        bool hidden = false;
        bool executable = false;
        bool symlink = false;
        bool absolutePath = false;
        std::string symlinkPath;
        // Whole-file SHA-256 from v2 metadata, when the metadata carries one.
        std::string sha256;
        bool sha256Complete = false;
    };

    std::vector<TrackerInfo> getTrackers() const;
    std::vector<PeerInfo> getPeers() const;
    std::vector<FileInfo> getFiles() const;
    // Same files in the shared model the metadata analyzer consumes.
    std::vector<SecurityFile> getSecurityFiles() const;

    // Utility
    static std::string toHex(const lt::sha1_hash& hash);
    // The torrent's identity in the manager: its v1 hash when it has one (hex,
    // as before), otherwise its full v2 hash. A v2-only torrent used to get the
    // all-zero v1 hash and collide with every other v2-only torrent.
    static std::string infoHashHex(const lt::info_hash_t& hashes);

private:
    lt::torrent_handle m_handle;
    mutable std::mutex m_mutex;

    // Cached information
    std::string m_name;
    std::string m_savePath;
    std::string m_hash;
    State m_state;

    int64_t m_totalSize;
    int64_t m_downloaded;
    int64_t m_uploaded;
    // Accumulated across sessions and pauses; used only by the seed limits.
    int64_t m_allTimeUploaded;
    int64_t m_allTimeDownloaded;
    int64_t m_finishedSeconds;
    double m_progress;

    int m_downloadRate;
    int m_uploadRate;

    int m_numPeers;
    int m_numSeeds;

    int64_t m_addedTime;
    int64_t m_completedTime;

    // Set when the queue paused this torrent at its ratio/time limit, and
    // bypassed when the user explicitly resumed it from there. Touched under
    // m_mutex like the rest of the cached status.
    bool m_seedLimitReached;
    bool m_seedLimitBypassed;
    QueuePolicy::Priority m_queuePriority;
    bool m_userPaused;

    void updateState(const lt::torrent_status& status);
    State convertState(lt::torrent_status::state_t ltState) const;
};

#endif // TORRENTITEM_H
