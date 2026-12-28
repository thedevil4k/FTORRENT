#ifndef TORRENT_FILE_HASH_TASK_H
#define TORRENT_FILE_HASH_TASK_H

#include "QuarantineArchive.h"

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/torrent_handle.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace lt = libtorrent;

/**
 * @brief Downloads only the pieces that cover one torrent file, computes its
 * SHA-256, and reads what a RAR/ZIP among them holds.
 *
 * Used by the pre-download security flow: the user wants to know the hash of
 * an executable, or of an archive, before deciding whether to download it.
 * This task fetches only the pieces that cover that file, hashes them, and -
 * when the caller keeps the quarantined file - lists a RAR/ZIP in place,
 * extracts its runnable entries and accompanying opaque data into the same
 * sealed folder and hashes each one. Nothing is run and nothing is uploaded;
 * the temporary session is torn down as soon as the answer is ready.
 */
class TorrentFileHashTask {
public:
    struct Result {
        bool ok = false;
        std::string error;
        std::string sha256; // lowercase hex, empty on failure
        std::string path;   // the file's path inside the torrent
        // Where the downloaded bytes are, and how many there are. Filled when
        // the download completed and the caller asked to keep the file.
        std::string diskPath;
        std::int64_t fileSize = 0;
        // What the kept archive holds, when it is a RAR/ZIP this build can
        // read. Empty in every other case; 'inspected' says which one it is.
        QuarantineArchiveReport archive;
    };

    using Deliver = std::function<void(Result)>;
    // Percentage and the phase it belongs to ("Waiting for peers",
    // "Downloading", "Hashing", "Inspecting the archive"). Called on the UI
    // thread; the receiver checks its own alive flag before touching widgets.
    using Progress = std::function<void(int, const std::string&)>;

    // Clears the flags a freshly parsed magnet or .torrent carries that would
    // keep the download from starting at all, and adds the default trackers so
    // a .torrent with dead trackers or a bare magnet still has a way to meet
    // peers. Both add_torrent_params constructors hand back default_flags,
    // which contain auto_managed and paused: a paused torrent contacts no
    // tracker and no peer, so without this the download sits at zero until its
    // deadline.
    static void prepareForDownload(lt::add_torrent_params& params);

    // Starts a detached worker thread. The caller owns the returned handle only
    // long enough to cancel() if the dialog closes before the answer arrives.
    //
    // `quarantineDir`, when non-empty, is used as the throwaway download dir
    // instead of a fresh temp dir. It is created with restrictive permissions
    // before the session starts; the directory itself belongs to the caller.
    //
    // `onProgress`, when non-empty, is called from the UI thread with a
    // percentage (0-100) and the phase it belongs to.
    //
    // `keepFile` leaves the downloaded file in the quarantine folder after the
    // hash is computed. The quarantine flow uses it so the optional VirusTotal
    // upload has a file to send and a RAR/ZIP can be read in place; the folder
    // itself still belongs to the caller.
    static std::shared_ptr<TorrentFileHashTask>
    start(lt::add_torrent_params params, int fileIndex,
          const std::string& filePath, std::string savePath, Deliver deliver,
          const std::string& quarantineDir = std::string(),
          Progress onProgress = nullptr, bool keepFile = false);

    void cancel();
    ~TorrentFileHashTask();

    TorrentFileHashTask(const TorrentFileHashTask&) = delete;
    TorrentFileHashTask& operator=(const TorrentFileHashTask&) = delete;

private:
    TorrentFileHashTask(lt::add_torrent_params params, int fileIndex,
                        const std::string& filePath, std::string savePath,
                        Deliver deliver,
                        const std::string& quarantineDir = std::string(),
                        Progress onProgress = nullptr, bool keepFile = false);
    void run();
    void reportProgress(int percent, const std::string& stage);
    static void deliverOnUiThread(void* data);
    static void deliverProgress(void* data);

    lt::add_torrent_params m_params;
    int m_fileIndex;
    std::string m_filePath;
    std::string m_savePath;      // caller's save path (not used for storage)
    std::string m_tempDir;       // throwaway directory the session writes into
    std::string m_quarantineDir; // caller-provided isolated dir, if any
    Deliver m_deliver;
    Progress m_onProgress;   // reports download progress on the UI thread
    bool m_keepFile = false; // leave the downloaded file in quarantine
    // Last progress posted to the UI thread. The worker ticks four times a
    // second; without this every tick would queue the same message.
    int m_lastPercent = -1;
    std::string m_lastStage;
    // Shared with WorkerRegistry, which sets it when the application ends.
    std::shared_ptr<std::atomic<bool>> m_cancel =
        std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<lt::session> m_session;
    lt::torrent_handle m_handle;
};

#endif // TORRENT_FILE_HASH_TASK_H
