// TorrentManager's engine list.
//
// The manager keeps its own list of TorrentItems in sync with the libtorrent
// session. This checks the one bookkeeping rule a bug would hide: a torrent is
// listed exactly once, the rates come from the same snapshot, and a removal is
// reflected by the next sync. It runs in its own process so it has one session
// for its whole life, like the application.
#include "SettingsManager.h"
#include "TorrentManager.h"
#include "test_support.h"
#include "torrent_fixture.h"

#include <chrono>
#include <filesystem>
#include <thread>

int main() {
    namespace fs = std::filesystem;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("torrent_manager");

    auto& settings = SettingsManager::instance();
    settings.load();
    settings.setListenPort(0);
    settings.setDHTEnabled(false);
    settings.setLSDEnabled(false);
    settings.setUPnPEnabled(false);
    settings.setNATPMPEnabled(false);
    settings.setPEXEnabled(false);
    settings.save();

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-torrent-manager-test";
    const fs::path torrentPath = testsupport::writeTestTorrent(root);

    testsupport::section("the manager syncs one torrent and its totals");
    {
        TorrentManager manager;
        testsupport::ok(manager.initialize(), "the manager starts");
        testsupport::ok(
            manager.addTorrentFile(torrentPath.string(),
                                   (root / "manager-download").string()),
            "it accepts the torrent");

        bool listed = false;
        for (int i = 0; i < 100 && !listed; ++i) {
            manager.update();
            listed = manager.getTorrentCount() == 1;
            if (!listed) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        testsupport::ok(listed, "the sync lists it exactly once");
        testsupport::ok(manager.getTotalDownloadRate() == 0 &&
                            manager.getTotalUploadRate() == 0,
                        "the rates come from the same snapshot (no peers)");

        // The list is filled from the engine's own snapshot now, and each item
        // gets the name the engine reported. A name that arrived means the
        // state_update_alert path ran end to end: processAlerts(), the status
        // callback, applyPendingUpdates() and updateFromStatus().
        if (listed) {
            const TorrentItem* only = manager.getAllTorrents()[0];
            bool named = false;
            for (int i = 0; i < 100 && !named; ++i) {
                manager.update();
                named = !only->getName().empty();
                if (!named) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
            }
            testsupport::ok(named,
                            "the engine's status snapshot reaches the item");
        }

        if (listed) {
            const std::string hash = manager.getAllTorrents()[0]->getHash();
            manager.removeTorrent(hash, false);
            manager.update();
            testsupport::ok(manager.getTorrentCount() == 0,
                            "a removal is reflected by the next sync");
        }
        manager.shutdown();
    }

    // One item, fed a status by hand: this is the only way to tell the two
    // paths apart. With status() per handle the item would re-read the live
    // engine and both assertions below would fail; with the snapshot path it
    // reports exactly what was handed to it.
    testsupport::section("an item applies the status the engine sent");
    {
        lt::torrent_handle invalid;
        TorrentItem item(invalid);

        lt::torrent_status status;
        status.name = "from-the-engine";
        status.download_rate = 4096;
        status.upload_rate = 1024;
        item.updateFromStatus(status);

        testsupport::ok(item.getName() == "from-the-engine",
                        "the item takes the name from the status it was given");
        testsupport::ok(item.getDownloadRate() == 4096 &&
                            item.getUploadRate() == 1024,
                        "the item takes the rates from that same status");

        // A torrent that stopped transferring is absent from the snapshot, so
        // nothing would ever lower those numbers again.
        item.clearRates();
        const bool ratesCleared =
            item.getDownloadRate() == 0 && item.getUploadRate() == 0;
        testsupport::ok(
            ratesCleared,
            "clearRates() drops a rate that stopped being reported");
        testsupport::ok(item.getName() == "from-the-engine",
                        "clearRates() leaves the rest of the status alone");
    }

    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("torrent_manager");
    return testsupport::report("torrent_manager");
}
