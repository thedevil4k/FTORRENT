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
#include "SecurityEvents.h"
#include "TorrentItem.h"
#include <libtorrent/peer_info.hpp>

namespace fs = std::filesystem;

namespace {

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

        // Limits
        params.settings.set_int(lt::settings_pack::active_downloads, 20);
        params.settings.set_int(lt::settings_pack::active_seeds, 20);
        params.settings.set_int(lt::settings_pack::active_limit, 50);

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
                                    const std::vector<int>& file_priorities) {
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

        // Add flags for better handling
        params.flags |= lt::torrent_flags::auto_managed |
                        lt::torrent_flags::duplicate_is_error;
        applyPeerExchange(params);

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
                                   const std::vector<int>& file_priorities) {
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

        params.flags |= lt::torrent_flags::auto_managed |
                        lt::torrent_flags::duplicate_is_error;
        applyPeerExchange(params);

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

std::string TorrentSession::getSessionStats() const {
    if (!m_initialized || !m_session) {
        return "Session not initialized";
    }

    // In libtorrent 2.0, status() is removed. Use metrics system.
    std::string stats = "Session stats (libtorrent 2.0 system)\n";
    // TODO: Implement metrics gathering via alerts
    return stats;
}

void TorrentSession::setRateLimits(int downloadKBps, int uploadKBps) {
    if (!m_initialized || !m_session) return;

    int finalDown = downloadKBps;
    int finalUp = uploadKBps;

    // Si estamos en ECO, forzamos máximos de 2MB/s y 512KB/s
    // a menos que el límite solicitado sea aún menor
    if (SettingsManager::instance().getRamMode() == 0) {
        if (finalDown == 0 || finalDown > 2048) finalDown = 2048;
        if (finalUp == 0 || finalUp > 512) finalUp = 512;
    }

    lt::settings_pack pack;
    pack.set_int(lt::settings_pack::download_rate_limit,
                 finalDown > 0 ? finalDown * 1024 : 0);
    pack.set_int(lt::settings_pack::upload_rate_limit,
                 finalUp > 0 ? finalUp * 1024 : 0);

    m_session->apply_settings(pack);
}

void TorrentSession::setRamMode(int mode) {
    if (!m_initialized || !m_session) return;

    lt::settings_pack pack;
    auto& sm = SettingsManager::instance();

    if (mode == 0) { // MODO ECO: Escritura inmediata "al corte", CERO retención
        // Cola de disco al mínimo técnico (64KB es el bloque mínimo de
        // libtorrent)
        pack.set_int(lt::settings_pack::max_queued_disk_bytes, 64 * 1024);

        // NO usar el caché del Sistema Operativo
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::disable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::disable_os_cache);

        // Minimizar buffers de red para no retener paquetes
        pack.set_int(lt::settings_pack::send_buffer_watermark, 16 * 1024);
        pack.set_int(lt::settings_pack::send_buffer_low_watermark, 8 * 1024);

        // Restringir conexiones y slots de subida drásticamente
        pack.set_int(lt::settings_pack::connections_limit, 20);
        pack.set_int(lt::settings_pack::unchoke_slots_limit, 2);
        pack.set_int(lt::settings_pack::active_downloads, 1);
        pack.set_int(lt::settings_pack::active_limit, 2);
    } else if (mode == 1) { // MODO NORMAL: Balanceado
        pack.set_int(lt::settings_pack::max_queued_disk_bytes,
                     256 * 1024 * 1024);
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::connections_limit, 200);
        pack.set_int(lt::settings_pack::active_limit, 20);
    } else { // MODO TURBO: Descarga máxima, RAM como buffer masivo
        // Buffer de disco masivo (2GB) para descargar a tope sin esperar al
        // disco
        pack.set_int(lt::settings_pack::max_queued_disk_bytes,
                     2000 * 1024 * 1024);

        // Habilitar caché del OS para máxima suavidad y velocidad
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::enable_os_cache);

        // Conexiones masivas para encontrar todos los peers posibles
        pack.set_int(lt::settings_pack::connections_limit, 2000);
        pack.set_int(lt::settings_pack::active_downloads, 100);
        pack.set_int(lt::settings_pack::active_limit, 200);

        // Buffers de red optimizados para alta velocidad
        pack.set_int(lt::settings_pack::send_buffer_watermark, 5 * 1024 * 1024);
        pack.set_int(lt::settings_pack::send_buffer_low_watermark,
                     1 * 1024 * 1024);
    }

    // Aplicar los límites de velocidad globales definidos en settings (si
    // existen)
    int userDown = sm.getMaxDownloadRate();
    int userUp = sm.getMaxUploadRate();
    pack.set_int(lt::settings_pack::download_rate_limit,
                 userDown > 0 ? userDown * 1024 : 0);
    pack.set_int(lt::settings_pack::upload_rate_limit,
                 userUp > 0 ? userUp * 1024 : 0);

    m_session->apply_settings(pack);
}

int TorrentSession::getDownloadRate() const {
    if (!m_initialized || !m_session) {
        return 0;
    }
    int total = 0;
    auto handles = m_session->get_torrents();
    for (const auto& h : handles) {
        if (h.is_valid()) {
            total += h.status().download_rate;
        }
    }
    return total;
}

int TorrentSession::getUploadRate() const {
    if (!m_initialized || !m_session) {
        return 0;
    }
    int total = 0;
    auto handles = m_session->get_torrents();
    for (const auto& h : handles) {
        if (h.is_valid()) {
            total += h.status().upload_rate;
        }
    }
    return total;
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
    std::string path = getResumeDataPath();
    std::string fileName = path + "/" + hash + ".fastresume";
    if (fs::exists(fileName)) {
        fs::remove(fileName);
    }
}

void TorrentSession::processAlerts() {
    if (!m_initialized || !m_session) {
        return;
    }

    std::vector<lt::alert*> alerts;
    m_session->pop_alerts(&alerts);

    for (lt::alert* alert : alerts) {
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
            } else if (add->handle.is_valid()) {
                add->handle.set_flags(lt::torrent_flags::auto_managed);
                add->handle.resume(); // Ensure it starts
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
            } catch (...) {}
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

                params.flags |= lt::torrent_flags::auto_managed;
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

    std::string path = getResumeDataPath();
    if (!fs::exists(path)) {
        fs::create_directories(path);
    }

    // Use info-hash as filename
    std::string hash = TorrentItem::toHex(rd->handle.info_hashes().v1);
    std::string fileName = path + "/" + hash + ".fastresume";

    std::ofstream os(fileName, std::ios::binary);
    if (os.is_open()) {
        std::vector<char> bencoded = lt::write_resume_data_buf(rd->params);
        os.write(bencoded.data(), bencoded.size());
        os.close();
#ifndef _WIN32
        // Resume data is the user's torrent state, not public information.
        std::error_code ec;
        fs::permissions(fileName,
                        fs::perms::owner_read | fs::perms::owner_write,
                        fs::perm_options::replace, ec);
#endif
    }
}

std::string TorrentSession::getResumeDataPath() const {
    // The same directory SettingsManager and the key store use. Reading
    // APPDATA/HOME directly ignored XDG_CONFIG_HOME and the test override, so
    // a test could load and overwrite the real user's resume data.
    return (fs::path(SystemUtils::getConfigDir()) / "torrents").string();
}
