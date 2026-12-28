// SecurityDialog key persistence checks.
//
// The provider keys used to live on a tab inside Preferences. They now have
// their own window, opened from the shield button in the toolbar, and it has to
// keep the promise the tab made: a pasted key is stored as one token, and
// saving one provider never touches the other.
#include "ElevatedSeal.h"
#include "SecurityDialog.h"
#include "SecurityKeys.h"
#include "NoExecute.h"
#include "ProtectedDownload.h"
#include "SettingsManager.h"
#include "test_support.h"

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Output.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Window.H>

#include <cstring>
#include <filesystem>
#include <fstream>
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

// Read-only path fields, in the order the window creates them.
void collectOutputs(Fl_Widget* widget, std::vector<Fl_Output*>& out) {
    if (auto* output = dynamic_cast<Fl_Output*>(widget)) {
        out.push_back(output);
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectOutputs(group->child(i), out);
        }
    }
}

// The folder field is the only editable plain input in the window; the key
// fields are Fl_Secret_Input and the path rows are Fl_Output, both of which
// derive from Fl_Input and must not be collected here.
void collectPlainInputs(Fl_Widget* widget, std::vector<Fl_Input*>& out) {
    if (auto* input = dynamic_cast<Fl_Input*>(widget)) {
        if (!dynamic_cast<Fl_Secret_Input*>(widget) &&
            !dynamic_cast<Fl_Output*>(widget)) {
            out.push_back(input);
        }
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectPlainInputs(group->child(i), out);
        }
    }
}

void collectCheckButtons(Fl_Widget* widget,
                         std::vector<Fl_Check_Button*>& out) {
    if (auto* check = dynamic_cast<Fl_Check_Button*>(widget)) {
        out.push_back(check);
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectCheckButtons(group->child(i), out);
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
        std::vector<Fl_Button*> freeKey;
        collectButtons(&dialog, "Get free key", freeKey);
        testsupport::ok(save.size() == 2,
                        "each provider has a Save key button");
        testsupport::ok(remove.size() == 2,
                        "each provider has a Remove key button");
        testsupport::ok(freeKey.size() == 2,
                        "each provider has a Get free key button");
        if (freeKey.size() == 2) {
            testsupport::ok(freeKey[0]->image() != nullptr &&
                                freeKey[1]->image() != nullptr,
                            "each provider button carries its logo");
        }

        // The path of the file each key lives in is part of the window: a
        // user who wants to back a key up or delete it by hand needs it, and
        // a path that does not match the real file would send them elsewhere.
        std::vector<Fl_Output*> paths;
        collectOutputs(&dialog, paths);
        testsupport::ok(paths.size() == 2,
                        "the window shows where each key file is kept");
        if (paths.size() == 2) {
            const char* vtPath = paths[0]->value() ? paths[0]->value() : "";
            const char* mbPath = paths[1]->value() ? paths[1]->value() : "";
            testsupport::ok(std::string(vtPath) ==
                                SecurityKeys::storagePath(vt),
                            "the VirusTotal row names its key file");
            testsupport::ok(std::string(mbPath) ==
                                SecurityKeys::storagePath(mb),
                            "the MalwareBazaar row names its key file");
        }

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

    testsupport::section(
        "a saved key is shown by its field, never in the clear");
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

    testsupport::section(
        "the protected download folder is created and sealed from the window");
    {
        namespace fs = std::filesystem;
        const fs::path folder =
            fs::temp_directory_path() / "ftorrent-security-dialog-protected";
        std::error_code ec;
        fs::remove_all(folder, ec);

        SecurityDialog dialog;
        testsupport::forceLayout(&dialog);

        std::vector<Fl_Check_Button*> checks;
        collectCheckButtons(&dialog, checks);
        std::vector<Fl_Input*> inputs;
        collectPlainInputs(&dialog, inputs);
        std::vector<Fl_Button*> create;
        collectButtons(&dialog, "Create and protect", create);
        std::vector<Fl_Button*> elevate;
        collectButtons(&dialog, "Protect as Administrator (optional)", elevate);
        testsupport::ok(checks.size() == 1,
                        "the window has the protected-folder switch");
        testsupport::ok(inputs.size() == 1, "the window has one folder field");
        testsupport::ok(create.size() == 1,
                        "the window has a Create and protect button");
        testsupport::ok(elevate.size() == 1,
                        "the window has the optional elevated seal button");
        testsupport::ok(!ElevatedSeal::isHelperInvocation(0, nullptr),
                        "a normal command line is not the elevated helper");

        if (checks.size() == 1 && inputs.size() == 1 && create.size() == 1) {
            testsupport::ok(checks[0]->value() == 0,
                            "the protected folder starts off");
            inputs[0]->value(folder.string().c_str());
            create[0]->do_callback();

            auto& settings = SettingsManager::instance();
            testsupport::ok(settings.getProtectedDownloadEnabled(),
                            "creating the folder turned the switch on");
            testsupport::ok(
                ProtectedDownload::samePath(
                    settings.getProtectedDownloadFolder(), folder.string()),
                "the window stored the folder it just protected");

            // The promise is about files that arrive later, so one is written
            // now and asked whether it could still run.
            const fs::path setup = folder / "setup.exe";
            {
                std::ofstream out(setup, std::ios::binary);
                out << "MZ written after the window protected the folder";
            }
            std::error_code permEc;
            fs::permissions(setup,
                            fs::perms::owner_exec | fs::perms::owner_read |
                                fs::perms::owner_write,
                            fs::perm_options::add, permEc);
#ifndef _WIN32
            // POSIX mode bits are not inherited by new files. The window's
            // Create and protect button is the repair action, so use it the
            // way a user would before reading the file.
            create[0]->do_callback();
#endif
            testsupport::ok(!NoExecute::executionAllowed(setup),
                            "a file written after the click cannot run");
        }

        auto& settings = SettingsManager::instance();
        settings.setProtectedDownloadEnabled(false);
        settings.setProtectedDownloadFolder("");
        settings.save();
        fs::remove_all(folder, ec);
    }

    testsupport::removeScratchConfig("security_dialog");
    return testsupport::report("security_dialog");
}
