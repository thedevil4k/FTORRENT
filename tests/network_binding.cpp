// Network-interface binding for torrent traffic.
//
// NetworkBinding is the single owner of what a chosen interface means for
// libtorrent: the listen_interfaces device:port string, the outgoing_interfaces
// binding, the fail-closed behaviour for a malformed stored value, and the
// adapter list Preferences offers. This suite pins those contracts without
// opening a session.
#include "NetworkBinding.h"
#include "SettingsManager.h"
#include "test_support.h"

#include <libtorrent/settings_pack.hpp>

#include <set>
#include <string>
#include <vector>

int main() {
    namespace lt = libtorrent;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("network_binding");

    auto& settings = SettingsManager::instance();
    settings.load();

    testsupport::section("validation of the interface identifier");
    {
        std::string error;
        NetworkBinding::Settings any;
        testsupport::ok(NetworkBinding::validate(any, error),
                        "an empty choice (any interface) is valid");

        NetworkBinding::Settings name;
        name.interfaceName = "  wg0  ";
        testsupport::ok(NetworkBinding::validate(name, error),
                        "a device name is valid after trimming");
        testsupport::ok(NetworkBinding::normalize(" wg0 ") == "wg0",
                        "normalize trims surrounding whitespace");

        NetworkBinding::Settings guid;
        guid.interfaceName = "{E4F0B674-0DFC-48BB-98A5-2AA730BDB6D6}";
        testsupport::ok(NetworkBinding::validate(guid, error),
                        "a Windows adapter GUID is a valid identifier");

        const char* const rejected[] = {
            "wg0,eth0",  "eth0:6881", "wire \"guard\"", "eth 0",
            "wg0\neth1", "[eth0]",    "wg0\teth1",
        };
        for (const char* value : rejected) {
            NetworkBinding::Settings bad;
            bad.interfaceName = value;
            std::string reason;
            testsupport::ok(!NetworkBinding::validate(bad, reason) &&
                                !reason.empty(),
                            "the invalid identifier '%s' is refused", value);
        }

        NetworkBinding::Settings tooLong;
        tooLong.interfaceName = std::string(200, 'a');
        std::string reason;
        testsupport::ok(!NetworkBinding::validate(tooLong, reason),
                        "an overlong identifier is refused");
    }

    testsupport::section("the choice round-trips through settings.ini");
    {
        std::string error;
        NetworkBinding::Settings chosen;
        chosen.interfaceName = "  wg0  ";
        testsupport::ok(NetworkBinding::save(chosen, error),
                        "the interface choice saves%s%s",
                        error.empty() ? "" : ": ", error.c_str());
        testsupport::ok(NetworkBinding::load().interfaceName == "wg0",
                        "load returns the trimmed stored identifier");
        testsupport::ok(settings.getString("NetworkInterface") == "wg0",
                        "settings.ini holds the interface identifier");

        NetworkBinding::Settings bad;
        bad.interfaceName = "wg0,eth0";
        error.clear();
        testsupport::ok(!NetworkBinding::save(bad, error) && !error.empty(),
                        "a comma-separated list is refused on save");
        testsupport::ok(NetworkBinding::load().interfaceName == "wg0",
                        "a refused save leaves the stored choice alone");

        NetworkBinding::Settings off;
        error.clear();
        testsupport::ok(NetworkBinding::save(off, error),
                        "choosing any interface saves%s%s",
                        error.empty() ? "" : ": ", error.c_str());
        testsupport::ok(NetworkBinding::load().interfaceName.empty(),
                        "an empty choice is stored as any interface");
    }

    testsupport::section("the libtorrent settings");
    {
        lt::settings_pack pack;
        pack.set_str(lt::settings_pack::listen_interfaces,
                     "0.0.0.0:6881,[::]:6881");
        pack.set_str(lt::settings_pack::outgoing_interfaces, "");

        NetworkBinding::Settings none;
        testsupport::ok(
            !NetworkBinding::applyTo(pack, 6881, none) &&
                pack.get_str(lt::settings_pack::listen_interfaces) ==
                    "0.0.0.0:6881,[::]:6881" &&
                pack.get_str(lt::settings_pack::outgoing_interfaces).empty(),
            "any interface leaves the default listen string untouched");

        NetworkBinding::Settings bound;
        bound.interfaceName = " wg0 ";
        testsupport::ok(NetworkBinding::applyTo(pack, 6881, bound),
                        "a selected interface is applied");
        testsupport::ok(
            pack.get_str(lt::settings_pack::listen_interfaces) == "wg0:6881",
            "the session listens only on the chosen interface and port");
        testsupport::ok(
            pack.get_str(lt::settings_pack::outgoing_interfaces) == "wg0",
            "outgoing connections are bound to the chosen interface");

        lt::settings_pack probe;
        probe.set_str(lt::settings_pack::listen_interfaces, "0.0.0.0:0");
        testsupport::ok(NetworkBinding::applyTo(probe, 0, bound),
                        "a throwaway probe uses the same binding");
        testsupport::ok(
            probe.get_str(lt::settings_pack::listen_interfaces) == "wg0:0" &&
                probe.get_str(lt::settings_pack::outgoing_interfaces) == "wg0",
            "the probe listens on the interface with an ephemeral port");

        lt::settings_pack failed;
        failed.set_str(lt::settings_pack::listen_interfaces, "0.0.0.0:6881");
        failed.set_str(lt::settings_pack::outgoing_interfaces, "");
        NetworkBinding::Settings invalid;
        invalid.interfaceName = "wg0,eth0";
        std::string error;
        testsupport::ok(NetworkBinding::applyTo(failed, 6881, invalid, &error),
                        "an invalid stored value still reports a decision");
        testsupport::ok(!error.empty(),
                        "an invalid stored value explains why it failed");
        testsupport::ok(
            failed.get_str(lt::settings_pack::listen_interfaces).empty(),
            "an invalid stored value opens no listen sockets");
        testsupport::ok(
            !failed.get_str(lt::settings_pack::outgoing_interfaces).empty() &&
                failed.get_str(lt::settings_pack::outgoing_interfaces) !=
                    "wg0,eth0",
            "outgoing connections target a device that cannot exist");
    }

    testsupport::section("interface enumeration");
    {
        const std::vector<NetworkBinding::Interface> interfaces =
            NetworkBinding::listInterfaces();
        testsupport::ok(!interfaces.empty(),
                        "the OS reports at least one network interface");
        std::set<std::string> seen;
        bool unique = true;
        bool valid = true;
        bool labelled = true;
        for (const NetworkBinding::Interface& iface : interfaces) {
            if (!seen.insert(iface.id).second) unique = false;
            NetworkBinding::Settings candidate;
            candidate.interfaceName = iface.id;
            std::string error;
            if (!NetworkBinding::validate(candidate, error)) valid = false;
            if (iface.label.empty()) labelled = false;
        }
        testsupport::ok(unique, "every interface is listed once");
        testsupport::ok(valid, "every listed identifier is accepted by "
                               "validation");
        testsupport::ok(labelled, "every listed interface has a label");
    }

    testsupport::removeScratchConfig("network_binding");
    return testsupport::report("network_binding");
}
