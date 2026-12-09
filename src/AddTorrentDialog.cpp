#include "AddTorrentDialog.h"
#include "AddTorrentDialogArchive.h"
#include "AddTorrentDialogHash.h"
#include "FolderAccess.h"
#include "ProtectedDownload.h"
#include "SettingsManager.h"
#include "SecurityAnalyzer.h"
#include "SecurityBadge.h"
#include "SecurityReputation.h"
#include "ReputationService.h"
#include "ArchiveCheckTask.h"
#include "ArchiveInspector.h"
#include "AddTorrentDialogReputation.h"
#include "TorrentFileHashTask.h"
#include "Format.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_File_Chooser.H>
#include <FL/fl_ask.H>
#include "PathUtils.h"
#include "SystemUtils.h"
#include <libtorrent/version.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/file_storage.hpp>
#include <algorithm>
#include <iomanip>
#include <filesystem>
#include <FL/fl_draw.H>
#include <cstdlib>
#include <cstring>

AddTorrentDialog::AddTorrentDialog()
    : Fl_Window(520, 910, "Add Torrent")
    , m_okClicked(false) {
    m_startImmediatelyResult = true;
    m_priority = Priority::Normal;

    createUI();
    createButtons();

    end();
    set_modal();

    loadDefaults();
    m_reputationHelper = std::make_unique<AddTorrentDialogReputation>(this);
    m_fileHashHelper = std::make_unique<AddTorrentDialogFileHash>(this);
    m_archiveHelper = std::make_unique<AddTorrentDialogArchive>(this);
}

AddTorrentDialog::~AddTorrentDialog() {
    // A lookup started from this dialog may still be in flight. Saying so here
    // keeps its completion from touching widgets that no longer exist.
    if (m_alive) *m_alive = false;
    // The archive check stops too, instead of running out its deadline in a
    // swarm nobody is waiting for.
    if (m_archiveTask) m_archiveTask->cancel();
    if (m_fileHashTask) m_fileHashTask->cancel();
}

void AddTorrentDialog::loadDefaults() {
    std::string error;
    const std::string savePath = ProtectedDownload::defaultSavePath(error);
    m_savePathInput->value(savePath.c_str());
    updateSavePathStatus();
    if (!error.empty()) {
        fl_alert("The protected download folder could not be used:\n%s\n"
                 "Torrents will be saved in the normal download path.",
                 error.c_str());
    }
}

void AddTorrentDialog::updateSavePathStatus() {
    if (!m_savePathPermissions) return;

    const std::string path = m_savePathInput && m_savePathInput->value()
                                 ? m_savePathInput->value()
                                 : "";
    const FolderAccess::Permissions permissions = FolderAccess::inspect(path);

    std::string line;
    if (path.empty()) {
        line = "Permissions: no folder selected.";
    } else if (!permissions.exists) {
        line = "Permissions: the folder does not exist.";
    } else {
        std::string allowed;
        const auto add = [&allowed](const char* name) {
            if (!allowed.empty()) allowed += ", ";
            allowed += name;
        };
        if (permissions.readable) add("read");
        if (permissions.writable) add("write");
        if (permissions.executable) add("execute");
        if (allowed.empty()) allowed = "none";
        line = "Permissions: " + allowed;
        line += permissions.isDirectory ? " (folder)" : " (file)";
        if (!permissions.executable) line += " - execute denied";
    }
    m_savePathPermissions->copy_label(line.c_str());
    m_savePathPermissions->labelcolor(permissions.exists || path.empty()
                                          ? FL_FOREGROUND_COLOR
                                          : fl_rgb_color(200, 100, 0));
    m_savePathPermissions->redraw();

    if (!m_savePathProtection) return;
    const std::string folder =
        SettingsManager::instance().getProtectedDownloadFolder();
    const bool isProtected =
        !folder.empty() && ProtectedDownload::samePath(path, folder);
    if (isProtected) {
        m_savePathProtection->copy_label(
            "Protected folder: files here cannot run.");
        m_savePathProtection->labelcolor(fl_rgb_color(0, 130, 0));
    } else if (folder.empty()) {
        m_savePathProtection->copy_label(
            "No protected folder: a downloaded program could run from here.");
        m_savePathProtection->labelcolor(fl_rgb_color(150, 110, 0));
    } else {
        m_savePathProtection->copy_label(
            "Not the protected folder: a downloaded program could run here.");
        m_savePathProtection->labelcolor(fl_rgb_color(150, 110, 0));
    }
    m_savePathProtection->redraw();
}

bool AddTorrentDialog::validate() {
    m_torrentPath = m_filePathInput->value();
    m_magnetLink = m_magnetInput->value();

    // Validate torrent source (at least one must be provided)
    if (m_torrentPath.empty() && m_magnetLink.empty()) {
        fl_alert("Please select a torrent file or enter a magnet link");
        return false;
    }

    if (!m_magnetLink.empty()) {
        if (m_magnetLink.substr(0, 8) != "magnet:?") {
            fl_alert("Invalid magnet link format");
            return false;
        }
        // If magnet is provided, we prioritize it or ensure m_torrentPath is
        // clear if we only want one
        if (!m_torrentPath.empty()) {
            fl_message("Both file and magnet provided. Prioritizing the "
                       "torrent file.");
            m_magnetLink = "";
        }
    }

    // Validate save path
    if (strlen(m_savePathInput->value()) == 0) {
        fl_alert("Please select a download directory");
        return false;
    }
    m_savePath = m_savePathInput->value();

    // Validate file selection. Priorities are indexed by the libtorrent file
    // index, not by the visible row: pad files occupy indices but have no row,
    // and getting this wrong shifts every later file by one.
    m_filePriorities.clear();
    bool anySelected = false;
    if (!m_files.empty() && m_totalFileCount > 0) {
        m_filePriorities.assign(static_cast<std::size_t>(m_totalFileCount), 0);
        for (int row = 0; row < static_cast<int>(m_files.size()); ++row) {
            if (!m_fileBrowser->checked(row + 1)) continue;
            anySelected = true;
            int index = m_files[static_cast<std::size_t>(row)].fileIndex;
            if (index < 0) index = row;
            if (index >= 0 && index < m_totalFileCount) {
                m_filePriorities[static_cast<std::size_t>(index)] = 1;
            }
        }
    }

    if (!m_files.empty() && !anySelected) {
        fl_alert("Please select at least one file to download");
        return false;
    }

    updateSecurityPanel();
    if (!confirmRiskySelection()) {
        return false;
    }

    switch (m_priorityChoice->value()) {
        case 0:
            m_priority = Priority::Normal;
            break;
        case 1:
            m_priority = Priority::High;
            break;
        case 2:
            m_priority = Priority::Low;
            break;
        default:
            m_priority = Priority::Normal;
    }

    return true;
}

bool AddTorrentDialog::confirmRiskySelection() {
    if (!SecurityBadge::hasWarning(m_selectedReport.level)) return true;

    std::string message =
        "The selected files have high-risk metadata indicators.\n\n";
    message += m_selectedReport.summary;
    message += "\n\nDownload them anyway?";

    // The first button is the non-destructive one. fl_choice() returns 0 for
    // it and 1 for the explicit "Download anyway".
    return fl_choice("%s", "Cancel", "Download anyway", nullptr,
                     message.c_str()) == 1;
}

bool AddTorrentDialog::show_modal() {
    m_okClicked = false;
    updateOriginDot();
    show();

    while (shown()) {
        Fl::wait();
    }

    return m_okClicked;
}

// Static callbacks
void AddTorrentDialog::onBrowseFile(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = (AddTorrentDialog*)data;

    const char* filename = PathUtils::showFileChooser(
        "Select Torrent File", "Torrent Files (*.torrent)", nullptr,
        Fl_File_Chooser::SINGLE);

    if (filename) {
        dlg->m_filePathInput->value(filename);
        dlg->updateFileList(filename);
        dlg->updateOriginDot();
    }
}

void AddTorrentDialog::onBrowseSavePath(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = (AddTorrentDialog*)data;

    const char* dir = PathUtils::showDirChooser("Select Download Directory",
                                                dlg->m_savePathInput->value());

    if (dir) {
        dlg->m_savePathInput->value(dir);
        dlg->updateSavePathStatus();
    }
}

void AddTorrentDialog::onSavePathChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->updateSavePathStatus();
}

void AddTorrentDialog::onOK(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = (AddTorrentDialog*)data;

    // Deleting the file while VirusTotal is still reading it would turn a
    // deliberate upload into a failed one with no explanation.
    if (dlg->m_uploadRunning) {
        fl_alert("VirusTotal is still receiving the quarantined file.\n\n"
                 "Wait for the upload to finish before closing this window.");
        return;
    }

    if (dlg->validate()) {
        dlg->m_okClicked = true;
        // The quarantine exists to inspect this one file; once the dialog has
        // made its decision there is no reason to keep a copy on disk.
        if (dlg->m_fileHashHelper) dlg->m_fileHashHelper->cleanupQuarantine();
        dlg->hide();
    }
}

void AddTorrentDialog::onCancel(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = (AddTorrentDialog*)data;
    if (dlg->m_uploadRunning) {
        fl_alert("VirusTotal is still receiving the quarantined file.\n\n"
                 "Wait for the upload to finish before closing this window.");
        return;
    }
    dlg->m_okClicked = false;
    if (dlg->m_fileHashHelper) dlg->m_fileHashHelper->cleanupQuarantine();
    dlg->hide();
}

void AddTorrentDialog::setTorrentPath(const std::string& path) {
    if (m_filePathInput) {
        m_filePathInput->value(path.c_str());
        updateFileList(path);
        updateOriginDot();
    }
}

void AddTorrentDialog::setMagnetLink(const std::string& magnet) {
    if (m_magnetInput) {
        m_magnetInput->value(magnet.c_str());
        updateOriginDot();
        updateTitleFromMagnet();
        updateSecurityPanel();
    }
    // A search-row prefill arrives here with its list in a moment; the
    // delivery ignores the probe's result when a list is already there.
    fetchMagnetFileList();
}

// Shows the dot only while the magnet is what validate() would actually use:
// a .torrent file wins over a magnet when both are filled in, so a dot next
// to the magnet field while a file is chosen would be a lie.
void AddTorrentDialog::updateOriginDot() {
    if (!m_magnetOriginDot) return;
    const char* magnet = m_magnetInput ? m_magnetInput->value() : nullptr;
    const char* file = m_filePathInput ? m_filePathInput->value() : nullptr;
    bool byMagnet = magnet && *magnet && (!file || !*file);
    if (byMagnet == (m_magnetOriginDot->visible() != 0)) return;
    if (byMagnet) m_magnetOriginDot->show();
    else m_magnetOriginDot->hide();
    m_magnetOriginDot->redraw();
}

void AddTorrentDialog::onMagnetFieldChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    dlg->updateOriginDot();
    dlg->updateTitleFromMagnet();
    dlg->updateSecurityPanel();
    dlg->fetchMagnetFileList();
}

void AddTorrentDialog::updateTitleFromMagnet() {
    if (!m_magnetInput || !m_magnetInput->value()) return;
    const std::string magnet = m_magnetInput->value();
    const std::size_t at = magnet.find("dn=");
    if (at == std::string::npos) {
        m_title.clear();
        return;
    }

    std::size_t end = magnet.find('&', at + 3);
    if (end == std::string::npos) end = magnet.size();

    // Percent escapes and '+' are how a magnet carries a display name. Only
    // the two things the analyzer needs are decoded: enough to see a word.
    std::string name;
    for (std::size_t i = at + 3; i < end; ++i) {
        const char ch = magnet[i];
        if (ch == '+') {
            name.push_back(' ');
            continue;
        }
        if (ch == '%' && i + 2 < end) {
            const auto hex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int high = hex(magnet[i + 1]);
            const int low = hex(magnet[i + 2]);
            if (high >= 0 && low >= 0) {
                name.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        name.push_back(ch);
    }
    m_title = name;
}

void AddTorrentDialog::setSavePath(const std::string& path) {
    if (m_savePathInput) {
        m_savePathInput->value(path.c_str());
        updateSavePathStatus();
    }
}

void AddTorrentDialog::updateFileList(const std::string& torrentPath) {
    if (!m_fileBrowser) return;
    m_fileBrowser->clearRows();
    m_files.clear();
    m_totalFileCount = 0;

    if (torrentPath.empty()) {
        updateSecurityPanel();
        return;
    }

    try {
        // load_torrent_file() works on libtorrent 2.0 and 2.1
        // (the torrent_info filename constructor was removed in 2.1).
        lt::add_torrent_params atp = lt::load_torrent_file(torrentPath);
        // The torrent's own name is part of the analysis: a title can name an
        // activation tool that none of the file names repeat.
        if (atp.ti) m_title = atp.ti->name();
#if LIBTORRENT_VERSION_NUM >= 20100
        // torrent_info::files() was removed in 2.1, use layout() instead.
        auto const& fs = atp.ti->layout();
#else
        auto const& fs = atp.ti->files();
#endif

        std::vector<TorrentFileEntry> files;
        for (int i = 0; i < fs.num_files(); ++i) {
            const lt::file_index_t index(i);
            // Pad files are piece alignment, not content. They still count
            // towards the priority vector, which is why totalFileCount is
            // taken from num_files() and not from the visible rows.
            if (fs.pad_file_at(index)) continue;

            TorrentFileEntry file;
            file.fileIndex = i;
            // file_path(), not file_name(): file_name() is only the leaf and
            // would hide both the folder and duplicate names.
            file.path = std::string(fs.file_path(index));
            file.size = fs.file_size(index);
            const auto flags = fs.file_flags(index);
            file.hidden =
                static_cast<bool>(flags & lt::file_storage::flag_hidden);
            file.executable =
                static_cast<bool>(flags & lt::file_storage::flag_executable);
            file.symlink =
                static_cast<bool>(flags & lt::file_storage::flag_symlink);
            file.absolutePath = fs.file_absolute_path(index);
            if (file.symlink) file.symlinkPath = fs.symlink(index);
            files.push_back(std::move(file));
        }
        showFiles(files, fs.num_files());
    } catch (const std::exception& e) {
        m_files.clear();
        m_totalFileCount = 0;
        m_fileBrowser->add(("Error: " + std::string(e.what())).c_str(), 0);
        updateSecurityPanel();
    }
}

void AddTorrentDialog::setFileList(const std::vector<TorrentFileEntry>& files) {
    if (!m_fileBrowser) return;

    // The search row already resolved the metadata. Its fileIndex values are
    // libtorrent indices, so the priority vector must cover every index,
    // including the pad files that have no row here.
    int total = static_cast<int>(files.size());
    for (const TorrentFileEntry& file : files) {
        total = std::max(total, file.fileIndex + 1);
    }
    showFiles(files, total);
}

void AddTorrentDialog::showFiles(const std::vector<TorrentFileEntry>& files,
                                 int totalFileCount) {
    if (!m_fileBrowser) return;

    m_fileBrowser->clearRows();
    m_files.clear();
    // A new list means new hashes; any answer from the old one is stale.
    m_reputation = ReputationResult{};
    m_reputationSha.clear();
    m_checkLine.clear();
    // A quarantined file from the previous list belongs to that list. It is
    // deleted here rather than left for the upload button to point at a file
    // the dialog no longer describes.
    m_quarantineFilePath.clear();
    m_quarantineFileSize = 0;
    m_uploadRunning = false;
    if (m_fileHashHelper) m_fileHashHelper->resetQuarantine();
    m_files.reserve(files.size());
    for (const TorrentFileEntry& file : files) {
        if (file.padFile) continue;
        m_files.push_back(file);
        m_fileBrowser->addFile(fileRowLabel(file), file, true); // checked
    }
    m_totalFileCount =
        std::max(totalFileCount, static_cast<int>(m_files.size()));
    updateSecurityPanel();
    m_fileBrowser->redraw();
}

std::string AddTorrentDialog::fileRowLabel(const TorrentFileEntry& file) const {
    std::string label = SecurityBadge::displayText(file.path);
    label += " (";
    label += Format::bytes(file.size);
    label += ")";

    const std::vector<std::string> tags = SecurityAnalyzer::tagsForFile(file);
    if (!tags.empty()) {
        label += "  [";
        for (std::size_t i = 0; i < tags.size() && i < 3; ++i) {
            if (i) label += ", ";
            label += tags[i];
        }
        label += "]";
    }
    return label;
}

std::vector<TorrentFileEntry> AddTorrentDialog::selectedFiles() const {
    std::vector<TorrentFileEntry> selected;
    if (!m_fileBrowser) return selected;

    for (int row = 0; row < static_cast<int>(m_files.size()); ++row) {
        if (m_fileBrowser->checked(row + 1)) {
            selected.push_back(m_files[static_cast<std::size_t>(row)]);
        }
    }
    return selected;
}

void AddTorrentDialog::updateSecurityPanel() {
    if (!m_securityShield) return;

    const std::vector<TorrentFileEntry> selected = selectedFiles();
    m_selectedReport = SecurityAnalyzer::analyze(selected, m_title);

    // A reputation answer belongs to one hash. When the selection changes the
    // hash, the old answer is forgotten rather than shown against another file.
    {
        const ReputationTarget target = findReputationTarget(selected);
        if (target.sha256 != m_reputationSha) {
            m_reputationSha = target.sha256;
            m_reputation = ReputationResult{};
        }
        // The small print is not tied to a provider: it says which hash the
        // metadata carries as soon as the selection is known.
        m_torrentSha256 = target.sha256;
        m_torrentSha256Path = target.path;
    }

    // An empty report means either "no metadata at all" or "the user
    // unchecked everything". They are different situations and should not
    // share the "expand the search row" hint.
    const bool hasList = !m_files.empty();
    const bool hasSelection = !selected.empty();

    RiskLevel level = m_selectedReport.level;
    std::string summary = m_selectedReport.summary;
    if (hasList && !hasSelection) {
        level = RiskLevel::Unknown;
        summary = "No files selected. Metadata risk is unknown.";
    }

    m_securityShield->setRisk(level,
                              SecurityBadge::riskLabel(level) + ". " + summary);

    if (m_securitySummary) {
        // The box is one fixed line. Its first sentence is what must be read;
        // the rest of the summary lives in the tooltip and in the detail box,
        // so a long sentence can never spill into the finding lines below.
        std::string headline = summary;
        const std::size_t stop = headline.find(". ");
        if (stop != std::string::npos) headline = headline.substr(0, stop + 1);
        m_securitySummary->copy_label(
            (SecurityBadge::riskLabel(level) + "  -  " + headline).c_str());
        m_securitySummary->copy_tooltip(summary.c_str());
        m_securitySummary->labelcolor(SecurityBadge::riskColor(level));
    }

    if (m_securityDetail) {
        std::string detail;
        int shown = 0;
        for (const Finding& finding : m_selectedReport.findings) {
            if (shown >= 3) break;
            if (!detail.empty()) detail += "\n";
            detail += SecurityBadge::displayText(
                SecurityAnalyzer::describeFinding(finding));
            ++shown;
        }
        if (detail.empty()) {
            if (!hasList) {
                detail = "No file list available. Metadata risk is unknown.";
            } else if (!hasSelection) {
                detail = "Select at least one file to analyze its metadata.";
            } else {
                detail = "No known indicators in file names or metadata.";
            }
        }
        m_securityDetail->copy_label(detail.c_str());
        m_securityDetail->labelcolor(SecurityBadge::riskColor(level));
    }

    if (m_securityHint) {
        if (!hasList) {
            m_securityHint->copy_label(
                "No metadata yet. Expand the search row first.");
        } else if (!hasSelection) {
            m_securityHint->copy_label(
                "Nothing is selected, so there is nothing to download.");
        } else {
            m_securityHint->copy_label(
                "Metadata only until you ask: no file contents are read on "
                "their own.");
        }
    }

    if (m_selectNonExecutables) {
        if (hasList) m_selectNonExecutables->activate();
        else m_selectNonExecutables->deactivate();
    }

    if (m_checkArchive) {
        const bool hasArchive = m_archiveHelper->target() != nullptr;
        if (hasArchive && !m_archiveRunning) m_checkArchive->activate();
        else m_checkArchive->deactivate();
    }

    // Hash-by-file targets any selectable file, archive or not. Disabled while
    // a hash is already running; enabled when there is at least one file row.
    if (m_calculateHashButton) {
        const bool hasFile = !m_files.empty();
        if (hasFile && !m_fileHashRunning && !m_archiveRunning)
            m_calculateHashButton->activate();
        else
            m_calculateHashButton->deactivate();
    }

    m_reputationHelper->refreshReputationLabel();
    m_reputationHelper->refreshUploadState();
}
void AddTorrentDialog::onCheckArchive(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->checkArchive();
}

void AddTorrentDialog::checkArchive() {
    if (m_archiveHelper) m_archiveHelper->checkArchive();
}

void AddTorrentDialog::calculateHash() {
    clearHashProgress();
    if (m_fileHashHelper) m_fileHashHelper->calculateHash();
}

void AddTorrentDialog::onCalculateHash(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->calculateHash();
}
void AddTorrentDialog::onFileSelectionChanged(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->updateSecurityPanel();
}

void AddTorrentDialog::onSelectNonExecutables(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (!dlg || !dlg->m_fileBrowser) return;

    // Archives and disk images stay checked: they are containers, not code,
    // and dropping them would silently lose the content the user asked for.
    for (int row = 0; row < static_cast<int>(dlg->m_files.size()); ++row) {
        const bool runnable = SecurityAnalyzer::isRunnable(
            dlg->m_files[static_cast<std::size_t>(row)]);
        dlg->m_fileBrowser->checked(row + 1, runnable ? 0 : 1);
    }
    dlg->m_fileBrowser->redraw();
    dlg->updateSecurityPanel();
}
void AddTorrentDialog::checkReputation() {
    const std::vector<TorrentFileEntry> selected = selectedFiles();
    const ReputationTarget target =
        m_reputationHelper->prepareReputation(selected);

    if (!target.found()) {
        // prepareReputation() may have just started the piece download that
        // produces the digest. Its own line explains that, and overwriting the
        // state here would put "no hash" under "reading the pieces".
        if (!m_fileHashRunning) {
            m_reputationSha.clear();
            m_reputation = ReputationService::noHashResult();
        }
        m_reputationHelper->refreshReputationLabel();
        return;
    }

    requestHashLookup(target.sha256);
}

void AddTorrentDialog::requestHashLookup(const std::string& sha256) {
    if (sha256.empty()) return;

    m_reputationSha = sha256;
    ReputationService& service = sharedReputationService();
    std::shared_ptr<bool> alive = m_alive;
    AddTorrentDialog* self = this;
    const ReputationService::Start start = service.request(
        sha256, [self, alive](const ReputationResult& result) {
            if (!alive || !*alive) return;
            self->m_reputation = result;
            self->m_reputationHelper->refreshReputationLabel();
        });

    switch (start) {
        case ReputationService::Start::Started:
        case ReputationService::Start::AlreadyRunning:
            m_reputation = ReputationResult{};
            m_reputation.state = ReputationState::Querying;
            m_reputation.sha256 = sha256;
            break;
        case ReputationService::Start::Cached:
            m_reputation = service.find(sha256);
            break;
        case ReputationService::Start::Rejected:
            m_reputation = ReputationResult{};
            m_reputation.state = ReputationState::Error;
            m_reputation.sha256 = sha256;
            m_reputation.message =
                "Too many reputation checks are running. "
                "Try again in a moment.";
            break;
    }
    m_reputationHelper->refreshReputationLabel();
}

void AddTorrentDialog::requestArchiveHash(std::size_t index,
                                          const std::string& sha256,
                                          ArchiveReputationDone done) {
    if (sha256.empty()) return;

    ReputationService& service = sharedReputationService();
    std::shared_ptr<bool> alive = m_alive;
    const ReputationService::Start start = service.request(
        sha256,
        [alive, done, index](const ReputationResult& result) {
            if (!alive || !*alive) return;
            done(index, result);
        });

    switch (start) {
        case ReputationService::Start::Started:
        case ReputationService::Start::AlreadyRunning:
            break;
        case ReputationService::Start::Cached:
            done(index, service.find(sha256));
            break;
        case ReputationService::Start::Rejected: {
            ReputationResult failure;
            failure.state = ReputationState::Error;
            failure.sha256 = sha256;
            failure.message =
                "Too many reputation checks are running. "
                "Try again in a moment.";
            done(index, failure);
            break;
        }
    }
}

std::optional<lt::add_torrent_params>
AddTorrentDialog::buildAddTorrentParams() {
    const std::string torrentPath = m_filePathInput &&
                                            m_filePathInput->value()
                                        ? m_filePathInput->value()
                                        : "";
    const std::string magnet =
        m_magnetInput && m_magnetInput->value() ? m_magnetInput->value()
                                               : "";
    std::string body = m_torrentBody;
    // A body that describes a different torrent than the magnet on screen must
    // never be used: the answer would be about someone else's files.
    if (!body.empty() && !magnet.empty()) {
        const std::string expected = TorrentFileList::magnetHash(magnet);
        const std::string actual = TorrentFileList::infoHashOfTorrentFile(body);
        if (!expected.empty() && !actual.empty() && expected != actual) {
            body.clear();
        }
    }
    const std::string torrentUrl = m_torrentUrl;
    if (torrentPath.empty() && body.empty() && torrentUrl.empty() &&
        magnet.empty()) {
        return std::nullopt;
    }

    lt::add_torrent_params atp;
    if (!body.empty()) {
        try {
            atp = lt::load_torrent_buffer(
                lt::span<char const>(body.data(), body.size()));
        } catch (const std::exception&) {
            return std::nullopt;
        }
    } else if (!torrentPath.empty()) {
        try {
            atp = lt::load_torrent_file(torrentPath);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    } else {
        lt::error_code mec;
        atp = lt::parse_magnet_uri(magnet, mec);
        if (mec) return std::nullopt;
        TorrentFileList::addDefaultTrackers(atp.trackers);
    }
    return atp;
}

void AddTorrentDialog::setHashProgress(int percent,
                                       const std::string& stage) {
    if (!m_fileHashProgress) return;
    m_fileHashProgress->value(static_cast<double>(percent));
    // The phase travels with the bar: "0 %" alone does not say whether the
    // download is waiting for a peer, hashing, or reading the archive.
    const std::string text =
        stage + (stage.empty() ? "" : "  ") + std::to_string(percent) + "%";
    m_fileHashProgress->copy_label(text.c_str());
    m_fileHashProgress->show();
    m_fileHashProgress->redraw();
}

void AddTorrentDialog::setHashQuarantinePath(const std::string& path) {
    if (!m_fileHashQuarantinePath) return;
    m_fileHashQuarantineDir = path;
    // Says the property that matters: the folder is not somewhere a file can
    // run from, so the user knows the download did not land in Downloads.
    // Clickable, and with a button beside it (m_openQuarantineButton):
    // opening it is what lets the user see the pieces without anyone
    // extracting anything themselves.
    const std::string label = "Quarantine (files cannot run here): " + path;
    m_fileHashQuarantinePath->copy_label(label.c_str());
    m_fileHashQuarantinePath->tooltip("Click to open this folder in Explorer");
    m_fileHashQuarantinePath->when(FL_WHEN_RELEASE);
    m_fileHashQuarantinePath->callback(onQuarantinePathClicked, this);
    if (m_openQuarantineButton) m_openQuarantineButton->activate();
    m_fileHashQuarantinePath->show();
    m_fileHashQuarantinePath->redraw();
}

void AddTorrentDialog::onQuarantinePathClicked(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->openQuarantineFolder();
}

void AddTorrentDialog::openQuarantineFolder() {
    if (m_fileHashQuarantineDir.empty()) return;
    std::error_code ec;
    const std::filesystem::path extracted =
        std::filesystem::path(m_fileHashQuarantineDir) / "extracted";
    // When the archive was read in place, open its extraction folder: that
    // is the content the user asked about.
    const std::filesystem::path& target =
        std::filesystem::is_directory(extracted, ec)
            ? extracted
            : std::filesystem::path(m_fileHashQuarantineDir);
    if (!std::filesystem::is_directory(target, ec)) return;
    SystemUtils::openFolder(target.string());
}

void AddTorrentDialog::clearHashProgress() {
    // Only the bar goes. The quarantine path stays while the kept file exists:
    // it is the one thing the user needs to find (or upload) that file.
    if (m_fileHashProgress) {
        m_fileHashProgress->value(0);
        m_fileHashProgress->copy_label("");
        m_fileHashProgress->hide();
    }
}
