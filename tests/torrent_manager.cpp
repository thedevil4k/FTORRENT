// TorrentManager's engine list.
//
// The manager keeps its own list of TorrentItems in sync with the libtorrent
// session. This checks the one bookkeeping rule a bug would hide: a torrent is
// listed exactly once, the rates come from the same snapshot, and a removal is
// reflected by the next sync. It runs in its own process so it has one session
// for its whole life, like the application.
#include "SettingsManager.h"
#include "TorrentManager.h"
#include "QueuePolicy.h"
#include "SystemUtils.h"
#include "test_support.h"
#include "torrent_fixture.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/write_resume_data.hpp>
#include <string>
#include <thread>

namespace {

// A 40-hex info hash that is different for each index, for magnets that need no
// metadata or peer to exist in libtorrent's queue.
std::string magnet(int index) {
    static const char hex[] = "0123456789abcdef";
    std::string hash;
    hash.reserve(40);
    for (int i = 0; i < 20; ++i) {
        const int byte = (index * 53 + i * 17) & 0xff;
        hash.push_back(hex[byte >> 4]);
        hash.push_back(hex[byte & 0xf]);
    }
    return "magnet:?xt=urn:btih:" + hash + "&dn=queue-" + std::to_string(index);
}

std::string magnetHash(const std::string& link) {
    const std::size_t at = link.find("urn:btih:");
    return at == std::string::npos ? std::string() : link.substr(at + 9, 40);
}

} // namespace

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

    testsupport::section("queued, paused and seed-limit states are distinct");
    {
        lt::torrent_handle invalid;
        TorrentItem item(invalid);
        lt::torrent_status status;
        status.name = "state";

        // libtorrent's auto-managed queue pauses a waiting torrent while still
        // setting auto_managed: the row must say Queued, not Paused.
        status.flags =
            lt::torrent_flags::paused | lt::torrent_flags::auto_managed;
        item.updateFromStatus(status);
        testsupport::ok(item.getState() == TorrentItem::State::Queued,
                        "paused with auto_managed is Queued");

        status.flags = lt::torrent_flags::paused;
        item.updateFromStatus(status);
        testsupport::ok(item.getState() == TorrentItem::State::Paused,
                        "paused without auto_managed is Paused");

        status.flags = lt::torrent_flags::auto_managed;
        status.state = lt::torrent_status::seeding;
        status.progress = 1.0;
        status.total_wanted = 100;
        status.total_wanted_done = 100;
        status.all_time_upload = 250;
        status.all_time_download = 100;
        status.finished_duration = std::chrono::seconds(60);
        item.updateFromStatus(status);
        testsupport::ok(item.getState() == TorrentItem::State::Seeding,
                        "an active seed is Seeding");
        testsupport::ok(item.getSeedRatio() == 2.5 &&
                            item.getSeedSeconds() == 60,
                        "the seed limits see all-time ratio and finished time");
        testsupport::ok(!item.isSeedLimitReached(),
                        "a fresh seed has not reached a limit");
        item.setSeedLimitReached(true);
        testsupport::ok(item.getStateString() == "Seed limit",
                        "a seed paused by its limit says so");
        item.allowSeedingPastLimit();
        testsupport::ok(!item.isSeedLimitReached() &&
                            item.isSeedLimitBypassed(),
                        "an explicit resume keeps it seeding past the limit");

        lt::sha1_hash v1;
        v1[0] = 0x12;
        lt::sha256_hash v2;
        v2[0] = 0xab;
        testsupport::ok(TorrentItem::infoHashHex(lt::info_hash_t(v1, v2)) ==
                            TorrentItem::toHex(v1),
                        "a hybrid torrent keeps its v1 hash as the identity");
        const std::string onlyV2 =
            TorrentItem::infoHashHex(lt::info_hash_t(v2));
        testsupport::ok(onlyV2.size() == 64 && onlyV2.compare(0, 2, "ab") == 0,
                        "a v2-only torrent gets its full v2 hash, not all "
                        "zeroes");
    }

    testsupport::section("the active limit queues torrents in priority order");
    {
        settings.setMaxActiveDownloads(1);
        settings.setMaxActiveSeeds(1);
        settings.setMaxActiveTorrents(1);
        settings.setSeedRatioLimitPercent(0);
        settings.setSeedTimeLimitMinutes(0);
        settings.save();

        const std::string normal = magnet(1);
        const std::string high = magnet(2);
        const std::string low = magnet(3);
        const std::string queuePath = (root / "queue-download").string();

        TorrentManager queue;
        testsupport::ok(queue.initialize(), "the queue manager starts");
        testsupport::ok(queue.addMagnetLink(normal, queuePath, {},
                                            QueuePolicy::Priority::Normal),
                        "a normal-priority magnet is accepted");
        testsupport::ok(queue.addMagnetLink(high, queuePath, {},
                                            QueuePolicy::Priority::High),
                        "a high-priority magnet is accepted");
        testsupport::ok(
            queue.addMagnetLink(low, queuePath, {}, QueuePolicy::Priority::Low),
            "a low-priority magnet is accepted");

        // Wait for all three to be listed and for the auto-managed queue to
        // settle. The interval QueuePolicy installs is one second.
        TorrentItem* normalItem = nullptr;
        TorrentItem* highItem = nullptr;
        TorrentItem* lowItem = nullptr;
        bool settled = false;
        for (int i = 0; i < 160 && !settled; ++i) {
            queue.update();
            normalItem = queue.getTorrent(magnetHash(normal));
            highItem = queue.getTorrent(magnetHash(high));
            lowItem = queue.getTorrent(magnetHash(low));
            auto active = [](const TorrentItem* item) {
                return item && item->getState() != TorrentItem::State::Queued &&
                       item->getState() != TorrentItem::State::Paused;
            };
            settled = normalItem && highItem && lowItem && active(highItem) &&
                      !active(normalItem) && !active(lowItem);
            if (!settled)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        testsupport::ok(settled,
                        "one slot is active and the other two wait as Queued");
        if (settled) {
            testsupport::ok(highItem->getState() != TorrentItem::State::Queued,
                            "the High priority torrent took the only slot");
            testsupport::ok(normalItem->getState() ==
                                TorrentItem::State::Queued,
                            "Normal waits behind High");
            testsupport::ok(lowItem->getState() == TorrentItem::State::Queued,
                            "Low waits behind Normal");

            const std::string highHash = magnetHash(high);
            queue.pauseTorrent(highHash);
            bool normalStarted = false;
            for (int i = 0; i < 160 && !normalStarted; ++i) {
                queue.update();
                normalItem = queue.getTorrent(magnetHash(normal));
                normalStarted =
                    normalItem &&
                    normalItem->getState() != TorrentItem::State::Queued &&
                    normalItem->getState() != TorrentItem::State::Paused;
                if (!normalStarted)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(normalStarted,
                            "pausing the active torrent lets the queued Normal "
                            "one start before Low");
            lowItem = queue.getTorrent(magnetHash(low));
            testsupport::ok(lowItem && lowItem->getState() ==
                                           TorrentItem::State::Queued,
                            "Low is still waiting while Normal fills the slot");
        }

        for (const std::string& m : {normal, high, low}) {
            queue.removeTorrent(magnetHash(m), false);
        }
        queue.shutdown();
    }

    testsupport::section(
        "an add with Start immediately unchecked waits paused");
    {
        settings.setMaxActiveDownloads(3);
        settings.setMaxActiveSeeds(5);
        settings.setMaxActiveTorrents(15);
        settings.setSeedRatioLimitPercent(0);
        settings.setSeedTimeLimitMinutes(0);
        settings.save();

        const std::string link = magnet(4);
        TorrentManager pausedManager;
        testsupport::ok(pausedManager.initialize(),
                        "the paused-add manager starts");
        testsupport::ok(
            pausedManager.addMagnetLink(link,
                                        (root / "paused-download").string(), {},
                                        QueuePolicy::Priority::High, true),
            "a magnet with Start immediately unchecked is accepted");

        TorrentItem* item = nullptr;
        bool paused = false;
        for (int i = 0; i < 120 && !paused; ++i) {
            pausedManager.update();
            item = pausedManager.getTorrent(magnetHash(link));
            paused = item && item->getState() == TorrentItem::State::Paused;
            if (!paused)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        testsupport::ok(paused,
                        "it is listed as Paused, not as a queued torrent");
        testsupport::ok(item && item->getQueuePriority() ==
                                    QueuePolicy::Priority::High,
                        "its High priority is remembered while paused");

        pausedManager.resumeTorrent(magnetHash(link));
        bool started = false;
        for (int i = 0; i < 160 && !started; ++i) {
            pausedManager.update();
            item = pausedManager.getTorrent(magnetHash(link));
            started = item && item->getState() != TorrentItem::State::Paused &&
                      item->getState() != TorrentItem::State::Queued;
            if (!started)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        testsupport::ok(started, "Resume puts it in the queue and it starts");

        pausedManager.removeTorrent(magnetHash(link), false);
        pausedManager.shutdown();
    }

    testsupport::section("a paused torrent stays paused across a restart");
    {
        const fs::path torrentsDir =
            fs::path(SystemUtils::getConfigDir()) / "torrents";
        fs::remove_all(torrentsDir, ec);
        fs::create_directories(torrentsDir, ec);
        const std::string link = magnet(5);

        {
            TorrentManager first;
            testsupport::ok(first.initialize(),
                            "the first manager starts for the paused add");
            testsupport::ok(
                first.addMagnetLink(link, (root / "restart-download").string(),
                                    {}, QueuePolicy::Priority::High, true),
                "a paused High priority magnet is added");
            bool paused = false;
            for (int i = 0; i < 120 && !paused; ++i) {
                first.update();
                const TorrentItem* item = first.getTorrent(magnetHash(link));
                paused = item && item->getState() == TorrentItem::State::Paused;
                if (!paused)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(paused, "it is Paused before the restart");
            first.shutdown();
        }

        {
            TorrentManager restored;
            testsupport::ok(restored.initialize(),
                            "the manager restores resume data");
            bool pausedAfterRestart = false;
            for (int i = 0; i < 200 && !pausedAfterRestart; ++i) {
                restored.update();
                const TorrentItem* item = restored.getTorrent(magnetHash(link));
                pausedAfterRestart =
                    item && item->getState() == TorrentItem::State::Paused;
                if (!pausedAfterRestart)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(pausedAfterRestart,
                            "it is still Paused after the restart, not "
                            "auto-started");
            const TorrentItem* restoredItem =
                restored.getTorrent(magnetHash(link));
            testsupport::ok(restoredItem && restoredItem->getQueuePriority() ==
                                                QueuePolicy::Priority::High,
                            "its High priority survives the restart too");
            restored.removeTorrent(magnetHash(link), false);
            restored.shutdown();
        }
        fs::remove_all(torrentsDir, ec);
    }

    testsupport::section("a seed that already reached its ratio is paused");
    {
        const fs::path torrentsDir =
            fs::path(SystemUtils::getConfigDir()) / "torrents";
        fs::remove_all(torrentsDir, ec);
        fs::create_directories(torrentsDir, ec);

        const fs::path seedRoot = root / "seed-limit";
        const fs::path seedTorrent = testsupport::writeTestTorrent(seedRoot);
        lt::add_torrent_params saved =
            lt::load_torrent_file(seedTorrent.string());
        saved.save_path = (seedRoot / "payload").string();
        saved.info_hashes = saved.ti->info_hashes();
        saved.total_uploaded = 100;
        saved.total_downloaded = 100;
        const std::string hash = TorrentItem::infoHashHex(saved.info_hashes);
        {
            const std::vector<char> resume = lt::write_resume_data_buf(saved);
            std::ofstream out(torrentsDir / (hash + ".fastresume"),
                              std::ios::binary);
            out.write(resume.data(),
                      static_cast<std::streamsize>(resume.size()));
        }

        settings.setMaxActiveDownloads(3);
        settings.setMaxActiveSeeds(5);
        settings.setMaxActiveTorrents(15);
        settings.setSeedRatioLimitPercent(50);
        settings.setSeedTimeLimitMinutes(0);
        settings.save();

        TorrentManager seedManager;
        testsupport::ok(seedManager.initialize(),
                        "the manager restores the completed seed");
        TorrentItem* seed = nullptr;
        bool stopped = false;
        for (int i = 0; i < 300 && !stopped; ++i) {
            seedManager.update();
            seed = seedManager.getTorrent(hash);
            stopped = seed && seed->isSeedLimitReached() &&
                      seed->getState() == TorrentItem::State::Paused;
            if (!stopped)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        testsupport::ok(stopped,
                        "a 1.00x seed with a 50% limit is paused by the "
                        "manager");
        testsupport::ok(seed && seed->getStateString() == "Seed limit",
                        "the row says it was the seed limit, not a manual "
                        "pause");
        if (seed) {
            // Raising the limit past the current ratio releases the seed that
            // was stopped by it. Lowering it again stops the seed once more.
            settings.setSeedRatioLimitPercent(200);
            settings.save();
            seedManager.applyQueueSettings(QueuePolicy::load());
            bool released = false;
            for (int i = 0; i < 160 && !released; ++i) {
                seedManager.update();
                seed = seedManager.getTorrent(hash);
                released = seed && !seed->isSeedLimitReached() &&
                           (seed->getState() == TorrentItem::State::Seeding ||
                            seed->getState() == TorrentItem::State::Complete);
                if (!released)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(
                released, "raising the ratio limit releases the stopped seed");

            settings.setSeedRatioLimitPercent(50);
            settings.save();
            seedManager.applyQueueSettings(QueuePolicy::load());
            bool stoppedAgain = false;
            for (int i = 0; i < 160 && !stoppedAgain; ++i) {
                seedManager.update();
                seed = seedManager.getTorrent(hash);
                stoppedAgain = seed && seed->isSeedLimitReached() &&
                               seed->getState() == TorrentItem::State::Paused;
                if (!stoppedAgain)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(stoppedAgain,
                            "lowering the limit again stops the seed");

            seedManager.resumeTorrent(hash);
            bool resumed = false;
            for (int i = 0; i < 160 && !resumed; ++i) {
                seedManager.update();
                seed = seedManager.getTorrent(hash);
                resumed = seed && !seed->isSeedLimitReached() &&
                          seed->isSeedLimitBypassed() &&
                          seed->getState() != TorrentItem::State::Paused;
                if (!resumed)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(resumed, "Resume keeps it seeding past the limit");

            // A Pause ends the bypass: the next Resume is judged by the limit
            // again, as the guide and the Preferences note say.
            seedManager.pauseTorrent(hash);
            bool paused = false;
            for (int i = 0; i < 120 && !paused; ++i) {
                seedManager.update();
                seed = seedManager.getTorrent(hash);
                paused =
                    seed && seed->getState() == TorrentItem::State::Paused &&
                    !seed->isSeedLimitReached() && !seed->isSeedLimitBypassed();
                if (!paused)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(paused,
                            "Pause clears the bypass and the Seed limit flag");

            seedManager.resumeTorrent(hash);
            bool limitedAgain = false;
            for (int i = 0; i < 160 && !limitedAgain; ++i) {
                seedManager.update();
                seed = seedManager.getTorrent(hash);
                limitedAgain = seed && seed->isSeedLimitReached() &&
                               seed->getState() == TorrentItem::State::Paused;
                if (!limitedAgain)
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            testsupport::ok(limitedAgain,
                            "after Pause then Resume the limit stops it again");
            seedManager.removeTorrent(hash, false);
        }
        seedManager.shutdown();
        fs::remove_all(torrentsDir, ec);
    }

    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("torrent_manager");
    return testsupport::report("torrent_manager");
}
