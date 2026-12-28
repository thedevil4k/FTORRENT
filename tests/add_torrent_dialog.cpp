// The "Check archive" button of the Add Torrent dialog.
//
// The button used to follow only the check boxes. Fl_Check_Browser toggles a
// check box when a row is selected, so clicking the (checked) .zip/.rar to look
// at it unchecked it and disabled the button: the one gesture the user makes to
// choose the archive was the gesture that made the check impossible. These
// checks pin the intended behaviour: an archive anywhere in the list is enough,
// and the highlighted row is the target even after the click unchecked it.
#include "AddTorrentDialog.h"
#include "ProtectedDownload.h"
#include "SecurityFileBrowser.h"
#include "SettingsManager.h"
#include "TorrentFileList.h"
#include "test_support.h"
#include "torrent_fixture.h"

#include <FL/Fl_Button.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Check_Browser.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Widget.H>

#include <cstring>
#include <filesystem>
#include <functional>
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

Fl_Check_Browser* checkBrowser(Fl_Widget* widget) {
    if (auto* browser = dynamic_cast<Fl_Check_Browser*>(widget)) return browser;
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            if (Fl_Check_Browser* found = checkBrowser(group->child(i))) {
                return found;
            }
        }
    }
    return nullptr;
}

void collectInputs(Fl_Widget* widget, std::vector<Fl_Input*>& out) {
    if (auto* input = dynamic_cast<Fl_Input*>(widget)) out.push_back(input);
    if (Fl_Group* group = widget->as_group()) {
        for (int i = 0; i < group->children(); ++i) {
            collectInputs(group->child(i), out);
        }
    }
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

// The path in the Save to field, wherever it sits among the dialog's inputs.
bool showsSavePath(const std::vector<Fl_Input*>& inputs,
                   const std::string& path) {
    for (const Fl_Input* input : inputs) {
        if (input->value() &&
            ProtectedDownload::samePath(input->value(), path)) {
            return true;
        }
    }
    return false;
}

TorrentFileEntry file(int index, const char* path, bool executable = false) {
    TorrentFileEntry entry;
    entry.fileIndex = index;
    entry.path = path;
    entry.size = 1024;
    entry.executable = executable;
    return entry;
}

} // namespace

int main() {
    testsupport::useScratchConfig("add_torrent_archive");

    namespace fs = std::filesystem;
    const fs::path protectedFolder =
        fs::temp_directory_path() / "ftorrent-add-dialog-protected";
    std::error_code ec;
    fs::remove_all(protectedFolder, ec);
    {
        auto& settings = SettingsManager::instance();
        settings.load();
        settings.setProtectedDownloadFolder(protectedFolder.string());
        settings.setProtectedDownloadEnabled(true);
        settings.save();
    }

    {
        AddTorrentDialog dialog;
        testsupport::forceLayout(&dialog);

        testsupport::section("the protected folder prefills the save path");
        std::vector<Fl_Input*> inputs;
        collectInputs(&dialog, inputs);
        testsupport::ok(showsSavePath(inputs, protectedFolder.string()),
                        "the Save to field starts in the protected folder");

        // The user has to be able to see, before downloading, what the chosen
        // folder allows and whether it is the sealed one.
        Fl_Box* permissions = boxStartingWith(&dialog, "Permissions:");
        testsupport::ok(permissions != nullptr,
                        "the save folder's permissions are shown");
        if (permissions) {
            const std::string text =
                permissions->label() ? permissions->label() : "";
            testsupport::ok(text.find("read") != std::string::npos,
                            "read access is reported for the save folder");
            testsupport::ok(text.find("write") != std::string::npos,
                            "write access is reported for the save folder");
            testsupport::ok(text.find("files here cannot run") !=
                                std::string::npos,
                            "the sealed folder says files cannot run in it");
        }
        Fl_Box* protection = boxStartingWith(&dialog, "Protected folder");
        testsupport::ok(protection != nullptr,
                        "the sealed folder is named as such");

        if (showsSavePath(inputs, protectedFolder.string())) {
            for (Fl_Input* input : inputs) {
                if (input->value() &&
                    ProtectedDownload::samePath(input->value(),
                                                protectedFolder.string())) {
                    input->value(
                        (protectedFolder / "one-download").string().c_str());
                    input->do_callback();
                    break;
                }
            }
            testsupport::ok(!showsSavePath(inputs, protectedFolder.string()),
                            "one download can still pick another folder");
            Fl_Box* changed = boxStartingWith(&dialog, "Not the protected");
            testsupport::ok(
                changed != nullptr,
                "leaving the protected folder is stated, not hidden");
            auto& settings = SettingsManager::instance();
            testsupport::ok(ProtectedDownload::samePath(
                                settings.getProtectedDownloadFolder(),
                                protectedFolder.string()),
                            "changing the field did not move the default");
        }

        // The window is planned from a vertical offset table; two labels
        // drawn on top of each other was the failure that table replaced.
        // No two visible children may share a pixel, except the panel, which
        // is the box that contains all of the security rows.
        testsupport::section("layout");
        testsupport::ok(dialog.w() == 520,
                        "the dialog is the width the panel was planned for");
        testsupport::ok(dialog.h() == 942,
                        "the dialog is tall enough for the whole panel");
        std::vector<Fl_Widget*> visible;
        for (int i = 0; i < dialog.children(); ++i) {
            Fl_Widget* child = dialog.child(i);
            if (!child->visible()) continue;
            if (child->box() == FL_THIN_DOWN_BOX) continue;
            visible.push_back(child);
        }
        bool overlap = false;
        std::string firstOverlap;
        for (std::size_t i = 0; i < visible.size(); ++i) {
            for (std::size_t j = i + 1; j < visible.size(); ++j) {
                const Fl_Widget* a = visible[i];
                const Fl_Widget* b = visible[j];
                const bool hit =
                    a->x() < b->x() + b->w() && b->x() < a->x() + a->w() &&
                    a->y() < b->y() + b->h() && b->y() < a->y() + a->h();
                if (hit && !overlap) {
                    overlap = true;
                    firstOverlap = std::string(a->label() ? a->label() : "?") +
                                   " / " + (b->label() ? b->label() : "?");
                }
            }
        }
        testsupport::ok(!overlap, "no two visible widgets share pixels%s%s",
                        overlap ? " -> " : "",
                        overlap ? firstOverlap.c_str() : "");

        Fl_Check_Browser* browser = checkBrowser(&dialog);
        Fl_Button* check =
            dynamic_cast<Fl_Button*>(byLabel(&dialog, "Check archive"));
        testsupport::ok(browser != nullptr, "the dialog has a file browser");
        testsupport::ok(check != nullptr,
                        "the dialog has a Check archive button");
        if (!browser || !check) {
            testsupport::removeScratchConfig("add_torrent_archive");
            return testsupport::report("add_torrent_dialog");
        }

        const TorrentFileEntry exe = file(0, "crack/rufus-4.1.exe", true);
        const TorrentFileEntry zip = file(1, "crack/tools.zip");
        const TorrentFileEntry rar = file(2, "crack/data.rar");

        dialog.setFileList({exe, zip, rar});
        testsupport::forceLayout(&dialog);
        testsupport::ok(check->active(),
                        "a checked .zip enables the button without a click");

        // Every row carries its own answer, not only the summary under the
        // list: the executable is maximum risk and each container names its
        // kind with the same badge the search rows use.
        auto* styled = dynamic_cast<SecurityFileBrowser*>(browser);
        testsupport::ok(styled != nullptr,
                        "the file list draws per-file security rows");
        if (styled) {
            const auto hasBadge = [styled](int row, ContentBadge badge) {
                for (ContentBadge found : styled->rowBadges(row)) {
                    if (found == badge) return true;
                }
                return false;
            };
            testsupport::ok(styled->rowRisk(1) == RiskLevel::Critical,
                            "an executable row is at maximum risk");
            testsupport::ok(hasBadge(1, ContentBadge::NativeExecutable),
                            "the executable row carries the executable icon");
            testsupport::ok(hasBadge(2, ContentBadge::Archive),
                            "a .zip row carries the archive icon");
            testsupport::ok(hasBadge(3, ContentBadge::Archive),
                            "a .rar row carries the archive icon");
        }

        dialog.setFileList(
            {file(0, "movie.mkv"), file(1, "disc.iso"), file(2, "pack.zip")});
        testsupport::forceLayout(&dialog);
        if (styled) {
            const auto hasBadge = [styled](int row, ContentBadge badge) {
                for (ContentBadge found : styled->rowBadges(row)) {
                    if (found == badge) return true;
                }
                return false;
            };
            testsupport::ok(hasBadge(1, ContentBadge::Video),
                            "a .mkv row carries the video icon");
            testsupport::ok(hasBadge(2, ContentBadge::DiscImage),
                            "an .iso row carries the disc-image icon");
            testsupport::ok(hasBadge(3, ContentBadge::Archive),
                            "a .zip row keeps the archive icon");
            testsupport::ok(styled->rowRisk(1) == RiskLevel::Low,
                            "a video row stays low risk");
            testsupport::ok(styled->rowRisk(2) == RiskLevel::Medium,
                            "a disc image is medium risk");
        }

        dialog.setFileList({exe, zip, rar});
        testsupport::forceLayout(&dialog);

        // What a click on the .zip row does: select it (which unchecks it) and
        // run the callback the dialog registered. item_at() is public from
        // FLTK 1.4; 1.3 has no public way to reach a row, so there the check
        // box and the callback are driven directly.
#if FL_MAJOR_VERSION > 1 || FL_MINOR_VERSION >= 4
        browser->select(browser->item_at(2), 1, 1);
#else
        browser->checked(2, 0);
        browser->do_callback();
#endif
        testsupport::forceLayout(&dialog);
        testsupport::ok(!browser->checked(2),
                        "selecting a checked row toggles its check box");
        testsupport::ok(check->active(),
                        "the highlighted .zip keeps the button enabled");
#if FL_MAJOR_VERSION > 1 || FL_MINOR_VERSION >= 4
        testsupport::ok(browser->value() == 2,
                        "the clicked row is the one the button targets");
#endif

        // A .rar deeper in the list works too, even when it is not checked.
#if FL_MAJOR_VERSION > 1 || FL_MINOR_VERSION >= 4
        browser->select(browser->item_at(3), 1, 1);
        testsupport::forceLayout(&dialog);
        testsupport::ok(check->active(),
                        "a highlighted .rar keeps the button enabled");
#endif

        dialog.setFileList({exe});
        testsupport::forceLayout(&dialog);
        testsupport::ok(!check->active(),
                        "a list without .zip/.rar disables the button");

        testsupport::section(
            "a huge list is capped and the rest is on request");
        std::vector<TorrentFileEntry> many;
        many.reserve(AddTorrentDialog::FILE_ROW_CAP + 3);
        for (int i = 0; i < AddTorrentDialog::FILE_ROW_CAP + 3; ++i) {
            const std::string path = "data/file" + std::to_string(i) + ".bin";
            many.push_back(file(i, path.c_str()));
        }
        dialog.setFileList(many);
        testsupport::forceLayout(&dialog);
        testsupport::ok(browser->nitems() == AddTorrentDialog::FILE_ROW_CAP,
                        "only the first rows are added to the browser");
        auto* showAll = dynamic_cast<Fl_Button*>(byLabel(&dialog, "Show all"));
        testsupport::ok(showAll != nullptr && showAll->visible(),
                        "the remaining rows have a button");

        // Uncheck a shown row, let the dialog copy the browser state into the
        // model, then add the rest: the choice must survive the expansion.
        browser->checked(2, 0);
        browser->do_callback();
        if (showAll) showAll->do_callback();
        testsupport::forceLayout(&dialog);
        testsupport::ok(browser->nitems() == static_cast<int>(many.size()),
                        "showing all adds every row");
        testsupport::ok(browser->checked(2) == 0,
                        "the row unchecked before is still unchecked");
        testsupport::ok(browser->checked(3) == 1,
                        "a row that was not shown stayed selected");
    }

    {
        auto& settings = SettingsManager::instance();
        settings.setProtectedDownloadEnabled(false);
        settings.setProtectedDownloadFolder("");
        settings.save();
    }

    testsupport::section("Priority and Start immediately reach the result");
    {
        const fs::path priorityRoot =
            fs::temp_directory_path() / "ftorrent-add-dialog-priority";
        const fs::path torrentPath =
            testsupport::writeTestTorrent(priorityRoot);
        AddTorrentDialog dialog;
        dialog.setTorrentPath(torrentPath.string());
        testsupport::forceLayout(&dialog);

        Fl_Choice* priority = nullptr;
        Fl_Check_Button* startNow = dynamic_cast<Fl_Check_Button*>(
            byLabel(&dialog, "Start download immediately"));
        Fl_Button* ok = dynamic_cast<Fl_Button*>(byLabel(&dialog, "OK"));
        std::function<void(Fl_Widget*)> findChoice = [&](Fl_Widget* w) {
            if (auto* c = dynamic_cast<Fl_Choice*>(w)) priority = c;
            if (Fl_Group* g = w->as_group())
                for (int i = 0; i < g->children(); ++i) findChoice(g->child(i));
        };
        findChoice(&dialog);
        testsupport::ok(priority && startNow && ok,
                        "the priority choice, start checkbox and OK exist");
        if (priority && startNow && ok) {
            priority->value(1); // High in the dialog's menu order
            startNow->value(0);
            ok->do_callback();
            testsupport::ok(dialog.getPriority() == QueuePolicy::Priority::High,
                            "the High choice becomes High for the queue");
            testsupport::ok(!dialog.getStartImmediately(),
                            "unchecking Start immediately is kept");
        }
        fs::remove_all(priorityRoot, ec);
    }

    fs::remove_all(protectedFolder, ec);
    testsupport::removeScratchConfig("add_torrent_archive");
    return testsupport::report("add_torrent_dialog");
}
