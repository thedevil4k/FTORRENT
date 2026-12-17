// IP blocklist parsing and policy.
//
// IpBlocklist is the one place that turns a text file into libtorrent's
// ip_filter. These checks pin the supported formats (CIDR, single addresses,
// ranges, eMule ipfilter.dat, PeerGuardian .p2p), the malformed-line and empty
// file rules, the settings round-trip, and the fail-closed filter installed
// when an enabled list cannot be read.
#include "IpBlocklist.h"
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "test_support.h"

#include <libtorrent/address.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace lt = libtorrent;
namespace fs = std::filesystem;

namespace {

bool blocked(const lt::ip_filter& filter, const char* text) {
    lt::error_code ec;
    const lt::address address = lt::make_address(text, ec);
    if (ec) return false;
    return (filter.access(address) & lt::ip_filter::blocked) != 0;
}

void writeText(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
}

std::string readText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)),
                       std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-ip-blocklist-test";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    testsupport::section("CIDR, single addresses and ranges become blocked");
    {
        const fs::path file = root / "formats.txt";
        writeText(file, "\xEF\xBB\xBF"
                        "10.0.0.0/8\n"
                        "# comment\n"
                        "// another comment\n"
                        "192.0.2.7\n"
                        "1.2.3.4 - 1.2.3.10\n"
                        "198.51.100.0/24 # inline comment\n"
                        "2001:db8::/32\n"
                        "2001:db9::1\n"
                        "2001:dba::1-2001:dba::5\n");
        lt::ip_filter filter;
        IpBlocklist::Stats stats;
        std::string error;
        testsupport::ok(
            IpBlocklist::loadFile(file.string(), filter, stats, error),
            "the mixed-format file loads%s%s", error.empty() ? "" : ": ",
            error.c_str());
        testsupport::ok(stats.ranges == 7 && stats.skippedLines == 0,
                        "seven ranges load and nothing is skipped");
        testsupport::ok(blocked(filter, "10.1.2.3") &&
                            !blocked(filter, "11.0.0.1"),
                        "an IPv4 /8 blocks its range only");
        testsupport::ok(blocked(filter, "192.0.2.7") &&
                            !blocked(filter, "192.0.2.8"),
                        "a single IPv4 address blocks only itself");
        testsupport::ok(blocked(filter, "1.2.3.4") &&
                            blocked(filter, "1.2.3.10") &&
                            !blocked(filter, "1.2.3.11"),
                        "an inclusive start-end range is blocked");
        testsupport::ok(blocked(filter, "198.51.100.200") &&
                            !blocked(filter, "198.51.101.1"),
                        "an inline comment does not break the CIDR");
        testsupport::ok(blocked(filter, "2001:db8::1") &&
                            blocked(filter, "2001:db8:1::1") &&
                            !blocked(filter, "2001:dbb::1"),
                        "an IPv6 /32 blocks its range only");
        testsupport::ok(blocked(filter, "2001:db9::1") &&
                            !blocked(filter, "2001:db9::2"),
                        "a single IPv6 address blocks only itself");
        testsupport::ok(blocked(filter, "2001:dba::1") &&
                            blocked(filter, "2001:dba::5") &&
                            !blocked(filter, "2001:dba::6"),
                        "an IPv6 start-end range is blocked");
    }

    testsupport::section("prefix boundaries cover the whole address space");
    {
        const fs::path file = root / "all.txt";
        writeText(file, "0.0.0.0/0\n::/0\n");
        lt::ip_filter filter;
        IpBlocklist::Stats stats;
        std::string error;
        testsupport::ok(
            IpBlocklist::loadFile(file.string(), filter, stats, error),
            "the /0 file loads");
        testsupport::ok(blocked(filter, "8.8.8.8") &&
                            blocked(filter, "255.255.255.255") &&
                            blocked(filter, "2001:4860:4860::8888"),
                        "/0 blocks every IPv4 and IPv6 address");
    }

    testsupport::section("eMule and PeerGuardian formats are understood");
    {
        const fs::path file = root / "community.txt";
        writeText(file,
                  "005.001.002.000 - 005.001.002.255 , 000 , Zero padded\n"
                  "Bad, Inc:203.0.113.4-203.0.113.9\n"
                  "Another:192.0.2.1-192.0.2.5\n"
                  "198.51.100.0/24\n");
        lt::ip_filter filter;
        IpBlocklist::Stats stats;
        std::string error;
        testsupport::ok(
            IpBlocklist::loadFile(file.string(), filter, stats, error),
            "the eMule and PeerGuardian file loads%s%s",
            error.empty() ? "" : ": ", error.c_str());
        testsupport::ok(stats.ranges == 4 && stats.skippedLines == 0,
                        "all four entries are accepted");
        testsupport::ok(blocked(filter, "5.1.2.3") &&
                            !blocked(filter, "5.1.3.1"),
                        "zero-padded eMule octets are parsed");
        testsupport::ok(blocked(filter, "203.0.113.4") &&
                            blocked(filter, "203.0.113.9") &&
                            !blocked(filter, "203.0.113.10"),
                        "a PeerGuardian description with a comma still "
                        "finds its range");
        testsupport::ok(blocked(filter, "192.0.2.3") &&
                            !blocked(filter, "192.0.2.6"),
                        "a plain PeerGuardian range is parsed");
        testsupport::ok(blocked(filter, "198.51.100.1"),
                        "plain CIDR lines still work beside them");
    }

    testsupport::section("malformed lines are skipped, valid ones stay");
    {
        const fs::path file = root / "mixed.txt";
        writeText(file, "not an address\n"
                        "1.2.3.4\n"
                        "999.1.1.1\n"
                        "1.2.3.0/33\n"
                        "2001:db8::/129\n"
                        "1.2.3.4-1.2.3.2\n"
                        "# only a comment\n" +
                            std::string(4200, 'a') + "\n");
        lt::ip_filter filter;
        IpBlocklist::Stats stats;
        std::string error;
        testsupport::ok(
            IpBlocklist::loadFile(file.string(), filter, stats, error),
            "a file with some bad lines still loads");
        testsupport::ok(stats.ranges == 1 && stats.skippedLines == 6,
                        "the one valid range is kept and six bad lines are "
                        "counted");
        testsupport::ok(blocked(filter, "1.2.3.4") &&
                            !blocked(filter, "1.2.3.5"),
                        "the valid range is the one that blocks");
    }

    testsupport::section("missing and unusable files are refused");
    {
        lt::ip_filter filter;
        IpBlocklist::Stats stats;
        std::string error;
        testsupport::ok(!IpBlocklist::loadFile((root / "missing.txt").string(),
                                               filter, stats, error),
                        "a missing file is refused");
        testsupport::ok(error.find("blocklist") != std::string::npos,
                        "the refusal names the blocklist file");

        const fs::path empty = root / "empty.txt";
        writeText(empty, "# nothing here\n\n");
        error.clear();
        testsupport::ok(
            !IpBlocklist::loadFile(empty.string(), filter, stats, error),
            "a file with no ranges is refused");
        testsupport::ok(error.find("no usable") != std::string::npos,
                        "the refusal says there is no usable range");

        const fs::path malformed = root / "malformed.txt";
        writeText(malformed, "not an address\n");
        error.clear();
        testsupport::ok(
            !IpBlocklist::loadFile(malformed.string(), filter, stats, error),
            "a malformed-only file is refused");
    }

    testsupport::section(
        "settings round-trip and the filter reaches the session");
    {
        testsupport::useScratchConfig("ip_blocklist");
        auto& settings = SettingsManager::instance();
        settings.load();

        IpBlocklist::Settings fresh = IpBlocklist::load();
        testsupport::ok(!fresh.enabled && fresh.path.empty(),
                        "a fresh install has the blocklist off");

        const fs::path file = root / "session.txt";
        writeText(file, "1.2.3.4\n2001:db8::/32\n");

        IpBlocklist::Settings config;
        config.enabled = false;
        config.path = (root / "missing.txt").string();
        std::string error;
        IpBlocklist::Stats stats;
        testsupport::ok(IpBlocklist::validate(config, &stats, error),
                        "a disabled blocklist ignores a missing file");

        config.enabled = true;
        config.path.clear();
        error.clear();
        testsupport::ok(!IpBlocklist::validate(config, &stats, error) &&
                            !error.empty(),
                        "an enabled blocklist needs a file");

        config.path = (root / "missing.txt").string();
        error.clear();
        testsupport::ok(!IpBlocklist::validate(config, &stats, error) &&
                            error.find("Cannot read") != std::string::npos,
                        "an enabled blocklist with a missing file is refused");

        config.path = file.string();
        error.clear();
        testsupport::ok(IpBlocklist::validate(config, &stats, error) &&
                            stats.ranges == 2 && stats.skippedLines == 0,
                        "a valid file reports its range count");
        testsupport::ok(IpBlocklist::save(config, error),
                        "the blocklist settings save%s%s",
                        error.empty() ? "" : ": ", error.c_str());

        const fs::path ini =
            fs::path(SystemUtils::getConfigDir()) / "settings.ini";
        const std::string text = readText(ini);
        testsupport::ok(text.find("IpBlocklistEnabled=true") !=
                            std::string::npos,
                        "the enabled flag is in settings.ini");
        testsupport::ok(text.find("IpBlocklistPath=") != std::string::npos,
                        "the blocklist path is in settings.ini");

        const fs::path normalized = fs::absolute(file, ec).lexically_normal();
        const IpBlocklist::Settings loaded = IpBlocklist::load();
        testsupport::ok(loaded.enabled && loaded.path == normalized.string(),
                        "the settings load back with the normalised path");

        lt::session_params params;
        std::string applyError;
        testsupport::ok(IpBlocklist::applyTo(params, &applyError),
                        "the configured blocklist is applied");
        testsupport::ok(applyError.empty(),
                        "a valid blocklist reports no error");
        testsupport::ok(params.settings.get_bool(
                            lt::settings_pack::apply_ip_filter_to_trackers),
                        "the filter applies to trackers as well as peers");
        testsupport::ok(blocked(params.ip_filter, "1.2.3.4") &&
                            blocked(params.ip_filter, "2001:db8::1") &&
                            !blocked(params.ip_filter, "8.8.8.8") &&
                            !blocked(params.ip_filter, "2001:4860:4860::8888"),
                        "the session filter blocks exactly the listed ranges");

        IpBlocklist::Settings invalid = config;
        invalid.path = (root / "missing.txt").string();
        std::string invalidError;
        testsupport::ok(!IpBlocklist::save(invalid, invalidError),
                        "saving an enabled blocklist with a missing file is "
                        "refused");
        testsupport::ok(!invalidError.empty(),
                        "the refused save carries a reason");
        testsupport::ok(IpBlocklist::load().enabled,
                        "the refused save did not change the stored settings");

        fs::remove(file, ec);
        lt::session_params blockedParams;
        applyError = "stale";
        testsupport::ok(IpBlocklist::applyTo(blockedParams, &applyError),
                        "an enabled unreadable blocklist is still applied");
        testsupport::ok(!applyError.empty(),
                        "the fail-closed filter reports why it was needed");
        testsupport::ok(
            blocked(blockedParams.ip_filter, "8.8.8.8") &&
                blocked(blockedParams.ip_filter, "1.2.3.4") &&
                blocked(blockedParams.ip_filter, "2001:4860:4860::8888"),
            "an unreadable enabled blocklist blocks every address");

        IpBlocklist::Settings off;
        off.enabled = false;
        off.path.clear();
        error.clear();
        testsupport::ok(IpBlocklist::save(off, error),
                        "the blocklist turns off and saves");
        lt::session_params untouched;
        applyError = "stale";
        testsupport::ok(!IpBlocklist::applyTo(untouched, &applyError),
                        "a disabled blocklist applies nothing");
        testsupport::ok(applyError.empty(),
                        "no error is reported when the blocklist is off");
        testsupport::ok(untouched.ip_filter.empty(),
                        "the disabled session filter stays empty");

        testsupport::removeScratchConfig("ip_blocklist");
    }

    fs::remove_all(root, ec);
    return testsupport::report("ip_blocklist");
}
