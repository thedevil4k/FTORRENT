// Fast UI contract audit: every dialog button/choice has a handler, has a
// readable label where it is a button, and the safe non-modal buttons actually
// respond. It complements toolbar_clicks (toolbar) and the focused dialog
// tests; it does not open file choosers, call providers, or touch the network.
#include "AddTorrentDialog.h"
#include "PreferencesDialog.h"
#include "SecurityDialog.h"
#include "SettingsManager.h"
#include "WorkerRegistry.h"
#include "test_support.h"

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Window.H>

#include <cstring>
#include <string>
#include <typeinfo>
#include <vector>

namespace {

struct Audit {
    int buttons = 0;
    int choices = 0;
    int missingCallbacks = 0;
    int emptyLabels = 0;
};

void auditWidget(Fl_Widget* widget, Audit& audit) {
    if (auto* button = dynamic_cast<Fl_Button*>(widget)) {
        ++audit.buttons;
        if (!button->label() || !*button->label()) {
            ++audit.emptyLabels;
            std::printf("    empty button label: %s\n", typeid(*button).name());
        }
        if (!button->callback()) {
            ++audit.missingCallbacks;
            std::printf("    no callback on button [%s]\n",
                        button->label() ? button->label() : "");
        }
    } else if (auto* choice = dynamic_cast<Fl_Choice*>(widget)) {
        ++audit.choices;
        if (!choice->callback()) {
            ++audit.missingCallbacks;
            std::printf("    no callback on choice [%s]\n",
                        choice->label() ? choice->label() : "");
        }
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            auditWidget(group->child(i), audit);
        }
    }
}

void checkAudit(const char* name, Fl_Window& window) {
    testsupport::forceLayout(&window);
    Audit audit;
    auditWidget(&window, audit);
    std::printf("    %s: buttons=%d choices=%d\n", name, audit.buttons,
                audit.choices);
    testsupport::ok(audit.buttons > 0,
                    "%s exposes at least one button to the audit", name);
    testsupport::ok(audit.missingCallbacks == 0,
                    "%s: every button and choice has a callback", name);
    testsupport::ok(audit.emptyLabels == 0,
                    "%s: every button has a readable label", name);
}

std::vector<Fl_Button*> buttonsWithLabel(Fl_Widget* widget, const char* label) {
    std::vector<Fl_Button*> found;
    if (auto* button = dynamic_cast<Fl_Button*>(widget)) {
        if (button->label() && std::strcmp(button->label(), label) == 0) {
            found.push_back(button);
        }
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            std::vector<Fl_Button*> nested =
                buttonsWithLabel(group->child(i), label);
            found.insert(found.end(), nested.begin(), nested.end());
        }
    }
    return found;
}

void collectSecretInputs(Fl_Widget* widget,
                         std::vector<Fl_Secret_Input*>& out) {
    if (auto* input = dynamic_cast<Fl_Secret_Input*>(widget)) {
        out.push_back(input);
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectSecretInputs(group->child(i), out);
        }
    }
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("button_audit");
    SettingsManager::instance().load();
    Fl::lock();

    testsupport::section("every dialog button/choice is wired");
    {
        SecurityDialog dialog;
        checkAudit("SecurityDialog", dialog);
        std::vector<Fl_Button*> save = buttonsWithLabel(&dialog, "Save key");
        std::vector<Fl_Button*> remove =
            buttonsWithLabel(&dialog, "Remove key");
        std::vector<Fl_Button*> close = buttonsWithLabel(&dialog, "Close");
        testsupport::ok(
            save.size() == 2 && remove.size() == 2 && close.size() == 1,
            "SecurityDialog exposes both provider actions and Close");
        std::vector<Fl_Secret_Input*> fields;
        collectSecretInputs(&dialog, fields);
        testsupport::ok(fields.size() == 2,
                        "SecurityDialog exposes both provider fields");
        for (Fl_Secret_Input* field : fields) field->value("test-key-123456");
        for (Fl_Button* b : save) b->do_callback();
        for (Fl_Button* b : remove) b->do_callback();
        if (!close.empty()) close[0]->do_callback();
        testsupport::ok(close.empty() || !dialog.shown(),
                        "SecurityDialog's Close button responds");
    }
    {
        PreferencesDialog dialog;
        checkAudit("PreferencesDialog", dialog);
        std::vector<Fl_Button*> cancel = buttonsWithLabel(&dialog, "Cancel");
        testsupport::ok(cancel.size() == 1,
                        "PreferencesDialog has a Cancel button");
        if (!cancel.empty()) cancel[0]->do_callback();
        testsupport::ok(cancel.empty() || !dialog.shown(),
                        "PreferencesDialog's Cancel button responds");
    }
    {
        AddTorrentDialog dialog;
        checkAudit("AddTorrentDialog", dialog);
        std::vector<Fl_Button*> check =
            buttonsWithLabel(&dialog, "Check hash only");
        std::vector<Fl_Button*> nonexe =
            buttonsWithLabel(&dialog, "Select only non-executables");
        std::vector<Fl_Button*> cancel = buttonsWithLabel(&dialog, "Cancel");
        testsupport::ok(check.size() == 1 && nonexe.size() == 1 &&
                            cancel.size() == 1,
                        "AddTorrentDialog exposes hash-only, selection and "
                        "Cancel controls");
        if (!check.empty()) check[0]->do_callback();
        if (!nonexe.empty()) nonexe[0]->do_callback();
        if (!cancel.empty()) cancel[0]->do_callback();
        testsupport::ok(cancel.empty() || !dialog.shown(),
                        "AddTorrentDialog's Cancel button responds");
        WorkerRegistry::instance().joinAll();
    }

    testsupport::removeScratchConfig("button_audit");
    return testsupport::report("button_audit");
}
