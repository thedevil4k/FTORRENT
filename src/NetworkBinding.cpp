#include "NetworkBinding.h"
#include "SettingsManager.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace lt = libtorrent;

namespace {

// The settings.ini key NetworkBinding owns.
const char* const INTERFACE_SETTING = "NetworkInterface";

// Real identifiers are short: Linux IFNAMSIZ is 16 bytes and a Windows adapter
// GUID is 38 characters. The cap stops a corrupted file from feeding libtorrent
// an unbounded string without rejecting any real interface.
const std::size_t MAX_INTERFACE_ID_LENGTH = 128;

// A device name that cannot exist on either platform (Linux names are at most
// 15 bytes; Windows adapter names are GUIDs). Applying it disables outgoing
// peer connections instead of silently falling back to the default route when
// a stored identifier is malformed. Libtorrent does not fall back to a direct
// connection when outgoing_interfaces names a missing device.
const char* const FAIL_CLOSED_INTERFACE = "ftorrent-no-such-interface";

bool validIdentifier(const std::string& id) {
    if (id.empty()) return true;
    if (id.size() > MAX_INTERFACE_ID_LENGTH) return false;
    for (const char ch : id) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7f) return false;
        if (std::isspace(c)) return false;
        // Libtorrent reads listen_interfaces as a comma-separated list of
        // device:port entries; these characters would change that syntax.
        if (c == ',' || c == ':' || c == '"' || c == '[' || c == ']') {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
std::string wideToUtf8(const wchar_t* text) {
    if (!text || !*text) return {};
    const int needed =
        WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), needed, nullptr,
                        nullptr);
    out.resize(static_cast<std::size_t>(needed - 1));
    return out;
}
#endif

} // namespace

std::string NetworkBinding::normalize(const std::string& name) {
    std::size_t first = 0;
    while (first < name.size() &&
           std::isspace(static_cast<unsigned char>(name[first]))) {
        ++first;
    }
    std::size_t last = name.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(name[last - 1]))) {
        --last;
    }
    return name.substr(first, last - first);
}

bool NetworkBinding::validate(const Settings& input, std::string& error) {
    const Settings config = {normalize(input.interfaceName)};
    if (config.interfaceName.empty()) {
        error.clear();
        return true;
    }
    if (config.interfaceName.size() > MAX_INTERFACE_ID_LENGTH) {
        error = "The network interface name is too long.";
        return false;
    }
    if (!validIdentifier(config.interfaceName)) {
        error = "The network interface name cannot contain commas, colons, "
                "quotes, brackets or whitespace.";
        return false;
    }
    error.clear();
    return true;
}

NetworkBinding::Settings NetworkBinding::load() {
    Settings config;
    config.interfaceName =
        normalize(SettingsManager::instance().getString(INTERFACE_SETTING));
    return config;
}

bool NetworkBinding::save(const Settings& input, std::string& error) {
    Settings config = input;
    config.interfaceName = normalize(config.interfaceName);
    if (!validate(config, error)) return false;

    auto& settings = SettingsManager::instance();
    settings.setString(INTERFACE_SETTING, config.interfaceName);
    if (!settings.save()) {
        error = "Could not write settings.ini";
        return false;
    }
    return true;
}

bool NetworkBinding::applyTo(lt::settings_pack& pack, int listenPort,
                             const Settings& input, std::string* error) {
    Settings config = input;
    config.interfaceName = normalize(config.interfaceName);
    if (config.interfaceName.empty()) return false;

    std::string reason;
    if (!validate(config, reason)) {
        // A hand-edited or corrupted value must not turn into "any
        // interface": leave no listen sockets and point outgoing connections
        // at a device that cannot exist, so the failure is a closed one.
        pack.set_str(lt::settings_pack::listen_interfaces, "");
        pack.set_str(lt::settings_pack::outgoing_interfaces,
                     FAIL_CLOSED_INTERFACE);
        if (error) *error = reason;
        return true;
    }

    pack.set_str(lt::settings_pack::listen_interfaces,
                 config.interfaceName + ":" + std::to_string(listenPort));
    pack.set_str(lt::settings_pack::outgoing_interfaces, config.interfaceName);
    return true;
}

std::vector<NetworkBinding::Interface> NetworkBinding::listInterfaces() {
    std::vector<Interface> interfaces;

#ifdef _WIN32
    ULONG size = 15000;
    std::vector<char> buffer(size);
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                        GAA_FLAG_SKIP_DNS_SERVER;
    ULONG result = GetAdaptersAddresses(
        AF_UNSPEC, flags, nullptr,
        reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
    if (result == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        result = GetAdaptersAddresses(
            AF_UNSPEC, flags, nullptr,
            reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
    }
    if (result != NO_ERROR) return interfaces;

    for (PIP_ADAPTER_ADDRESSES adapter =
             reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
         adapter != nullptr; adapter = adapter->Next) {
        Interface iface;
        iface.id = adapter->AdapterName ? adapter->AdapterName : "";
        if (iface.id.empty()) continue;
        iface.up = adapter->OperStatus == IfOperStatusUp;
        iface.loopback = adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK;
        std::string name = wideToUtf8(adapter->FriendlyName);
        if (name.empty()) name = wideToUtf8(adapter->Description);
        if (name.empty()) name = iface.id;
        iface.label = name + (iface.up ? " (up)" : " (down)");
        interfaces.push_back(iface);
    }
#elif defined(__unix__)
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return interfaces;
    for (ifaddrs* current = list; current != nullptr;
         current = current->ifa_next) {
        if (!current->ifa_name || !current->ifa_name[0]) continue;
        const std::string id(current->ifa_name);
        const bool up = (current->ifa_flags & IFF_UP) != 0;
        const bool loopback = (current->ifa_flags & IFF_LOOPBACK) != 0;
        auto existing = std::find_if(
            interfaces.begin(), interfaces.end(),
            [&id](const Interface& iface) { return iface.id == id; });
        if (existing == interfaces.end()) {
            Interface iface;
            iface.id = id;
            iface.up = up;
            iface.loopback = loopback;
            interfaces.push_back(iface);
        } else {
            // getifaddrs returns one entry per address; the flags are the
            // same for every entry of an interface, but OR them so an entry
            // with an incomplete flag set cannot hide the state.
            existing->up = existing->up || up;
            existing->loopback = existing->loopback || loopback;
        }
    }
    freeifaddrs(list);

    for (Interface& iface : interfaces) {
        iface.label =
            iface.id + (iface.loopback ? (iface.up ? " (loopback, up)"
                                                   : " (loopback, down)")
                                       : (iface.up ? " (up)" : " (down)"));
    }
#endif

    // Interfaces whose identifier libtorrent's listen syntax cannot carry are
    // not offered: selecting one would be stored and then fail closed.
    interfaces.erase(std::remove_if(interfaces.begin(), interfaces.end(),
                                    [](const Interface& iface) {
                                        return !validIdentifier(iface.id);
                                    }),
                     interfaces.end());
    std::sort(interfaces.begin(), interfaces.end(),
              [](const Interface& a, const Interface& b) {
                  if (a.label != b.label) return a.label < b.label;
                  return a.id < b.id;
              });
    return interfaces;
}
