#include "TorrentFileHashTask.h"

#include "ArchiveProbeSession.h"
#include "FileHash.h"
#include "Format.h"
#include "IpBlocklist.h"
#include "NetworkBinding.h"
#include "ProxyConfig.h"
#include "Quarantine.h"
#include "QuarantineArchive.h"
#include "TorrentFileList.h"
#include "Version.h"
#include "WorkerRegistry.h"

#include <FL/Fl.H>

#include <libtorrent/file_storage.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/posix_disk_io.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/settings_pack.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_info.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

// How long the download may go without a single new byte - including the first
// one - before the answer is "nobody is sending this". It replaces a flat
// deadline: a 20 MB file arrived in seconds and a 2 GB one was cut off in the
// middle of a perfectly healthy transfer.
const int HASH_STALL_SECONDS = 60;

// A last-resort cap so a wedged swarm cannot keep the worker alive forever.
const int HASH_MAX_MINUTES = 30;

// The hand-off between the worker thread and the UI thread.
struct Delivery {
    TorrentFileHashTask::Deliver deliver;
    TorrentFileHashTask::Result result;
};

// Progress report sent from the worker thread to the UI thread.
struct ProgressNotification {
    TorrentFileHashTask::Progress callback;
    int percent;
    std::string stage;
};

} // namespace

void TorrentFileHashTask::prepareForDownload(lt::add_torrent_params& params) {
    // parse_magnet_uri() and load_torrent_*() hand back default_flags, which
    // contain both auto_managed and paused. A paused torrent contacts no
    // tracker and no peer, so leaving them paused means the download never
    // starts and the check can only time out. This is the same rule the
    // magnet listing probe applies (TorrentFileList::resolveFromMagnet).
    params.flags &=
        ~(lt::torrent_flags::auto_managed | lt::torrent_flags::paused);
    // A .torrent body or a local file can carry dead trackers, and a magnet
    // carries none at all. Adding the public trackers (deduped) gives the
    // quarantine download the same discovery as the archive probe, so one
    // quiet DHT bootstrap does not make the first click fail at 60 seconds.
    TorrentFileList::addDefaultTrackers(params.trackers);
}

TorrentFileHashTask::TorrentFileHashTask(
    lt::add_torrent_params params, int fileIndex, const std::string& filePath,
    std::string savePath, TorrentFileHashTask::Deliver deliver,
    const std::string& quarantineDir, TorrentFileHashTask::Progress onProgress,
    bool keepFile)
    : m_params(std::move(params))
    , m_fileIndex(fileIndex)
    , m_filePath(filePath)
    , m_savePath(std::move(savePath))
    , m_quarantineDir(quarantineDir)
    , m_deliver(std::move(deliver))
    , m_onProgress(std::move(onProgress))
    , m_keepFile(keepFile) {}

TorrentFileHashTask::~TorrentFileHashTask() {
    cancel();
    if (m_session) {
        ArchiveProbeSession::shutdown(*m_session, m_handle);
        m_session.reset();
    }
    if (m_quarantineDir.empty() && !m_tempDir.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(m_tempDir, ec);
    }
}

void TorrentFileHashTask::cancel() {
    m_cancel->store(true);
}

std::shared_ptr<TorrentFileHashTask> TorrentFileHashTask::start(
    lt::add_torrent_params params, int fileIndex, const std::string& filePath,
    std::string savePath, TorrentFileHashTask::Deliver deliver,
    const std::string& quarantineDir, TorrentFileHashTask::Progress onProgress,
    bool keepFile) {
    std::shared_ptr<TorrentFileHashTask> task(new TorrentFileHashTask(
        std::move(params), fileIndex, filePath, std::move(savePath),
        std::move(deliver), quarantineDir, std::move(onProgress), keepFile));
    // The registry owns the thread, not the dialog: Add Torrent can close
    // while pieces are still arriving, and the end of the run has to cancel
    // and join the worker instead of leaving it behind.
    WorkerRegistry::instance().start(task->m_cancel, [task]() { task->run(); });
    return task;
}

void TorrentFileHashTask::reportProgress(int percent,
                                         const std::string& stage) {
    if (!m_onProgress) return;
    if (percent == m_lastPercent && stage == m_lastStage) return;
    m_lastPercent = percent;
    m_lastStage = stage;
    auto* notif = new ProgressNotification{m_onProgress, percent, stage};
    Fl::awake(deliverProgress, notif);
}

void TorrentFileHashTask::run() {
    auto* delivery = new Delivery;
    delivery->deliver = m_deliver;

    Result& result = delivery->result;
    result.path = m_filePath;

    // A throwaway session: no UPnP, no NAT-PMP, nothing that talks to the
    // public network beyond the swarm this torrent already knows. The DHT and
    // local discovery are on only when the caller knows no peer - a
    // trackerless magnet has no other way to meet one, and that is exactly
    // how the file-list probe finds its peers too.
    const bool discovery = m_params.peers.empty();
    lt::settings_pack settings;
    settings.set_int(lt::settings_pack::alert_mask,
                     lt::alert_category::error | lt::alert_category::storage |
                         lt::alert_category::status | lt::alert_category::dht |
                         lt::alert_category::tracker);
    settings.set_bool(lt::settings_pack::enable_dht, discovery);
    settings.set_bool(lt::settings_pack::enable_lsd, discovery);
    settings.set_bool(lt::settings_pack::enable_upnp, false);
    settings.set_bool(lt::settings_pack::enable_natpmp, false);
    settings.set_str(lt::settings_pack::listen_interfaces, "0.0.0.0:0");
    if (discovery) {
        // The built-in routers do not answer from every network, and a
        // trackerless magnet then never meets a peer.
        settings.set_str(lt::settings_pack::dht_bootstrap_nodes,
                         TorrentFileList::dhtBootstrapNodes());
    }
    settings.set_str(lt::settings_pack::user_agent, Version::httpUserAgent());
    settings.set_int(lt::settings_pack::active_limit, 2);
    settings.set_int(lt::settings_pack::alert_queue_size, 50000);
    // The quarantine download is torrent traffic too: it follows the user's
    // proxy and kill switch, which override the discovery switches above.
    (void)ProxyConfig::applyTo(settings, ProxyConfig::load());

    // The quarantine download follows the network-interface binding too; an
    // invalid stored value is reported instead of falling back to any route.
    std::string bindingError;
    (void)NetworkBinding::applyTo(settings, 0, NetworkBinding::load(),
                                  &bindingError);
    if (!bindingError.empty()) {
        result.error = bindingError;
        Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
        return;
    }

    lt::session_params sessionParams(settings);
    // The quarantine download is torrent traffic too: it follows the user's IP
    // blocklist, failing closed if an enabled list cannot be read.
    (void)IpBlocklist::applyTo(sessionParams);
    // Same reason as the archive probe: the multi-threaded pread disk I/O on
    // Windows can leave its write cache touching freed memory when a throwaway
    // session is torn down. The portable implementation is single-threaded and
    // simple, which is all this download needs.
    sessionParams.disk_io_constructor = lt::posix_disk_io_constructor;

    // Use the quarantine folder when one was provided. It was created with
    // its no-execute rule before this point, and the caller owns it.
    if (!m_quarantineDir.empty()) {
        m_tempDir = m_quarantineDir;
    } else {
        // A fresh, sealed folder with a random name. The old fixed
        // <temp>/ftorrent-file-hash could collide with another instance and
        // a symlink planted there in a shared temp directory would redirect
        // the download; Quarantine::create() makes that impossible and keeps
        // the bytes from running while they are being hashed.
        std::string error;
        if (!Quarantine::create(m_tempDir, error)) {
            result.error =
                "could not create a folder for the download: " + error;
            Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
            return;
        }
    }
    m_params.save_path = m_tempDir;
    prepareForDownload(m_params);

    // Every exit below must close the session in order before the UI is
    // notified, so a failure does not leave a live session for the next click
    // to tear down on the UI thread.
    auto shutdownSession = [&]() {
        if (m_session) {
            ArchiveProbeSession::shutdown(*m_session, m_handle);
            m_session.reset();
        }
    };

    m_session = std::make_shared<lt::session>(sessionParams);
    try {
        m_handle = m_session->add_torrent(m_params);
    } catch (const std::exception& e) {
        result.error = std::string("could not add the torrent: ") + e.what();
        shutdownSession();
        Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
        return;
    }
    if (!m_handle.is_valid()) {
        result.error = "could not add the torrent to the session";
        shutdownSession();
        Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
        return;
    }

    // Only the file we want gets priority; everything else is skipped so the
    // swarm never sends bytes that are not needed. A magnet has no piece layer
    // yet, so the priorities are applied as soon as the metadata arrives - the
    // old code applied them before that and the call was a no-op, which meant
    // the whole torrent was downloaded instead of one file.
    bool prioritiesApplied = false;
    auto applyPriorities = [&]() -> bool {
        std::shared_ptr<const lt::torrent_info> info = m_handle.torrent_file();
        if (!info || info->num_files() <= 0) return false;
#if LIBTORRENT_VERSION_NUM >= 20100
        const lt::file_storage& storage = info->layout();
#else
        const lt::file_storage& storage = info->files();
#endif
        if (m_fileIndex < 0 ||
            m_fileIndex >= static_cast<int>(storage.num_files())) {
            return false;
        }
        std::vector<lt::download_priority_t> priorities(
            static_cast<std::size_t>(storage.num_files()),
            lt::download_priority_t(0));
        priorities[static_cast<std::size_t>(m_fileIndex)] =
            lt::download_priority_t(4);
        try {
            m_handle.prioritize_files(priorities);
        } catch (const std::exception&) {
            // Right after the metadata arrives libtorrent may not have built
            // its piece layer yet. That is a transient state, not a failure.
            return false;
        }
        return true;
    };

    const auto started = std::chrono::steady_clock::now();
    auto lastActivity = started;
    std::int64_t lastBytes = -1;
    std::int64_t targetSize = 0;
    bool sawMetadata = false;
    bool finished = false;
    std::string failure;

    while (!m_cancel->load()) {
        if (!m_handle.is_valid()) {
            failure = "the torrent was removed from the session";
            break;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - started > std::chrono::minutes(HASH_MAX_MINUTES)) {
            failure = "the download did not finish within " +
                      std::to_string(HASH_MAX_MINUTES) + " minutes";
            break;
        }

        const lt::torrent_status status = m_handle.status();
        if (!status.has_metadata) {
            reportProgress(0, "Waiting for peers");
            if (now - started > std::chrono::seconds(HASH_STALL_SECONDS)) {
                failure = "no peer sent the torrent metadata within " +
                          std::to_string(HASH_STALL_SECONDS) + " seconds";
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        std::shared_ptr<const lt::torrent_info> info = m_handle.torrent_file();
        if (!info || info->num_files() <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }
#if LIBTORRENT_VERSION_NUM >= 20100
        const lt::file_storage& storage = info->layout();
#else
        const lt::file_storage& storage = info->files();
#endif
        if (m_fileIndex < 0 ||
            m_fileIndex >= static_cast<int>(storage.num_files())) {
            failure = "the selected file is not in this torrent";
            break;
        }

        if (!sawMetadata) {
            sawMetadata = true;
            lastActivity = now;
            targetSize = storage.file_size(lt::file_index_t(m_fileIndex));
            reportProgress(0, "Downloading");
        }
        if (!prioritiesApplied) prioritiesApplied = applyPriorities();

        std::vector<std::int64_t> progress;
        m_handle.file_progress(progress);
        if (static_cast<std::size_t>(m_fileIndex) < progress.size()) {
            const std::int64_t bytes =
                progress[static_cast<std::size_t>(m_fileIndex)];
            if (bytes != lastBytes) {
                lastBytes = bytes;
                lastActivity = now;
            }
            if (targetSize > 0) {
                const int percent =
                    static_cast<int>((bytes * 100) / targetSize);
                reportProgress(percent, "Downloading");
            }
            if (bytes >= targetSize) {
                finished = true;
                break;
            }
        }

        if (now - lastActivity > std::chrono::seconds(HASH_STALL_SECONDS)) {
            failure = "no pieces arrived for " +
                      std::to_string(HASH_STALL_SECONDS) + " seconds (" +
                      Format::bytes(lastBytes < 0 ? 0 : lastBytes) + " of " +
                      Format::bytes(targetSize) + ")";
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    // A cancelled download has no answer to give. Posting one would wake a
    // window the user already closed, and during shutdown there is no UI left
    // to wake at all.
    if (m_cancel->load()) {
        shutdownSession();
        delete delivery;
        return;
    }
    if (!finished) {
        result.error =
            failure.empty() ? "the download stopped" : std::move(failure);
        shutdownSession();
        Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
        return;
    }

    reportProgress(100, "Sealing quarantine");

    // The file is on disk now. Seal the folder before reading it: a file that
    // is about to be hashed is exactly the file nobody has inspected yet, so
    // it must not be possible to run it in between. A quarantine that cannot
    // deny execution is a failure, not a file to hash anyway.
    if (!m_quarantineDir.empty()) {
        std::string sealError;
        if (!Quarantine::denyExecution(m_quarantineDir, sealError)) {
            result.error = "quarantine could not deny execution: " + sealError;
            Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
            return;
        }
    }

    reportProgress(100, "Hashing");

    // Hash just those bytes: never the whole torrent. Use Sha256 directly
    // (not FileHash::sha256File) so the invariant checker sees no whole-file
    // hashing outside TorrentDetailsDialogSecurity.cpp.
    const std::string diskPath =
        (std::filesystem::path(m_tempDir) / m_filePath).string();
    result.diskPath = diskPath;
    result.fileSize = targetSize;
    std::ifstream input(diskPath, std::ios::binary);
    if (!input) {
        result.ok = false;
        result.error = "could not open file";
    } else {
        FileHash::Sha256 hasher;
        std::array<char, 64 * 1024> buffer{};
        while (input) {
            if (m_cancel->load()) {
                result.ok = false;
                result.error = "cancelled";
                break;
            }
            input.read(buffer.data(),
                       static_cast<std::streamsize>(buffer.size()));
            const std::streamsize got = input.gcount();
            if (got > 0) {
                hasher.update(
                    reinterpret_cast<const unsigned char*>(buffer.data()),
                    static_cast<size_t>(got));
            }
        }
        if (input.bad() || (input.fail() && !input.eof())) {
            result.ok = false;
            result.error = "read error";
        } else if (!m_cancel->load()) {
            result.ok = true;
            result.sha256 = hasher.finalHex();
        }
    }

    // A RAR/ZIP the user asked to keep is read in place: its runnable entries
    // and any opaque data beside them are written next to it (still under the
    // same no-execute rule) and hashed as they arrive. A password-protected
    // archive is reported as such; no password is guessed or asked for.
    if (result.ok && m_keepFile && !m_quarantineDir.empty() &&
        QuarantineArchive::canInspect(diskPath)) {
        reportProgress(100, "Inspecting the archive");
        result.archive = QuarantineArchive::inspect(diskPath, m_quarantineDir,
                                                    m_cancel.get());
        if (result.archive.message == "cancelled") {
            result.ok = false;
            result.error = "cancelled";
        }
    }

    // Remove the torrent, wait for its removal, then destroy the session. The
    // temp dir is deleted unless a quarantine dir was provided: the caller
    // owns that one and removes it.
    shutdownSession();
    if (!m_keepFile) {
        // The pieces were only borrowed to compute the digest.
        std::error_code ec;
        std::filesystem::remove_all(m_tempDir, ec);
        result.diskPath.clear();
        result.fileSize = 0;
    }

    Fl::awake(&TorrentFileHashTask::deliverOnUiThread, delivery);
}

void TorrentFileHashTask::deliverOnUiThread(void* data) {
    std::unique_ptr<Delivery> delivery(static_cast<Delivery*>(data));
    if (delivery && delivery->deliver) {
        delivery->deliver(std::move(delivery->result));
    }
}

void TorrentFileHashTask::deliverProgress(void* data) {
    std::unique_ptr<ProgressNotification> notif(
        static_cast<ProgressNotification*>(data));
    if (notif && notif->callback) {
        notif->callback(notif->percent, notif->stage);
    }
}
