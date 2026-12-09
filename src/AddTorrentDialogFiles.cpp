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
    m_fileSelected.clear();
    m_shownRows = 0;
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
    m_fileSelected.reserve(files.size());
    for (const TorrentFileEntry& file : files) {
        if (file.padFile) continue;
        m_files.push_back(file);
        m_fileSelected.push_back(1); // every file downloads unless unchecked
    }
    m_totalFileCount =
        std::max(totalFileCount, static_cast<int>(m_files.size()));

    // Only the first rows go into the browser. The model keeps the selection
    // for all of them, so a capped list still downloads every file and the
    // ones not shown can be reached with the button.
    m_shownRows = std::min<int>(FILE_ROW_CAP, static_cast<int>(m_files.size()));
    for (int row = 0; row < m_shownRows; ++row) {
        const TorrentFileEntry& file = m_files[static_cast<std::size_t>(row)];
        // One assessment per row: the label and the browser style both read
        // this answer instead of each computing it again.
        const FileAssessment assessment = SecurityAnalyzer::assessFile(file);
        m_fileBrowser->addFile(fileRowLabel(file, assessment), file, assessment,
                               m_fileSelected[static_cast<std::size_t>(row)] !=
                                   0);
    }

    if (m_filesLabel) {
        if (m_shownRows < static_cast<int>(m_files.size())) {
            const std::string label =
                "Files to download (showing " + std::to_string(m_shownRows) +
                " of " + std::to_string(m_files.size()) + ", all selected):";
            m_filesLabel->copy_label(label.c_str());
        } else {
            m_filesLabel->copy_label("Files to download (uncheck to skip):");
        }
        m_filesLabel->redraw();
    }
    if (m_showAllFiles) {
        if (m_shownRows < static_cast<int>(m_files.size()))
            m_showAllFiles->show();
        else m_showAllFiles->hide();
    }

    updateSecurityPanel();
    m_fileBrowser->redraw();
}

void AddTorrentDialog::ensureAllFileRows() {
    if (!m_fileBrowser) return;
    for (int row = m_shownRows; row < static_cast<int>(m_files.size()); ++row) {
        const TorrentFileEntry& file = m_files[static_cast<std::size_t>(row)];
        const FileAssessment assessment = SecurityAnalyzer::assessFile(file);
        m_fileBrowser->addFile(fileRowLabel(file, assessment), file, assessment,
                               m_fileSelected[static_cast<std::size_t>(row)] !=
                                   0);
    }
    m_shownRows = static_cast<int>(m_files.size());
    if (m_filesLabel) {
        m_filesLabel->copy_label("Files to download (uncheck to skip):");
        m_filesLabel->redraw();
    }
    if (m_showAllFiles) m_showAllFiles->hide();
    m_fileBrowser->redraw();
}

bool AddTorrentDialog::isFileSelected(int row) const {
    if (row < 0 || row >= static_cast<int>(m_fileSelected.size())) return false;
    return m_fileSelected[static_cast<std::size_t>(row)] != 0;
}

void AddTorrentDialog::onShowAllFiles(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->ensureAllFileRows();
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
    selected.reserve(m_files.size());
    for (std::size_t row = 0; row < m_files.size(); ++row) {
        if (isFileSelected(static_cast<int>(row)))
            selected.push_back(m_files[row]);
    }
    return selected;
}

void AddTorrentDialog::onFileSelectionChanged(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (!dlg || !dlg->m_fileBrowser) return;

    // The browser is the view of the first rows; copy its state back into the
    // model. Reading every shown row (rather than the selected one) keeps this
    // working for programmatic changes too.
    for (int row = 0; row < dlg->m_shownRows; ++row) {
        dlg->m_fileSelected[static_cast<std::size_t>(row)] =
            dlg->m_fileBrowser->checked(row + 1) ? 1 : 0;
    }
    dlg->updateSecurityPanel();
}

void AddTorrentDialog::onSelectNonExecutables(Fl_Widget*, void* data) {
    AddTorrentDialog* dlg = static_cast<AddTorrentDialog*>(data);
    if (!dlg || !dlg->m_fileBrowser) return;

    // Archives and disk images stay checked: they are containers, not code,
    // and dropping them would silently lose the content the user asked for.
    for (int row = 0; row < static_cast<int>(dlg->m_files.size()); ++row) {
        const bool runnable = SecurityAnalyzer::isRunnable(
            dlg->m_files[static_cast<std::size_t>(row)]);
        const int wanted = runnable ? 0 : 1;
        dlg->m_fileSelected[static_cast<std::size_t>(row)] =
            static_cast<char>(wanted);
        if (row < dlg->m_shownRows) {
            dlg->m_fileBrowser->checked(row + 1, wanted);
        }
    }
    dlg->m_fileBrowser->redraw();
    dlg->updateSecurityPanel();
}
