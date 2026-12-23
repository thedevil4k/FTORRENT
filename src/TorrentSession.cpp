#include "TorrentSession.h"
#include <libtorrent/session_params.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/load_torrent.hpp>
#include <iostream>
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <libtorrent/write_resume_data.hpp>
#include <libtorrent/bencode.hpp>
#include "SettingsManager.h"
#include "PathUtils.h"
#include "SystemUtils.h"
#include "PeerLatency.h"
#include "PeerEncryption.h"
#include "ProxyConfig.h"
#include "IpBlocklist.h"
#include "NetworkBinding.h"
#include "RamMode.h"
#include "SecurityEvents.h"
#include "TorrentItem.h"
#include <libtorrent/peer_info.hpp>

namespace fs = std::filesystem;

namespace {

// Queue priority survives a restart as one settings key per torrent. The hash
// makes it independent of add order; a removed torrent clears its key.
std::string priorityKey(const std::string& hash) {
    return "QueuePriority." + hash;
}

const char* priorityName(QueuePolicy::Priority priority) {
    switch (priority) {
        case QueuePolicy::Priority::High:
            return "High";
        case QueuePolicy::Priority::Low:
            return "Low";
        default:
            return "Normal";
    }
}

QueuePolicy::Priority priorityFromName(const std::string& name) {
    if (name == "High") return QueuePolicy::Priority::High;
    if (name == "Low") return QueuePolicy::Priority::Low;
    return QueuePolicy::Priority::Normal;
}

// The name a person would recognise for the torrent behind an alert. Metadata
// may not have arrived yet; "torrent" is better than an empty column.
std::string torrentNameOf(const lt::torrent_handle& handle) {
    try {
        if (auto info = handle.torrent_file()) return info->name();
    } catch (...) {
        // A handle can go stale mid-loop; the event is still worth recording.
    }
    return "torrent";
}

// PEX is a per-torrent flag in libtorrent 2.x, not a session setting, and it is
// on unless the flag says otherwise. The Preference is applied to everything
// added after it is read; a running torrent keeps its flag until restart, which
// is what the Preferences window already says.
void applyPeerExchange(lt::add_torrent_params& params) {
    if (!SettingsManager::instance().getPEXEnabled()) {
        params.flags |= lt::torrent_flags::disable_pex;
    }
}

// How long shutdown waits for libtorrent to hand back resume data. It is the
// last chance to keep the progress made since the periodic save, but a stuck
// disk thread must not keep the window from closing forever.
const int SHUTDOWN_SAVE_SECONDS = 5;

// How long the teardown waits for libtorrent to let go of a removed torrent.
// Same safety net as ArchiveProbeSession's REMOVAL_WAIT_SECONDS: the wait ends
// as soon as the handle is invalid, and the cap only stops a stuck disk thread
// from hanging the exit.
const int SHUTDOWN_REMOVAL_SECONDS = 10;

} // namespace

TorrentSession::TorrentSession()
    : m_initialized(false) {}

TorrentSession::~TorrentSession() {
    shutdown();
}

bool TorrentSession::initialize() {
    if (m_initialized) {
        return true;
    }

    try {
        auto& sm = SettingsManager::instance();
        sm.load();

        // Create session with parameters
        lt::session_params params;

        // Alert mask - expand for better diagnostics
        params.settings.set_int(
            lt::settings_pack::alert_mask,
            lt::alert_category::error | lt::alert_category::status |
                lt::alert_category::storage | lt::alert_category::tracker |
                lt::alert_category::connect | lt::alert_category::peer |
                lt::alert_category::dht | lt::alert_category::port_mapping);

        // Connectivity and Discovery
        params.settings.set_bool(lt::settings_pack::enable_dht,
                                 sm.getDHTEnabled());
        params.settings.set_bool(lt::settings_pack::enable_lsd,
                                 sm.getLSDEnabled());
        params.settings.set_bool(lt::settings_pack::enable_upnp,
                                 sm.getUPnPEnabled());
        params.settings.set_bool(lt::settings_pack::enable_natpmp,
                                 sm.getNATPMPEnabled());

        // Peer protocol encryption follows the user's policy; see
        // PeerEncryption for why the payload level stays negotiable.
        PeerEncryption::applyTo(params.settings, sm.getPeerEncryptionPolicy());

        // Proxy and kill switch come after the discovery switches above so an
        // enabled kill switch can override them and keep DHT/LSD/UPnP/NAT-PMP
        // off even when the stored toggles are on.
        (void)ProxyConfig::applyTo(params.settings, ProxyConfig::load());

        // The IP blocklist follows the same rules in every session; an enabled
        // list whose file cannot be read fails closed inside IpBlocklist.
        std::string blocklistError;
        (void)IpBlocklist::applyTo(params, &blocklistError);
        if (!blocklistError.empty()) {
            std::cerr << "IP blocklist: " << blocklistError << std::endl;
        }

        // Default trackers for bootstrapping if needed
        params.settings.set_str(
            lt::settings_pack::dht_bootstrap_nodes,
            "router.bittorrent.com:6881,router.utorrent.com:6881,dht."
            "transmissionbt.com:6881,dht.libtorrent.org:25401");

        // Network settings
        std::string listen_if =
            "0.0.0.0:" + std::to_string(sm.getListenPort()) +
            ",[::]:" + std::to_string(sm.getListenPort());
        params.settings.set_str(lt::settings_pack::listen_interfaces,
                                listen_if);

        // A chosen network interface overrides the default listen string and
        // binds outgoing connections to it. A stored value that cannot be
        // parsed fails closed inside NetworkBinding instead of listening on
        // every interface.
        std::string bindingError;
        (void)NetworkBinding::applyTo(params.settings, sm.getListenPort(),
                                      NetworkBinding::load(), &bindingError);
        if (!bindingError.empty()) {
            std::cerr << "Network interface: " << bindingError << std::endl;
        }

        // Queue. The active limits, the seed limits and the auto-manage
        // interval are owned by QueuePolicy; the old hard-coded 20/20/50 is
        // gone.
        QueuePolicy::applyTo(params.settings, QueuePolicy::load());

        if (sm.getMaxDownloadRate() > 0)
            params.settings.set_int(lt::settings_pack::download_rate_limit,
                                    sm.getMaxDownloadRate() * 1024);
        if (sm.getMaxUploadRate() > 0)
            params.settings.set_int(lt::settings_pack::upload_rate_limit,
                                    sm.getMaxUploadRate() * 1024);

        params.settings.set_int(lt::settings_pack::connections_limit,
                                sm.getMaxConnections());

        // User agent
        params.settings.set_str(lt::settings_pack::user_agent,
                                sm.getUserAgent());

        // Create session
        m_session = std::make_unique<lt::session>(params);

        // Apply RAM mode settings
        setRamMode(sm.getRamMode());

        m_initialized = true;
        std::cout << "TorrentSession initialized with port "
                  << sm.getListenPort() << std::endl;
        return true;

    } catch (const std::exception& e) {
        std::cerr << "Failed to initialize TorrentSession: " << e.what()
                  << std::endl;
        return false;
    }
}

void TorrentSession::shutdown() {
    if (m_initialized && m_session) {
        std::cout << "Shutting down TorrentSession..." << std::endl;

        // Pause first, so no new piece arrives while the state is being
        // written, then ask every torrent for its resume data and drain the
        // alerts it produces. Without this the next start rechecks from the
        // last periodic save (up to 30 seconds of work) or from scratch.
        std::vector<lt::torrent_handle> torrents = m_session->get_torrents();
        int pending = 0;
        for (auto& handle : torrents) {
            if (!handle.is_valid()) continue;
            handle.pause();
            try {
                handle.save_resume_data();
                ++pending;
            } catch (...) {
                // A handle that went stale has nothing to save.
            }
        }

        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::seconds(SHUTDOWN_SAVE_SECONDS);
        while (pending > 0 && std::chrono::steady_clock::now() < deadline) {
            std::vector<lt::alert*> alerts;
            m_session->pop_alerts(&alerts);
            for (lt::alert* alert : alerts) {
                if (auto* saved =
                        lt::alert_cast<lt::save_resume_data_alert>(alert)) {
                    writeResumeData(saved);
                    --pending;
                } else if (lt::alert_cast<lt::save_resume_data_failed_alert>(
                               alert)) {
                    --pending;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        // The saves above were queued, not written. A clean exit has to leave
        // them on disk, and this is the one place that is allowed to wait for
        // the writer. On the way out that wait is cheaper than losing the last
        // 30 seconds of progress.
        m_resumeWriter.flush();

        // Same order AGENTS requires for a throwaway session: remove the
        // torrents and wait until libtorrent releases their handles before
        // destroying the session. Resetting it while a disk thread still
        // references a torrent is the upstream use-after-free the archive
        // probe works around, and this session can hit it too.
        std::vector<lt::torrent_handle> live = m_session->get_torrents();
        for (auto& handle : live) {
            if (!handle.is_valid()) continue;
            try {
                m_session->remove_torrent(handle);
            } catch (...) {
                // Already gone; the wait below sees an invalid handle.
            }
        }
        const auto removalDeadline =
            std::chrono::steady_clock::now() +
            std::chrono::seconds(SHUTDOWN_REMOVAL_SECONDS);
        bool anyValid = true;
        while (anyValid && std::chrono::steady_clock::now() < removalDeadline) {
            anyValid = false;
            for (const auto& handle : live) {
                if (handle.is_valid()) {
                    anyValid = true;
                    break;
                }
            }
            if (anyValid) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        }

        m_session.reset();
        m_initialized = false;
    }
}

void TorrentSession::setupSessionSettings() {
    // Additional session configuration can go here
    // For now, using defaults from initialize()
}

bool TorrentSession::addTorrentFile(const std::string& torrentFile,
                                    const std::string& savePath,
                                    const std::vector<int>& file_priorities,
                                    QueuePolicy::Priority priority,
                                    bool startPaused) {
    if (!m_initialized || !m_session) {
        std::cerr << "Session not initialized" << std::endl;
        return false;
    }

    try {
        lt::add_torrent_params params;
        // load_torrent_file() works on libtorrent 2.0 and 2.1
        // (the torrent_info filename constructor was removed in 2.1).
        params.ti = lt::load_torrent_file(torrentFile).ti;
        params.save_path = savePath;

        // Apply file priorities if provided
        if (!file_priorities.empty()) {
            params.file_priorities.reserve(file_priorities.size());
            for (int p : file_priorities) {
                params.file_priorities.push_back(
                    lt::download_priority_t(static_cast<std::uint8_t>(p)));
            }
        }

        // Add flags for better handling. startPaused clears auto_managed at
        // once so the torrent is paused from its first status, not only after
        // add_torrent_alert arrives.
        params.flags |= lt::torrent_flags::duplicate_is_error;
        if (startPaused) {
            params.flags |= lt::torrent_flags::paused;
            params.flags &= ~lt::torrent_flags::auto_managed;
        } else {
            params.flags |= lt::torrent_flags::auto_managed;
        }
        applyPeerExchange(params);

        // The handle only exists once libtorrent accepts the add, so the
        // chosen priority waits for add_torrent_alert keyed by info hash.
        if (params.ti) {
            const std::string hash =
                TorrentItem::infoHashHex(params.ti->info_hashes());
            if (!hash.empty()) {
                std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
                m_addPriorities[hash] = PendingAdd{priority, startPaused};
                // Visible to the manager as soon as the torrent is listed,
                // even if that happens before add_torrent_alert is handled.
                m_priorities[hash] = priority;
                SettingsManager::instance().setString(priorityKey(hash),
                                                      priorityName(priority));
            }
        }
        m_session->async_add_torrent(params);

        std::cout << "Added torrent: " << params.ti->name() << " with "
                  << file_priorities.size() << " priority overrides."
                  << std::endl;
        return true;

    } catch (const std::exception& e) {
        std::cerr << "Failed to add torrent file: " << e.what() << std::endl;
        return false;
    }
}

bool TorrentSession::addMagnetLink(const std::string& magnetLink,
                                   const std::string& savePath,
                                   const std::vector<int>& file_priorities,
                                   QueuePolicy::Priority priority,
                                   bool startPaused) {
    if (!m_initialized || !m_session) {
        std::cerr << "Session not initialized" << std::endl;
        return false;
    }

    try {
        lt::add_torrent_params params;
        params.save_path = savePath;

        lt::error_code ec;
        lt::parse_magnet_uri(magnetLink, params, ec);

        if (ec) {
            std::cerr << "Invalid magnet link: " << ec.message() << std::endl;
            return false;
        }

        // Same pattern as addTorrentFile(): libtorrent holds the vector and
        // applies it once the swarm delivers the metadata, so unchecked files
        // are never downloaded. Empty still means "everything".
        if (!file_priorities.empty()) {
            params.file_priorities.reserve(file_priorities.size());
            for (int p : file_priorities) {
                params.file_priorities.push_back(
                    lt::download_priority_t(static_cast<std::uint8_t>(p)));
            }
        }

        params.flags |= lt::torrent_flags::duplicate_is_error;
        if (startPaused) {
            params.flags |= lt::torrent_flags::paused;
            params.flags &= ~lt::torrent_flags::auto_managed;
        } else {
            params.flags |= lt::torrent_flags::auto_managed;
        }
        applyPeerExchange(params);

        const std::string hash = TorrentItem::infoHashHex(params.info_hashes);
        if (!hash.empty()) {
            std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
            m_addPriorities[hash] = PendingAdd{priority, startPaused};
            m_priorities[hash] = priority;
            SettingsManager::instance().setString(priorityKey(hash),
                                                  priorityName(priority));
        }
        m_session->async_add_torrent(params);

        std::cout << "Added magnet link with " << file_priorities.size()
                  << " priority overrides." << std::endl;
        return true;

    } catch (const std::exception& e) {
        std::cerr << "Failed to add magnet link: " << e.what() << std::endl;
        return false;
    }
}

void TorrentSession::removeTorrent(const lt::torrent_handle& handle,
                                   bool deleteFiles) {
    if (!m_initialized || !m_session || !handle.is_valid()) {
        return;
    }
    const std::string hash = TorrentItem::infoHashHex(handle.info_hashes());
    {
        std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
        m_priorities.erase(hash);
        m_addPriorities.erase(hash);
    }
    if (!hash.empty()) {
        SettingsManager::instance().setString(priorityKey(hash), "");
    }

    lt::remove_flags_t flags = {};
    if (deleteFiles) {
        flags |= lt::session::delete_files;
    }

    m_session->remove_torrent(handle, flags);
}

void TorrentSession::pauseTorrent(const lt::torrent_handle& handle) {
    if (handle.is_valid()) {
        handle.unset_flags(lt::torrent_flags::auto_managed);
        handle.pause();
    }
}

void TorrentSession::resumeTorrent(const lt::torrent_handle& handle) {
    if (handle.is_valid()) {
        handle.set_flags(lt::torrent_flags::auto_managed);
        handle.resume();
    }
}

std::vector<lt::torrent_handle> TorrentSession::getTorrents() const {
    if (!m_initialized || !m_session) {
        return {};
    }
    return m_session->get_torrents();
}

lt::settings_pack TorrentSession::getSessionSettings() const {
    if (!m_initialized || !m_session) {
        return {};
    }
    return m_session->get_settings();
}

lt::ip_filter TorrentSession::getSessionIpFilter() const {
    if (!m_initialized || !m_session) {
        return {};
    }
    return m_session->get_ip_filter();
}

void TorrentSession::setRateLimits(int downloadKBps, int uploadKBps) {
    if (!m_initialized || !m_session) return;

    // The user's limits, exactly. A RAM mode must not cap them.
    lt::settings_pack pack;
    pack.set_int(lt::settings_pack::download_rate_limit,
                 downloadKBps > 0 ? downloadKBps * 1024 : 0);
    pack.set_int(lt::settings_pack::upload_rate_limit,
                 uploadKBps > 0 ? uploadKBps * 1024 : 0);

    m_session->apply_settings(pack);
}

void TorrentSession::applyQueueSettings(const QueuePolicy::Settings& settings) {
    if (!m_initialized || !m_session) return;

    lt::settings_pack pack;
    QueuePolicy::applyTo(pack, settings);
    m_session->apply_settings(pack);
}

void TorrentSession::setRamMode(int mode) {
    if (!m_initialized || !m_session) return;

    // Only the memory/disk buffering settings: see RamMode. Connection slots
    // and transfer rates stay exactly as the user configured them.
    lt::settings_pack pack = RamMode::settingsFor(mode);

    // A mode switch re-applies the user's global limits unchanged, so it can
    // never leave them at a value the mode picked.
    auto& sm = SettingsManager::instance();
    const int userDown = sm.getMaxDownloadRate();
    const int userUp = sm.getMaxUploadRate();
    pack.set_int(lt::settings_pack::download_rate_limit,
                 userDown > 0 ? userDown * 1024 : 0);
    pack.set_int(lt::settings_pack::upload_rate_limit,
                 userUp > 0 ? userUp * 1024 : 0);

    m_session->apply_settings(pack);
}

QueuePolicy::Priority TorrentSession::priorityOf(const std::string& hash) {
    std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
    const auto found = m_priorities.find(hash);
    return found == m_priorities.end() ? QueuePolicy::Priority::Normal
                                       : found->second;
}

int TorrentSession::samplePeerRtt() const {
    if (!m_initialized || !m_session) return -1;

    std::vector<int> samples;
    samples.reserve(PeerLatency::kMaxPeersPerSample);
    int torrents = 0;
    for (const auto& handle : m_session->get_torrents()) {
        if (!handle.is_valid()) continue;
        if (torrents++ >= PeerLatency::kMaxTorrentsPerSample) break;

        std::vector<lt::peer_info> peers;
        try {
            handle.get_peer_info(peers);
        } catch (...) {
            // A handle can go stale between get_torrents() and this call; its
            // peer list is simply not part of the sample.
            continue;
        }
        for (const lt::peer_info& peer : peers) {
            if (peer.rtt > 0) samples.push_back(peer.rtt);
            if (static_cast<int>(samples.size()) >=
                PeerLatency::kMaxPeersPerSample) {
                break;
            }
        }
        if (static_cast<int>(samples.size()) >=
            PeerLatency::kMaxPeersPerSample) {
            break;
        }
    }
    return PeerLatency::representative(samples);
}

void TorrentSession::removeResumeData(const std::string& hash) {
    // Through the writer, not straight to the filesystem: a save queued a
    // moment earlier would otherwise be written after this delete and the
    // torrent would come back on the next start.
    m_resumeWriter.remove(getResumeDataPath(), hash);
}

void TorrentSession::processAlerts() {
    if (!m_initialized || !m_session) {
        return;
    }

    std::vector<lt::alert*> alerts;
    m_session->pop_alerts(&alerts);

    for (lt::alert* alert : alerts) {
        // The engine's own snapshot of what changed. It is handed over as one
        // callback rather than turned into events here, so the manager stays
        // the only place that decides what a status update means.
        if (auto* update = lt::alert_cast<lt::state_update_alert>(alert)) {
            if (m_statusCallback) m_statusCallback(update->status);
            continue;
        }
        // Handle different alert types
        if (auto* err = lt::alert_cast<lt::torrent_error_alert>(alert)) {
            // torrent_alert::torrent_name() was removed in libtorrent 2.1
            // builds with deprecated functions disabled (vcpkg); use filename()
            // instead.
            std::string msg = std::string("Torrent error [") + err->filename() +
                              "]: " + err->message();
            std::cerr << msg << std::endl;
            SecurityEvents::instance().add(torrentNameOf(err->handle),
                                           "Torrent error", err->message());
            if (m_errorCallback) m_errorCallback(msg);
        } else if (auto* fea = lt::alert_cast<lt::file_error_alert>(alert)) {
            std::string msg = std::string("File error: ") + fea->filename() +
                              " - " + fea->message();
            std::cerr << msg << std::endl;
            SecurityEvents::instance().add(torrentNameOf(fea->handle),
                                           "File error", fea->message());
            if (m_errorCallback) m_errorCallback(msg);
        } else if (auto* add = lt::alert_cast<lt::add_torrent_alert>(alert)) {
            if (add->error) {
                std::string msg = std::string("Failed to add torrent: ") +
                                  add->error.message();
                std::cerr << msg << std::endl;
                if (m_errorCallback) m_errorCallback(msg);
                const std::string hash =
                    TorrentItem::infoHashHex(add->params.info_hashes);
                if (!hash.empty()) {
                    std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
                    m_addPriorities.erase(hash);
                    m_priorities.erase(hash);
                    SettingsManager::instance().setString(priorityKey(hash),
                                                          "");
                }
            } else if (add->handle.is_valid()) {
                PendingAdd pending;
                const std::string hash =
                    TorrentItem::infoHashHex(add->handle.info_hashes());
                {
                    std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
                    const auto found = m_addPriorities.find(hash);
                    if (found != m_addPriorities.end()) {
                        pending = found->second;
                        m_addPriorities.erase(found);
                    }
                    if (!hash.empty()) m_priorities[hash] = pending.priority;
                }
                if (pending.startPaused) {
                    // "Start download immediately" was unchecked: leave it as a
                    // pause the user asked for. The manager reapplies the
                    // priority if it is resumed later.
                    add->handle.unset_flags(lt::torrent_flags::auto_managed);
                    add->handle.pause();
                } else {
                    add->handle.set_flags(lt::torrent_flags::auto_managed);
                    add->handle.resume(); // Ensure it starts
                    // High goes to the head and Low to the tail of the download
                    // queue; Normal keeps the add order. The choice was made in
                    // the Add Torrent dialog and waits for the handle to exist.
                    QueuePolicy::applyPriority(add->handle, pending.priority);
                }
                // Trigger an initial save
                add->handle.save_resume_data();
            } else {
                // libtorrent does deliver add_torrent_alert with a dead handle
                // and no error (seen when a torrent cannot be restored, e.g.
                // its data is gone). set_flags() on it throws
                // "invalid torrent handle used" and takes the whole app down
                // on the next update tick, so there is nothing to start here.
                std::cerr << "Add torrent alert without a torrent; ignoring it"
                          << std::endl;
            }
        } else if (auto* ma =
                       lt::alert_cast<lt::metadata_received_alert>(alert)) {
            // torrent_alert::torrent_name() was removed in libtorrent 2.1
            // builds with deprecated functions disabled (vcpkg); get the name
            // from torrent_file().
            std::string metaName = "torrent";
            try {
                if (auto ti = ma->handle.torrent_file()) metaName = ti->name();
            } catch (...) {
                // torrent_file() throws on a handle that went stale between
                // the alert and this loop. The name is only printed, so the
                // placeholder is the answer and the resume data below is still
                // saved.
            }
            std::cout << "Metadata received for: " << metaName << std::endl;
            ma->handle.save_resume_data();
        } else if (auto* rd =
                       lt::alert_cast<lt::save_resume_data_alert>(alert)) {
            writeResumeData(rd);
        } else if (auto* rdf =
                       lt::alert_cast<lt::save_resume_data_failed_alert>(
                           alert)) {
            std::cerr << "Save resume data failed: " << rdf->message()
                      << std::endl;
        } else if (auto* tea = lt::alert_cast<lt::tracker_error_alert>(alert)) {
            // Log tracker errors but don't alert user every time as they are
            // common
            std::cerr << "Tracker error: " << tea->tracker_url() << " - "
                      << tea->error_message() << std::endl;
            SecurityEvents::instance().add(
                torrentNameOf(tea->handle), "Tracker error",
                std::string(tea->tracker_url()) + ": " + tea->error_message());
        }
        // Connection-level events for the network monitor. They are recorded,
        // not acted on: libtorrent has already made its own decision about the
        // peer by the time the alert exists.
        else if (auto* ban = lt::alert_cast<lt::peer_ban_alert>(alert)) {
            SecurityEvents::instance().add(torrentNameOf(ban->handle),
                                           "Peer banned", ban->message());
        } else if (auto* perr = lt::alert_cast<lt::peer_error_alert>(alert)) {
            SecurityEvents::instance().add(torrentNameOf(perr->handle),
                                           "Peer error", perr->message());
        } else if (auto* inv =
                       lt::alert_cast<lt::invalid_request_alert>(alert)) {
            SecurityEvents::instance().add(torrentNameOf(inv->handle),
                                           "Invalid request", inv->message());
        }
    }
}

void TorrentSession::requestTorrentUpdates() {
    if (!m_initialized || !m_session) return;

    // The alert is built on libtorrent's thread and carries one torrent_status
    // per torrent that changed since the last request. That is the whole point
    // of asking this way: status() builds the same object on *this* thread, so
    // a list of N torrents costs N round trips into the engine every tick.
    m_session->post_torrent_updates();
}

void TorrentSession::triggerSaveResumeData() {
    if (!m_initialized || !m_session) return;

    auto torrents = m_session->get_torrents();
    for (auto& h : torrents) {
        if (h.is_valid() && h.status().has_metadata) {
            h.save_resume_data();
        }
    }
}

void TorrentSession::loadResidentTorrents() {
    if (!m_initialized || !m_session) return;

    std::string path = getResumeDataPath();
    if (!fs::exists(path)) return;

    int loaded = 0;
    for (const auto& entry : fs::directory_iterator(path)) {
        if (entry.path().extension() == ".fastresume") {
            try {
                std::ifstream is(entry.path(), std::ios::binary);
                std::vector<char> resume_data(
                    (std::istreambuf_iterator<char>(is)),
                    std::istreambuf_iterator<char>());

                if (resume_data.empty()) continue;

                lt::error_code ec;
                lt::add_torrent_params params =
                    lt::read_resume_data(resume_data, ec);

                if (ec) {
                    std::cerr << "Error reading resume data: " << ec.message()
                              << std::endl;
                    continue;
                }

                // A pause the user asked for (or one the seed limit applied)
                // is stored without auto_managed; preserve it across a restart.
                // A queue-paused torrent keeps auto_managed, so libtorrent may
                // start it again when a slot is free.
                const bool wasPaused =
                    (params.flags & lt::torrent_flags::paused) &&
                    !(params.flags & lt::torrent_flags::auto_managed);
                const std::string hash =
                    TorrentItem::infoHashHex(params.info_hashes);
                if (!hash.empty()) {
                    const QueuePolicy::Priority savedPriority =
                        priorityFromName(SettingsManager::instance().getString(
                            priorityKey(hash), ""));
                    std::lock_guard<std::mutex> lock(m_addPrioritiesMutex);
                    m_addPriorities[hash] =
                        PendingAdd{savedPriority, wasPaused};
                    m_priorities[hash] = savedPriority;
                }
                params.flags |= lt::torrent_flags::auto_managed;
                if (wasPaused) {
                    params.flags |= lt::torrent_flags::paused;
                    params.flags &= ~lt::torrent_flags::auto_managed;
                }
                applyPeerExchange(params);
                m_session->async_add_torrent(params);
                loaded++;
            } catch (...) {
                std::cerr << "Failed to load: " << entry.path().string()
                          << std::endl;
            }
        }
    }
    std::cout << "Loaded " << loaded << " torrents from resume data."
              << std::endl;
}

void TorrentSession::writeResumeData(const lt::save_resume_data_alert* rd) {
    if (!rd) return;

    // Serialising the alert is a memory copy; creating the folder and writing
    // the file are disk work, and this runs in the UI thread's timer. Only the
    // bytes and the destination travel to the writer's own thread. The alert
    // itself cannot: libtorrent owns it until the next pop_alerts().
    std::vector<char> bencoded = lt::write_resume_data_buf(rd->params);
    const std::string hash = TorrentItem::infoHashHex(rd->handle.info_hashes());
    m_resumeWriter.submit(getResumeDataPath(), hash, std::move(bencoded));
}

std::string TorrentSession::getResumeDataPath() const {
    // The same directory SettingsManager and the key store use. Reading
    // APPDATA/HOME directly ignored XDG_CONFIG_HOME and the test override, so
    // a test could load and overwrite the real user's resume data.
    return (fs::path(SystemUtils::getConfigDir()) / "torrents").string();
}
