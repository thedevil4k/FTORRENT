#include "AddTorrentDialog.h"
#include "AddTorrentDialogReputation.h"

#include "Reputation.h"
#include "SecurityKeys.h"
#include "SecurityReputation.h"

#include <FL/Fl.H>
#include <FL/filename.H>
#include <FL/fl_ask.H>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>

namespace {

// The leaf of a path as it appears in the small print: the file's own name,
// which already carries its extension.
std::string leafName(const std::string& path) {
    const std::filesystem::path p(path);
    const std::string name = p.filename().string();
    return name.empty() ? p.string() : name;
}

// One row of the archive list, short enough to read next to a file name.
// "No detections reported" is a fact about the providers' answers, not a
// verdict on the file: nothing here ever calls a file harmless.
std::string shortVerdict(const ReputationResult& result) {
    switch (result.state) {
        case ReputationState::NotRequested:
            return std::string();
        case ReputationState::Querying:
            return "checking...";
        case ReputationState::NoKey:
            return "no API key";
        case ReputationState::Error:
            return result.message.empty() ? "check failed" : result.message;
        case ReputationState::NoCompleteHash:
            return reputationNoHashMessage();
        case ReputationState::Known:
        case ReputationState::Unknown: {
            int malicious = 0;
            int suspicious = 0;
            int engines = 0;
            int answered = 0;
            for (const ProviderVerdict& verdict : result.verdicts) {
                if (!verdict.answered) continue;
                ++answered;
                malicious += verdict.malicious;
                suspicious += verdict.suspicious;
                engines = std::max(engines, verdict.total);
            }
            if (malicious > 0 || suspicious > 0) {
                return "flagged " + std::to_string(malicious) + "/" +
                       std::to_string(engines);
            }
            return answered ? "no detections reported" : "no answer";
        }
    }
    return std::string();
}

} // namespace

AddTorrentDialogReputation::AddTorrentDialogReputation(AddTorrentDialog* dlg)
    : dlg(dlg) {}

ReputationTarget AddTorrentDialogReputation::prepareReputation(
    const std::vector<TorrentFileEntry>& selected) {
    // Not const: the only use is the return, which moves it out.
    ReputationTarget target = findReputationTarget(selected);

    if (target.found()) return target;

    // A quarantined download already hashed this file. Asking about that
    // digest is the whole point; fetching the same pieces a second time just
    // to arrive at the same answer would be a download with no purpose.
    if (!dlg->m_fileHashSha256.empty()) {
        for (const TorrentFileEntry& file : selected) {
            if (file.path != dlg->m_fileHashPath) continue;
            ReputationTarget hashed;
            hashed.sha256 = dlg->m_fileHashSha256;
            hashed.path = dlg->m_fileHashPath;
            return hashed;
        }
    }

    // No whole-file hash in the metadata, so the answer is the exact sentence
    // the product requires: a file is never downloaded just to compute one.
    // Turning a download into a digest is the explicit "Download to
    // quarantine" action; its digest is then looked up only by a click on the
    // shield or "Check hash only".
    return ReputationTarget{};
}

void AddTorrentDialogReputation::refreshReputationLabel() {
    if (!dlg->m_reputationLabel) return;

    // Whichever explicit check ran last owns the line. Both say what they found
    // and neither calls anything safe. The small print follows: which hash the
    // metadata carries, so the user can check it themselves, or that there is
    // none to check.
    // The check line and the verdict used to be alternatives: once a hash had
    // been computed the verdict never appeared, which made a finished lookup
    // look like it never happened. They are both shown, in that order.
    // When the digest is the result of the on-demand download it leads the
    // text instead, because that is the one thing the user needs at a glance
    // on a short label; the path and the archive line follow it.
    const std::string verdict = reputationLine(dlg->m_reputation);
    const std::string hash =
        !dlg->m_fileHashSha256.empty()      ? dlg->m_fileHashSha256
        : !dlg->m_reputation.sha256.empty() ? dlg->m_reputation.sha256
                                            : dlg->m_torrentSha256;
    // When the download finished, the real file path is the one the user
    // wants: it sits in the quarantine folder, not inside the torrent.
    const std::string hashPath =
        !dlg->m_quarantineFilePath.empty()  ? dlg->m_quarantineFilePath
        : !dlg->m_fileHashSha256.empty()    ? dlg->m_fileHashPath
        : !dlg->m_reputation.sha256.empty() ? std::string()
                                            : dlg->m_torrentSha256Path;

    std::string line;
    if (!dlg->m_fileHashSha256.empty()) {
        // Green digest line: the name, the extension and the digest in one
        // short line the user can read at a glance: was the hash of the
        // RAR/ZIP or of an executable inside it? The line that says what the
        // archive holds follows, then the verdict.
        line = leafName(hashPath);
        if (!line.empty()) line += "  ";
        line += "SHA-256: " + dlg->m_fileHashSha256;
        if (!dlg->m_checkLine.empty()) line += "\n" + dlg->m_checkLine;
        if (dlg->m_reputation.state != ReputationState::NotRequested &&
            !verdict.empty()) {
            line += "\n" + verdict;
        }
    } else {
        // No digest yet: the check line and the verdict are the news. While
        // the download is in flight the digest is still coming, so nothing
        // is promised.
        line = dlg->m_checkLine;
        if (dlg->m_reputation.state != ReputationState::NotRequested) {
            if (!line.empty()) line += "\n";
            line += verdict;
        } else if (line.empty()) {
            line = verdict;
        }
        // Every answer names the hash it was based on, or says there was none;
        // a verdict on its own does not tell the user which digest it covers.
        // NoCompleteHash already says so in the exact product sentence.
        if (!dlg->m_fileHashRunning &&
            dlg->m_reputation.state != ReputationState::NoCompleteHash) {
            if (!line.empty()) line += "\n";
            line += hashSmallPrint(hash, hashPath);
        }
    }
    dlg->m_reputationLabel->buffer()->text(line.c_str());
    // Only a computed digest gets the green line; reset the colour when a
    // later flow clears it so a plain verdict is not left green.
    dlg->m_reputationLabel->textcolor(!dlg->m_fileHashSha256.empty()
                                          ? fl_rgb_color(64, 184, 80)
                                          : FL_FOREGROUND_COLOR);
    if (reputationHasDetections(dlg->m_reputation)) {
        dlg->m_reputationLabel->labelcolor(
            SecurityBadge::riskColor(RiskLevel::Critical));
    } else if (dlg->m_reputation.state == ReputationState::Querying ||
               dlg->m_archiveRunning || dlg->m_fileHashRunning) {
        dlg->m_reputationLabel->labelcolor(
            SecurityBadge::riskColor(RiskLevel::Medium));
    } else {
        dlg->m_reputationLabel->labelcolor(fl_rgb_color(110, 110, 110));
    }
    dlg->m_reputationLabel->redraw();
    // The report button depends on the digest, and this is the one place that
    // runs whenever the digest or the verdict changes. refreshUploadState()
    // never calls back here, so this is not a loop.
    refreshUploadState();
}

void AddTorrentDialogReputation::refreshUploadState() {
    if (!dlg->m_uploadButton) return;

    std::error_code ec;
    const bool hasFile =
        !dlg->m_quarantineFilePath.empty() &&
        std::filesystem::is_regular_file(dlg->m_quarantineFilePath, ec);
    const bool hasKey =
        SecurityKeys::exists(SecurityKeys::Provider::VirusTotal);

    std::string tip;
    if (dlg->m_uploadRunning) {
        tip = "VirusTotal is receiving the quarantined file.";
    } else if (!hasFile) {
        tip = "Download the file to quarantine first; this sends the file "
              "itself, so there has to be one.";
    } else if (!hasKey) {
        tip = "Add a VirusTotal API key first: open Security from the toolbar.";
    } else {
        tip = "Sends the quarantined file itself to VirusTotal for analysis. "
              "A click here is the whole permission.";
    }
    dlg->m_uploadButton->copy_tooltip(tip.c_str());

    if (hasFile && hasKey && !dlg->m_uploadRunning) {
        dlg->m_uploadButton->activate();
    } else {
        dlg->m_uploadButton->deactivate();
    }

    // The report page is public and belongs to the digest, not to the upload:
    // it is there for a lookup too, and it needs no key.
    if (dlg->m_openReportButton) {
        const std::string digest = !dlg->m_fileHashSha256.empty()
                                       ? dlg->m_fileHashSha256
                                       : dlg->m_reputation.sha256;
        const bool canReport =
            !VirusTotalProvider::reportPageUrl(digest).empty();
        if (canReport) {
            dlg->m_openReportButton->activate();
            dlg->m_openReportButton->copy_tooltip(
                "Opens the VirusTotal report for this SHA-256 in the browser. "
                "The app sends nothing: the page is public.");
        } else {
            dlg->m_openReportButton->deactivate();
            dlg->m_openReportButton->copy_tooltip(
                "There is no whole-file SHA-256 yet, so there is no report to "
                "open.");
        }
    }
}

void AddTorrentDialogReputation::uploadQuarantinedFile() {
    if (dlg->m_uploadRunning) return;

    if (dlg->m_quarantineFilePath.empty()) {
        dlg->m_checkLine = "Upload: download the file to quarantine first.";
        refreshReputationLabel();
        refreshUploadState();
        return;
    }

    std::string key;
    if (!SecurityKeys::load(SecurityKeys::Provider::VirusTotal, key) ||
        key.empty()) {
        dlg->m_checkLine =
            "Upload: VirusTotal needs an API key (Security button).";
        refreshReputationLabel();
        refreshUploadState();
        return;
    }

    const std::string path = dlg->m_quarantineFilePath;
    // Sending the file itself is a different promise from sending a hash.
    // Every upload names the exact file, including one triggered by the
    // automatic-upload checkbox.
    const int choice = fl_choice(
        "VirusTotal will receive the file itself, not only its SHA-256:\n\n"
        "%s\n\nSend it?",
        "Cancel", "Upload", nullptr, path.c_str());
    if (choice != 1) return;

    dlg->m_uploadRunning = true;
    dlg->m_checkLine =
        "Upload: sending " + path + " and waiting for the analysis...";
    refreshReputationLabel();
    refreshUploadState();

    struct Delivery {
        AddTorrentDialog* dialog = nullptr;
        std::shared_ptr<bool> alive;
        UploadResult answer;
        AnalysisOutcome outcome;
        std::string digest;
    };

    AddTorrentDialog* self = dlg;
    std::shared_ptr<bool> alive = dlg->m_alive;
    // The lambda takes it by value, so the copy is the capture itself.
    std::string uploadPath = path;
    const std::string apiKey = key;
    const std::string digest = dlg->m_fileHashSha256;
    std::thread([self, alive, uploadPath = std::move(uploadPath), apiKey,
                 digest]() {
        std::atomic<bool> cancel{false};
        const UploadResult answer =
            VirusTotalProvider::uploadFile(uploadPath, apiKey, cancel);

        // The upload only says the file was received. The report the user
        // asked for exists once the analysis finishes, so the same worker
        // waits for it inside a bounded budget.
        AnalysisOutcome outcome;
        if (answer.ok && !answer.analysisId.empty() && !digest.empty()) {
            outcome = VirusTotalProvider::waitForAnalysis(answer.analysisId,
                                                          apiKey, cancel);
        }

        auto* delivery = new Delivery;
        delivery->dialog = self;
        delivery->alive = alive;
        delivery->answer = answer;
        delivery->outcome = outcome;
        delivery->digest = digest;
        Fl::awake(
            [](void* data) {
                std::unique_ptr<Delivery> delivery(
                    static_cast<Delivery*>(data));
                if (!delivery->alive || !*delivery->alive) return;
                AddTorrentDialog* dialog = delivery->dialog;
                dialog->m_uploadRunning = false;
                if (delivery->outcome.completed && !delivery->digest.empty()) {
                    dialog->m_checkLine =
                        "Upload: VirusTotal finished the analysis.";
                    // The report exists now. Reading it is the same lookup a
                    // shield click runs, so the verdict and its colour are the
                    // ones the rest of the dialog already uses.
                    dialog->requestHashLookup(delivery->digest);
                } else {
                    // The message to show, in the order that makes it useful:
                    // the provider's own failure if the call failed, otherwise
                    // what it said about the upload, otherwise its answer.
                    const std::string& reason =
                        !delivery->answer.ok
                            ? delivery->answer.message
                            : (!delivery->outcome.message.empty()
                                   ? delivery->outcome.message
                                   : delivery->answer.message);
                    dialog->m_checkLine = "Upload: " + reason;
                }
                dialog->m_reputationHelper->refreshUploadState();
                dialog->m_reputationHelper->refreshReputationLabel();
            },
            delivery);
    }).detach();
}

void AddTorrentDialog::openVirusTotalReport() {
    const std::string digest =
        !m_fileHashSha256.empty() ? m_fileHashSha256 : m_reputation.sha256;
    const std::string url = VirusTotalProvider::reportPageUrl(digest);
    if (url.empty()) return;
    if (fl_open_uri(url.c_str()) != 0) {
        m_checkLine = "Report: the browser could not be opened.";
        if (m_reputationHelper) m_reputationHelper->refreshReputationLabel();
    }
}

void AddTorrentDialogReputation::showQuarantineArchive(
    const QuarantineArchiveReport& report) {
    dlg->m_quarantineFiles.clear();
    for (const QuarantineArchiveFile& file : report.files) {
        AddTorrentDialog::QuarantineFileCheck check;
        check.path = file.path;
        check.diskPath = file.diskPath;
        check.sha256 = file.sha256;
        check.size = file.size;
        check.skipped = file.skipped;
        dlg->m_quarantineFiles.push_back(std::move(check));
    }
    m_archiveLookupNext = 0;
    m_archiveLookupRunning = false;
    showQuarantineFiles();
    startNextArchiveLookup();
}

void AddTorrentDialogReputation::showQuarantineFiles() {
    if (!dlg->m_archiveBrowser) return;
    dlg->m_archiveBrowser->clear();
    if (dlg->m_quarantineFiles.empty()) {
        dlg->m_archiveBrowser->hide();
        return;
    }

    for (const AddTorrentDialog::QuarantineFileCheck& file :
         dlg->m_quarantineFiles) {
        std::string line = file.path;
        const std::string verdict = shortVerdict(file.reputation);
        if (!verdict.empty()) line += "  -  " + verdict;
        line += "\n";
        if (!file.sha256.empty()) {
            // The whole digest, so the user can check it themselves. It is
            // the hash the provider was asked about, not a shortened label.
            line += "SHA-256: " + file.sha256;
        } else if (!file.skipped.empty()) {
            line += "not extracted: " + file.skipped;
        } else {
            line += "no digest";
        }
        dlg->m_archiveBrowser->add(line.c_str());
    }
    dlg->m_archiveBrowser->show();
    dlg->redraw();
}

void AddTorrentDialogReputation::startNextArchiveLookup() {
    if (!dlg || m_archiveLookupRunning) return;

    while (m_archiveLookupNext < dlg->m_quarantineFiles.size() &&
           dlg->m_quarantineFiles[m_archiveLookupNext].sha256.empty()) {
        ++m_archiveLookupNext;
    }
    if (m_archiveLookupNext >= dlg->m_quarantineFiles.size()) return;

    const std::size_t index = m_archiveLookupNext++;
    const std::string sha256 = dlg->m_quarantineFiles[index].sha256;
    dlg->m_quarantineFiles[index].reputation.state = ReputationState::Querying;
    showQuarantineFiles();
    m_archiveLookupRunning = true;

    AddTorrentDialog* self = dlg;
    std::shared_ptr<bool> alive = dlg->m_alive;
    dlg->requestArchiveHash(
        index, sha256,
        [this, self, alive, index, sha256](std::size_t,
                                           const ReputationResult& result) {
            if (!alive || !*alive) return;
            m_archiveLookupRunning = false;
            // A second quarantine download may have replaced the list while
            // this answer was in flight; the digest says whether this row is
            // still the one the answer belongs to.
            if (index < self->m_quarantineFiles.size() &&
                self->m_quarantineFiles[index].sha256 == sha256) {
                self->m_quarantineFiles[index].reputation = result;
            }
            showQuarantineFiles();
            startNextArchiveLookup();
        });
}
