#ifndef NETWORKBINDING_H
#define NETWORKBINDING_H

#include <libtorrent/settings_pack.hpp>

#include <string>
#include <vector>

/**
 * @brief The network-interface binding preference for torrent traffic.
 *
 * NetworkBinding is the single owner of what binding torrent traffic to an
 * interface means. An empty choice keeps libtorrent's default behaviour: listen
 * on all interfaces and let the operating system route outgoing connections.
 * A non-empty choice makes every session listen only on that interface
 * (listen_interfaces = "<id>:<port>") and bind outgoing TCP connections to it
 * (outgoing_interfaces = "<id>"). UDP traffic (uTP, DHT, UDP trackers) uses the
 * bound listen sockets, so torrent traffic cannot fall back to another route.
 *
 * If the chosen interface is missing or has no address, no listen sockets open
 * and outgoing connections fail with a device error: binding fails closed,
 * like a VPN kill switch for torrent traffic. It is not an OS firewall and
 * cannot bind search, provider or public-IP HTTP requests, or the OS resolver's
 * DNS lookups.
 *
 * On Windows libtorrent identifies an adapter by its GUID (AdapterName, in
 * curly braces); on Linux by the device name (eth0, wg0, ...). The UI stores
 * the identifier listInterfaces() returns so libtorrent gets the spelling it
 * resolves.
 */
class NetworkBinding {
public:
    struct Settings {
        std::string interfaceName; // empty = any interface (the default)
    };

    struct Interface {
        std::string id;    // value stored and passed to libtorrent
        std::string label; // human-readable name and state for the UI
        bool up = false;
        bool loopback = false;
    };

    // Trims the surrounding whitespace of an interface identifier.
    static std::string normalize(const std::string& name);

    // Checks what save() would store: either empty (any interface) or a single
    // interface identifier without the comma, colon, quote, bracket or
    // whitespace characters libtorrent's listen syntax uses as delimiters.
    static bool validate(const Settings& config, std::string& error);

    // Reads the chosen interface from SettingsManager.
    static Settings load();

    // Stores the choice in settings.ini. Returns false and fills 'error' when
    // validation or the write fails.
    static bool save(const Settings& config, std::string& error);

    // Applies the binding to pack when an interface is selected. Returns false
    // and leaves pack untouched when no interface is configured. An invalid
    // stored value fails closed (no listen sockets, outgoing connections sent
    // to a device that cannot exist) and fills 'error'; true is still returned
    // because a binding decision was written. Callers pass the port their
    // session would otherwise listen on (the configured port for the main
    // session, 0 for throwaway probes).
    static bool applyTo(libtorrent::settings_pack& pack, int listenPort,
                        const Settings& config, std::string* error = nullptr);

    // Enumerates the interfaces the OS reports for the Preferences choice,
    // deduplicated and sorted by label. Unsupported platforms return an empty
    // list; a saved identifier remains usable.
    static std::vector<Interface> listInterfaces();
};

#endif // NETWORKBINDING_H
