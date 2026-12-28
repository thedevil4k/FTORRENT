#include "SecurityDialog.h"
#include "AssetLoader.h"
#include "SecurityKeys.h"
#include "SystemUtils.h"
#include "PathUtils.h"
#include "ProtectedDownload.h"
#include "ElevatedSeal.h"
#include "SettingsManager.h"

#include <FL/Fl.H>
#include <FL/fl_ask.H>

#include <filesystem>
#include <string>

SecurityDialog::SecurityDialog()
    : Fl_Window(560, 668, "Security") {
    createUI();
    end();
    set_modal();
    loadKeys();
    loadProtectedFolder();
}

SecurityDialog::~SecurityDialog() {
    delete m_virusTotalLogo;
    delete m_bazaarLogo;
    delete m_virusTotalButtonLogo;
    delete m_bazaarButtonLogo;
}

void SecurityDialog::createUI() {
    m_body = new Fl_Group(0, 0, 560, 620);
    m_body->begin();

    Fl_Box* heading = new Fl_Box(20, 16, 520, 24, "Reputation providers");
    heading->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    heading->labelfont(FL_HELVETICA_BOLD);

    Fl_Box* why = new Fl_Box(
        20, 42, 520, 36,
        "A shield click asks these providers about a file's SHA-256, and only "
        "after the click. The hash is 64 characters; no file is sent by a "
        "lookup.");
    why->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    why->labelsize(11);

    // Provider logos: the same PNGs the providers use, loaded from assets/ at
    // a size that fits the section header and the free-key button. If the
    // asset is missing both fall back to the text-only window.
    constexpr int kLogoSize = 24;
    constexpr int kButtonLogoSize = 18;
    m_virusTotalLogo = AssetLoader::load("virustotal.png", kLogoSize);
    m_bazaarLogo = AssetLoader::load("malware_bazaar.png", kLogoSize);
    m_virusTotalButtonLogo =
        AssetLoader::load("virustotal.png", kButtonLogoSize);
    m_bazaarButtonLogo =
        AssetLoader::load("malware_bazaar.png", kButtonLogoSize);
    if (m_virusTotalLogo) {
        Fl_Box* logo = new Fl_Box(20, 82, kLogoSize, kLogoSize);
        logo->box(FL_NO_BOX);
        logo->image(m_virusTotalLogo);
        logo->tooltip("VirusTotal");
    }

    Fl_Box* vtLabel = new Fl_Box(52, 84, 300, 22, "VirusTotal API key:");
    vtLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    vtLabel->labelfont(FL_HELVETICA_BOLD);

    m_virusTotalKey = new Fl_Secret_Input(20, 108, 380, 28);
    m_virusTotalKey->tooltip(
        "A free VirusTotal API key. Used only when you click a shield or ask "
        "to upload a quarantined file.");

    m_getVirusTotalKey = new Fl_Button(405, 108, 135, 28, "Get free key");
    m_getVirusTotalKey->callback(onGetVirusTotalKey, this);
    if (m_virusTotalButtonLogo) {
        m_getVirusTotalKey->image(m_virusTotalButtonLogo);
        m_getVirusTotalKey->align(FL_ALIGN_IMAGE_NEXT_TO_TEXT);
        m_getVirusTotalKey->labelsize(11);
    }
    m_getVirusTotalKey->tooltip(
        "Opens virustotal.com to create a free account and copy your own API "
        "key. FTorrent never ships or shares a key.");

    m_saveVirusTotalKey = new Fl_Button(20, 142, 110, 26, "Save key");
    m_saveVirusTotalKey->callback(onSaveVirusTotalKey, this);

    m_clearVirusTotalKey = new Fl_Button(140, 142, 120, 26, "Remove key");
    m_clearVirusTotalKey->callback(onClearVirusTotalKey, this);

    if (m_bazaarLogo) {
        Fl_Box* logo = new Fl_Box(20, 176, kLogoSize, kLogoSize);
        logo->box(FL_NO_BOX);
        logo->image(m_bazaarLogo);
        logo->tooltip("MalwareBazaar");
    }

    Fl_Box* bazaarLabel =
        new Fl_Box(52, 178, 300, 22, "MalwareBazaar Auth-Key:");
    bazaarLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    bazaarLabel->labelfont(FL_HELVETICA_BOLD);

    m_malwareBazaarKey = new Fl_Secret_Input(20, 202, 380, 28);
    m_malwareBazaarKey->tooltip(
        "The abuse.ch Auth-Key. MalwareBazaar answers HTTP 401 without one.");

    m_getBazaarKey = new Fl_Button(405, 202, 135, 28, "Get free key");
    m_getBazaarKey->callback(onGetBazaarKey, this);
    if (m_bazaarButtonLogo) {
        m_getBazaarKey->image(m_bazaarButtonLogo);
        m_getBazaarKey->align(FL_ALIGN_IMAGE_NEXT_TO_TEXT);
        m_getBazaarKey->labelsize(11);
    }
    m_getBazaarKey->tooltip(
        "Opens auth.abuse.ch to create the free Auth-Key MalwareBazaar asks "
        "for. FTorrent never ships or shares a key.");

    m_saveBazaarKey = new Fl_Button(20, 236, 110, 26, "Save key");
    m_saveBazaarKey->callback(onSaveBazaarKey, this);

    m_clearBazaarKey = new Fl_Button(140, 236, 120, 26, "Remove key");
    m_clearBazaarKey->callback(onClearBazaarKey, this);

    m_keyStatus = new Fl_Box(20, 270, 520, 40);
    m_keyStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_keyStatus->labelsize(11);

    // Where the keys are kept, spelled out: the mechanism first, then the
    // exact file each provider reads. Fl_Output is read-only but selectable,
    // so a path longer than the field can be scrolled and copied, and a user
    // can find or delete a key without guessing at the folder name.
    Fl_Box* storageNote = new Fl_Box(20, 312, 520, 32);
    storageNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    storageNote->labelsize(11);
    storageNote->labelcolor(fl_rgb_color(110, 110, 110));
    storageNote->copy_label(SecurityKeys::storageDescription().c_str());

    Fl_Box* vtPathLabel = new Fl_Box(20, 348, 145, 24, "VirusTotal key file:");
    vtPathLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    vtPathLabel->labelsize(11);
    m_virusTotalPath = new Fl_Output(170, 348, 370, 24);
    m_virusTotalPath->labelsize(10);
    m_virusTotalPath->tooltip(
        "Select the path and press Ctrl+C to copy it. Keep the file private: "
        "it is what the provider key lives in.");

    Fl_Box* bazaarPathLabel =
        new Fl_Box(20, 376, 145, 24, "MalwareBazaar key file:");
    bazaarPathLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    bazaarPathLabel->labelsize(11);
    m_bazaarPath = new Fl_Output(170, 376, 370, 24);
    m_bazaarPath->labelsize(10);
    m_bazaarPath->tooltip(
        "Select the path and press Ctrl+C to copy it. Keep the file private: "
        "it is what the provider key lives in.");

    m_uploadNote = new Fl_Box(20, 408, 520, 52);
    m_uploadNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_uploadNote->labelsize(11);
    m_uploadNote->labelcolor(fl_rgb_color(150, 110, 0));
    m_uploadNote->copy_label(
        "Optional: after a file is downloaded to quarantine (a temporary "
        "folder where it cannot run), it can be uploaded to VirusTotal. That "
        "sends the file itself, so it is off by default and each upload needs "
        "a click or the checkbox beside the file.");

    // The folder every torrent lands in unless Add Torrent picks another one
    // for that download. The checkbox only decides whether it is used; the
    // button is what creates it and applies the deny-execute rule.
    m_useProtectedDownload = new Fl_Check_Button(
        20, 466, 520, 24, "Use a protected download folder for every torrent");
    m_useProtectedDownload->callback(onToggleProtectedFolder, this);
    m_useProtectedDownload->tooltip(
        "Every torrent is saved here by default. The files in this folder are "
        "denied execute permission; copy one somewhere else to run it. Add "
        "Torrent can still pick another folder for one download.");

    m_protectedNote = new Fl_Box(20, 492, 520, 32);
    m_protectedNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_protectedNote->labelsize(11);

    m_protectedPath = new Fl_Input(20, 528, 280, 26);
    m_protectedPath->tooltip(
        "The folder that receives every torrent by default. It must be new or "
        "empty when first protected.");

    m_chooseProtectedFolder = new Fl_Button(305, 528, 90, 26, "Choose...");
    m_chooseProtectedFolder->callback(onChooseProtectedFolder, this);
    m_chooseProtectedFolder->tooltip(
        "Pick an existing empty folder; a new path can also be typed above.");

    m_createProtectedFolder =
        new Fl_Button(400, 528, 140, 26, "Create and protect");
    m_createProtectedFolder->callback(onCreateProtectedFolder, this);
    m_createProtectedFolder->tooltip(
        "Creates the folder if needed and denies execution on every file "
        "inside. Only a new or empty folder is accepted.");

    // Optional elevation: the normal app stays unprivileged and only this one
    // command asks the OS for admin/root rights to protect a folder more
    // strongly (a SYSTEM-owned deny ACE on Windows, a noexec mount on Linux).
    m_elevationNote = new Fl_Box(20, 560, 520, 26);
    m_elevationNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_elevationNote->labelsize(11);
    m_elevationNote->labelcolor(fl_rgb_color(110, 110, 110));
#ifdef _WIN32
    m_elevationNote->copy_label(
        "Optional: seal as Administrator to also remove the standard user's "
        "right to undo the rule. Only a new or empty folder is accepted.");
#else
    m_elevationNote->copy_label(
        "Optional: mount as noexec with polkit, so files cannot run even if "
        "created with an execute bit. Requires a configured polkit policy.");
#endif

    m_elevateProtectedFolder =
        new Fl_Button(305, 588, 235, 26, "Protect as Administrator (optional)");
    m_elevateProtectedFolder->callback(onElevateProtectedFolder, this);
    m_elevateProtectedFolder->tooltip(
        "Runs one elevated helper to seal the chosen new or empty folder. "
        "FTorrent itself stays unprivileged.");

    m_body->end();

    m_closeButton = new Fl_Button(440, 628, 100, 30, "Close");
    m_closeButton->callback(onClose, this);
}

void SecurityDialog::loadKeys() {
    const auto fill = [](Fl_Input* field, SecurityKeys::Provider provider) {
        if (!field) return;
        std::string key;
        if (SecurityKeys::load(provider, key)) field->value(key.c_str());
        else field->value("");
    };
    fill(m_virusTotalKey, SecurityKeys::Provider::VirusTotal);
    fill(m_malwareBazaarKey, SecurityKeys::Provider::MalwareBazaar);

    // The path is the same before and after a key is saved: it names the file
    // the provider reads, not a value.
    const auto fillPath = [](Fl_Output* field,
                             SecurityKeys::Provider provider) {
        if (!field) return;
        field->value(SecurityKeys::storagePath(provider).c_str());
    };
    fillPath(m_virusTotalPath, SecurityKeys::Provider::VirusTotal);
    fillPath(m_bazaarPath, SecurityKeys::Provider::MalwareBazaar);

    refreshKeyStatus();
}

void SecurityDialog::refreshKeyStatus() {
    if (!m_keyStatus) return;
    const bool vt = SecurityKeys::exists(SecurityKeys::Provider::VirusTotal);
    const bool bazaar =
        SecurityKeys::exists(SecurityKeys::Provider::MalwareBazaar);

    std::string text = std::string("VirusTotal: ") +
                       (vt ? "key saved" : "no key") + "   |   " +
                       "MalwareBazaar: " + (bazaar ? "key saved" : "no key") +
                       "\n";
    if (vt && bazaar) {
        text += "A shield check asks both providers.";
    } else if (vt) {
        text += "MalwareBazaar is skipped until its Auth-Key is added.";
    } else if (bazaar) {
        text += "VirusTotal is skipped until its API key is added.";
    } else {
        text += "A shield check cannot ask either provider until one key is "
                "added; Get free key opens the page that issues it.";
    }

    if (SecurityKeys::exists(SecurityKeys::Provider::VirusTotal)) {
        m_uploadNote->labelcolor(fl_rgb_color(110, 110, 110));
    } else {
        m_uploadNote->labelcolor(fl_rgb_color(150, 110, 0));
    }

    m_keyStatus->copy_label(text.c_str());
    m_keyStatus->labelcolor(vt && bazaar ? FL_FOREGROUND_COLOR
                                         : fl_rgb_color(150, 110, 0));
}

void SecurityDialog::loadProtectedFolder() {
    auto& settings = SettingsManager::instance();
    const std::string folder = settings.getProtectedDownloadFolder();
    if (!folder.empty()) {
        m_protectedPath->value(folder.c_str());
    } else {
        // A path the user can accept with one click, beside the normal
        // downloads. It is new, so nothing already there is affected.
        std::string base = settings.getDefaultSavePath();
        while (!base.empty() && (base.back() == '/' || base.back() == '\\')) {
            base.pop_back();
        }
        const std::string suggested =
            base.empty() ? "FTorrent Downloads" : base + "/FTorrent Downloads";
        m_protectedPath->value(suggested.c_str());
    }
    m_useProtectedDownload->value(settings.getProtectedDownloadEnabled() ? 1
                                                                         : 0);
    refreshProtectedFolder();
}

void SecurityDialog::refreshProtectedFolder() {
    if (!m_protectedNote) return;
    auto& settings = SettingsManager::instance();
    const bool on = settings.getProtectedDownloadEnabled() &&
                    !settings.getProtectedDownloadFolder().empty();
    if (on) {
        std::string error;
        const std::string folder = settings.getProtectedDownloadFolder();
        // Asking for the preferred path checks the marker and the actual
        // per-file rule on disk, so the note never claims protection that was
        // removed by hand.
        const bool sealed =
            ProtectedDownload::defaultSavePath(error) == folder && error.empty();
        m_protectedNote->copy_label(
            sealed
                ? "On: torrents are saved here by default and files in it "
                  "cannot run. Copy a file elsewhere to run it; Add Torrent "
                  "can still pick another folder for one download."
                : ("On, but not sealed (" + error +
                   "). Press Create and protect to repair it.").c_str());
        m_protectedNote->labelcolor(sealed ? FL_FOREGROUND_COLOR
                                           : fl_rgb_color(200, 50, 50));
    } else {
        m_protectedNote->copy_label(
            "Off: torrents use the download path from Preferences. Create a "
            "new or empty folder to use a protected one instead.");
        m_protectedNote->labelcolor(fl_rgb_color(110, 110, 110));
    }
    m_protectedNote->redraw();
}

bool SecurityDialog::storeKey(SecurityKeys::Provider provider,
                              Fl_Input* field) {
    if (!field) return true;

    // A key pasted from a page or an email often carries spaces, tabs or a
    // line break. None of them are part of any key, so they are dropped.
    const std::string key =
        SecurityKeys::normalize(field->value() ? field->value() : "");
    if (key.empty()) return true;

    std::string error;
    if (!SecurityKeys::save(provider, key, error)) {
        fl_alert("The key could not be saved: %s", error.c_str());
        return false;
    }
    field->value(key.c_str());
    m_changed = true;
    return true;
}

void SecurityDialog::saveKeyFromField(SecurityKeys::Provider provider,
                                      Fl_Input* field) {
    if (!field) return;
    const std::string key =
        SecurityKeys::normalize(field->value() ? field->value() : "");
    if (key.empty()) {
        fl_alert("Paste the key first, or use Remove key.");
        return;
    }
    if (storeKey(provider, field)) refreshKeyStatus();
}

void SecurityDialog::clearKeyFor(SecurityKeys::Provider provider,
                                 Fl_Input* field) {
    SecurityKeys::remove(provider);
    if (field) field->value("");
    m_changed = true;
    refreshKeyStatus();
}

void SecurityDialog::onSaveVirusTotalKey(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (self) {
        self->saveKeyFromField(SecurityKeys::Provider::VirusTotal,
                               self->m_virusTotalKey);
    }
}

void SecurityDialog::onClearVirusTotalKey(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (self) {
        self->clearKeyFor(SecurityKeys::Provider::VirusTotal,
                          self->m_virusTotalKey);
    }
}

void SecurityDialog::onSaveBazaarKey(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (self) {
        self->saveKeyFromField(SecurityKeys::Provider::MalwareBazaar,
                               self->m_malwareBazaarKey);
    }
}

void SecurityDialog::onClearBazaarKey(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (self) {
        self->clearKeyFor(SecurityKeys::Provider::MalwareBazaar,
                          self->m_malwareBazaarKey);
    }
}

void SecurityDialog::onGetVirusTotalKey(Fl_Widget*, void*) {
    SystemUtils::openUrl("https://www.virustotal.com/gui/my-apikey");
}

void SecurityDialog::onGetBazaarKey(Fl_Widget*, void*) {
    SystemUtils::openUrl("https://auth.abuse.ch/");
}

void SecurityDialog::onToggleProtectedFolder(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (!self) return;

    auto& settings = SettingsManager::instance();
    if (self->m_useProtectedDownload->value() != 0) {
        if (settings.getProtectedDownloadFolder().empty()) {
            // Flipping the switch without a folder would promise a rule no
            // download could follow.
            self->m_useProtectedDownload->value(0);
            fl_alert("Create and protect a folder first, then it can be used "
                     "for every torrent.");
            return;
        }
        settings.setProtectedDownloadEnabled(true);
    } else {
        settings.setProtectedDownloadEnabled(false);
    }
    settings.save();
    self->refreshProtectedFolder();
}

void SecurityDialog::onChooseProtectedFolder(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (!self) return;
    const char* dir = PathUtils::showDirChooser(
        "Select the protected download folder", self->m_protectedPath->value());
    if (dir) self->m_protectedPath->value(dir);
}

void SecurityDialog::onCreateProtectedFolder(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (!self) return;

    auto& settings = SettingsManager::instance();
    const char* typed = self->m_protectedPath->value();
    const std::string requested = typed ? typed : "";
    const std::string stored = settings.getProtectedDownloadFolder();

    std::string path;
    std::string error;
    bool ok = false;
    if (!stored.empty() && ProtectedDownload::exists(stored) &&
        ProtectedDownload::samePath(requested, stored)) {
        // Repair is an explicit action on the folder this window already
        // stored. If it is populated and has no marker, it may hold the user's
        // own programs, so say what stripping execute permission would do.
        bool needsConfirmation = false;
        std::error_code ec;
#ifdef _WIN32
        const std::filesystem::path storedPath =
            std::filesystem::path(std::u8string(stored.begin(), stored.end()));
#else
        const std::filesystem::path storedPath = std::filesystem::path(stored);
#endif
        if (!std::filesystem::is_empty(storedPath, ec) &&
            !std::filesystem::is_regular_file(
                storedPath / ".ftorrent-protected", ec)) {
            const int choice = fl_choice(
                "This folder already contains files and has no protection "
                "marker.\n\nDenying execution here will stop those existing "
                "programs from running. Repair it anyway?",
                "Cancel", "Repair folder", nullptr);
            needsConfirmation = choice != 1;
        }
        if (needsConfirmation) return;
        ok = ProtectedDownload::reseal(stored, error);
        path = stored;
    } else {
        ok = ProtectedDownload::create(requested, path, error);
    }

    if (!ok) {
        fl_alert("The folder could not be protected:\n%s", error.c_str());
        return;
    }

    settings.setProtectedDownloadFolder(path);
    settings.setProtectedDownloadEnabled(true);
    settings.save();
    self->m_useProtectedDownload->value(1);
    self->m_protectedPath->value(path.c_str());
    self->refreshProtectedFolder();
}

void SecurityDialog::onElevateProtectedFolder(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (!self) return;
    const char* typed = self->m_protectedPath->value();
    const std::string requested = typed ? typed : "";
    std::string error;
    if (!ElevatedSeal::startForFolder(requested, error)) {
        fl_alert("The folder could not be protected with elevated rights:\n%s",
                 error.c_str());
        return;
    }
    auto& settings = SettingsManager::instance();
    settings.setProtectedDownloadFolder(requested);
    settings.setProtectedDownloadEnabled(true);
    settings.save();
    self->m_useProtectedDownload->value(1);
    self->m_changed = true;
    self->refreshProtectedFolder();
}

void SecurityDialog::onClose(Fl_Widget*, void* data) {
    auto* self = static_cast<SecurityDialog*>(data);
    if (self) self->hide();
}

bool SecurityDialog::show_modal() {
    m_changed = false;
    show();
    while (shown()) Fl::wait();
    return m_changed;
}
