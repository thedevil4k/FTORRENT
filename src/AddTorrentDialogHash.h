#ifndef ADDTORRENTDIALOG_HASH_H
#define ADDTORRENTDIALOG_HASH_H

#include <FL/Fl.H>
#include <filesystem>
#include <string>

class AddTorrentDialog;

/**
 * @brief Download one selected file into quarantine and hash it.
 *
 * The pieces that cover the highlighted file are written to a quarantine
 * folder: a fresh directory under the system temp folder where every file is
 * denied execute permission. Only after the download does the task compute the
 * SHA-256. The file stays there so the optional VirusTotal upload has
 * something to send, and the folder is deleted when the dialog is destroyed.
 *
 * Nothing is executed and nothing is uploaded by this class.
 */
class AddTorrentDialogFileHash {
public:
    explicit AddTorrentDialogFileHash(AddTorrentDialog* dlg);
    ~AddTorrentDialogFileHash();

    // Download the highlighted (or first checked, or first) file's pieces into
    // quarantine and hash them.
    bool calculateHash();
    // Automatic upload is opt-in for this dialog only: both a successful
    // download and the user's checkbox are required. Kept here so the rule can
    // be tested without a swarm.
    static bool shouldAutoUpload(bool downloadOk, bool autoUploadChecked);

    // Deletes the quarantine folder and forgets the file. Called when the file
    // list is replaced and when the dialog closes.
    void resetQuarantine();
    void cleanupQuarantine();

    static void onCalculateHash(Fl_Widget* w, void* data);

private:
    AddTorrentDialog* dlg;
    std::string m_quarantineDir;
};

#endif // ADDTORRENTDIALOG_HASH_H
