#ifndef PROXYCONFIG_H
#define PROXYCONFIG_H

#include <libtorrent/settings_pack.hpp>

#include <string>

/**
 * @brief The proxy and kill-switch preferences for torrent traffic.
 *
 * ProxyConfig is the single owner of what the proxy choice means: the mapping
 * to libtorrent's proxy_type, the hostname/authentication settings, and the
 * kill switch. When a proxy is selected, peer, tracker and web-seed
 * connections go through it and hostnames are resolved by it (SOCKS5 and HTTP
 * proxies both support that), so DNS does not leak locally. The kill switch
 * additionally turns off DHT, LSD, UPnP and NAT-PMP, none of which libtorrent
 * can route safely through the proxy, and libtorrent never falls back to a
 * direct connection while a proxy is configured.
 *
 * The non-secret fields live in settings.ini. The password is stored through
 * SecretStore (DPAPI on Windows, a 0600 file on Linux), never in settings.ini.
 */
class ProxyConfig {
public:
    // "None" would collide with Xlib's None macro on Linux, so the disabled
    // type is named Off here and labelled "None" in the UI.
    enum Type { Off = 0, Socks5 = 1, Socks5Auth = 2, Http = 3, HttpAuth = 4 };

    struct Settings {
        int type = Off;
        std::string host;
        int port = 1080;
        std::string username;
        std::string password;
        bool killSwitch = false;
    };

    // Any stored or UI value maps to one of the five types; unknown values
    // fall back to Off so a corrupted file cannot silently pick a proxy.
    static int normalizeType(int type);

    static bool requiresAuthentication(int type);
    static bool validPort(int port);

    // Checks the values save() would store: a host and a valid port when a
    // proxy is selected, a username for the authenticated types, and no kill
    // switch without a proxy. Fills 'error' with a human-readable reason.
    static bool validate(const Settings& config, std::string& error);

    // Reads the non-secret settings from SettingsManager and the password from
    // SecretStore when the selected type uses authentication. A missing or
    // unreadable secret is reported as an empty password rather than as a
    // different proxy configuration.
    static Settings load();

    // Stores the non-secret settings in settings.ini and the password through
    // SecretStore. A type that does not use credentials stores neither a
    // username nor a password, and an empty password removes the stored
    // secret. Returns false and fills 'error' when validation or either write
    // fails.
    static bool save(const Settings& config, std::string& error);

    // Writes the libtorrent settings for config into pack. Returns false when
    // no proxy is configured (and therefore nothing was written).
    static bool applyTo(libtorrent::settings_pack& pack,
                        const Settings& config);
};

#endif // PROXYCONFIG_H
