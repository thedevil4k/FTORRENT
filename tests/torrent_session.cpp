// Session state on the way out.
//
// A torrent's progress lives in its .fastresume file. The periodic save covers
// a running session, but a clean exit has to ask once more and wait for the
// answer, or the next start rechecks from an older state. This test adds a real
// torrent to a real session (no peers, no network) and checks that shutdown
// leaves resume data behind.
#include "IpBlocklist.h"
#include "NetworkBinding.h"
#include "QueuePolicy.h"
#include "ProxyConfig.h"
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "TorrentSession.h"
#include "test_support.h"
#include "torrent_fixture.h"

#include <libtorrent/address.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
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
    // Discovery preferences are on in the test on purpose: the proxy kill
    // switch below must override them before the session starts. The proxy
    // itself points at a closed loopback port, so nothing leaves the machine.
    settings.setDHTEnabled(true);
    settings.setLSDEnabled(true);
    settings.setUPnPEnabled(true);
    settings.setNATPMPEnabled(true);
    settings.setPEXEnabled(false);
    settings.setPeerEncryptionPolicy(2);
    ProxyConfig::Settings proxy;
    proxy.type = ProxyConfig::Socks5Auth;
    proxy.host = "127.0.0.1";
    proxy.port = 1;
    proxy.username = "user";
    proxy.password = "secret";
    proxy.killSwitch = true;
    std::string proxyError;
    testsupport::ok(ProxyConfig::save(proxy, proxyError),
                    "the proxy settings save%s%s",
                    proxyError.empty() ? "" : ": ", proxyError.c_str());

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-torrent-session-test";
    const fs::path torrentPath = testsupport::writeTestTorrent(root);

    const fs::path blocklistPath = root / "blocklist.txt";
    {
        std::ofstream file(blocklistPath);
        file << "1.2.3.4\n2001:db8::/32\n";
    }
    IpBlocklist::Settings blocklist;
    blocklist.enabled = true;
    blocklist.path = blocklistPath.string();
    std::string blocklistError;
    testsupport::ok(IpBlocklist::save(blocklist, blocklistError),
                    "the IP blocklist settings save%s%s",
                    blocklistError.empty() ? "" : ": ", blocklistError.c_str());

    // A syntactically valid interface that does not exist: the session must
    // still start, with listen and outgoing connections kept on that device
    // (fail closed) rather than falling back to any interface. The listen port
    // is 0, so the bound listen string is "<interface>:0". This session also
    // carries the proxy above, which is the combination libtorrent documents as
    // "the proxy overrides the listen side": the app's answer is that both keys
    // are written and the proxy keeps its own precedence inside libtorrent.
    NetworkBinding::Settings binding;
    binding.interfaceName = "wg-test0";
    std::string bindingError;
    testsupport::ok(NetworkBinding::save(binding, bindingError),
                    "the network interface binding saves%s%s",
                    bindingError.empty() ? "" : ": ", bindingError.c_str());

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
        testsupport::ok(
            active.get_int(lt::settings_pack::proxy_type) ==
                    lt::settings_pack::socks5_pw &&
                active.get_str(lt::settings_pack::proxy_hostname) ==
                    "127.0.0.1" &&
                active.get_int(lt::settings_pack::proxy_port) == 1 &&
                active.get_str(lt::settings_pack::proxy_username) == "user" &&
                active.get_str(lt::settings_pack::proxy_password) == "secret",
            "the authenticated proxy reaches the session");
        testsupport::ok(
            active.get_bool(lt::settings_pack::proxy_peer_connections) &&
                active.get_bool(lt::settings_pack::proxy_tracker_connections) &&
                active.get_bool(lt::settings_pack::proxy_hostnames),
            "peers, trackers and hostnames all use the proxy");
        testsupport::ok(
            !active.get_bool(lt::settings_pack::enable_dht) &&
                !active.get_bool(lt::settings_pack::enable_lsd) &&
                !active.get_bool(lt::settings_pack::enable_upnp) &&
                !active.get_bool(lt::settings_pack::enable_natpmp),
            "the kill switch disables discovery even when its preferences are "
            "on");
        lt::error_code addressError;
        const lt::ip_filter filter = session.getSessionIpFilter();
        const auto isBlocked = [&](const char* text) {
            const lt::address address = lt::make_address(text, addressError);
            return !addressError &&
                   (filter.access(address) & lt::ip_filter::blocked) != 0;
        };
        testsupport::ok(isBlocked("1.2.3.4") && isBlocked("2001:db8::1") &&
                            !isBlocked("8.8.8.8"),
                        "the IP blocklist reaches the session");
        testsupport::ok(
            active.get_bool(lt::settings_pack::apply_ip_filter_to_trackers),
            "the IP blocklist applies to peers and trackers");
        testsupport::ok(
            active.get_str(lt::settings_pack::listen_interfaces) ==
                    "wg-test0:0" &&
                active.get_str(lt::settings_pack::outgoing_interfaces) ==
                    "wg-test0",
            "the network interface binding reaches the session");
        testsupport::ok(
            active.get_int(lt::settings_pack::active_downloads) == 3 &&
                active.get_int(lt::settings_pack::active_seeds) == 5 &&
                active.get_int(lt::settings_pack::active_limit) == 15,
            "the default queue limits reach the session");
        testsupport::ok(
            active.get_int(lt::settings_pack::share_ratio_limit) == 200 &&
                active.get_int(lt::settings_pack::seed_time_ratio_limit) ==
                    1000000 &&
                active.get_int(lt::settings_pack::seed_time_limit) ==
                    24 * 60 * 60 &&
                active.get_int(lt::settings_pack::auto_manage_interval) == 1,
            "the default seed limits and the one-second queue tick reach it "
            "too");
    }

    testsupport::section("queue settings can change while the session runs");
    {
        QueuePolicy::Settings live;
        live.activeDownloads = 1;
        live.activeSeeds = 2;
        live.activeTorrents = 7;
        live.shareRatioPercent = 125;
        live.seedTimeMinutes = 45;
        session.applyQueueSettings(live);

        const lt::settings_pack changed = session.getSessionSettings();
        testsupport::ok(
            changed.get_int(lt::settings_pack::active_downloads) == 1 &&
                changed.get_int(lt::settings_pack::active_seeds) == 2 &&
                changed.get_int(lt::settings_pack::active_limit) == 7 &&
                changed.get_int(lt::settings_pack::share_ratio_limit) == 125 &&
                changed.get_int(lt::settings_pack::seed_time_limit) == 45 * 60,
            "a live queue change reaches the running session");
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
