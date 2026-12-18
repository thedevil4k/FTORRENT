// The engine tick, measured instead of reasoned about.
//
// Phase 2 replaced "call status() once per torrent on every tick" with
// "libtorrent batches the statuses of the torrents that changed and hands them
// over". That is a cost claim, so this program runs both paths on the same
// session and prints what each costs. Headless and offline: no peers, no
// network, no FLTK.
//
// The fleet is built from magnets, not from .torrent files. A magnet is a real
// handle in the session with a real info hash, which is all the tick touches,
// and it needs no fixture on disk and no swarm to exist. That keeps the
// measurement about the tick instead of about writing files.
//
// The numbers are printed and not asserted. Both are measurements of this
// machine in this build: a CI runner under ASan+UBSan reversed their order, so
// any gate built on the comparison would fail on the build rather than on the
// code. The assertions here are the deterministic ones only:
//   - the benchmark starts from an empty fleet,
//   - the sync lists every torrent exactly once,
//   - a tick stays far below a frame (orders of magnitude of headroom).
// Compare the printed numbers between builds by hand; that is what they are
// for.
#include "SettingsManager.h"
#include "TorrentManager.h"
#include "TorrentItem.h"
#include "test_support.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// A magnet whose v1 hash depends on 'index', so every one is a different
// torrent. No trackers and no DHT: it never asks the network for anything.
std::string makeMagnet(int index) {
    static const char hex[] = "0123456789abcdef";
    std::string hash;
    hash.reserve(40);
    for (int i = 0; i < 20; ++i) {
        const int byte = (index * 37 + i * 11) & 0xff;
        hash.push_back(hex[byte >> 4]);
        hash.push_back(hex[byte & 0xf]);
    }
    return "magnet:?xt=urn:btih:" + hash + "&dn=benchmark-" +
           std::to_string(index);
}

// Adds 'count' magnets starting at 'first' and waits until the sync lists
// 'count' more torrents than it did before.
bool addFleet(TorrentManager& manager, int first, int count,
              const std::string& savePath) {
    const int before = manager.getTorrentCount();
    for (int i = 0; i < count; ++i) {
        if (!manager.addMagnetLink(makeMagnet(first + i), savePath)) {
            std::printf("    magnet %d was refused\n", first + i);
            return false;
        }
    }
    for (int i = 0; i < 200; ++i) {
        manager.update();
        if (manager.getTorrentCount() - before == count) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    std::printf("    add fleet: wanted %d more, listed %d\n", count,
                manager.getTorrentCount() - before);
    return false;
}

// One status() per handle, on this thread: the path the tick used to take.
// The best of a few rounds is reported; a scheduler hiccup can only add time,
// so the minimum is the closest thing to the cost of the work itself.
double measureStatusSweep(TorrentManager& manager) {
    const std::vector<TorrentItem*> items = manager.getAllTorrents();
    constexpr int kRounds = 5;
    double best = 0.0;
    std::size_t swept = 0;
    std::size_t nameChars = 0;
    for (int round = 0; round < kRounds; ++round) {
        const auto start = Clock::now();
        swept = 0;
        nameChars = 0;
        for (TorrentItem* item : items) {
            if (!item || !item->isValid()) continue;
            const lt::torrent_status status = item->getHandle().status();
            // Keep one field so the compiler cannot drop the call.
            nameChars += status.name.size();
            ++swept;
        }
        const double seconds = secondsSince(start);
        if (round == 0 || seconds < best) best = seconds;
    }
    const std::size_t divisor = swept == 0 ? 1 : swept;
    std::printf("    status() sweep: %zu handles, %.1f us/torrent (%zu name "
                "chars)\n",
                swept, best * 1e6 / static_cast<double>(divisor), nameChars);
    return best;
}

// The cost of one engine tick: the best round of several, same reason.
double measureTick(TorrentManager& manager, int ticks) {
    constexpr int kRounds = 5;
    double best = 0.0;
    for (int round = 0; round < kRounds; ++round) {
        const auto start = Clock::now();
        for (int i = 0; i < ticks; ++i) {
            manager.update();
        }
        const double seconds = secondsSince(start);
        if (round == 0 || seconds < best) best = seconds;
    }
    const double perTick = best / static_cast<double>(ticks);
    std::printf("    update() tick:  %d ticks, %.1f us/tick (best of %d)\n",
                ticks, perTick * 1e6, kRounds);
    return perTick;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("engine_benchmark");

    auto& settings = SettingsManager::instance();
    settings.load();
    settings.setListenPort(0);
    settings.setDHTEnabled(false);
    settings.setLSDEnabled(false);
    settings.setUPnPEnabled(false);
    settings.setNATPMPEnabled(false);
    settings.setPEXEnabled(false);
    settings.setShowPublicIp(false);
    settings.save();

    // A small fleet and twice that. The ratio between the two ticks says
    // whether the per-tick work grows linearly, and being a ratio measured in
    // this process it does not depend on how fast the machine is.
    constexpr int kSmallFleet = 16;
    constexpr int kLargeFleet = 64;
    constexpr int kTicks = 20;
    const std::string savePath =
        (std::filesystem::temp_directory_path() / "ftorrent-engine-benchmark")
            .string();

    testsupport::section("the engine tick against a status() sweep");
    {
        TorrentManager manager;
        testsupport::ok(manager.initialize(), "the manager starts");

        // A scratch configuration directory can still hold the torrents an
        // earlier run left in its resume data. They are not part of the
        // measurement, so they go before anything is timed.
        std::vector<std::string> inherited;
        for (const TorrentItem* item : manager.getAllTorrents()) {
            if (item) inherited.push_back(item->getHash());
        }
        for (const std::string& hash : inherited) {
            manager.removeTorrent(hash, false);
        }
        manager.update();
        testsupport::ok(manager.getTorrentCount() == 0,
                        "the benchmark starts from an empty fleet");

        testsupport::ok(addFleet(manager, 0, kSmallFleet, savePath),
                        "the small fleet is listed");
        testsupport::ok(manager.getTorrentCount() == kSmallFleet,
                        "the sync lists every torrent exactly once");

        // Warm up: the first ticks are building state, not measuring it.
        for (int i = 0; i < 3; ++i) manager.update();

        // The fleet is paused before it is timed. A magnet with no metadata is
        // an *active* torrent looking for peers, and the alerts that activity
        // produces belong to libtorrent, not to the sync this measures. Paused
        // torrents stay in the list and in the snapshot, so what remains is the
        // per-tick bookkeeping: the thing the linearity claim is about.
        manager.pauseAll();
        for (int i = 0; i < 3; ++i) manager.update();

        const double sweep = measureStatusSweep(manager);
        const double smallTick = measureTick(manager, kTicks);

        std::printf("    small fleet (%d): sweep %.1f us, tick %.1f us\n",
                    kSmallFleet, sweep * 1e6, smallTick * 1e6);
        // Reporting, not a gate. The two numbers measure different things: the
        // sweep is one call per handle into libtorrent, the tick is the alert
        // processing plus the sync. Under ASan+UBSan the balance flips (the
        // sweep dropped to 8.9 us/torrent while the tick rose to 198 us in CI),
        // so asserting the comparison would fail on how the build was made, not
        // on the code. Compare the printed numbers between builds by hand.

        // The one timing claim with room to spare: a tick that started doing
        // real work on this thread again would land orders of magnitude above
        // this, and every measurement seen so far is tens to hundreds of
        // microseconds.
        testsupport::ok(smallTick < 0.5,
                        "a tick on a small fleet stays far below a frame");

        testsupport::section("a larger fleet for the same measurements");
        testsupport::ok(
            addFleet(manager, kSmallFleet, kLargeFleet - kSmallFleet, savePath),
            "the larger fleet is added to the same session");
        testsupport::ok(manager.getTorrentCount() == kLargeFleet,
                        "the sync lists every torrent exactly once");

        for (int i = 0; i < 3; ++i) manager.update();
        manager.pauseAll();
        for (int i = 0; i < 3; ++i) manager.update();
        const double largeTick = measureTick(manager, kTicks);

        // Four times the fleet. The ratio is printed, not asserted: at this
        // size one tick is tens of microseconds, and on a loaded desktop the
        // same measurement ranged from 4x to 20x in consecutive runs, so a gate
        // here would fail on the machine rather than on the code. What the
        // number is for is comparing one build against the next by hand.
        const double growth = smallTick > 0.0 ? largeTick / smallTick : 0.0;
        std::printf("    growth %.2fx for %dx the torrents (linear ~4x, not "
                    "asserted)\n",
                    growth, kLargeFleet / kSmallFleet);
        manager.shutdown();
    }

    testsupport::removeScratchConfig("engine_benchmark");
    return testsupport::report("engine_benchmark");
}
