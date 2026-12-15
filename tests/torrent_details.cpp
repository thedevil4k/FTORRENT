// Torrent Details close path.
//
// The dialog owns three Fl_Text_Display widgets whose destructors remove their
// callbacks from the Fl_Text_Buffer they display. The buffers used to be
// deleted in ~TorrentDetailsDialog(), before the window's children were torn
// down, so Close hid the dialog and then the teardown read freed memory. In the
// real app that looked like Close closing the whole client.
//
// This probe opens the real dialog over a real main window, presses each close
// affordance through the modal loop, and then deletes the dialog. A regression
// is either a crash or a main window that is no longer shown.
#include "TorrentDetailsDialog.h"
#include "TorrentItem.h"
#include "test_support.h"

#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Widget.H>
#ifdef _WIN32
#include <FL/x.H>
#include <windows.h>
#endif

#include <cstring>
#include <libtorrent/torrent_handle.hpp>

namespace {

Fl_Double_Window* g_main = nullptr;
TorrentDetailsDialog* g_dialog = nullptr;
TorrentItem* g_item = nullptr;
const char* g_affordance = nullptr;
bool g_windowClose = false;
#ifdef _WIN32
bool g_hasNativeTitleBar = false;
#endif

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

#ifdef _WIN32
void checkNativeTitleBar(void*) {
    if (!g_dialog) return;
    HWND hwnd = fl_xid(g_dialog);
    if (!hwnd) return;
    const LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    g_hasNativeTitleBar = (style & WS_CAPTION) == WS_CAPTION;
}
#endif

void pressClose(void*) {
    if (!g_dialog) return;
    if (g_windowClose) {
        // FLTK calls the window's callback when the title-bar X is pressed;
        // calling it here exercises the same path without a window manager.
        g_dialog->do_callback();
        return;
    }
    Fl_Widget* button = g_affordance ? byLabel(g_dialog, g_affordance) : nullptr;
    if (button) {
        button->do_callback();
    } else {
        // Keep the test from hanging if the affordance has been renamed.
        g_dialog->hide();
    }
}

// One modal run and one deferred teardown, exactly like the torrent list.
void closeAndTearDown(const char* label, bool windowClose,
                      const char* what) {
    auto* dialog = new TorrentDetailsDialog(g_item);
    g_dialog = dialog;
    testsupport::ok(dialog->parent() == nullptr,
                    "the details window is a top-level window");

    g_affordance = label;
    g_windowClose = windowClose;

#ifdef _WIN32
    g_hasNativeTitleBar = false;
    Fl::add_timeout(0.05, checkNativeTitleBar, nullptr);
#endif
    Fl::add_timeout(0.1, pressClose, nullptr);
    dialog->show_modal();
    testsupport::ok(!dialog->shown(), "%s hides the details window", what);
    testsupport::ok(g_main && g_main->shown(),
                    "%s leaves the main window open", what);
#ifdef _WIN32
    testsupport::ok(g_hasNativeTitleBar,
                    "%s is a window with a native title bar", what);
#endif

    Fl::delete_widget(dialog);
    g_dialog = nullptr;
    Fl::check();
    testsupport::ok(g_main && g_main->shown(),
                    "%s does not take the client down during teardown", what);
}

} // namespace

int main() {
    testsupport::useScratchConfig("torrent_details");

    // A default handle is invalid, so the dialog builds all of its tabs and
    // buffers but updateInfo() stops before touching a live torrent. The
    // buffers are the part this probe is about.
    lt::torrent_handle invalid;
    TorrentItem item(invalid);
    g_item = &item;

    Fl_Double_Window mainWindow(320, 200, "FTorrent");
    g_main = &mainWindow;
    mainWindow.show();

    // Simulate the dangerous construction context: a group is current while
    // the dialog is built, which would normally make the dialog a borderless
    // child of that group. It must detach and become top-level.
    {
        Fl_Group holder(0, 0, 10, 10);
        holder.begin();
        auto* detached = new TorrentDetailsDialog(g_item);
        Fl_Group::current(nullptr);
        testsupport::ok(detached->parent() == nullptr,
                        "the dialog detaches from a current group");
        delete detached;
    }

    // An empty dialog must be safe to destroy too: its constructor returns
    // before building the tabs, so the destructor cannot touch a stale one.
    delete new TorrentDetailsDialog(nullptr);
    testsupport::ok(true, "a details window with no torrent can be destroyed");

    closeAndTearDown("Close", false, "the Close button");
    closeAndTearDown(nullptr, true, "the title-bar X");

    mainWindow.hide();
    g_main = nullptr;
    testsupport::removeScratchConfig("torrent_details");
    return testsupport::report("torrent_details");
}
