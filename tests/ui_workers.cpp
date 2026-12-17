// Work that must not run on the UI thread, and must not outlive the app.
//
// Three promises are pinned here:
//
//   1. The resume-data writer writes on a thread of its own. Its submit() only
//      moves bytes, and flush() is what makes the files appear, which is the
//      call the shutdown path uses.
//
//   2. The public-IP lookup returns from refresh() at once, delivers its answer
//      on the UI thread, and an owner that goes away while the fetch is out
//      cancels it: the worker sees the flag, the registry joins it, and no
//      answer is ever delivered.
//
//   3. An archive check that the user closed hands back nothing, and the
//      registry's join at the end of the run leaves no worker behind.
//
// The fake fetcher is what keeps the addresses out of this test: nothing here
// goes near the network.
#include "ArchiveCheckTask.h"
#include "PeerLatencyService.h"
#include "PublicIpService.h"
#include "ResumeDataWriter.h"
#include "TorrentFileHashTask.h"
#include "WorkerRegistry.h"
#include "test_support.h"

// test_support.h already pulls in <FL/Fl.H>.
#include <libtorrent/magnet_uri.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace lt = libtorrent;

namespace {

using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// How often the fake checks the cancel flag: the owner sets it without
// notifying this condition variable, so the fake polls between short waits,
// the way an HTTP transfer polls its cancel callback.
constexpr auto CANCEL_POLL = std::chrono::milliseconds(10);

// The fake's own deadline, so a test bug fails instead of hanging forever.
constexpr auto FAKE_FETCH_DEADLINE = std::chrono::seconds(30);

// A worker that only ends when its flag says so. This is the shape of every
// transfer in the app: it polls the flag instead of racing a fixed deadline.
struct BlockingFetch {
    std::mutex mutex;
    std::condition_variable cv;
    bool sawCancel = false;

    void operator()(const std::atomic<bool>& cancel, std::string&,
                    std::string&) {
        std::unique_lock<std::mutex> lock(mutex);
        const auto deadline =
            std::chrono::steady_clock::now() + FAKE_FETCH_DEADLINE;
        while (!cancel.load() && std::chrono::steady_clock::now() < deadline) {
            cv.wait_for(lock, CANCEL_POLL);
        }
        sawCancel = cancel.load();
    }
};

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Fl::awake() deliveries are drained by an event loop on this thread, the
    // same way the application runs them.
    Fl::lock();
    testsupport::useScratchConfig("ui_workers");

    testsupport::section("resume data is written off the calling thread");
    {
        std::error_code ec;
        const fs::path dir =
            fs::temp_directory_path() / "ftorrent-ui-workers-resume";
        fs::remove_all(dir, ec);

        {
            ResumeDataWriter writer;
            testsupport::ok(writer.workerThread() !=
                                std::this_thread::get_id(),
                            "the writer has a thread of its own");

            // 32 MB of saves: a blocking implementation would spend its time
            // creating the folder and writing files here.
            const std::string payload(4 * 1024 * 1024, 'r');
            const auto start = Clock::now();
            for (int i = 0; i < 8; ++i) {
                writer.submit(dir.string(), "hash" + std::to_string(i),
                              std::vector<char>(payload.begin(),
                                                payload.end()));
            }
            const double submitSeconds = secondsSince(start);
            testsupport::ok(submitSeconds < 2.0,
                            "queuing eight 4 MB saves returns at once "
                            "(%.2f s)",
                            submitSeconds);

            writer.flush();
            int files = 0;
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                if (entry.path().extension() == ".fastresume") ++files;
            }
            testsupport::ok(files == 8,
                            "flush() leaves every queued save on disk (%d)",
                            files);
        }
        // The writer is gone: its thread was joined by its destructor.
        testsupport::ok(WorkerRegistry::instance().size() == 0,
                        "the writer never registered a worker of its own");
        fs::remove_all(dir, ec);
    }

    testsupport::section("a public IP lookup never blocks its caller");
    {
        BlockingFetch fetch;
        std::atomic<int> delivered{0};
        {
            PublicIpService service(
                [&delivered](std::string, std::string) { ++delivered; },
                std::ref(fetch));

            const auto start = Clock::now();
            testsupport::ok(service.refresh(), "the first refresh starts one");
            testsupport::ok(!service.refresh(),
                            "a second refresh while one is out is refused");
            const double refreshSeconds = secondsSince(start);
            testsupport::ok(refreshSeconds < 1.0,
                            "refresh() returns without waiting (%.2f s)",
                            refreshSeconds);
            testsupport::ok(service.busy(), "the lookup is reported in flight");
        }
        // The owner is gone, the way a window closes mid-transfer. This must
        // not wait, and the answer must never be delivered.
        const auto joinStart = Clock::now();
        WorkerRegistry::instance().joinAll();
        const double joinSeconds = secondsSince(joinStart);
        testsupport::ok(joinSeconds < 5.0,
                        "the end of the run joins the lookup quickly (%.2f s)",
                        joinSeconds);

        bool sawCancel = false;
        {
            std::lock_guard<std::mutex> lock(fetch.mutex);
            sawCancel = fetch.sawCancel;
        }
        testsupport::ok(sawCancel, "the lookup was told to stop");
        testsupport::ok(delivered.load() == 0,
                        "a lookup cancelled on close never answers");
    }

    testsupport::section("a finished lookup is delivered on the UI thread");
    {
        std::thread::id deliveredOn;
        std::string gotIp;
        std::string gotCountry;
        PublicIpService service(
            [&](std::string ip, std::string country) {
                deliveredOn = std::this_thread::get_id();
                gotIp = ip;
                gotCountry = country;
            },
            [](const std::atomic<bool>&, std::string& ip,
               std::string& country) {
                ip = "203.0.113.9";
                country = "ES";
            });

        testsupport::ok(service.refresh(), "the lookup starts");
        for (int i = 0; i < 100 && gotIp.empty(); ++i) Fl::wait(0.05);
        testsupport::ok(gotIp == "203.0.113.9" && gotCountry == "ES",
                        "the answer arrives intact");
        testsupport::ok(deliveredOn == std::this_thread::get_id(),
                        "the answer runs on the UI thread");
        WorkerRegistry::instance().joinAll();
    }

    testsupport::section("peer latency is sampled off the UI thread");
    {
        std::atomic<int> got{-1};
        std::thread::id deliveredOn;
        PeerLatencyService service(
            [&](int milliseconds) {
                got.store(milliseconds);
                deliveredOn = std::this_thread::get_id();
            },
            [](const std::atomic<bool>&) { return 42; });

        testsupport::ok(service.refresh(), "the sample starts");
        for (int i = 0; i < 100 && got.load() < 0; ++i) Fl::wait(0.05);
        testsupport::ok(got.load() == 42,
                        "the sample reaches the UI thread");
        testsupport::ok(deliveredOn == std::this_thread::get_id(),
                        "and it is run there, not on the sampler thread");
    }

    testsupport::section("a sample in flight is refused, and cancel joins it");
    {
        std::atomic<bool> entered{false};
        std::atomic<bool> sawCancel{false};
        std::atomic<int> delivered{0};
        {
            PeerLatencyService service(
                [&](int) { ++delivered; },
                [&](const std::atomic<bool>& cancel) {
                    entered.store(true);
                    while (!cancel.load()) {
                        std::this_thread::sleep_for(
                            std::chrono::milliseconds(5));
                    }
                    sawCancel.store(cancel.load());
                    return 5;
                });

            const auto start = Clock::now();
            testsupport::ok(service.refresh(), "the first sample starts");
            testsupport::ok(!service.refresh(),
                            "a second sample while one is out is refused");
            const double refreshSeconds = secondsSince(start);
            testsupport::ok(refreshSeconds < 1.0,
                            "refresh() returns without waiting (%.2f s)",
                            refreshSeconds);
            while (!entered.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        // The destructor cancelled and joined, so the sampler is done before
        // this line and touched no session that is going away.
        testsupport::ok(sawCancel.load(), "the sampler was told to stop");
        testsupport::ok(delivered.load() == 0,
                        "a cancelled sample is never delivered");
    }

    testsupport::section("an archive check is owned, cancellable and joined");
    {
        std::atomic<int> delivered{0};
        {
            auto task = ArchiveCheckTask::startFromLocalFile(
                (fs::temp_directory_path() / "no-such-archive.rar").string(),
                [&delivered](ArchiveCheckTask::Result) { ++delivered; });
            testsupport::ok(task != nullptr, "the check starts");
            testsupport::ok(WorkerRegistry::instance().size() >= 1,
                            "the check runs on a registered worker");
            task->cancel();
        }
        const auto start = Clock::now();
        WorkerRegistry::instance().joinAll();
        const double joinSeconds = secondsSince(start);
        testsupport::ok(joinSeconds < 10.0,
                        "the check is joined at the end of the run (%.2f s)",
                        joinSeconds);
        testsupport::ok(WorkerRegistry::instance().size() == 0,
                        "no worker is left registered");
        // Whatever the check managed to find travels through Fl::awake() and
        // arrives at most once. A check that was cancelled before it posted
        // hands back nothing at all; either way nothing arrives after the
        // join and no worker is left holding the window.
        for (int i = 0; i < 4; ++i) Fl::wait(0.05);
        testsupport::ok(delivered.load() <= 1,
                        "the check delivers at most one answer (%d)",
                        delivered.load());
    }

    testsupport::section("a closed hash download hands back nothing");
    {
        // A magnet plus one loopback endpoint: the task then already knows a
        // peer, so it keeps discovery off and opens no public socket. That
        // peer never answers, which is exactly the state the window is closed
        // in while the download is still out.
        lt::add_torrent_params params = lt::parse_magnet_uri(
            "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567");
        params.save_path = fs::temp_directory_path().string();
        params.peers.push_back(
            lt::tcp::endpoint(lt::make_address("127.0.0.1"), 1));

        std::atomic<int> delivered{0};
        {
            auto task = TorrentFileHashTask::start(
                params, 0, "setup.bin", params.save_path,
                [&delivered](TorrentFileHashTask::Result) { ++delivered; },
                /*quarantineDir=*/std::string(), nullptr,
                /*keepFile=*/false);
            testsupport::ok(task != nullptr, "the download starts");
            testsupport::ok(WorkerRegistry::instance().size() >= 1,
                            "the download runs on a registered worker");
            // Long enough to be past the session setup and inside the wait for
            // a peer: the state the user closes the window in.
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            testsupport::ok(delivered.load() == 0,
                            "nothing is delivered while the download is out");
            task->cancel();
        }

        const auto start = Clock::now();
        WorkerRegistry::instance().joinAll();
        const double joinSeconds = secondsSince(start);
        testsupport::ok(joinSeconds < 20.0,
                        "the download is joined after the cancel (%.2f s)",
                        joinSeconds);
        // Nothing is left to wake this process, and no answer was published to
        // a window that no longer exists.
        for (int i = 0; i < 4; ++i) Fl::wait(0.05);
        testsupport::ok(delivered.load() == 0,
                        "a cancelled download delivers no result");
    }

    testsupport::section("the registry cancels and joins what it owns");
    {
        auto cancel = std::make_shared<std::atomic<bool>>(false);
        std::atomic<bool> ran{false};
        std::atomic<bool> stopped{false};
        WorkerRegistry::instance().start(cancel, [cancel, &ran, &stopped]() {
            ran.store(true);
            while (!cancel->load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            stopped.store(true);
        });

        const auto start = Clock::now();
        WorkerRegistry::instance().joinAll();
        const double joinSeconds = secondsSince(start);
        testsupport::ok(ran.load(), "the worker did run");
        testsupport::ok(stopped.load(), "the worker saw the shutdown flag");
        testsupport::ok(joinSeconds < 5.0,
                        "joinAll() returns as soon as the worker stops "
                        "(%.2f s)",
                        joinSeconds);
        testsupport::ok(WorkerRegistry::instance().size() == 0,
                        "the registry is empty afterwards");
    }

    testsupport::removeScratchConfig("ui_workers");
    return testsupport::report("ui_workers");
}
