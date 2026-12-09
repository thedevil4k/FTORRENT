#include "AddTorrentDialog.h"
#include "AddTorrentDialogHash.h"
#include "Format.h"
#include "SecurityAnalyzer.h"
#include "SecurityBadge.h"

#include <algorithm>
#include <string>
#include <vector>

// The file-list half of Add Torrent: filling the browser, deciding which rows
// are selected and turning the selection into the priorities the engine gets.
// Kept out of AddTorrentDialog.cpp so that file stays under the source-size
// limit; the class and its header are still one.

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
        // One assessment per row: the label and the browser style both read
        // this answer instead of each computing it again.
        const FileAssessment assessment = SecurityAnalyzer::assessFile(file);
        m_fileBrowser->addFile(fileRowLabel(file, assessment), file, assessment,
                               true); // checked
    }
    m_totalFileCount =
        std::max(totalFileCount, static_cast<int>(m_files.size()));
    updateSecurityPanel();
    m_fileBrowser->redraw();
}

std::string
AddTorrentDialog::fileRowLabel(const TorrentFileEntry& file,
                               const FileAssessment& assessment) const {
    std::string label = SecurityBadge::displayText(file.path);
    label += " (";
    label += Format::bytes(file.size);
    label += ")";

    const std::vector<std::string>& tags = assessment.tags;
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
