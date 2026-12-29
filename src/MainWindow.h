#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Pack.H>
#include <FL/Fl_Box.H>
#include <memory>
#include <future>
#include "ToolbarLayout.h"
#include "TorrentManager.h"
#include "TorrentListWidget.h"
#include "PreferencesDialog.h"
#include "AddTorrentDialog.h"
#include "TorrentDetailsDialog.h"
#include "SearchResultsWidget.h"
#include "SearchEngine.h"
#include "Favorites.h"
#include <thread>
#include <atomic>
#include <mutex>
#include <deque>
#include <map>
#include <string>
#include <vector>

// Menu rows carry no images at all: image parts of menu labels proved
// unrenderable on some FLTK builds (blank rows), while plain text always
// draws. Status travels as a colored "●" prefix instead.
#ifdef _WIN32
#include <shellapi.h>
#define WM_TRAY_MESSAGE (WM_USER + 1)
#endif

/**
 * @brief FTorrent main window
 *
 * Contains the menu, toolbar, torrent list and status bar.
 * Inspired by qBittorrent/Transmission.
 */

class MainWindow : public Fl_Double_Window {
public:
    MainWindow(int w, int h, const char* title);
    ~MainWindow();

    static constexpr const char* VERSION = "0.6.0";

    // False once the window is destroyed: worker threads check it before
    // handing results back, so a search in flight cannot touch freed memory.
    static bool isAlive() { return s_alive; }

    // Window management
    void show() override;
    int handle(int event) override;
    void resize(int x, int y, int w, int h) override;

    // TorrentManager integration
    void setTorrentManager(TorrentManager* manager);

    // Update UI
    void updateUI();
    void updateStatusBar();
    void updateToolbar();

    // Theme
    void applyTheme();
    void toggleDarkMode();
    void toggleNetworkLimit();
    void toggleCensorship();

    // Syncs the censor (eye) button with m_censored / m_showPublicIp
    void updateCensorButtonState();

    // Actions
    // True when the user confirmed and the torrent was handed to the session.
    // Callers may ignore the result; search uses it to stay on the results
    // when the dialog is cancelled. prefilledFiles lists the magnet's files in
    // torrent order (empty when unknown): the dialog shows one checkbox each.
    // prefilledTorrentUrl and prefilledBody are the .torrent link and bytes the
    // search row already holds, so the dialog's archive check needs no second
    // metadata exchange.
    bool showAddTorrentDialog(
        const std::string& prefilledPath = "",
        const std::string& prefilledMagnet = "",
        const std::vector<TorrentFileEntry>& prefilledFiles = {},
        const std::string& prefilledTorrentUrl = "",
        const std::string& prefilledBody = "");
    void showCreateTorrentDialog();
    void showPreferencesDialog();
    // The provider keys, moved out of Preferences: the shield button in the
    // toolbar opens them, so the user reaches them in one click.
    void showSecurityDialog();
    void showAboutDialog();

    // Torrent actions
    void toggleSelectedTorrents();
    // The confirmation dialog asks whether the files go too, so there is no
    // deleteFiles argument: a caller cannot pre-answer the user's question.
    void removeSelectedTorrents();

    // Waits for every engine-probe and search worker to finish (in-flight
    // requests abort at once: s_alive is already false, which is their stop
    // condition). Idempotent: safe to call twice, and the destructor calls it
    // too. main() and the tests call it because neither deletes the window.
    void shutdownEngineProbes();

private:
    // UI Components
    // The bar and the row of buttons are separate widgets. The group is the
    // 44px strip; the pack inside it is 34px, because Fl_Pack stretches its
    // children to ITS OWN height and the buttons have to be the ones that get
    // padding, not the strip.
    Fl_Group* m_toolbar;
    Fl_Pack* m_toolbarPack;
    Fl_Group* m_statusGroup;
    // Elastic spacers at both ends of the pack: their widths are the margins
    // that centre the rest of the bar in the window. Fl_Pack shrinks to its
    // children, so both ends are needed for the block to land in the middle.
    Fl_Box* m_leadSpacer;
    Fl_Box* m_trailSpacer;
    Fl_Button* m_btnAdd;
    Fl_Button* m_btnCreate;
    Fl_Box* m_spacer1;
    Fl_Box* m_spacer2;
    Fl_Button* m_btnPrefs;
    // Opens the Security window (provider keys). Icon only, like the other
    // fixed-size buttons.
    Fl_Button* m_btnSecurity;
    Fl_Button* m_btnTogglePause;
    Fl_Button* m_btnRemove;
    Fl_Button* m_darkModeBtn;
    Fl_Button* m_btnSearch;
    // Opens the network monitor: connections and engine events.
    Fl_Button* m_btnNetwork;
    TorrentListWidget* m_torrentList;

    // Reachability of each search engine, shown as a dot in the engine
    // dropdown: green = answered, red = unreachable, amber = being checked,
    // gray = not checked yet. Green means the host answered, not that its
    // results are good.
    enum class EngineStatus { Unknown, Checking, Up, Down };
    // Search view (shown in place of the torrent list)
    Fl_Group* m_searchView;
    Fl_Input* m_searchInput;
    Fl_Button* m_btnSearchGo;
    Fl_Button* m_btnSearchCancel;
    // Takes the Search button's place while a mobile-style multi selection is
    // active: adds every checked result at once.
    Fl_Button* m_btnAddChecked;
    // Opens the saved favorites (magnet links the user flagged); its label
    // turns to "Back" while the favorites list is shown in the table.
    Fl_Button* m_btnFavorites;
    Fl_Choice* m_choiceSearchEngine;
    // Category for the selected engine (only visible when it declares more
    // than one). Width is reclaimed by the query field when hidden.
    Fl_Choice* m_choiceSearchCategory;
    Fl_Box* m_searchStatus;
    SearchResultsWidget* m_searchResults;
    bool m_searching;
    // True while the results table holds the Favorites list instead of a
    // search's rows. Filled from Favorites::entries() by
    // refreshFavoritesView().
    bool m_showingFavorites = false;
    // User-marked torrents, kept by magnet link in config/favorites.txt.
    Favorites m_favorites;
    // Set when the user cancels: the worker checks it and stops early
    std::atomic<bool> m_searchCancelled;
    // Incremented on every search. A thread whose number is no longer the
    // current one has been superseded and must not touch the UI state.
    std::atomic<unsigned long> m_searchGeneration;
    // One future per engine per search. Unlike a detached thread, these are
    // owned: finished ones are reaped at the start of the next search and the
    // rest are waited for at shutdown, so none can touch FLTK after teardown.
    // UI thread only.
    std::vector<std::future<void>> m_searchWorkers;
    // Status line text saved when selection mode starts, restored when it ends.
    std::string m_selectionStatusBackup;

    // Which view is currently visible
    bool m_showSearchView;
    Fl_Box* m_statusBar;
    Fl_Button* m_btnCensor;
    Fl_Button* m_btnLimit;
    // RAM mode is a cycling button, not a dropdown: every click moves to the
    // next mode (NORMAL -> TURBO -> ECO -> NORMAL) and the button always shows
    // the current icon plus its name. A dropdown hid the mode behind a popup
    // whose rows could not be trusted to draw.
    Fl_Button* m_btnRamMode;
    bool m_limitModerate;
    // The background the limit button had before it ever turned magenta, i.e.
    // the one every other button in the toolbar uses.
    Fl_Color m_limitIdleColor;
    bool m_censored;
    bool m_showPublicIp;

    // The theme is not a preference any more. It is true from the moment the
    // window is built and nothing but the toolbar button can change it, so no
    // settings.ini can hand the light theme over to the next launch.
    bool m_darkMode;

    // How much room the toolbar had when it was last laid out, as a level of
    // detail. The policy behind the number lives in ToolbarLayout.
    ToolbarLayout::Level m_toolbarLevel;
    // How much spare width the bar was last laid out for. The level alone is
    // not enough to tell whether the layout needs redoing: widening the window
    // inside the same level still has to move the block and re-centre it.
    int m_toolbarSlack;

    // False once the window is destroyed: worker threads check it before
    // handing results back, so a search in flight cannot touch freed memory.
    static std::atomic<bool> s_alive;

    // Fl::awake() only accepts a plain function pointer, so a worker thread
    // cannot carry its results inside a capturing lambda. They are parked here
    // under a mutex instead, and the callback (which receives "this") picks
    // them up on the UI thread.
    // One thing a search worker reports to the UI thread. A search may run
    // several engines at once, so every message says which engine it came from
    // and the UI keeps a per-engine state instead of a single "done" flag.
    struct SearchEvent {
        enum class Kind { Batch, Stage, EngineDone };
        Kind kind = Kind::Batch;
        std::string engine;
        std::vector<SearchResult> batch; // Batch only
        std::string text;                // Stage line, or EngineDone's error
        bool ok = true;                  // EngineDone: finished without error
        // The search this message belongs to. Checked again on the UI thread,
        // so a message parked before a cancel or a new search is dropped
        // instead of painting rows into a table that has moved on.
        unsigned long generation = 0;
    };
    // Progress of one engine, touched only on the UI thread. 'running' ends
    // when that engine reports EngineDone, whatever the others are doing: one
    // slow or blocked site never holds up the rest.
    struct EngineState {
        bool running = true;
        bool failed = false;
    };

    // Fl::awake() takes a plain function pointer, so the handlers that bring
    // worker results back to the UI are static members: that way they keep
    // access to the private state they need.
    static void handleSearchEvents(void* data);
    static void handleStatusRefresh(void* data);
    std::mutex m_searchMutex;
    // Everything the workers posted, in the order they posted it. A queue and
    // not a single slot: Fl::awake() only queues the handler, not the payload,
    // so two messages back to back used to overwrite each other and a batch
    // was lost without a trace. The handler drains all of them per wake, and
    // appends their batches in one go so a burst costs one repaint.
    std::deque<SearchEvent> m_pendingEvents;
    // UI-thread only: which engines this search started, and how each is doing.
    std::map<std::string, EngineState> m_engineStates;

    // Manager
    TorrentManager* m_manager;

    // Last known reachability per engine name; absent means not checked yet.
    // Shown as a colored bullet prefixing the engine name ("● X"): green =
    // answered, red = unreachable, gray = not checked yet. Text-only by
    // design, so every backend draws it.
    std::map<std::string, EngineStatus> m_engineStatus;
    // The reachability probe runs once per session, the first time the search
    // view is opened, so startup and the torrent list never pay for it.
    bool m_engineStatusChecked;
    // Probe workers. Joinable, never detached: a detached probe doing a
    // blocking GET outlives main() and dies inside teardown (curl/WinInet
    // already half gone), which is a segfault at exit. Touched only on the
    // UI thread (launch here, join in shutdownEngineProbes()).
    std::vector<std::thread> m_engineProbes;
    // Tells in-flight probes to abort at once, so the join never waits out a
    // full timeout (matters for the test suite, where s_alive never falls).
    std::atomic<bool> m_probesStop;
    // Probes still to answer. UI-thread only: startEngineStatusCheck() counts
    // them, applyEngineStatus() retires them. While one is left the status
    // line shows an animated "Checking search engines" instead of leaving the
    // user to guess whether the gray dots mean "slow" or "broken".
    int m_engineChecksPending = 0;
    int m_engineCheckFrame = 0;
    // True while the checking line owns the status box. A search takes it
    // over and clears this, so a late probe answer cannot overwrite the search.
    bool m_engineCheckOwnsStatus = false;
    // Display strings of the engine menu ("● Name"), in menu order. Owns the
    // text the rows show, so updates never dangle whatever copy semantics a
    // given FLTK release uses for add()/label(). Rebuilt with the menu.
    std::vector<std::string> m_engineLabels;
    // Row of the "Re-check engines" action inside the engine dropdown, or -1
    // while no menu has been built. It is an action, not an engine: the
    // callback puts the previous selection back before asking again, so a
    // search can never be aimed at this row.
    int m_engineRecheckRow = -1;
    // The engine row to return to after the action row was picked (0 is the
    // all-engines mode, which is a real choice too).
    int m_engineChoicePrevious = 0;
    // The dropdown callback: selecting an engine updates the category menu;
    // selecting the action row asks the reachability question again.
    void onEngineChoicePicked();

    // Icons
    Fl_Image* m_brightIcon;
    Fl_Image* m_darkIcon;
    Fl_Image* m_addIcon;
    Fl_Image* m_createIcon;
    Fl_Image* m_ecoIcon;
    Fl_Image* m_normalIcon;
    Fl_Image* m_turboIcon;
    Fl_Image* m_eyeOpenedIcon;
    Fl_Image* m_eyeClosedIcon;
    // Supplied as PNGs. Unlike the eye icons these never change with the
    // theme, so they are loaded once and never reloaded.
    Fl_Image* m_findIcon;
    Fl_Image* m_limitIcon;
    Fl_Image* m_securityIcon;
    // Drawn, not loaded: the same mark the Favorites column draws, and its
    // colour is resolved when it is painted so the theme flip needs no reload.
    Fl_Image* m_favoritesIcon;

    // Latency measurement
    int m_latency = -1;
    int m_latencyTicker = 0;
    // Counts 100 ms ticks; the engine snapshot runs every other one.
    int m_engineTicker = 0;

    // Layout constants
    static constexpr int MENU_HEIGHT = 0;
    static constexpr int TOOLBAR_HEIGHT = ToolbarLayout::kBarHeight;
    static constexpr int STATUS_HEIGHT = 25;
    // Search bar sits right under the toolbar; the status line under it
    static constexpr int SEARCH_BAR_HEIGHT = 35;
    static constexpr int SEARCH_STATUS_HEIGHT = 18;

    // UI Creation
    void createToolbar();
    void createTorrentList();
    void createStatusBar();
    void createSearchView();
    void layoutSearchView();
    void layoutSearchViewContents(int available);
    void switchView(bool showSearch);
    void startSearch();
    // Cancels the running search and waits for its workers. Called by
    // shutdownEngineProbes(), so main() and the destructor already reach it.
    void shutdownSearchWorkers();
    void updateEngineChoice();
    // Engine reachability dots. startEngineStatusCheck() launches one joinable
    // probe per enabled engine (HttpClient only, no new libraries) and each
    // result comes back through Fl::awake() to applyEngineStatus(), which runs
    // on the UI thread. engineMenuIndex() maps an engine name to its dropdown
    // row, or -1 when it is not listed.
    //
    // The automatic check runs once, when the search view is first opened.
    // 'force' is the user asking again from the dropdown's action row: it runs
    // the same probes and re-colours the same rows. Nothing starts after
    // shutdownEngineProbes() (m_probesStop).
    void startEngineStatusCheck(bool force = false);
    void applyEngineStatus(const std::string& name, bool up);
    // Recolors one row, keeping the label text owned by m_engineLabels.
    void setEngineStatus(const std::string& name, EngineStatus status);
    // The "Checking search engines" line: written when a probe starts,
    // advanced by the UI timer, and removed when the last one answers.
    void updateEngineCheckStatus();
    void animateEngineCheck();
    void stopEngineCheckAnimation();
    int engineMenuIndex(const std::string& name) const;
    // Status of an engine plus the row color carrying it. Unknown engines
    // render gray; the map simply has no entry for them yet.
    EngineStatus engineStatusOf(const std::string& name) const;
    static Fl_Color engineColor(EngineStatus status);
    static std::string engineLabel(const std::string& name);
    struct EngineStatusDelivery {
        MainWindow* win;
        std::string name;
        bool up;
    };
    static void handleEngineStatus(void* data);
    void updateCategoryChoice();
    void setSearchStatus(const std::string& text);
    // Worker side: park one message and wake the UI thread. 'generation' is the
    // search the worker belongs to; a superseded search is dropped.
    void postSearchEvent(SearchEvent event, unsigned long generation);
    // UI side: called when the last engine of a search has reported.
    void finishSearch();
    // UI side: one line describing how the whole search is going.
    void updateSearchProgressStatus();
    static void onSearchCancelClick(Fl_Widget* w, void* data);
    // Swaps Search for Add (N) and explains the mode in the status line.
    void onSearchSelectionChanged(bool active, int count);
    static void onAddChecked(Fl_Widget* w, void* data);
    void toggleFavoritesView();
    void refreshFavoritesView();
    void updateFavoritesButton();
    void onFavoritesChanged();
    static void onFavoritesButton(Fl_Widget* w, void* data);
    void loadSearchEngines();

    // Responsive layout
    void layoutToolbar(int available);
    void reloadEyeIcons();
    void applyLimitStyle();

    // Menu callbacks
    static void menuCallback(Fl_Widget* w, void* data);

    // Toolbar button callbacks
    static void onAddTorrent(Fl_Widget* w, void* data);
    static void onCreateTorrent(Fl_Widget* w, void* data);
    static void onTogglePause(Fl_Widget* w, void* data);
    static void onRemove(Fl_Widget* w, void* data);
    static void onPreferences(Fl_Widget* w, void* data);
    static void onSecurity(Fl_Widget* w, void* data);
    static void onToggleTheme(Fl_Widget* w, void* data);
    static void onSearchToggle(Fl_Widget* w, void* data);
    static void onNetworkMonitor(Fl_Widget* w, void* data);
    static void onSearchGo(Fl_Widget* w, void* data);
    static void onToggleLimit(Fl_Widget* w, void* data);
    static void onToggleCensorship(Fl_Widget* w, void* data);
    static void onRamModeCycle(Fl_Widget* w, void* data);
    // Paints m_btnRamMode from SettingsManager: icon, label and tooltip for
    // the current mode. Called after every change and once at creation.
    void updateRamModeButton();

    // Update timer
    static void updateTimerCallback(void* data);

    // Helper methods
    void saveWindowState();
    void restoreWindowState();
    std::string formatStatusBar() const;
    std::string getRamUsage() const;

#ifdef _WIN32
    void setupTrayIcon();
    void removeTrayIcon();
    bool m_trayHasIcon = false;
    static int win_event_handler(int event);
#endif
};

#endif // MAINWINDOW_H
