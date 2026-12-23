#include "TorrentItem.h"
#include "Format.h"
#include "SecurityHashes.h"
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/hex.hpp>
#include <libtorrent/announce_entry.hpp>
#include <libtorrent/peer_info.hpp>
#include <algorithm>
#include <sstream>
#include <iomanip>
#include <vector>

TorrentItem::TorrentItem(const lt::torrent_handle& handle)
    : m_handle(handle)
    , m_state(State::Queued)
    , m_totalSize(0)
    , m_downloaded(0)
    , m_uploaded(0)
    , m_allTimeUploaded(0)
    , m_allTimeDownloaded(0)
    , m_finishedSeconds(0)
    , m_progress(0.0)
    , m_downloadRate(0)
    , m_uploadRate(0)
    , m_numPeers(0)
    , m_numSeeds(0)
    , m_addedTime(0)
    , m_completedTime(0)
    , m_seedLimitReached(false)
    , m_seedLimitBypassed(false)
    , m_queuePriority(QueuePolicy::Priority::Normal)
    , m_userPaused(false) {
    if (m_handle.is_valid()) {
        update();
    }
}

void TorrentItem::update() {
    if (!m_handle.is_valid()) {
        return;
    }

    try {
        updateFromStatus(m_handle.status());
    } catch (const std::exception& e) {
        // Torrent might have been removed or something else went wrong
        m_state = State::Error;
    }
}

void TorrentItem::updateFromStatus(const lt::torrent_status& status) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);

        // Basic info
        m_name = status.name;

        m_savePath = status.save_path;
        // The hash must come from the handle, not from torrent_status:
        // status.info_hashes.v1 comes back with its first 16 bytes zeroed in
        // this libtorrent build, so every torrent ended up with a bogus
        // identity. That broke TorrentManager's duplicate detection (it matches
        // on this hash), which threw the whole list away and rebuilt it on
        // every sync. handle.info_hashes() returns the real value.
        //
        // It never changes, so it is computed once per torrent instead of
        // allocating a 40-character string on every tick.
        if (m_hash.empty()) m_hash = infoHashHex(m_handle.info_hashes());

        // Size info
        m_totalSize = status.total_wanted;
        m_downloaded = status.total_wanted_done;
        m_uploaded = status.total_upload;
        m_allTimeUploaded = status.all_time_upload;
        m_allTimeDownloaded = status.all_time_download;
        m_finishedSeconds = status.finished_duration.count();
        m_progress = status.progress;

        // Speed info
        m_downloadRate = status.download_rate;
        m_uploadRate = status.upload_rate;

        // Peer info
        m_numPeers = status.num_peers;
        m_numSeeds = status.num_seeds;

        // State info
        updateState(status);

        // If paused or waiting in the queue, force rates to 0 for UI clarity.
        if (m_state == State::Paused || m_state == State::Queued) {
            m_downloadRate = 0;
            m_uploadRate = 0;
            m_numPeers = 0;
        }

        // Time info
        m_addedTime = status.added_time;

        if (status.completed_time > 0) {
            m_completedTime = status.completed_time;
        }
    }
}

void TorrentItem::clearRates() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_downloadRate = 0;
    m_uploadRate = 0;
}

std::string TorrentItem::getStateString() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state == State::Error) return "Error";
    if (m_seedLimitReached) return "Seed limit";
    switch (m_state) {
        case State::Queued:
            return "Queued";
        case State::Checking:
            return "Checking";
        case State::Downloading:
            return "Downloading";
        case State::Seeding:
            return "Seeding";
        case State::Paused:
            return "Paused";
        case State::Error:
            return "Error";
        case State::Complete:
            return "Complete";
        default:
            return "Unknown";
    }
}

int TorrentItem::getETA() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state != State::Downloading || m_downloadRate <= 0) {
        return -1; // No ETA
    }

    int64_t remaining = m_totalSize - m_downloaded;
    if (remaining <= 0) return 0;

    return static_cast<int>(remaining / m_downloadRate);
}

std::string TorrentItem::getETAString() const {
    int eta = getETA();
    if (eta < 0) return Format::duration(-1);
    if (eta == 0) return "Done";

    return Format::duration(eta);
}

double TorrentItem::getRatio() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_downloaded <= 0) {
        return m_uploaded > 0 ? 999.0 : 0.0;
    }
    return static_cast<double>(m_uploaded) / m_downloaded;
}

double TorrentItem::getSeedRatio() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const int64_t downloaded = std::max(m_allTimeDownloaded, m_totalSize);
    if (downloaded <= 0) {
        return m_allTimeUploaded > 0 ? 999.0 : 0.0;
    }
    return static_cast<double>(m_allTimeUploaded) / downloaded;
}

int64_t TorrentItem::getSeedSeconds() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_finishedSeconds;
}

bool TorrentItem::isSeedLimitReached() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_seedLimitReached;
}

bool TorrentItem::isSeedLimitBypassed() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_seedLimitBypassed;
}

void TorrentItem::setSeedLimitReached(bool reached) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_seedLimitReached = reached;
    if (reached) m_seedLimitBypassed = false;
}

void TorrentItem::allowSeedingPastLimit() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_seedLimitReached = false;
    m_seedLimitBypassed = true;
}

void TorrentItem::clearSeedLimitState() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_seedLimitReached = false;
    m_seedLimitBypassed = false;
}

bool TorrentItem::isUserPaused() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_userPaused;
}

void TorrentItem::markUserPaused() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_userPaused = true;
    m_seedLimitReached = false;
    m_seedLimitBypassed = false;
}

void TorrentItem::markUserResumed() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_userPaused = false;
}

QueuePolicy::Priority TorrentItem::getQueuePriority() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queuePriority;
}

void TorrentItem::setQueuePriority(QueuePolicy::Priority priority) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queuePriority = priority;
}

void TorrentItem::updateState(const lt::torrent_status& status) {
    if (m_userPaused) {
        // Until the engine has applied the pause, the status can still say the
        // torrent is downloading or seeding. The user's Pause wins that tick.
        m_state = State::Paused;
    } else if (status.flags & lt::torrent_flags::paused) {
        // Libtorrent's auto-managed queue pauses a torrent that is waiting for
        // a slot while keeping auto_managed set; that is "Queued", not a pause
        // the user asked for. Without this distinction a queued row looked
        // paused and the Play button could not tell the two apart.
        m_state = (status.flags & lt::torrent_flags::auto_managed)
                      ? State::Queued
                      : State::Paused;
    } else {
        m_state = convertState(status.state);

        // If finished but seeding
        if (m_progress >= 1.0 && m_state == State::Downloading) {
            m_state = State::Complete;
        }
    }

    if (status.errc) {
        m_state = State::Error;
    }
}

TorrentItem::State
TorrentItem::convertState(lt::torrent_status::state_t ltState) const {
    switch (ltState) {
        case lt::torrent_status::checking_files:
            return State::Checking;
        case lt::torrent_status::downloading_metadata:
        case lt::torrent_status::downloading:
            return State::Downloading;
        case lt::torrent_status::finished:
        case lt::torrent_status::seeding:
            return State::Seeding;
        case lt::torrent_status::checking_resume_data:
            return State::Checking;
        default:
            return State::Queued;
    }
}

std::string TorrentItem::toHex(const lt::sha1_hash& hash) {
    static const char hex[] = "0123456789abcdef";
    std::string result;
    result.clear();
    for (unsigned char c : hash) {
        result.push_back(hex[c >> 4]);
        result.push_back(hex[c & 0xf]);
    }
    return result;
}

std::string TorrentItem::infoHashHex(const lt::info_hash_t& hashes) {
    if (hashes.has_v1()) return toHex(hashes.v1);
    if (!hashes.has_v2()) return {};
    static const char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (unsigned char c : hashes.v2) {
        result.push_back(hex[c >> 4]);
        result.push_back(hex[c & 0xf]);
    }
    return result;
}

std::vector<TorrentItem::TrackerInfo> TorrentItem::getTrackers() const {
    std::vector<TrackerInfo> result;
    if (!m_handle.is_valid()) return result;

    auto trackers = m_handle.trackers();
    for (const auto& t : trackers) {
        TrackerInfo info;
        info.url = t.url;
        info.status = "Working";
        info.message = "";
        result.push_back(info);
    }
    return result;
}

std::vector<TorrentItem::PeerInfo> TorrentItem::getPeers() const {
    std::vector<PeerInfo> result;
    if (!m_handle.is_valid()) return result;

    std::vector<lt::peer_info> peers;
    m_handle.get_peer_info(peers);

    for (const auto& p : peers) {
        PeerInfo info;
#if LIBTORRENT_VERSION_NUM >= 20100
        // peer_info::ip was removed in libtorrent 2.1, use remote_endpoint().
        info.ip = p.remote_endpoint().address().to_string();
        info.port = p.remote_endpoint().port();
#else
        info.ip = p.ip.address().to_string();
        info.port = p.ip.port();
#endif
        info.client = p.client;
        // Direction and encryption are facts about the link, not about the
        // data, so the monitor can state them without inspecting traffic.
        info.outgoing =
            static_cast<bool>(p.flags & lt::peer_info::outgoing_connection);
        info.encrypted =
            static_cast<bool>(p.flags & (lt::peer_info::rc4_encrypted |
                                         lt::peer_info::plaintext_encrypted));
        info.downloadRate = p.down_speed;
        info.uploadRate = p.up_speed;
        info.progress = p.progress;

        // Flags
        if (p.flags & lt::peer_info::interesting) info.flags += "I";
        if (p.flags & lt::peer_info::choked) info.flags += "C";
        if (p.flags & lt::peer_info::remote_interested) info.flags += "i";
        if (p.flags & lt::peer_info::remote_choked) info.flags += "c";
        if (p.flags & lt::peer_info::supports_extensions) info.flags += "e";
#if LIBTORRENT_VERSION_NUM >= 20100
        // local_connection was removed in libtorrent 2.1, outgoing_connection
        // is equivalent.
        if (p.flags & lt::peer_info::outgoing_connection) info.flags += "L";
#else
        if (p.flags & lt::peer_info::local_connection) info.flags += "L";
#endif

        result.push_back(info);
    }
    return result;
}

std::vector<TorrentItem::FileInfo> TorrentItem::getFiles() const {
    std::vector<FileInfo> result;
    if (!m_handle.is_valid()) return result;

    auto info = m_handle.torrent_file();
    if (!info) return result;

#if LIBTORRENT_VERSION_NUM >= 20100
    // torrent_info::files() was removed in libtorrent 2.1, use layout()
    // instead.
    lt::file_storage const& fs = info->layout();
#else
    lt::file_storage const& fs = info->files();
#endif
    std::vector<int64_t> file_progress;
    m_handle.file_progress(file_progress);

    for (int i = 0; i < fs.num_files(); ++i) {
        // v2/hybrid torrents use internal pad files to align pieces. They are
        // not content and must not appear in a list the user picks from.
        if (fs.pad_file_at(lt::file_index_t(i))) continue;

        FileInfo fi;
        fi.fileIndex = i;
        fi.name = std::string(fs.file_name(lt::file_index_t(i)));
        // file_path() keeps the folders. Hashing needs the on-disk path, and
        // two files with the same leaf name can otherwise not be told apart.
        fi.path = std::string(fs.file_path(lt::file_index_t(i)));
        fi.size = fs.file_size(lt::file_index_t(i));
        const auto flags = fs.file_flags(lt::file_index_t(i));
        fi.hidden = static_cast<bool>(flags & lt::file_storage::flag_hidden);
        fi.executable =
            static_cast<bool>(flags & lt::file_storage::flag_executable);
        fi.symlink = static_cast<bool>(flags & lt::file_storage::flag_symlink);
        fi.absolutePath = fs.file_absolute_path(lt::file_index_t(i));
        if (fi.symlink) {
            fi.symlinkPath = fs.symlink(lt::file_index_t(i));
        }
        SecurityFile hashSource;
        SecurityHashes::fillWholeFileHash(*info, fs, i, hashSource);
        fi.sha256 = hashSource.sha256;
        fi.sha256Complete = hashSource.sha256Complete;

        if (fi.size > 0 && i < (int)file_progress.size()) {
            fi.progress = (double)file_progress[i] / fi.size;
            fi.complete = file_progress[i] >= fi.size;
        } else {
            fi.progress = 0.0;
            fi.complete = fi.size == 0;
        }

        fi.priority = (int)static_cast<std::uint8_t>(
            m_handle.file_priority(lt::file_index_t(i)));
        result.push_back(fi);
    }
    return result;
}

std::vector<SecurityFile> TorrentItem::getSecurityFiles() const {
    std::vector<SecurityFile> result;
    for (const FileInfo& info : getFiles()) {
        SecurityFile file;
        file.fileIndex = info.fileIndex;
        file.path = info.path;
        file.size = info.size;
        file.hidden = info.hidden;
        file.executable = info.executable;
        file.symlink = info.symlink;
        file.absolutePath = info.absolutePath;
        file.symlinkPath = info.symlinkPath;
        file.sha256 = info.sha256;
        file.sha256Complete = info.sha256Complete;
        result.push_back(std::move(file));
    }
    return result;
}
