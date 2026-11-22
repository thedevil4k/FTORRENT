// SecurityDialog key persistence checks.
//
// The provider keys used to live on a tab inside Preferences. They now have
// their own window, opened from the shield button in the toolbar, and it has to
// keep the promise the tab made: a pasted key is stored as one token, and
// saving one provider never touches the other.
#include "SecurityDialog.h"
#include "SecurityKeys.h"
#include "test_support.h"

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Window.H>

#include <cstring>
#include <string>
#include <vector>

namespace {

// The Security window creates the VirusTotal field before the MalwareBazaar
// one, so child order is the order the user sees on screen.
void collectSecrets(Fl_Widget* widget, std::vector<Fl_Secret_Input*>& out) {
    if (auto* secret = dynamic_cast<Fl_Secret_Input*>(widget)) {
        out.push_back(secret);
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectSecrets(group->child(i), out);
        }
    }
}

void collectButtons(Fl_Widget* widget, const char* label,
                    std::vector<Fl_Button*>& out) {
    if (auto* button = dynamic_cast<Fl_Button*>(widget)) {
        if (button->label() && std::strcmp(button->label(), label) == 0) {
            out.push_back(button);
        }
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectButtons(group->child(i), label, out);
        }
    }
}

std::string stored(SecurityKeys::Provider provider) {
    std::string key;
    SecurityKeys::load(provider, key);
    return key;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("security_dialog");

    const SecurityKeys::Provider vt = SecurityKeys::Provider::VirusTotal;
    const SecurityKeys::Provider mb = SecurityKeys::Provider::MalwareBazaar;

    testsupport::section("the window offers both providers");
    {
        SecurityDialog dialog;
        testsupport::forceLayout(&dialog);

        std::vector<Fl_Secret_Input*> fields;
        collectSecrets(&dialog, fields);
        testsupport::ok(fields.size() == 2,
                        "the window has one secret field per provider");

        std::vector<Fl_Button*> save;
        collectButtons(&dialog, "Save key", save);
        std::vector<Fl_Button*> remove;
        collectButtons(&dialog, "Remove key", remove);
        testsupport::ok(save.size() == 2, "each provider has a Save key button");
        testsupport::ok(remove.size() == 2,
                        "each provider has a Remove key button");

        if (fields.size() == 2 && save.size() == 2 && remove.size() == 2) {
            // Paste noise is what a browser or an email adds; it is not the
            // key. Each provider is saved by its own button.
            fields[0]->value("  vt-key-1234567890\n");
            fields[1]->value(" mb-key-1234567890\t");
            save[0]->do_callback();
            save[1]->do_callback();

            testsupport::ok(stored(vt) == "vt-key-1234567890",
                            "Save key stored the VirusTotal key without the "
                            "paste noise");
            testsupport::ok(stored(mb) == "mb-key-1234567890",
                            "Save key stored the MalwareBazaar key too");

            // Removing one provider must leave the other exactly as it was.
            remove[0]->do_callback();
            testsupport::ok(!SecurityKeys::exists(vt),
                            "Remove key removed the VirusTotal key");
            testsupport::ok(stored(mb) == "mb-key-1234567890",
                            "removing one key left the other provider alone");
        }
    }

    testsupport::section("a saved key is shown by its field, never in the clear");
    {
        SecurityDialog dialog;
        testsupport::forceLayout(&dialog);
        std::vector<Fl_Secret_Input*> fields;
        collectSecrets(&dialog, fields);
        if (fields.size() == 2) {
            // The dialog loads the stored key into the field, which is a
            // secret input: the user sees dots, not the key.
            testsupport::ok(std::string(fields[1]->value()) ==
                                "mb-key-1234567890",
                            "the saved MalwareBazaar key is loaded back");
        }
    }

    testsupport::removeScratchConfig("security_dialog");
    return testsupport::report("security_dialog");
}
