#include "AddTorrentDialogHash.h"
#include "AddTorrentDialog.h"
#include "AddTorrentDialogReputation.h"
#include "Quarantine.h"
#include "SecurityAnalyzer.h"
#include "TorrentFileHashTask.h"
#include "TorrentFileList.h"
#include "WorkerRegistry.h"

#include <FL/fl_ask.H>

#include <atomic>
#include <filesystem>
#include <memory>
#include <utility>

AddTorrentDialogFileHash::AddTorrentDialogFileHash(AddTorrentDialog* dlg)
    : dlg(dlg) {}

AddTorrentDialogFileHash::~AddTorrentDialogFileHash() {
    cleanupQuarantine();
}

bool AddTorrentDialogFileHash::shouldAutoUpload(bool downloadOk,
                                                bool autoUploadChecked) {
    return downloadOk && autoUploadChecked;
}

void AddTorrentDialogFileHash::cleanupQuarantine() {
    if (!m_quarantineDir.empty()) {
        Quarantine::remove(m_quarantineDir);
        m_quarantineDir.clear();
    }
    if (!dlg) return;
    dlg->m_quarantineFilePath.clear();
    dlg->m_quarantineFileSize = 0;
    dlg->m_fileHashQuarantineDir.clear();
    if (dlg->m_openQuarantineButton) {
        dlg->m_openQuarantineButton->deactivate();
    }
    if (dlg->m_fileHashQuarantinePath) dlg->m_fileHashQuarantinePath->hide();
    if (dlg->m_fileHashQuarantinePermissions) {
        dlg->m_fileHashQuarantinePermissions->hide();
    }
}

void AddTorrentDialogFileHash::resetQuarantine() {
    cleanupQuarantine();
    if (!dlg) return;
    dlg->m_fileHashSha256.clear();
    dlg->m_uploadRunning = false;
    if (dlg->m_fileHashQuarantinePath) dlg->m_fileHashQuarantinePath->hide();
    if (dlg->m_fileHashQuarantinePermissions) {
        dlg->m_fileHashQuarantinePermissions->hide();
    }
    if (dlg->m_reputationHelper) {
        dlg->m_reputationHelper->refreshUploadState();
        dlg->m_reputationHelper->refreshReputationLabel();
    }
}

bool AddTorrentDialogFileHash::calculateHash() {
    if (dlg->m_fileHashRunning || dlg->m_archiveRunning) return false;

    const TorrentFileEntry* target = nullptr;
    const int highlighted =
        dlg->m_fileBrowser ? dlg->m_fileBrowser->value() : 0;
    if (highlighted >= 1 &&
        highlighted <= static_cast<int>(dlg->m_files.size())) {
        target = &dlg->m_files[static_cast<std::size_t>(highlighted - 1)];
    }
    if (!target) {
        for (int row = 0; row < static_cast<int>(dlg->m_files.size()); ++row) {
            if (dlg->isFileSelected(row)) {
                target = &dlg->m_files[static_cast<std::size_t>(row)];
                break;
            }
        }
    }
    if (!target && !dlg->m_files.empty()) target = &dlg->m_files.front();
    if (!target) {
        dlg->m_checkLine = "Hash: no file to download.";
        dlg->m_reputationHelper->refreshReputationLabel();
        return false;
    }

    // The metadata may already carry the whole file's SHA-256. Showing it
    // costs nothing and does not touch the network or the disk.
    if (target->sha256Complete && !target->sha256.empty()) {
        dlg->m_fileHashSha256 = target->sha256;
        dlg->m_fileHashPath = target->path;
        dlg->m_checkLine = "Hash: " + target->sha256;
        dlg->m_reputationHelper->refreshReputationLabel();
        dlg->m_reputationHelper->refreshUploadState();
        return true;
    }

    // A second download replaces the first one's quarantine: keeping both
    // would leave an orphan folder with a file nobody can upload or delete.
    cleanupQuarantine();
    dlg->m_quarantineFiles.clear();
    if (dlg->m_archiveBrowser) {
        dlg->m_archiveBrowser->clear();
        dlg->m_archiveBrowser->hide();
    }

    std::string quarantineError;
    if (!Quarantine::create(m_quarantineDir, quarantineError)) {
        dlg->m_checkLine = "Quarantine: " + quarantineError;
        dlg->m_reputationHelper->refreshReputationLabel();
        return false;
    }
    // The path is shown before the download starts, so the user can see where
    // the file will be and that it is not the download folder.
    dlg->setHashQuarantinePath(m_quarantineDir);

    dlg->m_fileHashRunning = true;
    dlg->m_calculateHashButton->deactivate();
    dlg->m_checkLine =
        "Quarantine: downloading the pieces of " + target->path + "...";
    dlg->m_reputationHelper->refreshReputationLabel();
    // Shown from the first moment, not only when a byte arrives: a bar that
    // appears only after the download started cannot say it is waiting.
    dlg->setHashProgress(0, "Waiting for peers");

    dlg->m_fileHashSha256.clear();
    dlg->m_fileHashPath = target->path;
    dlg->m_quarantineFilePath.clear();
    dlg->m_quarantineFileSize = 0;
    dlg->m_uploadRunning = false;

    auto params = dlg->buildAddTorrentParams();
    if (!params) {
        dlg->m_fileHashRunning = false;
        dlg->m_calculateHashButton->activate();
        dlg->m_checkLine = "Hash: could not build torrent parameters.";
        dlg->m_reputationHelper->refreshReputationLabel();
        cleanupQuarantine();
        dlg->clearHashProgress();
        fl_alert(
            "Cannot download the file.\\n\\n"
            "FTorrent needs a valid .torrent file or a complete magnet link "
            "(magnet:?xt=urn:btih:...). Your link looks incomplete.");
        return false;
    }

    std::shared_ptr<bool> alive = dlg->m_alive;
    AddTorrentDialog* self = dlg;
    auto deliver = [self, alive](const TorrentFileHashTask::Result& result) {
        if (!alive || !*alive) return;
        self->m_fileHashRunning = false;
        self->m_calculateHashButton->activate();
        if (result.ok) {
            self->m_fileHashSha256 = result.sha256;
            self->m_quarantineFilePath = result.diskPath;
            self->m_quarantineFileSize = result.fileSize;
            // The digest is on the small print under the panel. This line is
            // kept for what was found inside the archive, if anything was.
            self->m_checkLine =
                result.archive.inspected ? result.archive.message : "";
        } else {
            // A failed download leaves nothing worth keeping, so its folder
            // goes now instead of waiting for the dialog to close.
            self->m_checkLine = "Quarantine: " + result.error;
            if (self->m_fileHashHelper) {
                self->m_fileHashHelper->cleanupQuarantine();
            }
        }
        self->m_reputationHelper->refreshReputationLabel();
        self->m_reputationHelper->refreshUploadState();
        self->updateSecurityPanel();
        self->clearHashProgress();

        if (result.ok && result.archive.inspected) {
            self->m_reputationHelper->showQuarantineArchive(result.archive);
            if (result.archive.passwordProtected) {
                fl_alert("The archive needs a password.\n\n%s\n\n"
                         "FTorrent does not ask for or guess one, so the "
                         "files inside could not be hashed.",
                         result.archive.message.c_str());
            }
        }

        // A quarantine download only computes the digest and shows it. The
        // providers are asked from an explicit click on the shield or "Check
        // hash only", never as a side effect of this download.
        if (shouldAutoUpload(result.ok, self->m_autoUpload &&
                                            self->m_autoUpload->value() != 0)) {
            self->m_reputationHelper->uploadQuarantinedFile();
        }
    };

    dlg->m_fileHashTask = TorrentFileHashTask::start(
        *params, target->fileIndex, target->path, dlg->m_savePath, deliver,
        m_quarantineDir,
        [self, alive](int percent, const std::string& stage) {
            if (!alive || !*alive) return;
            self->setHashProgress(percent, stage);
        },
        /*keepFile=*/true);
    return true;
}

void AddTorrentDialogFileHash::onCalculateHash(Fl_Widget*, void* data) {
    auto* self = static_cast<AddTorrentDialogFileHash*>(data);
    if (self) self->calculateHash();
}

void AddTorrentDialog::fetchMagnetFileList() {
    const std::string magnet =
        m_magnetInput ? m_magnetInput->value() : std::string();
    if (magnet.empty()) {
        m_magnetFilesTried.clear();
        return;
    }
    if (magnet == m_magnetFilesTried) return;
    if (m_magnetFilesRunning.exchange(true)) return;
    m_magnetFilesTried = magnet;

    // TorrentFileList::resolve() blocks by contract; it runs on its own
    // worker. The delivery is awaited with Fl::awake() and checks the
    // dialog's alive flag first, the same rule as the other async flows.
    std::shared_ptr<bool> alive = m_alive;
    AddTorrentDialog* self = this;
    // The lambda takes it by value, so the copy is the capture itself.
    std::string magnetValue = magnet;
    // The registry owns the thread and the resolve loop polls the same flag,
    // so closing the dialog stops the swarm instead of leaving a worker to
    // wake a window that no longer exists.
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    WorkerRegistry::instance().start(
        cancel, [self, alive, magnetValue = std::move(magnetValue), cancel]() {
            std::vector<TorrentFileEntry> files;
            std::string error;
            TorrentFileList::resolve(magnetValue, "", files, error,
                                     TorrentFileList::DEFAULT_TIMEOUT_SECONDS,
                                     nullptr,
                                     [cancel]() { return cancel->load(); });
            if (!alive || !*alive || cancel->load()) return;
            auto* delivery = new MagnetListDelivery{self, std::move(files),
                                                    alive, magnetValue};
            Fl::awake(onMagnetFilesReady, delivery);
        });
}

void AddTorrentDialog::onMagnetFilesReady(void* data) {
    std::unique_ptr<MagnetListDelivery> delivery(
        static_cast<MagnetListDelivery*>(data));
    AddTorrentDialog* dlg = delivery->dialog;
    if (!dlg || !delivery->alive || !*delivery->alive) return;
    dlg->m_magnetFilesRunning = false;
    if (!dlg->m_files.empty()) return; // a real list is already there
    if (dlg->m_magnetInput && delivery->magnet != dlg->m_magnetFilesTried) {
        // The magnet moved while the probe ran: probe the current one.
        dlg->fetchMagnetFileList();
        return;
    }
    if (delivery->files.empty()) return; // nothing resolved, nothing to show
    int total = static_cast<int>(delivery->files.size());
    for (const TorrentFileEntry& file : delivery->files) {
        total = std::max(total, file.fileIndex + 1);
    }
    dlg->showFiles(delivery->files, total);
}
