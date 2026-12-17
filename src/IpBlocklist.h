#ifndef IPBLOCKLIST_H
#define IPBLOCKLIST_H

#include <libtorrent/ip_filter.hpp>
#include <libtorrent/session_params.hpp>

#include <cstddef>
#include <string>

/**
 * @brief The IP blocklist preference and its parsed filter.
 *
 * IpBlocklist is the single owner of the blocklist: the file formats it
 * accepts, the size and rule caps, the cached libtorrent::ip_filter and the
 * fail-closed behaviour when the file is enabled but cannot be read.
 *
 * Supported line formats:
 * - an IPv4/IPv6 address or CIDR prefix (for example 192.0.2.0/24 or
 *   2001:db8::/32)
 * - start-end ranges, with or without spaces around the hyphen
 * - eMule ipfilter.dat: "start - end , access , description" (the access
 *   level is descriptive; every listed range is blocked)
 * - PeerGuardian .p2p: "description:start-end"
 *
 * Every listed range is blocked for peers and trackers. An enabled blocklist
 * whose file cannot be read at session start fails closed: all IPv4 and IPv6
 * addresses are blocked until the file can be loaded again.
 *
 * The preference (enabled flag and path) lives in settings.ini; the file
 * itself is never copied or decoded, and a blocklist is not anonymity: it only
 * refuses the addresses it lists.
 */
class IpBlocklist {
public:
    struct Settings {
        bool enabled = false;
        std::string path;
    };

    struct Stats {
        std::size_t ranges = 0;
        std::size_t skippedLines = 0;
    };

    // Reads the enabled flag and path from SettingsManager.
    static Settings load();

    // Checks a configuration. When enabled, the path must be non-empty and the
    // file must parse with at least one range; fills 'stats' with the counts.
    // Disabled configurations never touch the file.
    static bool validate(const Settings& config, Stats* stats,
                         std::string& error);

    // Validates and writes the enabled flag and normalised path to
    // settings.ini. Returns false and fills 'error' without changing the
    // stored settings when validation or the write fails.
    static bool save(const Settings& config, std::string& error);

    // Parses one blocklist file into 'filter'. The filter is replaced, not
    // merged. Enforces the file size, line length and rule caps; malformed
    // lines are skipped and counted, but a file with no usable range fails.
    static bool loadFile(const std::string& path, libtorrent::ip_filter& filter,
                         Stats& stats, std::string& error);

    // Applies the configured blocklist to a session's parameters. Returns
    // false when the blocklist is disabled (params is left untouched). When it
    // is enabled the filter is set for peers and trackers; if the file cannot
    // be read a block-all filter is installed (fail closed) and 'error' names
    // the reason.
    static bool applyTo(libtorrent::session_params& params,
                        std::string* error = nullptr);
};

#endif // IPBLOCKLIST_H
