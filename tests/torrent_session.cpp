// Session state on the way out.
//
// A torrent's progress lives in its .fastresume file. The periodic save covers
// a running session, but a clean exit has to ask once more and wait for the
// answer, or the next start rechecks from an older state. This test adds a real
// torrent to a real session (no peers, no network) and checks that shutdown
// leaves resume data behind.
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "TorrentManager.h"
#include "TorrentSession.h"
#include "test_support.h"

#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/entry.hpp>
#include <libtorrent/file_storage.hpp>
#include <libtorrent/version.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

int main() {
    namespace fs = std::filesystem;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("torrent_session");

    auto& settings = SettingsManager::instance();
    settings.load();
    // Nothing in this test should reach the network: no discovery, no port
    // mapping, and an ephemeral listening port.
    settings.setListenPort(0);
    settings.setDHTEnabled(false);
    settings.setLSDEnabled(false);
    settings.setUPnPEnabled(false);
    settings.setNATPMPEnabled(false);
    settings.setPEXEnabled(false);
    settings.save();

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-torrent-session-test";
    fs::remove_all(root, ec);
    fs::create_directories(root / "payload", ec);
    {
        std::ofstream out(root / "payload" / "data.bin", std::ios::binary);
        out << "data";
    }

#if LIBTORRENT_VERSION_NUM >= 20100
    std::vector<lt::create_file_entry> files;
    files.emplace_back("data.bin", 4);
    lt::create_torrent creator(std::move(files));
#else
    lt::file_storage files;
    files.add_file("data.bin", 4);
    lt::create_torrent creator(files);
#endif
    lt::set_piece_hashes(creator, (root / "payload").string());
    const lt::entry metadata = creator.generate();
    std::vector<char> encoded;
    lt::bencode(std::back_inserter(encoded), metadata);
    const fs::path torrentPath = root / "test.torrent";
    {
        std::ofstream out(torrentPath, std::ios::binary);
        out.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
    }

    testsupport::section("a torrent is added to a real session");
    TorrentSession session;
    testsupport::ok(session.initialize(), "the session starts");
    testsupport::ok(session.addTorrentFile(torrentPath.string(),
                                           (root / "download").string()),
                    "the torrent file is accepted");

    bool appeared = false;
    for (int i = 0; i < 100 && !appeared; ++i) {
        appeared = !session.getTorrents().empty();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    testsupport::ok(appeared, "the session lists the torrent");

    testsupport::section("shutdown saves the resume data");
    session.shutdown();

    const fs::path resumeDir =
        fs::path(SystemUtils::getConfigDir()) / "torrents";
    bool saved = false;
    if (fs::is_directory(resumeDir, ec)) {
        for (const auto& entry : fs::directory_iterator(resumeDir, ec)) {
            if (entry.path().extension() == ".fastresume") {
                saved = true;
                break;
            }
        }
    }
    testsupport::ok(saved, "a .fastresume file was written before the exit");

    testsupport::section("the manager syncs one torrent and its totals");
    // The resume file above would be restored by the manager as a pre-existing
    // torrent; this section starts it from an empty state.
    fs::remove_all(resumeDir, ec);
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

        if (listed) {
            const std::string hash = manager.getAllTorrents()[0]->getHash();
            manager.removeTorrent(hash, false);
            manager.update();
            testsupport::ok(manager.getTorrentCount() == 0,
                            "a removal is reflected by the next sync");
        }
        manager.shutdown();
    }

    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("torrent_session");
    return testsupport::report("torrent_session");
}
