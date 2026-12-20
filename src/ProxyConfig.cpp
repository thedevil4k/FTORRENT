#include "ProxyConfig.h"
#include "SecretStore.h"
#include "SettingsManager.h"

#include <cctype>
#include <string>

namespace lt = libtorrent;

namespace {

// Named so the default is not a number that appears in two places: the
// SettingsManager defaults and a dialog that has never seen a stored value.
const int DEFAULT_PROXY_PORT = 1080;

// The secret file name inside SecretStore's security folder.
const char* const PROXY_SECRET_ID = "proxy-password";

std::string trim(const std::string& text) {
    std::size_t first = 0;
    while (first < text.size() &&
           std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return text.substr(first, last - first);
}

} // namespace

int ProxyConfig::normalizeType(int type) {
    if (type >= Socks5 && type <= HttpAuth) return type;
    return Off;
}

bool ProxyConfig::requiresAuthentication(int type) {
    const int normalized = normalizeType(type);
    return normalized == Socks5Auth || normalized == HttpAuth;
}

bool ProxyConfig::validPort(int port) {
    return port >= 1 && port <= 65535;
}

bool ProxyConfig::validate(const Settings& input, std::string& error) {
    Settings config = input;
    config.type = normalizeType(config.type);
    if (config.type == Off) {
        if (config.killSwitch) {
            error = "The kill switch needs a proxy. Choose a proxy type first.";
            return false;
        }
        return true;
    }
    if (trim(config.host).empty()) {
        error = "Proxy host cannot be empty";
        return false;
    }
    if (!validPort(config.port)) {
        error = "Proxy port must be between 1 and 65535";
        return false;
    }
    if (requiresAuthentication(config.type) && trim(config.username).empty()) {
        error = "This proxy type needs a username";
        return false;
    }
    return true;
}

ProxyConfig::Settings ProxyConfig::load() {
    auto& settings = SettingsManager::instance();
    Settings config;
    config.type = normalizeType(settings.getInt("ProxyType", Off));
    config.host = trim(settings.getString("ProxyHost"));
    config.port = settings.getInt("ProxyPort", DEFAULT_PROXY_PORT);
    config.username = trim(settings.getString("ProxyUsername"));
    config.killSwitch = settings.getBool("ProxyKillSwitch", false);
    if (requiresAuthentication(config.type)) {
        SecretStore::load(PROXY_SECRET_ID, config.password);
    }
    return config;
}

bool ProxyConfig::save(const Settings& input, std::string& error) {
    Settings config = input;
    config.type = normalizeType(config.type);
    config.host = trim(config.host);
    config.username = trim(config.username);
    if (!validate(config, error)) return false;

    if (config.type == Off) {
        // With no proxy there is no port to reach; keep a valid number in the
        // file and let the next active proxy default rather than inherit a
        // disabled value.
        if (!validPort(config.port)) config.port = DEFAULT_PROXY_PORT;
    }
    // Credentials are meaningful only for the authenticated types. Clearing
    // them here also removes a previously stored secret when the user switches
    // back to an unauthenticated proxy or turns the proxy off.
    if (!requiresAuthentication(config.type)) {
        config.username.clear();
        config.password.clear();
    }

    auto& settings = SettingsManager::instance();
    settings.setInt("ProxyType", config.type);
    settings.setString("ProxyHost", config.host);
    settings.setInt("ProxyPort", config.port);
    settings.setString("ProxyUsername", config.username);
    settings.setBool("ProxyKillSwitch", config.killSwitch);
    if (!settings.save()) {
        error = "Could not write settings.ini";
        return false;
    }
    // The password is the one secret: it goes through SecretStore, and an
    // empty value removes it. Keeping it out of settings.ini is the same rule
    // SecurityKeys follows for provider keys.
    return SecretStore::save(PROXY_SECRET_ID, config.password, error);
}

bool ProxyConfig::applyTo(lt::settings_pack& pack, const Settings& input) {
    // A copy is not needed: nothing below writes to the settings, it only
    // reads them into libtorrent.
    const Settings& config = input;
    const int type = normalizeType(config.type);
    if (type == Off) return false;

    int proxyType = lt::settings_pack::socks5;
    switch (type) {
        case Socks5Auth:
            proxyType = lt::settings_pack::socks5_pw;
            break;
        case Http:
            proxyType = lt::settings_pack::http;
            break;
        case HttpAuth:
            proxyType = lt::settings_pack::http_pw;
            break;
        case Socks5:
        default:
            proxyType = lt::settings_pack::socks5;
            break;
    }

    pack.set_int(lt::settings_pack::proxy_type, proxyType);
    pack.set_str(lt::settings_pack::proxy_hostname, trim(config.host));
    // An invalid port is written as 0 instead of being replaced with a working
    // default: a hand-edited file must fail closed rather than reach some
    // other process listening on the usual proxy port.
    pack.set_int(lt::settings_pack::proxy_port,
                 validPort(config.port) ? config.port : 0);
    if (requiresAuthentication(type)) {
        pack.set_str(lt::settings_pack::proxy_username, config.username);
        pack.set_str(lt::settings_pack::proxy_password, config.password);
    } else {
        pack.set_str(lt::settings_pack::proxy_username, "");
        pack.set_str(lt::settings_pack::proxy_password, "");
    }

    // All three are true in libtorrent's defaults today, but they are the
    // promise of this feature, so the policy is stated here rather than
    // inherited from a library default that could change.
    pack.set_bool(lt::settings_pack::proxy_peer_connections, true);
    pack.set_bool(lt::settings_pack::proxy_tracker_connections, true);
    pack.set_bool(lt::settings_pack::proxy_hostnames, true);

    if (config.killSwitch) {
        // None of these can be guaranteed to stay inside a SOCKS5/HTTP proxy;
        // leaving them on would announce the user's address or torrents.
        pack.set_bool(lt::settings_pack::enable_dht, false);
        pack.set_bool(lt::settings_pack::enable_lsd, false);
        pack.set_bool(lt::settings_pack::enable_upnp, false);
        pack.set_bool(lt::settings_pack::enable_natpmp, false);
    }
    return true;
}
