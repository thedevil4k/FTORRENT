// The General tab of Preferences.
//
// Two promises are checked here: the path field shows what the operating
// system allows for the folder in it (read, write, execute), and the protected
// folder from the Security window is what a new torrent would use - with a
// button to switch to it and a note before saving turns it off.
#include "FolderAccess.h"
#include "IpBlocklist.h"
#include "NetworkBinding.h"
#include "PreferencesDialog.h"
#include "ProtectedDownload.h"
#include "ProxyConfig.h"
#include "SettingsManager.h"
#include "test_support.h"

#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Widget.H>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

Fl_Widget* byLabel(Fl_Widget* widget, const char* label) {
    if (widget->label() && std::strcmp(widget->label(), label) == 0) {
        return widget;
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Widget* found = byLabel(group->child(i), label)) {
                return found;
            }
        }
    }
    return nullptr;
}

Fl_Group* generalTab(Fl_Widget* widget) {
    return dynamic_cast<Fl_Group*>(byLabel(widget, "General"));
}

Fl_Input* firstInput(Fl_Widget* widget) {
    if (auto* input = dynamic_cast<Fl_Input*>(widget)) return input;
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Input* found = firstInput(group->child(i))) return found;
        }
    }
    return nullptr;
}

Fl_Choice* firstChoice(Fl_Widget* widget) {
    if (auto* choice = dynamic_cast<Fl_Choice*>(widget)) return choice;
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Choice* found = firstChoice(group->child(i))) return found;
        }
    }
    return nullptr;
}

void collectInputs(Fl_Widget* widget, std::vector<Fl_Input*>& out) {
    if (auto* input = dynamic_cast<Fl_Input*>(widget)) {
        out.push_back(input);
        return;
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectInputs(group->child(i), out);
        }
    }
}

void collectChoices(Fl_Widget* widget, std::vector<Fl_Choice*>& out) {
    if (auto* choice = dynamic_cast<Fl_Choice*>(widget)) {
        out.push_back(choice);
        return;
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectChoices(group->child(i), out);
        }
    }
}

bool hasOverlappingChildren(Fl_Group* group) {
    if (!group) return false;
    for (int i = 0; i < group->children(); ++i) {
        Fl_Widget* a = group->child(i);
        if (!a->visible()) continue;
        for (int j = i + 1; j < group->children(); ++j) {
            Fl_Widget* b = group->child(j);
            if (!b->visible()) continue;
            if (a->x() < b->x() + b->w() && b->x() < a->x() + a->w() &&
                a->y() < b->y() + b->h() && b->y() < a->y() + a->h()) {
                return true;
            }
        }
    }
    return false;
}

Fl_Box* boxStartingWith(Fl_Widget* widget, const char* prefix) {
    if (auto* box = dynamic_cast<Fl_Box*>(widget)) {
        const char* label = box->label() ? box->label() : "";
        if (std::strncmp(label, prefix, std::strlen(prefix)) == 0) return box;
    }
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Box* found = boxStartingWith(group->child(i), prefix)) {
                return found;
            }
        }
    }
    return nullptr;
}

std::string labelOf(Fl_Widget* widget) {
    return widget && widget->label() ? widget->label() : "";
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("preferences_dialog");

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-preferences-test";
    fs::remove_all(root, ec);
    const fs::path normal = root / "normal";
    const fs::path protectedDir = root / "protected";
    fs::create_directories(normal, ec);

    std::string protectedPath;
    std::string error;
    testsupport::ok(
        ProtectedDownload::create(protectedDir.string(), protectedPath, error),
        "the test protected folder is created%s%s", error.empty() ? "" : ": ",
        error.c_str());

    auto& settings = SettingsManager::instance();
    settings.load();
    settings.setDefaultSavePath(normal.string());
    settings.setProtectedDownloadFolder(protectedPath);
    settings.setProtectedDownloadEnabled(true);
    settings.save();

    testsupport::section("the General tab reports and offers the path");
    {
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* general = generalTab(&dialog);
        Fl_Input* path = general ? firstInput(general) : nullptr;
        testsupport::ok(general != nullptr, "the General tab exists");
        testsupport::ok(path != nullptr, "the download path field exists");
        if (path) {
            testsupport::ok(
                ProtectedDownload::samePath(path->value(), protectedPath),
                "Preferences opens on the protected folder a torrent would "
                "use");
        }

        Fl_Box* read = general ? boxStartingWith(general, "Read:") : nullptr;
        Fl_Box* write = general ? boxStartingWith(general, "Write:") : nullptr;
        Fl_Box* execute =
            general ? boxStartingWith(general, "Enter folder:") : nullptr;
        testsupport::ok(read && write && execute,
                        "read, write and folder traversal are shown separately");
        if (read && write && execute) {
            testsupport::ok(labelOf(read).find("yes") != std::string::npos,
                            "the folder is reported as readable");
            testsupport::ok(labelOf(write).find("yes") != std::string::npos,
                            "the folder is reported as writable");
            testsupport::ok(labelOf(execute).find("yes") != std::string::npos,
                            "the folder is reported as enterable");
        }
        Fl_Box* antivirus =
            general ? boxStartingWith(general, "Antivirus:") : nullptr;
        testsupport::ok(antivirus != nullptr,
                        "the antivirus exclusion status is shown");

        if (general) {
            // The tab grew a permissions line, a button and a note; none of
            // them may be drawn on top of the existing rows.
            bool overlap = false;
            for (int i = 0; i < general->children() && !overlap; ++i) {
                Fl_Widget* a = general->child(i);
                if (!a->visible()) continue;
                for (int j = i + 1; j < general->children(); ++j) {
                    Fl_Widget* b = general->child(j);
                    if (!b->visible()) continue;
                    if (a->x() < b->x() + b->w() && b->x() < a->x() + a->w() &&
                        a->y() < b->y() + b->h() && b->y() < a->y() + a->h()) {
                        overlap = true;
                        break;
                    }
                }
            }
            testsupport::ok(!overlap,
                            "no two General-tab widgets share pixels");
        }

        Fl_Button* use = general ? dynamic_cast<Fl_Button*>(
                                       byLabel(general, "Use protected folder"))
                                 : nullptr;
        testsupport::ok(use != nullptr,
                        "the switch-to-protected button is there");

        if (path) {
            path->value((root / "missing").string().c_str());
            path->do_callback();
            Fl_Box* missingRead = boxStartingWith(general, "Read:");
            Fl_Box* missingWrite = boxStartingWith(general, "Write:");
            Fl_Box* missingExecute =
                boxStartingWith(general, "Enter folder:");
            testsupport::ok(
                missingRead && missingWrite && missingExecute &&
                    labelOf(missingRead).find("no") != std::string::npos &&
                    labelOf(missingWrite).find("no") != std::string::npos &&
                    labelOf(missingExecute).find("no") != std::string::npos,
                "a missing folder claims no permission");
        }
    }

    testsupport::section("saving another path turns the protected folder off");
    {
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* general = generalTab(&dialog);
        Fl_Input* path = general ? firstInput(general) : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(path != nullptr && ok != nullptr,
                        "the dialog has a path and an OK button");
        if (path && ok) {
            path->value(normal.string().c_str());
            path->do_callback();
            Fl_Box* note = boxStartingWith(general, "Security's protected");
            testsupport::ok(
                note != nullptr,
                "the note warns before the protected folder is lost");
            ok->do_callback();
            testsupport::ok(!settings.getProtectedDownloadEnabled(),
                            "OK turned the protected folder off");
            testsupport::ok(settings.getDefaultSavePath() == normal.string(),
                            "and stored the chosen path as the default");
        }
    }

    testsupport::section("the button switches back to the protected folder");
    {
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* general = generalTab(&dialog);
        Fl_Input* path = general ? firstInput(general) : nullptr;
        Fl_Button* use = general ? dynamic_cast<Fl_Button*>(
                                       byLabel(general, "Use protected folder"))
                                 : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(path != nullptr && use != nullptr && ok != nullptr,
                        "the dialog has the path, the button and OK");
        if (path && use && ok) {
            testsupport::ok(
                ProtectedDownload::samePath(path->value(), normal.string()),
                "protection is off, so the ordinary path is shown");
            use->do_callback();
            testsupport::ok(
                ProtectedDownload::samePath(path->value(), protectedPath),
                "the button filled the field with the protected folder");
            ok->do_callback();
            testsupport::ok(settings.getProtectedDownloadEnabled(),
                            "OK turned the protection back on");
            testsupport::ok(settings.getDefaultSavePath() == normal.string(),
                            "and left the ordinary fallback path alone");
        }
    }

    testsupport::section("the protocol switches reach the settings");
    {
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        auto* pex = dynamic_cast<Fl_Check_Button*>(
            byLabel(&dialog, "Enable PEX (Peer Exchange)"));
        auto* natpmp =
            dynamic_cast<Fl_Check_Button*>(byLabel(&dialog, "Enable NAT-PMP"));
        auto* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(pex != nullptr && natpmp != nullptr && ok != nullptr,
                        "PEX, NAT-PMP and OK are in the window");
        if (pex && natpmp && ok) {
            testsupport::ok(pex->value() == 1 && natpmp->value() == 1,
                            "both start on, as a fresh install had them");
            pex->value(0);
            natpmp->value(0);
            ok->do_callback();
            testsupport::ok(!settings.getPEXEnabled(),
                            "OK stored the PEX switch");
            testsupport::ok(!settings.getNATPMPEnabled(),
                            "OK stored the NAT-PMP switch");
        }

        // A switch that promises something the app does not do is worse than
        // no switch at all; these two were removed until they are real.
        testsupport::ok(byLabel(&dialog, "Anonymous mode (disable tracking)") ==
                            nullptr,
                        "the unimplemented anonymous mode is gone");
        testsupport::ok(
            byLabel(&dialog, "Apply rate limits to local network") == nullptr,
            "the unimplemented local-network switch is gone");
    }

    testsupport::section("the proxy and kill switch reach the settings");
    {
        std::string error;
        ProxyConfig::Settings cleared;
        cleared.type = ProxyConfig::Off;
        ProxyConfig::save(cleared, error);
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* connection =
            dynamic_cast<Fl_Group*>(byLabel(&dialog, "Connection"));
        Fl_Choice* proxyType = connection ? firstChoice(connection) : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        Fl_Check_Button* kill = dynamic_cast<Fl_Check_Button*>(
            byLabel(&dialog, "Block all traffic outside the proxy "
                             "(kill switch)"));
        testsupport::ok(connection && proxyType && ok && kill,
                        "the Connection tab has the proxy controls and OK");
        if (connection && proxyType && ok && kill) {
            testsupport::ok(!hasOverlappingChildren(connection),
                            "no two Connection-tab widgets share pixels");
            testsupport::ok(proxyType->value() == 0,
                            "a fresh install starts with no proxy");
            std::vector<Fl_Input*> inputs;
            collectInputs(connection, inputs);
            testsupport::ok(inputs.size() == 8,
                            "the Connection tab has its four limit fields "
                            "and four proxy fields");
            if (inputs.size() == 8) {
                // Creation order: listen port, max down, max up, max
                // connections, then proxy host, port, username, password.
                proxyType->value(ProxyConfig::Socks5Auth);
                proxyType->do_callback();
                inputs[4]->value("127.0.0.1");
                inputs[5]->value("9050");
                inputs[6]->value("alice");
                inputs[7]->value("s3cret");
                kill->value(1);
                ok->do_callback();
                const ProxyConfig::Settings saved = ProxyConfig::load();
                testsupport::ok(
                    saved.type == ProxyConfig::Socks5Auth &&
                        saved.host == "127.0.0.1" && saved.port == 9050 &&
                        saved.username == "alice" &&
                        saved.password == "s3cret" && saved.killSwitch,
                    "OK stored the authenticated proxy and the kill switch");
            }
        }
        ProxyConfig::save(cleared, error);
    }

    testsupport::section("the network interface choice reaches the settings");
    {
        std::string error;
        NetworkBinding::Settings cleared;
        NetworkBinding::save(cleared, error);
        const std::vector<NetworkBinding::Interface> interfaces =
            NetworkBinding::listInterfaces();
        testsupport::ok(!interfaces.empty(),
                        "the OS reports an interface to choose");
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* connection =
            dynamic_cast<Fl_Group*>(byLabel(&dialog, "Connection"));
        std::vector<Fl_Choice*> choices;
        if (connection) collectChoices(connection, choices);
        // Creation order: proxy type first, then the network interface.
        Fl_Choice* network = choices.size() == 2 ? choices[1] : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(connection && network && ok,
                        "the Connection tab has the interface choice and OK");
        if (connection && network && ok) {
            testsupport::ok(!hasOverlappingChildren(connection),
                            "no two Connection-tab widgets share pixels after "
                            "adding the interface choice");
            testsupport::ok(network->value() == 0,
                            "a fresh install binds to any interface");
            Fl_Box* initial = boxStartingWith(connection, "Any interface:");
            testsupport::ok(initial != nullptr,
                            "the status line starts on any interface");
            if (!interfaces.empty()) {
                network->value(1);
                network->do_callback();
                Fl_Box* bound = boxStartingWith(connection, "Bound to");
                testsupport::ok(bound != nullptr,
                                "selecting an interface describes the binding");
                ok->do_callback();
                testsupport::ok(NetworkBinding::load().interfaceName ==
                                    interfaces[0].id,
                                "OK stored the selected network interface");
            }
        }

        NetworkBinding::Settings missing;
        missing.interfaceName = "wg-missing0";
        NetworkBinding::save(missing, error);
        PreferencesDialog missingDialog;
        testsupport::forceLayout(&missingDialog);
        Fl_Group* missingConnection =
            dynamic_cast<Fl_Group*>(byLabel(&missingDialog, "Connection"));
        Fl_Button* missingOk =
            dynamic_cast<Fl_Button*>(byLabel(&missingDialog, "OK"));
        testsupport::ok(missingConnection && missingOk,
                        "a saved missing interface still opens the dialog");
        if (missingConnection && missingOk) {
            Fl_Box* status = boxStartingWith(missingConnection, "Bound to");
            testsupport::ok(
                status &&
                    labelOf(status).find("fails closed") != std::string::npos,
                "a saved interface that is absent is reported as fail-closed");
            missingOk->do_callback();
            testsupport::ok(
                NetworkBinding::load().interfaceName == "wg-missing0",
                "OK keeps a saved absent interface instead of dropping it");
        }
        NetworkBinding::save(cleared, error);
    }

    testsupport::section("the peer encryption choice reaches the settings");
    {
        settings.setPeerEncryptionPolicy(1);
        settings.save();
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* bittorrent =
            dynamic_cast<Fl_Group*>(byLabel(&dialog, "BitTorrent"));
        Fl_Choice* encryption = bittorrent ? firstChoice(bittorrent) : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(encryption != nullptr && ok != nullptr,
                        "the encryption choice and OK are in the window");
        if (encryption && ok) {
            testsupport::ok(encryption->value() == 1,
                            "the choice opens on prefer, the default");
            encryption->value(2);
            ok->do_callback();
            testsupport::ok(settings.getPeerEncryptionPolicy() == 2,
                            "OK stored the required encryption policy");
            settings.setPeerEncryptionPolicy(1);
            settings.save();
        }
    }

    testsupport::section("the IP blocklist controls reach the settings");
    {
        const fs::path blocklistFile = root / "blocklist.txt";
        {
            std::ofstream file(blocklistFile);
            file << "1.2.3.4\n2001:db8::/32\n";
        }
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* advanced =
            dynamic_cast<Fl_Group*>(byLabel(&dialog, "Advanced"));
        Fl_Check_Button* enable =
            advanced
                ? dynamic_cast<Fl_Check_Button*>(byLabel(
                      advanced, "Enable IP blocklist (block listed IP ranges)"))
                : nullptr;
        std::vector<Fl_Input*> inputs;
        if (advanced) collectInputs(advanced, inputs);
        Fl_Input* path = inputs.size() >= 2 ? inputs[1] : nullptr;
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(advanced && enable && path && ok,
                        "the Advanced tab has the blocklist controls and OK");
        if (advanced && enable && path && ok) {
            testsupport::ok(!hasOverlappingChildren(advanced),
                            "no two Advanced-tab widgets share pixels");
            testsupport::ok(enable->value() == 0,
                            "the IP blocklist starts off");
            testsupport::ok(!path->active(),
                            "the blocklist path field is disabled while off");
            enable->value(1);
            enable->do_callback();
            testsupport::ok(path->active(),
                            "ticking the box enables the path field");
            path->value(blocklistFile.string().c_str());
            ok->do_callback();
            const IpBlocklist::Settings saved = IpBlocklist::load();
            const fs::path expected =
                fs::absolute(blocklistFile).lexically_normal();
            testsupport::ok(saved.enabled && saved.path == expected.string(),
                            "OK stored the enabled blocklist and its path");
            Fl_Box* status = boxStartingWith(advanced, "IP blocklist:");
            testsupport::ok(status && labelOf(status).find("2 ranges loaded") !=
                                          std::string::npos,
                            "the status line shows the loaded range count");
        }
        IpBlocklist::Settings off;
        off.enabled = false;
        off.path.clear();
        std::string error;
        IpBlocklist::save(off, error);
    }

    testsupport::section("the Queue tab shows, validates and saves its limits");
    {
        settings.setMaxActiveDownloads(3);
        settings.setMaxActiveSeeds(5);
        settings.setMaxActiveTorrents(15);
        settings.setSeedRatioLimitPercent(200);
        settings.setSeedTimeLimitMinutes(24 * 60);
        settings.save();

        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        Fl_Group* queue = dynamic_cast<Fl_Group*>(byLabel(&dialog, "Queue"));
        std::vector<Fl_Input*> inputs;
        if (queue) collectInputs(queue, inputs);
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        testsupport::ok(queue != nullptr && inputs.size() == 5 && ok,
                        "the Queue tab has its five inputs and OK");
        if (queue && inputs.size() == 5 && ok) {
            testsupport::ok(inputs[0]->value() &&
                                std::strcmp(inputs[0]->value(), "3") == 0 &&
                                std::strcmp(inputs[1]->value(), "5") == 0 &&
                                std::strcmp(inputs[2]->value(), "15") == 0,
                            "the active limits open on the queue defaults");
            testsupport::ok(std::strcmp(inputs[3]->value(), "200") == 0 &&
                                std::strcmp(inputs[4]->value(), "1440") == 0,
                            "the seed limits open on 200% and 24 hours");
            testsupport::ok(!hasOverlappingChildren(queue),
                            "no two Queue-tab widgets share pixels");

            inputs[0]->value("4");
            inputs[1]->value("2");
            inputs[2]->value("9");
            inputs[3]->value("150");
            inputs[4]->value("30");
            ok->do_callback();
            testsupport::ok(settings.getMaxActiveDownloads() == 4 &&
                                settings.getMaxActiveSeeds() == 2 &&
                                settings.getMaxActiveTorrents() == 9,
                            "OK stored the three active limits");
            testsupport::ok(settings.getSeedRatioLimitPercent() == 150 &&
                                settings.getSeedTimeLimitMinutes() == 30,
                            "OK stored the ratio and time seed limits");
        }

        settings.setMaxActiveDownloads(3);
        settings.setMaxActiveSeeds(5);
        settings.setMaxActiveTorrents(15);
        settings.setSeedRatioLimitPercent(200);
        settings.setSeedTimeLimitMinutes(24 * 60);
        settings.save();
    }

    settings.setProtectedDownloadEnabled(false);
    settings.setProtectedDownloadFolder("");
    settings.setPEXEnabled(true);
    settings.setNATPMPEnabled(true);
    settings.save();
    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("preferences_dialog");
    return testsupport::report("preferences_dialog");
}
