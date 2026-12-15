// Session state on the way out.
//
// A torrent's progress lives in its .fastresume file. The periodic save covers
// a running session, but a clean exit has to ask once more and wait for the
// answer, or the next start rechecks from an older state. This test adds a real
// torrent to a real session (no peers, no network) and checks that shutdown
// leaves resume data behind.
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "TorrentSession.h"
#include "test_support.h"
#include "torrent_fixture.h"

#include <chrono>
#include <filesystem>
#include <thread>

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
    settings.setPeerEncryptionPolicy(2);
    settings.save();

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-torrent-session-test";
    const fs::path torrentPath = testsupport::writeTestTorrent(root);

    testsupport::section("a torrent is added to a real session");
    TorrentSession session;
    testsupport::ok(session.initialize(), "the session starts");
    {
        const lt::settings_pack active = session.getSessionSettings();
        testsupport::ok(
            active.get_int(lt::settings_pack::out_enc_policy) ==
                    lt::settings_pack::pe_forced &&
                active.get_int(lt::settings_pack::in_enc_policy) ==
                    lt::settings_pack::pe_forced,
            "the required peer encryption policy reaches the session");
    }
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

    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("torrent_session");
    return testsupport::report("torrent_session");
}
