// Proxy and kill-switch preferences.
//
// ProxyConfig is the one place that maps the user's proxy choice to
// libtorrent's settings. These checks pin the SOCKS5/HTTP mapping, the kill
// switch disabling discovery, the fail-closed handling of an invalid port, and
// that the proxy password goes through SecretStore instead of settings.ini.
#include "ProxyConfig.h"
#include "SecretStore.h"
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "test_support.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace lt = libtorrent;

namespace {

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)),
                       std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("stored types normalize and unknown values fall back");
    testsupport::ok(ProxyConfig::normalizeType(ProxyConfig::Off) ==
                        ProxyConfig::Off,
                    "none stays none");
    testsupport::ok(ProxyConfig::normalizeType(ProxyConfig::HttpAuth) ==
                        ProxyConfig::HttpAuth,
                    "the last known type stays itself");
    testsupport::ok(ProxyConfig::normalizeType(99) == ProxyConfig::Off,
                    "an unknown stored type becomes none");
    testsupport::ok(ProxyConfig::normalizeType(-1) == ProxyConfig::Off,
                    "a negative stored type becomes none");
    testsupport::ok(
        ProxyConfig::requiresAuthentication(ProxyConfig::Socks5Auth),
        "SOCKS5 with authentication requires credentials");
    testsupport::ok(ProxyConfig::requiresAuthentication(ProxyConfig::HttpAuth),
                    "HTTP with authentication requires credentials");
    testsupport::ok(!ProxyConfig::requiresAuthentication(ProxyConfig::Socks5) &&
                        !ProxyConfig::requiresAuthentication(ProxyConfig::Http),
                    "plain SOCKS5 and HTTP do not require credentials");
    testsupport::ok(ProxyConfig::validPort(1) && ProxyConfig::validPort(65535),
                    "the port bounds are accepted");
    testsupport::ok(!ProxyConfig::validPort(0) &&
                        !ProxyConfig::validPort(65536),
                    "port 0 and above 65535 are refused");

    testsupport::section("validation names what is missing");
    {
        ProxyConfig::Settings config;
        std::string error;
        config.type = ProxyConfig::Off;
        config.killSwitch = true;
        testsupport::ok(!ProxyConfig::validate(config, error) &&
                            error.find("proxy") != std::string::npos,
                        "the kill switch without a proxy is refused");
        config = ProxyConfig::Settings();
        config.type = ProxyConfig::Socks5;
        config.host = "   ";
        config.port = 1080;
        error.clear();
        testsupport::ok(!ProxyConfig::validate(config, error) &&
                            error.find("host") != std::string::npos,
                        "a whitespace-only host is refused");
        config.host = "127.0.0.1";
        config.port = 70000;
        error.clear();
        testsupport::ok(!ProxyConfig::validate(config, error) &&
                            error.find("port") != std::string::npos,
                        "an out-of-range port is refused");
        config.type = ProxyConfig::Socks5Auth;
        config.port = 1080;
        config.username = "  ";
        error.clear();
        testsupport::ok(!ProxyConfig::validate(config, error) &&
                            error.find("username") != std::string::npos,
                        "an authenticated proxy needs a username");
        config.username = "alice";
        testsupport::ok(ProxyConfig::validate(config, error),
                        "a complete authenticated proxy validates");
    }

    testsupport::section("no proxy writes nothing");
    {
        lt::settings_pack pack;
        ProxyConfig::Settings config;
        testsupport::ok(!ProxyConfig::applyTo(pack, config),
                        "applyTo reports that no proxy was configured");
        testsupport::ok(!pack.has_val(lt::settings_pack::proxy_type),
                        "the pack is left untouched");
        testsupport::ok(!pack.has_val(lt::settings_pack::enable_dht),
                        "discovery switches are left to their own preferences");
    }

    testsupport::section("SOCKS5 routes peers, trackers and hostnames");
    {
        lt::settings_pack pack;
        ProxyConfig::Settings config;
        config.type = ProxyConfig::Socks5;
        config.host = " 127.0.0.1 ";
        config.port = 9050;
        config.username = "ignored-user";
        config.password = "ignored-password";
        config.killSwitch = false;
        testsupport::ok(ProxyConfig::applyTo(pack, config),
                        "SOCKS5 is applied");
        testsupport::ok(pack.get_int(lt::settings_pack::proxy_type) ==
                            lt::settings_pack::socks5,
                        "libtorrent gets the plain SOCKS5 type");
        testsupport::ok(pack.get_str(lt::settings_pack::proxy_hostname) ==
                            "127.0.0.1",
                        "the host is trimmed");
        testsupport::ok(pack.get_int(lt::settings_pack::proxy_port) == 9050,
                        "the port reaches libtorrent");
        testsupport::ok(
            pack.get_str(lt::settings_pack::proxy_username).empty() &&
                pack.get_str(lt::settings_pack::proxy_password).empty(),
            "credentials are not sent for an unauthenticated "
            "proxy type");
        testsupport::ok(
            pack.get_bool(lt::settings_pack::proxy_peer_connections),
            "peer and web-seed connections use the proxy");
        testsupport::ok(
            pack.get_bool(lt::settings_pack::proxy_tracker_connections),
            "tracker connections use the proxy");
        testsupport::ok(pack.get_bool(lt::settings_pack::proxy_hostnames),
                        "hostnames are resolved through the proxy");
        testsupport::ok(!pack.has_val(lt::settings_pack::enable_dht) &&
                            !pack.has_val(lt::settings_pack::enable_lsd) &&
                            !pack.has_val(lt::settings_pack::enable_upnp) &&
                            !pack.has_val(lt::settings_pack::enable_natpmp),
                        "without the kill switch discovery stays under its own "
                        "preferences");
    }

    testsupport::section("authenticated HTTP maps to http_pw");
    {
        lt::settings_pack pack;
        ProxyConfig::Settings config;
        config.type = ProxyConfig::HttpAuth;
        config.host = "proxy.example";
        config.port = 8080;
        config.username = "alice";
        config.password = "p a s s";
        config.killSwitch = false;
        testsupport::ok(ProxyConfig::applyTo(pack, config),
                        "HTTP with authentication is applied");
        testsupport::ok(pack.get_int(lt::settings_pack::proxy_type) ==
                            lt::settings_pack::http_pw,
                        "libtorrent gets the authenticated HTTP type");
        testsupport::ok(pack.get_str(lt::settings_pack::proxy_username) ==
                            "alice",
                        "the username reaches libtorrent");
        testsupport::ok(pack.get_str(lt::settings_pack::proxy_password) ==
                            "p a s s",
                        "the password keeps its characters intact");
    }

    testsupport::section("the kill switch turns discovery off");
    {
        lt::settings_pack pack;
        ProxyConfig::Settings config;
        config.type = ProxyConfig::Socks5Auth;
        config.host = "127.0.0.1";
        config.port = 9050;
        config.username = "user";
        config.password = "secret";
        config.killSwitch = true;
        testsupport::ok(ProxyConfig::applyTo(pack, config),
                        "SOCKS5 with authentication is applied");
        testsupport::ok(pack.get_int(lt::settings_pack::proxy_type) ==
                            lt::settings_pack::socks5_pw,
                        "libtorrent gets the authenticated SOCKS5 type");
        testsupport::ok(!pack.get_bool(lt::settings_pack::enable_dht) &&
                            !pack.get_bool(lt::settings_pack::enable_lsd) &&
                            !pack.get_bool(lt::settings_pack::enable_upnp) &&
                            !pack.get_bool(lt::settings_pack::enable_natpmp),
                        "DHT, LSD, UPnP and NAT-PMP are disabled");
    }

    testsupport::section("an invalid port fails closed");
    {
        lt::settings_pack pack;
        ProxyConfig::Settings config;
        config.type = ProxyConfig::Http;
        config.host = "127.0.0.1";
        config.port = 0;
        config.killSwitch = true;
        testsupport::ok(ProxyConfig::applyTo(pack, config),
                        "the proxy type is still applied");
        testsupport::ok(pack.get_int(lt::settings_pack::proxy_port) == 0,
                        "the invalid port is not replaced with a working "
                        "default");
        testsupport::ok(!pack.get_bool(lt::settings_pack::enable_dht) &&
                            !pack.get_bool(lt::settings_pack::enable_lsd) &&
                            !pack.get_bool(lt::settings_pack::enable_upnp) &&
                            !pack.get_bool(lt::settings_pack::enable_natpmp),
                        "the kill switch still disables discovery");
    }

    testsupport::section("settings and password round-trip separately");
    {
        testsupport::useScratchConfig("proxy_config");
        auto& settings = SettingsManager::instance();
        settings.load();

        ProxyConfig::Settings config;
        config.type = ProxyConfig::Socks5Auth;
        config.host = " 127.0.0.1 ";
        config.port = 1081;
        config.username = " user ";
        config.password = "s3cret pass";
        config.killSwitch = true;
        std::string error;
        testsupport::ok(ProxyConfig::save(config, error),
                        "the proxy settings save");

        const std::filesystem::path ini =
            std::filesystem::path(SystemUtils::getConfigDir()) / "settings.ini";
        const std::string text = readFile(ini);
        testsupport::ok(text.find("ProxyType=2") != std::string::npos,
                        "the type is in settings.ini");
        testsupport::ok(text.find("ProxyHost=127.0.0.1") != std::string::npos,
                        "the trimmed host is in settings.ini");
        testsupport::ok(text.find("ProxyPort=1081") != std::string::npos,
                        "the port is in settings.ini");
        testsupport::ok(text.find("ProxyUsername=user") != std::string::npos,
                        "the trimmed username is in settings.ini");
        testsupport::ok(text.find("ProxyKillSwitch=true") != std::string::npos,
                        "the kill switch is in settings.ini");
        testsupport::ok(text.find("ProxyPassword") == std::string::npos,
                        "settings.ini has no password key");
        testsupport::ok(text.find("s3cret") == std::string::npos,
                        "the password itself is not in settings.ini");

        settings.load();
        const ProxyConfig::Settings loaded = ProxyConfig::load();
        testsupport::ok(loaded.type == ProxyConfig::Socks5Auth &&
                            loaded.host == "127.0.0.1" && loaded.port == 1081 &&
                            loaded.username == "user" &&
                            loaded.killSwitch == true,
                        "the non-secret fields load back");
        testsupport::ok(loaded.password == "s3cret pass",
                        "the password loads back from SecretStore");
        std::string storedSecret;
        testsupport::ok(SecretStore::exists("proxy-password"),
                        "the password has its own protected file");
        testsupport::ok(SecretStore::load("proxy-password", storedSecret) &&
                            storedSecret == "s3cret pass",
                        "SecretStore holds the password");

        config.type = ProxyConfig::Socks5;
        testsupport::ok(ProxyConfig::save(config, error),
                        "switching to an unauthenticated type saves");
        const ProxyConfig::Settings plain = ProxyConfig::load();
        testsupport::ok(plain.type == ProxyConfig::Socks5 && plain.killSwitch,
                        "the plain proxy keeps the kill switch");
        testsupport::ok(plain.username.empty() && plain.password.empty(),
                        "an unauthenticated type keeps no credentials");
        testsupport::ok(!SecretStore::exists("proxy-password"),
                        "switching to an unauthenticated type removes the "
                        "stored password");

        config.type = ProxyConfig::Off;
        config.killSwitch = false;
        config.password.clear();
        testsupport::ok(ProxyConfig::save(config, error),
                        "a disabled proxy with an empty password saves");
        const ProxyConfig::Settings cleared = ProxyConfig::load();
        testsupport::ok(cleared.type == ProxyConfig::Off,
                        "the proxy type stays cleared");
        testsupport::ok(!cleared.killSwitch,
                        "the kill switch is off without a proxy");
        testsupport::ok(cleared.password.empty(),
                        "the password is empty after removal");
        testsupport::ok(!SecretStore::exists("proxy-password"),
                        "no secret file is left behind");

        {
            ProxyConfig::Settings invalid = config;
            invalid.type = ProxyConfig::Socks5;
            invalid.port = 70000;
            std::string invalidError;
            testsupport::ok(!ProxyConfig::save(invalid, invalidError),
                            "an out-of-range port is refused");
            testsupport::ok(!invalidError.empty(),
                            "the refusal carries a reason");
            testsupport::ok(ProxyConfig::load().type == ProxyConfig::Off,
                            "the refused save changed nothing");
            invalid.port = 1080;
            invalid.killSwitch = true;
            invalid.type = ProxyConfig::Off;
            invalidError.clear();
            testsupport::ok(!ProxyConfig::save(invalid, invalidError),
                            "a kill switch without a proxy is refused");
            testsupport::ok(ProxyConfig::load().type == ProxyConfig::Off,
                            "the refused kill switch changed nothing");
        }

        settings.setInt("ProxyType", 99);
        settings.save();
        testsupport::ok(ProxyConfig::load().type == ProxyConfig::Off,
                        "an unknown stored type loads as none");

        testsupport::removeScratchConfig("proxy_config");
    }

    return testsupport::report("proxy_config");
}
