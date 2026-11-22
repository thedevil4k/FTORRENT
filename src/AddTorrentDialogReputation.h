#ifndef ADDTORRETDIALOGREPUTATION_H
#define ADDTORRETDIALOGREPUTATION_H

#include "QuarantineArchive.h"
#include "SecurityReputation.h"
#include "TorrentFileList.h"

#include <cstddef>
#include <string>
#include <vector>

class AddTorrentDialog;

/**
 * @brief Reputation logic for AddTorrentDialog.
 *
 * Kept in a separate file so AddTorrentDialog.cpp stays under the source-size
 * limit. Has friend access to AddTorrentDialog's private members. Does NOT call
 * ReputationService::request directly — that stays in AddTorrentDialog so the
 * invariant checker sees the reputation action owned by AddTorrentDialog.
 */
class AddTorrentDialogReputation {
public:
    explicit AddTorrentDialogReputation(AddTorrentDialog* dlg);

    // Prepares the reputation target from the selected files. A whole-file
    // hash the metadata carries, or one a quarantine download already
    // produced, is the answer; otherwise the caller shows the exact "no hash
    // before the download" sentence. This never downloads anything.
    ReputationTarget prepareReputation(
        const std::vector<TorrentFileEntry>& selected);

    void refreshReputationLabel();

    // Shows what a quarantined archive held: one row per runnable entry with
    // its digest, then the providers' answer for each digest, one at a time.
    // A password-protected archive is announced here, because the user has to
    // know why nothing could be hashed.
    void showQuarantineArchive(const QuarantineArchiveReport& report);

    // Sends the file kept in quarantine to VirusTotal. 'automatic' means the
    // user already confirmed the checkbox, so it does not ask again; the
    // manual button always confirms once, in words that say the file itself
    // leaves the machine.
    void uploadQuarantinedFile(bool automatic);

    // Keeps the upload button honest: it is enabled only when there is a
    // quarantined file, a VirusTotal key and no transfer already running.
    void refreshUploadState();

private:
    void showQuarantineFiles();
    void startNextArchiveLookup();

    AddTorrentDialog* dlg;
    std::size_t m_archiveLookupNext = 0;
    bool m_archiveLookupRunning = false;
};

#endif // ADDTORRETDIALOGREPUTATION_H
