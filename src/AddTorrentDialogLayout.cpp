#include "AddTorrentDialog.h"
#include "AddTorrentDialogHash.h"
#include "AddTorrentDialogReputation.h"
#include "AssetLoader.h"
#include "SecurityBadge.h"
#include "SecurityKeys.h"
#include "SecurityReputation.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <cstring>
#include <cstdlib>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_File_Chooser.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Progress.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

namespace {

// The green dot that sits at the right end of the magnet field. Drawn rather
// than imaged, so it needs no asset and no theme lookup.
class OriginDot : public Fl_Box {
public:
    OriginDot(int X, int Y, int W, int H)
        : Fl_Box(X, Y, W, H) {
        box(FL_NO_BOX);
    }
    void draw() override {
        fl_color(fl_rgb_color(64, 184, 80));
        fl_pie(x() + 1, y() + 1, w() - 2, h() - 2, 0.0, 6.28318530718);
    }
};

// A progress bar that says what it is doing. Fl_Progress draws an empty box
// and a filled box and nothing else; at this size that reads as a stray
// rectangle and never explains a bar that stays at zero while the swarm is
// being found. This one draws the phase and the percentage over the fill.
class QuarantineProgress : public Fl_Progress {
public:
    QuarantineProgress(int X, int Y, int W, int H)
        : Fl_Progress(X, Y, W, H) {
        box(FL_NO_BOX);
        selection_color(fl_rgb_color(214, 150, 40));
    }

    void draw() override {
        const bool dark = SecurityBadge::darkBackground();
        fl_color(dark ? fl_rgb_color(56, 56, 56) : fl_rgb_color(226, 226, 226));
        fl_rectf(x(), y(), w(), h());

        const double span = maximum() - minimum();
        double fraction = span > 0 ? (value() - minimum()) / span : 0.0;
        if (fraction < 0) fraction = 0;
        if (fraction > 1) fraction = 1;
        const int filled = static_cast<int>(w() * fraction);
        if (filled > 0) {
            fl_color(selection_color());
            fl_rectf(x(), y(), filled, h());
        }

        fl_color(dark ? fl_rgb_color(100, 100, 100)
                      : fl_rgb_color(170, 170, 170));
        fl_rect(x(), y(), w(), h());

        // The text crosses two backgrounds, so it is drawn twice, each time
        // clipped to the half it sits on. One colour for both would be
        // unreadable on the amber fill or on the dark trough.
        const char* text = label() ? label() : "";
        fl_font(FL_HELVETICA, 10);
        if (filled < w()) {
            fl_push_clip(x() + filled, y(), w() - filled, h());
            fl_color(dark ? FL_WHITE : fl_rgb_color(55, 55, 55));
            fl_draw(text, x() + 4, y(), w() - 8, h(), FL_ALIGN_CENTER);
            fl_pop_clip();
        }
        if (filled > 0) {
            fl_push_clip(x(), y(), filled, h());
            fl_color(fl_rgb_color(30, 30, 30));
            fl_draw(text, x() + 4, y(), w() - 8, h(), FL_ALIGN_CENTER);
            fl_pop_clip();
        }
    }
};

// The dialog's vertical plan. Every row is written down once and the next one
// starts below the previous one's height, which is what keeps two labels from
// being drawn on top of each other - the failure a hand-placed offset makes
// silently. The security panel has its own block below.
constexpr int kLeft = 20;
constexpr int kFieldWidth = 370;
constexpr int kBrowseX = 400;
constexpr int kBrowseWidth = 100;
constexpr int kContentWidth = 480; // dialog width minus both margins

constexpr int kFileLabelY = 16;
constexpr int kFileInputY = 38;
constexpr int kMagnetLabelY = 76;
constexpr int kMagnetInputY = 98;
constexpr int kSaveLabelY = 136;
constexpr int kSaveInputY = 158;
// The OS's answer for the save folder, then whether it is the sealed one.
constexpr int kSaveInfoY = 190;
constexpr int kSaveProtectionY = 212;
constexpr int kOptionsY = 242;
constexpr int kFilesLabelY = 272;
constexpr int kBrowserY = 294;
constexpr int kBrowserHeight = 150;

constexpr int kPanelTop = 454;
constexpr int kPanelHeight = 358;
// Inside the panel, measured from its top edge.
constexpr int kShieldOffset = 10;
constexpr int kSummaryOffset = 8;
constexpr int kDetailOffset = 36;
constexpr int kDetailHeight = 48;
constexpr int kHintOffset = 88;
constexpr int kButtonsOffset = 106;
constexpr int kCheckHashOffset = 138;
constexpr int kUploadOffset = 170;
constexpr int kAutoUploadOffset = 202;
constexpr int kReputationOffset = 228;
// The line plus the hash small print can wrap to five lines at this width.
// The height is what stops the last of them from being drawn over the rows
// below when FLTK wraps text past its box.
constexpr int kReputationHeight = 60;
constexpr int kQuarantineOffset = 290;
constexpr int kQuarantinePermissionsOffset = 318;
constexpr int kProgressOffset = 338;

constexpr int kArchiveTop = 816;
constexpr int kArchiveHeight = 76;
constexpr int kButtonsTop = 920;

} // namespace

void AddTorrentDialog::createUI() {
    int y = kFileLabelY;

    Fl_Box* fileLabel = new Fl_Box(kLeft, y, 100, 20, "Torrent File:");
    fileLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_filePathInput = new Fl_Input(kLeft, kFileInputY, kFieldWidth, 28);
    m_browseFile =
        new Fl_Button(kBrowseX, kFileInputY, kBrowseWidth, 28, "Browse...");
    m_browseFile->callback(onBrowseFile, this);

    Fl_Box* magnetLabel =
        new Fl_Box(kLeft, kMagnetLabelY, 100, 20, "Magnet Link:");
    magnetLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_magnetInput = new Fl_Input(kLeft, kMagnetInputY, kContentWidth, 28);
    m_magnetInput->tooltip("Paste magnet link here (magnet:?xt=...)");
    // Marks the magnet field while this import is the one going through it.
    m_magnetOriginDot =
        new OriginDot(kLeft + kContentWidth - 18, kMagnetInputY + 8, 12, 12);
    m_magnetOriginDot->hide();
    // FL_WHEN_CHANGED so the dot follows what is actually in the field while
    // the user types or pastes, instead of only on release.
    m_magnetInput->when(FL_WHEN_CHANGED);
    m_magnetInput->callback(onMagnetFieldChanged, this);

    Fl_Box* saveLabel = new Fl_Box(kLeft, kSaveLabelY, 100, 20, "Save to:");
    saveLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_savePathInput = new Fl_Input(kLeft, kSaveInputY, kFieldWidth, 28);
    m_savePathInput->when(FL_WHEN_CHANGED);
    m_savePathInput->callback(onSavePathChanged, this);
    m_savePathInput->tooltip(
        "Where this torrent is saved. It starts in the protected folder when "
        "one is enabled, and can be changed for this download only.");
    m_browseSavePath =
        new Fl_Button(kBrowseX, kSaveInputY, kBrowseWidth, 28, "Browse...");
    m_browseSavePath->callback(onBrowseSavePath, this);

    // What the operating system says the folder in the field allows, and
    // whether it is the sealed one. Updated as the path changes: the point is
    // to see, before the download starts, whether a program saved here could
    // run afterwards.
    m_savePathPermissions = new Fl_Box(kLeft, kSaveInfoY, kContentWidth, 20);
    m_savePathPermissions->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_savePathPermissions->labelsize(11);

    m_savePathProtection =
        new Fl_Box(kLeft, kSaveProtectionY, kContentWidth, 20);
    m_savePathProtection->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_savePathProtection->labelsize(11);

    m_startImmediately = new Fl_Check_Button(kLeft, kOptionsY, 210, 24,
                                             "Start download immediately");
    m_startImmediately->value(1);
    m_startImmediately->tooltip(
        "Uncheck to add the torrent paused. Resume it later to put it in the "
        "queue with the priority chosen here.");

    Fl_Box* priorityLabel = new Fl_Box(240, kOptionsY, 70, 24, "Priority:");
    priorityLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_priorityChoice = new Fl_Choice(312, kOptionsY, 100, 24);
    m_priorityChoice->add("Normal");
    m_priorityChoice->add("High");
    m_priorityChoice->add("Low");
    m_priorityChoice->value(0); // Normal

    // Only visible when the file list was capped: the rest of the rows are
    // added on request, because adding a hundred thousand rows is what made
    // the dialog freeze.
    m_showAllFiles = new Fl_Button(420, kOptionsY, 80, 24, "Show all");
    m_showAllFiles->callback(onShowAllFiles, this);
    m_showAllFiles->tooltip(
        "Adds the remaining file rows to the list. They are already selected "
        "for download; this only lets you see and uncheck them.");
    m_showAllFiles->hide();

    m_filesLabel = new Fl_Box(kLeft, kFilesLabelY, kContentWidth, 20,
                              "Files to download (uncheck to skip):");
    m_filesLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_fileBrowser = new SecurityFileBrowser(kLeft, kBrowserY, kContentWidth,
                                            kBrowserHeight);
    m_fileBrowser->textsize(12);
    m_fileBrowser->when(FL_WHEN_CHANGED);
    m_fileBrowser->callback(onFileSelectionChanged, this);

    m_securityPanel = new Fl_Box(kLeft, kPanelTop, kContentWidth, kPanelHeight);
    m_securityPanel->box(FL_THIN_DOWN_BOX);
    m_securityPanel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_securityShield =
        new SecurityShieldBox(kLeft + 10, kPanelTop + kShieldOffset, 20, 20);
    m_securityShield->setRisk(RiskLevel::Unknown,
                              "No file list is available yet.");
    // The shield is the only thing that starts a reputation lookup.
    m_securityShield->onClick([this]() { checkReputation(); });

    // One line, clipped on purpose: the full sentence belongs to the detail
    // box below, which wraps. Giving both of them the same text was what made
    // them overlap.
    m_securitySummary =
        new Fl_Box(kLeft + 36, kPanelTop + kSummaryOffset, 440, 24);
    // CLIP, not just a shorter string: FLTK draws a box label past its own
    // right edge when it does not fit, and a long summary would run into the
    // panel border. The full sentence stays in the tooltip.
    m_securitySummary->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    m_securitySummary->labelfont(FL_HELVETICA_BOLD);
    m_securitySummary->labelsize(12);

    m_securityDetail =
        new Fl_Box(kLeft + 10, kPanelTop + kDetailOffset, 460, kDetailHeight);
    m_securityDetail->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP |
                            FL_ALIGN_CLIP);
    m_securityDetail->labelsize(11);

    m_securityHint = new Fl_Box(kLeft + 10, kPanelTop + kHintOffset, 460, 15,
                                "Metadata only. No file contents were read.");
    m_securityHint->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    m_securityHint->labelsize(10);
    m_securityHint->labelcolor(fl_rgb_color(140, 140, 140));

    m_selectNonExecutables =
        new Fl_Button(kLeft + 10, kPanelTop + kButtonsOffset, 215, 26,
                      "Select only non-executables");
    m_selectNonExecutables->callback(onSelectNonExecutables, this);
    m_selectNonExecutables->tooltip(
        "Uncheck files that run code: executables, scripts, shortcuts and "
        "macros");

    // Second explicit check: read a RAR/ZIP's index without downloading the
    // archive. Disabled until there is an archive in the selection.
    m_checkArchive = new Fl_Button(kLeft + 245, kPanelTop + kButtonsOffset, 235,
                                   26, "Check archive");
    m_checkArchive->callback(onCheckArchive, this);
    m_checkArchive->tooltip(
        "Reads only the archive index (first and last piece for ZIP/RAR5, a "
        "bounded header walk for older RAR) to list what is inside. The "
        "highlighted .zip/.rar is used; it does not need to be checked for "
        "download.");
    m_checkArchive->deactivate();

    // Third explicit check: download one file's pieces into a folder where it
    // cannot run, then hash them. The file is kept there so the optional
    // upload has something to send, and the whole folder is deleted when this
    // dialog closes.
    m_calculateHashButton = new Fl_Button(kLeft + 10, kPanelTop + kUploadOffset,
                                          215, 26, "Download to quarantine");
    m_calculateHashButton->callback(onCalculateHash, this);
    m_calculateHashButton->tooltip(
        "Downloads only the pieces that cover the highlighted file into a "
        "temporary folder where it cannot execute, computes its SHA-256, and "
        "for a RAR/ZIP extracts and hashes the executables inside. The file "
        "is kept until this window closes; nothing is run, no provider is "
        "asked, and no file is uploaded unless you ask.");
    m_calculateHashButton->deactivate();

    // Hash-only lookup: the third explicit way to ask a provider, between
    // downloading a file's pieces and sending the file itself. It never
    // downloads and never uploads a file, so it is enabled whenever a hash
    // check is possible; with no hash it prints the exact no-hash sentence.
    m_checkHashButton = new Fl_Button(kLeft + 10, kPanelTop + kCheckHashOffset,
                                      460, 26, "Check hash only");
    m_checkHashButton->callback(onCheckHashOnly, this);
    m_checkHashButton->tooltip(
        "Asks VirusTotal and MalwareBazaar about the SHA-256 already in the "
        "torrent metadata or computed by a quarantine download. Sends only "
        "the hash, never the file, and downloads nothing.");

    // Carries the provider's own mark, like the "Get free key" button in the
    // Security window: the same PNG at a size that fits a 26 px row, next to
    // the label rather than above it. The label keeps its full wording, so it
    // is one size down to leave room for both inside the panel.
    m_uploadButton = new Fl_Button(kLeft + 245, kPanelTop + kUploadOffset, 155,
                                   26, "Upload to VirusTotal");
    m_uploadButton->callback(onUpload, this);
    m_uploadButton->labelsize(11);
    m_uploadLogo = AssetLoader::load("virustotal.png", 16);
    if (m_uploadLogo) {
        m_uploadButton->image(m_uploadLogo);
        m_uploadButton->align(FL_ALIGN_IMAGE_NEXT_TO_TEXT);
    }
    m_uploadButton->tooltip(
        "Sends the quarantined file itself to VirusTotal, waits up to two "
        "minutes for the analysis, and shows what it found. Needs an API key, "
        "and is always a click.");
    m_uploadButton->deactivate();

    // The report page is public: this only opens the browser on it. It is
    // enabled as soon as the dialog knows a whole-file SHA-256, whatever the
    // lookup found.
    m_openReportButton = new Fl_Button(kLeft + 407, kPanelTop + kUploadOffset,
                                       73, 26, "Ver informe");
    m_openReportButton->labelsize(11);
    m_openReportButton->callback(onOpenReport, this);
    m_openReportButton->deactivate();

    m_autoUpload = new Fl_Check_Button(
        kLeft + 10, kPanelTop + kAutoUploadOffset, 460, 22,
        "Upload each quarantined file to VirusTotal automatically (optional)");
    m_autoUpload->labelsize(11);
    m_autoUpload->callback(onAutoUploadChanged, this);
    m_autoUpload->tooltip(
        "Off by default. Checking it asks once, then each successful "
        "quarantine download is sent to VirusTotal without another click.");

    // Reputation and the hash small print live below the buttons: it is a
    // second, explicit step, and it says why it cannot run when there is no
    // whole-file hash. It is a selectable text area with its own scrollbars,
    // so the user can select the green digest and copy it, and read a longer
    // result without it being clipped.
    m_reputationLabel = new ResultTextDisplay(
        kLeft + 10, kPanelTop + kReputationOffset, 460, kReputationHeight);
    m_reputationLabel->textsize(10);
    m_reputationLabel->buffer()->text(
        reputationLine(ReputationResult{}).c_str());

    // Where the quarantine file is, while it exists. Wraps so a long path never
    // runs off the window, and its own row so it never covers the reputation
    // line above it. The button beside it opens the folder in the file
    // explorer, so the user can explore the isolated files without anyone
    // extracting anything themselves.
    m_fileHashQuarantinePath =
        new Fl_Box(kLeft + 10, kPanelTop + kQuarantineOffset, 355, 26, "");
    m_fileHashQuarantinePath->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE |
                                    FL_ALIGN_WRAP | FL_ALIGN_CLIP);
    m_fileHashQuarantinePath->labelsize(10);
    m_fileHashQuarantinePath->labelcolor(fl_rgb_color(140, 140, 140));
    m_fileHashQuarantinePath->hide();

    m_fileHashQuarantinePermissions =
        new Fl_Box(kLeft + 10, kPanelTop + kQuarantinePermissionsOffset,
                   kContentWidth - 10, 18, "");
    m_fileHashQuarantinePermissions->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_fileHashQuarantinePermissions->labelsize(11);
    m_fileHashQuarantinePermissions->hide();

    m_openQuarantineButton = new Fl_Button(
        kLeft + 385, kPanelTop + kQuarantineOffset, 100, 26, "Abrir carpeta");
    m_openQuarantineButton->callback(onOpenQuarantineButton, this);
    m_openQuarantineButton->tooltip(
        "Abre la carpeta de cuarentena en el explorador de archivos: la que "
        "se muestra en verde, sin permisos de ejecución");
    m_openQuarantineButton->deactivate();

    m_fileHashProgress = new QuarantineProgress(
        kLeft + 10, kPanelTop + kProgressOffset, 460, 14);
    m_fileHashProgress->minimum(0);
    m_fileHashProgress->maximum(100);
    m_fileHashProgress->value(0);
    m_fileHashProgress->hide();

    // What the last check listed, under the panel. Its place is reserved at a
    // fixed offset: appearing must never push the buttons off the window.
    m_archiveBrowser =
        new Fl_Hold_Browser(kLeft, kArchiveTop, kContentWidth, kArchiveHeight);
    m_archiveBrowser->textsize(11);
    m_archiveBrowser->hide();
}

void AddTorrentDialog::createButtons() {
    m_okButton = new Fl_Button(kLeft + 300, kButtonsTop, 90, 30, "OK");
    m_okButton->callback(onOK, this);

    m_cancelButton = new Fl_Button(kLeft + 400, kButtonsTop, 90, 30, "Cancel");
    m_cancelButton->callback(onCancel, this);
}

void AddTorrentDialog::onAutoUploadChanged(Fl_Widget* w, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    auto* check = static_cast<Fl_Check_Button*>(w);
    if (!check) return;

    if (check->value() != 0) {
        std::string key;
        if (!SecurityKeys::load(SecurityKeys::Provider::VirusTotal, key)) {
            fl_alert("Add a VirusTotal API key first: open Security from the "
                     "toolbar.");
            check->value(0);
        } else {
            // The checkbox is the opt-in for this dialog; every file is still
            // named and confirmed when it actually leaves the machine.
            const int choice = fl_choice(
                "VirusTotal will receive each quarantined file itself, not "
                "only its hash.\n\nAllow that in this window? Each file is "
                "still named and confirmed when it is sent.",
                "Cancel", "Allow uploads", nullptr);
            if (choice != 1) check->value(0);
        }
    }

    // The consent belongs to this dialog only: a later run must start with
    // the box off, and must never inherit permission to send a file.
    if (dlg) dlg->updateSecurityPanel();
}

void AddTorrentDialog::onCheckHashOnly(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->checkReputation();
}

void AddTorrentDialog::onUpload(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg && dlg->m_reputationHelper) {
        dlg->m_reputationHelper->uploadQuarantinedFile();
    }
}

void AddTorrentDialog::onOpenReport(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->openVirusTotalReport();
}

void AddTorrentDialog::onOpenQuarantineButton(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->openQuarantineFolder();
}

// Ctrl+C on the result text: copies the selection to the clipboard. With no
// selection it copies the whole text, because what the user is after there is
// the digest the first line carries.
void ResultTextDisplay::copySelection() {
    if (!buffer()) return;
    char* selected = buffer()->selection_text();
    if (selected && *selected) {
        Fl::copy(selected, static_cast<int>(std::strlen(selected)), 1);
        free(selected);
        return;
    }
    free(selected);
    char* all = buffer()->text();
    if (all) {
        Fl::copy(all, static_cast<int>(std::strlen(all)), 1);
        free(all);
    }
}

int ResultTextDisplay::handle(int event) {
    if (event == FL_KEYDOWN) {
        const int key = Fl::event_key();
        if ((key == 'c' || key == 'C') &&
            (Fl::event_state(FL_CTRL) || Fl::event_state(FL_META))) {
            copySelection();
            return 1;
        }
    }
    return Fl_Text_Display::handle(event);
}
