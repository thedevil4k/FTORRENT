#include "SecurityDialog.h"
#include "SecurityKeys.h"
#include "SystemUtils.h"

#include <FL/Fl.H>
#include <FL/fl_ask.H>

#include <string>

SecurityDialog::SecurityDialog()
    : Fl_Window(560, 520, "Security") {
    createUI();
    end();
    set_modal();
    loadKeys();
}

SecurityDialog::~SecurityDialog() = default;

void SecurityDialog::createUI() {
    m_body = new Fl_Group(0, 0, 560, 470);
    m_body->begin();

    Fl_Box* heading =
        new Fl_Box(20, 16, 520, 24, "Reputation providers");
    heading->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    heading->labelfont(FL_HELVETICA_BOLD);

    Fl_Box* why = new Fl_Box(
        20, 42, 520, 36,
        "A shield click asks these providers about a file's SHA-256, and only "
        "after the click. The hash is 64 characters; no file is sent by a "
        "lookup.");
    why->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    why->labelsize(11);

    Fl_Box* vtLabel = new Fl_Box(20, 86, 220, 22, "VirusTotal API key:");
    vtLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_virusTotalKey = new Fl_Secret_Input(20, 108, 390, 28);
    m_virusTotalKey->tooltip(
        "A free VirusTotal API key. Used only when you click a shield or ask "
        "to upload a quarantined file.");

    m_getVirusTotalKey = new Fl_Button(420, 108, 120, 28, "Get free key");
    m_getVirusTotalKey->callback(onGetVirusTotalKey, this);
    m_getVirusTotalKey->tooltip(
        "Opens virustotal.com to create a free account and copy your own API "
        "key. FTorrent never ships or shares a key.");

    m_saveVirusTotalKey = new Fl_Button(20, 142, 110, 26, "Save key");
    m_saveVirusTotalKey->callback(onSaveVirusTotalKey, this);

    m_clearVirusTotalKey = new Fl_Button(140, 142, 120, 26, "Remove key");
    m_clearVirusTotalKey->callback(onClearVirusTotalKey, this);

    Fl_Box* bazaarLabel =
        new Fl_Box(20, 180, 260, 22, "MalwareBazaar Auth-Key:");
    bazaarLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_malwareBazaarKey = new Fl_Secret_Input(20, 202, 390, 28);
    m_malwareBazaarKey->tooltip(
        "The abuse.ch Auth-Key. MalwareBazaar answers HTTP 401 without one.");

    m_getBazaarKey = new Fl_Button(420, 202, 120, 28, "Get free key");
    m_getBazaarKey->callback(onGetBazaarKey, this);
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

    Fl_Box* vtPathLabel =
        new Fl_Box(20, 348, 145, 24, "VirusTotal key file:");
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

    m_body->end();

    m_closeButton = new Fl_Button(440, 480, 100, 30, "Close");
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
    const auto fillPath = [](Fl_Output* field, SecurityKeys::Provider provider) {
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
