#include <FL/Fl.H>
#include <FL/fl_ask.H>
#include "MainWindow.h"
#include "ArchiveSandbox.h"
#include "ElevatedSeal.h"
#include "TorrentManager.h"
#include "SettingsManager.h"
#include "SingleInstance.h"
#include "Resources.h"
#include "Theme.h"
#include "WorkerRegistry.h"
#include <memory>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    // The archive reader runs in a process of its own, and that process is
    // this same binary with a flag. It has to be recognised before anything
    // else: the single-instance lock below would refuse it, and the helper
    // must never look like a second copy of the application.
    if (ArchiveSandbox::isHelperInvocation(argc, argv)) {
        return ArchiveSandbox::runHelper(argc, argv);
    }
    // The optional elevated folder-sealing helper is another short-lived
    // invocation of this binary: recognise it before FLTK or the single-instance
    // lock, and apply the second-generation marker check there too.
    if (ElevatedSeal::isHelperInvocation(argc, argv)) {
        return ElevatedSeal::runHelper(argc, argv);
    }

    // Makes the FLTK toolkit usable from the worker threads below.
    //
    // The search feature hands its results back to this thread with
    // Fl::awake(), and every Fl::awake() call was being dropped on the floor:
    // without this call the event loop never drains the awake queue, so the
    // searches did run and did parse, but no row ever reached the table and the
    // status line stayed on "Searching..." forever.
    //
    // It has to come before any thread is created (libtorrent starts its own in
    // TorrentManager::initialize(), and the search and latency workers call
    // Fl::awake()), which is why it is the first thing in main().
    //
    // No Fl::mutex() is needed anywhere else: the callbacks registered with
    // Fl::awake() are already run on this thread by Fl::wait().
    Fl::lock();

    // Before the first window measures a label, so every face is the UI family
    // from the start instead of Helvetica that only later widgets replace.
    Theme::installFonts();

    // One instance per configuration directory: a second one would share
    // settings and resume data with the first and overwrite its state.
    std::string instanceError;
    if (!SingleInstance::acquire(instanceError)) {
        fl_alert("%s", instanceError.c_str());
        return 0;
    }

    // Initialize resources (icons, etc.)
    Resources::initialize();
    auto& settings = SettingsManager::instance();
    settings.load();

    // Create torrent manager
    auto manager = std::make_unique<TorrentManager>();

    // Initialize torrent session
    if (!manager->initialize()) {
        std::cerr << "Failed to initialize TorrentManager" << std::endl;
        return 1;
    }

    std::cout << "FTorrent initialized successfully" << std::endl;

    // Create main window
    MainWindow* window = new MainWindow(settings.getWindowWidth(),
                                        settings.getWindowHeight(), "FTorrent");

    // Connect manager to window
    window->setTorrentManager(manager.get());

    // Show window
    window->show();

    // Run FLTK event loop
    int result = Fl::run();

    // Join the engine probe workers before the libraries they use (curl, FLTK)
    // start going away. The window itself is intentionally not deleted here.
    window->shutdownEngineProbes();

    // Every check, hash download and address lookup a window started is
    // cancelled and joined here. A dialog that closed while its worker was
    // still reading a swarm leaves the worker in the registry, and this is the
    // one place that waits for all of them, before FLTK goes.
    WorkerRegistry::instance().joinAll();

    // Cleanup
    manager->shutdown();
    settings.save();
    Resources::cleanup();

    std::cout << "FTorrent shutdown complete" << std::endl;

    return result;
}
