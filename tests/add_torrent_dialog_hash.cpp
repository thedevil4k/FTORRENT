// The Calculate hash button on the Add Torrent dialog, and the quarantine
// path it shows while the pieces are downloaded.
//
// Dialogs run show_modal() in the real flow, but the widgets are the same and
// the button callbacks are synchronous here: we click the button the way a
// user does and check what the user would see. Nothing reaches the swarm: the
// flow's pieces are pinned by torrent_file_hash (the download of the pieces,
// the hash and the archive extraction).
//
// The user-visible promises checked:
//   - the button enables once there is something to hash (files on the list)
//   - clicking it shows where the pieces are being isolated
#include "AddTorrentDialog.h"
#include "AddTorrentDialogHash.h"
#include "ReputationService.h"
#include "SecurityTypes.h"
#include "SettingsManager.h"
#include "TorrentFileList.h"
#include "WorkerRegistry.h"
#include "test_support.h"

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Text_Display.H>
#include <FL/Fl_Widget.H>

#include <chrono>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void ok(bool condition, const char* what) {
    checks++;
    if (!condition) {
        failures++;
        printf("    FAIL %s\n", what);
    } else printf("    ok   %s\n", what);
}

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

bool labelStartsWith(Fl_Widget* widget, const char* prefix) {
    return widget->label() &&
           std::strncmp(widget->label(), prefix, std::strlen(prefix)) == 0;
}

Fl_Widget* byLabelPrefix(Fl_Widget* widget, const char* prefix) {
    if (widget && labelStartsWith(widget, prefix)) return widget;
    if (Fl_Group* group = widget ? widget->as_group() : nullptr) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Widget* found = byLabelPrefix(group->child(i), prefix)) {
                return found;
            }
        }
    }
    return nullptr;
}

Fl_Text_Display* textDisplay(Fl_Widget* widget) {
    if (auto* display = dynamic_cast<Fl_Text_Display*>(widget)) return display;
    if (Fl_Group* group = widget ? widget->as_group() : nullptr) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Text_Display* found = textDisplay(group->child(i))) {
                return found;
            }
        }
    }
    return nullptr;
}

int countBoxPrefixWith(Fl_Widget* widget, const char* prefix,
                       const char* needle) {
    int count = 0;
    if (auto* box = dynamic_cast<Fl_Box*>(widget)) {
        const char* label = box->label();
        if (labelStartsWith(box, prefix) && label &&
            std::strstr(label, needle) != nullptr) {
            ++count;
        }
    }
    if (Fl_Group* group = widget ? widget->as_group() : nullptr) {
        for (int i = 0; i < group->children(); ++i) {
            count += countBoxPrefixWith(group->child(i), prefix, needle);
        }
    }
    return count;
}

class CountingProvider : public ReputationProvider {
public:
    std::string name() const override { return "VirusTotal"; }
    bool requiresKey() const override { return false; }
    ProviderVerdict query(const std::string& sha256, const std::string&,
                          const std::atomic<bool>&) const override {
        seen = sha256;
        // Publish 'seen' before the counter so the reader that observes
        // queries > 0 also observes the written hash (no data race).
        queries.fetch_add(1, std::memory_order_release);
        ProviderVerdict verdict;
        verdict.provider = "VirusTotal";
        verdict.answered = true;
        verdict.known = true;
        verdict.malicious = 0;
        verdict.suspicious = 0;
        verdict.total = 3;
        verdict.summary = "VirusTotal: 0 of 3 engines flagged this file";
        return verdict;
    }

    mutable std::atomic<int> queries{0};
    mutable std::string seen;
};

} // namespace

int main() {
    Fl::lock();
    testsupport::useScratchConfig("add_torrent_dialog_hash");

    const std::string magnet =
        "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567"
        "&dn=Fake%20Release%202.0";

    // A stale consent from an earlier run must never reopen the automatic
    // upload in a new dialog.
    SettingsManager::instance().setBool("QuarantineAutoUpload", true);
    SettingsManager::instance().save();

    AddTorrentDialog dialog;
    dialog.setMagnetLink(magnet);

    Fl_Widget* checkHash = byLabel(&dialog, "Check hash only");
    ok(checkHash != nullptr, "the dialog has a button to check only the hash");
    ok(checkHash && static_cast<Fl_Button*>(checkHash)->active(),
       "the hash-only button is available even before a list arrives");

    Fl_Widget* autoUpload = byLabelPrefix(
        &dialog, "Upload each quarantined file to VirusTotal automatically");
    ok(autoUpload != nullptr, "the automatic-upload checkbox exists");
    ok(autoUpload && static_cast<Fl_Check_Button*>(autoUpload)->value() == 0,
       "automatic upload starts off even if a setting was left on");

    // With no whole-file hash in the metadata, the hash-only button must give
    // the exact product sentence and start neither a download nor a lookup.
    if (checkHash) {
        checkHash->callback()(checkHash, checkHash->user_data());
        Fl_Text_Display* display = textDisplay(&dialog);
        const std::string text =
            display && display->buffer() ? display->buffer()->text() : "";
        ok(text == reputationNoHashMessage(),
           "clicking Check hash only without a hash shows the exact no-hash "
           "sentence");
        ok(byLabelPrefix(&dialog, "Quarantine (files") == nullptr,
           "the hash-only button does not start a download");
    }

    Fl_Widget* button = byLabel(&dialog, "Download to quarantine");
    ok(button != nullptr, "the Download to quarantine button exists");

    // Opening the public report needs a digest, so the button starts disabled
    // and becomes usable only after a hash exists. Its label sits next to the
    // upload button, which is the action that waits for the analysis.
    Fl_Widget* report = byLabel(&dialog, "Ver informe");
    ok(report != nullptr,
       "the dialog has a button to open the VirusTotal report");
    ok(report && !static_cast<Fl_Button*>(report)->active(),
       "the report button is disabled until there is a SHA-256");
    if (!button) {
        testsupport::removeScratchConfig("add_torrent_dialog_hash");
        printf("\nadd torrent dialog hash checks=%d failures=%d\n", checks,
               failures);
        return 1;
    }

    // Magnet-added, before the metadata probe answers: there is no file
    // list yet, so the button has nothing to target. When metadata
    // arrives the dialog shows the files (fetchMagnetFileList() ->
    // showFiles()); the flow past that point is pinned by
    // torrent_file_hash.
    ok(!static_cast<Fl_Button*>(button)->active(),
       "the button is not usable until the magnet's file list is known");

    // A file list -- what the search row gives a dialog, or the .torrent
    // loader gives one -- puts the button in the working state.
    std::vector<TorrentFileEntry> files;
    TorrentFileEntry entry;
    entry.fileIndex = 0;
    entry.path = "setup.zip";
    entry.size = 408;
    entry.executable = true;
    files.push_back(entry);
    dialog.setFileList(files);

    ok(static_cast<Fl_Button*>(button)->active(),
       "the button is enabled once there are files to hash");

    // The path the user asked to see is the one the dialog shows: the
    // quarantine folder is where the pieces are isolated. Click the button
    // the way the user does; the synchronous part of the flow shows the path
    // before any piece is fetched.
    button->callback()(button, button->user_data());
    Fl::wait(0.05);
    Fl_Text_Display* display = textDisplay(&dialog);
    const std::string downloadText =
        display && display->buffer() ? display->buffer()->text() : "";
    ok(downloadText.find("Checking the hash with VirusTotal") ==
           std::string::npos,
       "starting a quarantine download does not ask a provider on its own");

    // The quarantine path label is the box that starts with "Quarantine
    // (files"; other widgets can start with "Quarantine" (the check line of
    // the flow, the small print) and must not be matched.
    Fl_Widget* path = byLabelPrefix(&dialog, "Quarantine (files");
    ok(path != nullptr,
       "the dialog shows the quarantine path while the hash is calculated");
    ok(countBoxPrefixWith(&dialog, "Permissions:", "files here cannot run") >=
           1,
       "the quarantine folder shows its own permissions line saying files "
       "here cannot run");
    Fl_Widget* openButton = byLabel(&dialog, "Abrir carpeta");
    ok(openButton != nullptr,
       "the dialog has a button to open the quarantine folder");
    ok(openButton && static_cast<Fl_Button*>(openButton)->active(),
       "the button is enabled while a quarantine folder exists");

    // The click started a task whose flow is pinned by torrent_file_hash. The
    // dialog cancels it when the scope ends, but the thread belongs to
    // WorkerRegistry, so the run is joined here, exactly as main() does after
    // Fl::run(). Leaving it for process exit is what this test used to do, and
    // a worker still tearing a libtorrent session down while the runtime is
    // shutting down hangs instead of exiting: it has cost this suite its 600 s
    // timeout three times.
    const auto joinStart = std::chrono::steady_clock::now();
    WorkerRegistry::instance().joinAll();
    const std::chrono::duration<double> joinElapsed =
        std::chrono::steady_clock::now() - joinStart;
    ok(joinElapsed.count() < 30.0,
       "the quarantine worker is joined before exit");

    testsupport::section("Check hash only asks with the metadata digest");
    {
        const std::string hash(64, 'a');
        auto provider = std::make_shared<CountingProvider>();
        ReputationService fake({provider});
        AddTorrentDialog hashDialog;
        hashDialog.setReputationService(&fake);
        TorrentFileEntry hashed;
        hashed.fileIndex = 0;
        hashed.path = "setup.exe";
        hashed.size = 123;
        hashed.executable = true;
        hashed.sha256 = hash;
        hashed.sha256Complete = true;
        hashDialog.setFileList({hashed});

        Fl_Widget* check = byLabel(&hashDialog, "Check hash only");
        ok(check != nullptr, "the hash-only button is present with a digest");
        if (check) {
            check->callback()(check, check->user_data());
            const auto deadline =
                std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (provider->queries.load() == 0 &&
                   std::chrono::steady_clock::now() < deadline) {
                Fl::wait(0.05);
            }
            while (fake.pending() > 0 &&
                   std::chrono::steady_clock::now() < deadline) {
                Fl::wait(0.05);
            }
            Fl::wait(0.1);
            ok(provider->queries.load() == 1,
               "one explicit click asks the fake provider exactly once");
            ok(provider->seen == hash,
               "the provider receives only the 64-character SHA-256");
            const ReputationResult cached = fake.find(hash);
            ok(cached.state == ReputationState::Known,
               "the answer reaches the service cache");
            Fl_Text_Display* display = textDisplay(&hashDialog);
            const std::string shown =
                display && display->buffer() ? display->buffer()->text() : "";
            ok(shown.find(hash) != std::string::npos,
               "the verdict keeps the digest it is based on on screen");
            ok(shown.find("VirusTotal") != std::string::npos,
               "the provider's answer is on screen");
            Fl_Widget* upload = byLabel(&hashDialog, "Upload to VirusTotal");
            ok(upload && !static_cast<Fl_Button*>(upload)->active(),
               "checking a hash alone does not upload a file");
        }
    }

    testsupport::section("automatic upload needs both a result and the box");
    ok(!AddTorrentDialogFileHash::shouldAutoUpload(true, false),
       "a successful download with the box off does not auto-upload");
    ok(!AddTorrentDialogFileHash::shouldAutoUpload(false, true),
       "a failed download never auto-uploads");
    ok(AddTorrentDialogFileHash::shouldAutoUpload(true, true),
       "only a successful download with the box checked auto-uploads");

    testsupport::removeScratchConfig("add_torrent_dialog_hash");
    printf("\nadd torrent dialog hash checks=%d failures=%d\n", checks,
           failures);
    return failures ? 1 : 0;
}
