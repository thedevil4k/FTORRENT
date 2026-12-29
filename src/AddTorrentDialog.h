#ifndef ADDTORRENTDIALOG_H
#define ADDTORRENTDIALOG_H

#include <FL/Fl_Window.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include "SecurityFileBrowser.h"
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Progress.H>
#include "TorrentFileList.h" // TorrentFileEntry, for pre-filling magnets
#include "SecurityBadge.h"
#include "SecurityReputation.h"
#include "QueuePolicy.h"
#include <libtorrent/add_torrent_params.hpp>
#include <FL/Fl_Text_Display.H>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <filesystem>

// The result text area of the flow: multi-line, read-only text with its own
// scrollbars, selectable by mouse. Ctrl+C copies the selection to the
// clipboard (the whole text when nothing is selected). The text is set
// through buffer()->text(); the widget owns its buffer.
class ResultTextDisplay : public Fl_Text_Display {
public:
    ResultTextDisplay(int X, int Y, int W, int H, const char* L = nullptr)
        : Fl_Text_Display(X, Y, W, H, L) {
        buffer(new Fl_Text_Buffer());
        // A verdict now carries the score and three named engine results, so
        // it is longer than one row of this area: wrap instead of letting the
        // end sit off-screen.
        wrap_mode(WRAP_AT_BOUNDS, 0);
    }
    int handle(int event) override;
    void copySelection();
};

class ArchiveCheckTask;
class ReputationService;
class AddTorrentDialogReputation;
class AddTorrentDialogFileHash;
class AddTorrentDialogArchive;
class TorrentFileHashTask;

/**
 * @brief Diálogo avanzado para añadir torrents
 *
 * Permite:
 * - Seleccionar archivo .torrent o ingresar magnet link
 * - Elegir ruta de descarga
 * - Opción de iniciar inmediatamente o pausado
 * - Seleccionar prioridad
 */
class AddTorrentDialog : public Fl_Window {
public:
    // The download-queue priority chosen in this dialog. QueuePolicy owns the
    // values (Low, Normal, High) and what they mean; the dialog only picks one.
    using Priority = QueuePolicy::Priority;

    // How many file rows are put in the browser at once. A torrent can list
    // hundreds of thousands of files; adding them all before the window is
    // usable is what made a huge one freeze. The rest are one button away, and
    // they stay selected in the model while they are not shown.
    static constexpr int FILE_ROW_CAP = 5000;

    AddTorrentDialog();
    ~AddTorrentDialog();

    // Show dialog and return true if OK was clicked
    bool show_modal();

    // Get results
    const std::string& getTorrentPath() const { return m_torrentPath; }
    const std::string& getMagnetLink() const { return m_magnetLink; }
    const std::string& getSavePath() const { return m_savePath; }
    bool getStartImmediately() const { return m_startImmediatelyResult; }
    Priority getPriority() const { return m_priority; }
    const std::vector<int>& getFilePriorities() const {
        return m_filePriorities;
    }
    bool isMagnet() const { return !m_magnetLink.empty(); }

    // Setters for pre-filling
    void setTorrentPath(const std::string& path);
    void setMagnetLink(const std::string& magnet);
    void setSavePath(const std::string& path);
    // Shows the already-known files of a magnet (from the search row) with
    // every box checked, so the user unchecks what to skip. Same order as
    // getFilePriorities() returns, and as libtorrent expects them.
    void setFileList(const std::vector<TorrentFileEntry>& files);
    // The .torrent link and bytes the search row already resolved. Either one
    // lets Check archive read its two pieces without a second metadata
    // exchange with the swarm; without them it falls back to the magnet.
    void setTorrentUrl(const std::string& url) { m_torrentUrl = url; }
    void setTorrentBody(const std::string& body) { m_torrentBody = body; }
    // Test seam: lets a test hand the dialog a ReputationService built with
    // fake providers. Production leaves this null and uses the shared service.
    void setReputationService(ReputationService* service) {
        m_reputationServiceOverride = service;
    }

private:
    friend class AddTorrentDialogReputation;
    friend class AddTorrentDialogFileHash;
    friend class AddTorrentDialogArchive;

    // Common widgets
    Fl_Input* m_savePathInput;
    Fl_Button* m_browseSavePath;
    Fl_Box* m_savePathPermissions;
    Fl_Box* m_savePathProtection;
    Fl_Check_Button* m_startImmediately;
    Fl_Choice* m_priorityChoice;

    // File-specific widgets
    Fl_Input* m_filePathInput;
    Fl_Button* m_browseFile;

    // Magnet-specific widgets
    Fl_Input* m_magnetInput;
    // Green dot drawn at the right end of the magnet field while this import
    // is the one going through a magnet link. Shown or hidden as the fields
    // change; it carries no state of its own.
    Fl_Box* m_magnetOriginDot;

    // Files display
    SecurityFileBrowser* m_fileBrowser;
    Fl_Box* m_filesLabel;
    Fl_Button* m_showAllFiles;
    Fl_Button* m_selectNonExecutables;
    Fl_Box* m_securityPanel;
    SecurityShieldBox* m_securityShield;
    Fl_Box* m_securitySummary;
    Fl_Box* m_securityDetail;
    Fl_Box* m_securityHint;
    ResultTextDisplay* m_reputationLabel;
    Fl_Button* m_checkArchive;
    // Hash-only provider lookup, an explicit alternative to downloading the
    // file to quarantine or uploading it. Sends only the SHA-256.
    Fl_Button* m_checkHashButton;
    // Optional second half of the quarantine flow: the file itself can be sent
    // to VirusTotal, but only after an explicit click here or on the checkbox
    // beside it. Starts off in every dialog and never persists across runs.
    Fl_Check_Button* m_autoUpload;
    Fl_Button* m_uploadButton;
    // The provider's own mark on that button, the same one the Security window
    // puts next to its key field. Owned here because AssetLoader hands back an
    // image the caller deletes.
    Fl_Image* m_uploadLogo = nullptr;
    // Opens the public VirusTotal report page for the digest; enabled once
    // there is a whole-file SHA-256 to look up.
    Fl_Button* m_openReportButton;
    // What the last archive check listed, one line per entry. Hidden until a
    // check answers, so the dialog stays compact while nothing is known.
    Fl_Hold_Browser* m_archiveBrowser = nullptr;
    // One runnable file extracted from a quarantined archive. The digest was
    // computed as the entry was written; the provider answer arrives later.
    struct QuarantineFileCheck {
        std::string path;     // Name inside the archive
        std::string diskPath; // Where it was written in quarantine
        std::string sha256;
        std::int64_t size = 0;
        std::string skipped; // Why it was not extracted, empty when it was
        ReputationResult reputation;
    };
    std::vector<QuarantineFileCheck> m_quarantineFiles;
    // Result of the last extra check, whichever ran last. Both are explicit
    // user actions and share one line so the dialog stays compact.
    std::string m_checkLine;
    bool m_archiveRunning = false;
    // Where the check can read metadata without touching the swarm: the bytes
    // the search row already resolved, or the .torrent link it came from.
    std::string m_torrentBody;
    std::string m_torrentUrl;
    // The whole-file SHA-256 the selection's metadata carries, and the file it
    // belongs to. Shown in the small print whether or not a provider is asked.
    std::string m_torrentSha256;
    std::string m_torrentSha256Path;
    std::vector<SecurityFile> m_archiveEntries;

    // Buttons
    Fl_Button* m_okButton;
    Fl_Button* m_cancelButton;

    // Hash-by-file: an explicit, per-file, opt-in check. Only one runs at a
    // time; clicking a row first, then this button, hashes that file's pieces.
    Fl_Button* m_calculateHashButton;
    // Progress bar and quarantine path shown while hashing a file's pieces.
    Fl_Progress* m_fileHashProgress;
    Fl_Box* m_fileHashQuarantinePath;
    // What the operating system allows in the quarantine folder, shown under
    // its path so the "files cannot run" claim can be checked at a glance.
    Fl_Box* m_fileHashQuarantinePermissions;
    // Button next to the quarantine path: opens the folder in the file
    // explorer. Active only while a flow has set the path.
    Fl_Button* m_openQuarantineButton;
    // The path behind the label above, while a flow has set it. Used by
    // openQuarantineFolder().
    std::string m_fileHashQuarantineDir;
    std::unique_ptr<AddTorrentDialogFileHash> m_fileHashHelper;
    std::unique_ptr<AddTorrentDialogArchive> m_archiveHelper;

    // Results
    std::string m_torrentPath;
    std::string m_magnetLink;
    std::string m_savePath;
    std::vector<int> m_filePriorities;
    bool m_startImmediatelyResult;
    Priority m_priority;
    bool m_okClicked;

    // Files currently shown in the browser. The vector is indexed by browser
    // row (row 1 is m_files[0]); fileIndex is the libtorrent index and may
    // contain gaps for pad files.
    std::vector<TorrentFileEntry> m_files;
    // One selection per m_files entry, including rows not yet added to the
    // browser. The browser is only a view of the first m_shownRows entries,
    // so a capped list can still download (or skip) every file.
    std::vector<char> m_fileSelected;
    int m_shownRows = 0;
    int m_totalFileCount = 0;
    SecurityReport m_selectedReport;
    // Reputation of the hash the user asked about. Never starts on its own:
    // only a click on the shield runs checkReputation().
    ReputationResult m_reputation;
    std::string m_reputationSha;
    // Cleared in the destructor so a lookup that lands later cannot touch a
    // dialog that is already gone.
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    // The archive check currently running, so the destructor can stop it.
    // Null when nothing is being read.
    std::shared_ptr<ArchiveCheckTask> m_archiveTask;
    // The on-demand file hash currently running, so the destructor can stop it.
    // Null when nothing is being hashed.
    std::shared_ptr<TorrentFileHashTask> m_fileHashTask;
    // SHA-256 computed on demand from a selected file's pieces, and the file
    // it belongs to. Shown in the small print once available.
    std::string m_fileHashSha256;
    std::string m_fileHashPath;
    bool m_fileHashRunning = false;
    // The file that was downloaded into quarantine and kept there. Empty until
    // a quarantine download succeeds. It is what the optional upload sends.
    std::string m_quarantineFilePath;
    std::int64_t m_quarantineFileSize = 0;
    bool m_uploadRunning = false;
    // The torrent's own name, when known from the .torrent or the magnet. It
    // is analyzed for activation/cracking keywords: a title can name what no
    // file name repeats.
    std::string m_title;
    // Reputation logic (hash lookup, provider queries) kept in a separate file
    // so AddTorrentDialog.cpp stays under the source-size limit.
    std::unique_ptr<AddTorrentDialogReputation> m_reputationHelper;
    ReputationService* m_reputationServiceOverride = nullptr;

    // UI Creation
    void createUI();
    void createButtons();

    // Validation
    bool validate();

    // Callbacks
    static void onBrowseFile(Fl_Widget* w, void* data);
    static void onBrowseSavePath(Fl_Widget* w, void* data);
    static void onSavePathChanged(Fl_Widget* w, void* data);
    static void onOK(Fl_Widget* w, void* data);
    static void onCancel(Fl_Widget* w, void* data);
    static void onMagnetFieldChanged(Fl_Widget* w, void* data);
    static void onFileSelectionChanged(Fl_Widget* w, void* data);
    static void onSelectNonExecutables(Fl_Widget* w, void* data);

    // Helper
    void loadDefaults();
    // Rewrites the permissions line and the protection note for the folder in
    // the Save to field. Inspects only; creates nothing.
    void updateSavePathStatus();
    void updateFileList(const std::string& torrentPath);
    // Fills the browser and the security panel from a resolved list. The
    // total count includes pad files, because file priorities are indexed by
    // the libtorrent file index, not by visible row.
    void showFiles(const std::vector<TorrentFileEntry>& files,
                   int totalFileCount);
    // Adds the rows the cap held back and hides the button. Every selection in
    // the model is applied to the new rows.
    void ensureAllFileRows();
    bool isFileSelected(int row) const;
    static void onShowAllFiles(Fl_Widget* w, void* data);
    std::vector<TorrentFileEntry> selectedFiles() const;
    void updateSecurityPanel();
    void checkReputation();
    std::optional<lt::add_torrent_params> buildAddTorrentParams();
    void checkArchive();
    static void onCheckArchive(Fl_Widget* w, void* data);
    static void onCheckHashOnly(Fl_Widget* w, void* data);
    static void onAutoUploadChanged(Fl_Widget* w, void* data);
    static void onUpload(Fl_Widget* w, void* data);
    static void onOpenReport(Fl_Widget* w, void* data);
    bool confirmRiskySelection();
    std::string fileRowLabel(const TorrentFileEntry& file,
                             const FileAssessment& assessment) const;
    // Hash the highlighted (or first checked) file's pieces, without touching
    // the rest of the torrent. Opt-in: the user must click this button.
    void calculateHash();
    static void onCalculateHash(Fl_Widget* w, void* data);
    // Update the hash progress bar (0-100), its phase text and the quarantine
    // path label.
    void setHashProgress(int percent, const std::string& stage);
    void setHashQuarantinePath(const std::string& path);
    // Opens the folder the path label points at in the system file explorer.
    // When the archive was read in place, opens its extraction folder: that
    // is the content the user asked about.
    void openQuarantineFolder();
    // Opens the VirusTotal page for the digest in the browser. The app sends
    // nothing: the page is public and already exists.
    void openVirusTotalReport();
    static void onQuarantinePathClicked(Fl_Widget*, void* data);
    static void onOpenQuarantineButton(Fl_Widget*, void* data);
    void clearHashProgress();
    // Asks the providers an explicit, already-computed hash. Only ever called
    // from a click: the shield, "Check hash only", or after an upload the user
    // confirmed. A quarantine download only computes the digest.
    void requestHashLookup(const std::string& sha256);
    // The same request for one file extracted from a quarantined archive. It
    // is defined here, next to the other provider request, so the rule "the
    // providers are asked only from a click" still has one owner; the archive
    // helper only supplies the row index and the continuation.
    using ArchiveReputationDone =
        std::function<void(std::size_t, const ReputationResult&)>;
    void requestArchiveHash(std::size_t index, const std::string& sha256,
                            ArchiveReputationDone done);
    // Reads the display name out of a magnet link (dn=), decoded so a keyword
    // is visible to the analyzer. Empty when the link carries no dn.
    void updateTitleFromMagnet();
    // Shows or hides the green dot, following the same precedence validate()
    // uses: a .torrent file wins over a magnet, so the dot only shows while
    // the magnet is what would actually be imported.
    void updateOriginDot();

    // A magnet carries no file list, so a dialog opened with one has an
    // empty file area and the "Download to quarantine" button has nothing to
    // target. When the user pastes or edits a magnet, fetchMagnetFileList()
    // starts the metadata probe -- TorrentFileList::resolve() on a worker
    // thread, the same probe the search row uses -- and, when metadata
    // arrives, posts showFiles() on the UI thread. A .torrent file or the
    // search row's list fills the same area first; the delivery then ignores
    // its own result.
    void fetchMagnetFileList();
    static void onMagnetFilesReady(void* data);
    struct MagnetListDelivery {
        AddTorrentDialog* dialog;
        std::vector<TorrentFileEntry> files;
        std::shared_ptr<bool> alive;
        std::string magnet;
    };
    std::atomic<bool> m_magnetFilesRunning{false};
    std::string m_magnetFilesTried;
};

#endif // ADDTORRENTDIALOG_H
