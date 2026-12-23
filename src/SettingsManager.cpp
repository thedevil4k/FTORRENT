#include "SettingsManager.h"
#include "QueuePolicy.h"
#include "SystemUtils.h"
#include "Version.h"
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <cctype>
#include <charconv>
#include <algorithm>
#include <filesystem>
#include <system_error>

// User agent reported to trackers. The version comes from the build, so it is
// bumped by project(FTorrent VERSION ...) and nowhere else.
static const std::string DEFAULT_USER_AGENT =
    Version::defaultTrackerUserAgent();

SettingsManager& SettingsManager::instance() {
    static SettingsManager instance;
    return instance;
}

SettingsManager::SettingsManager() {
    m_settingsPath = getConfigPath();
    setDefaults();
}

SettingsManager::~SettingsManager() {
    save();
}

bool SettingsManager::load() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::ifstream file(m_settingsPath);
    if (!file.is_open()) {
        // File doesn't exist, use defaults
        return save(); // Create default settings file
    }

    std::string line;
    while (std::getline(file, line)) {
        parseLine(line);
    }

    file.close();

    // Keys the app no longer has. The theme is not a setting any more, and
    // latency has no switch any more, but parseLine() keeps every key it
    // reads, so a retired one would be written back on every save and the file
    // would keep advertising something the app ignores. Match the key
    // case-insensitively: a retired name survives in any spelling, so an exact
    // erase only removed the one spelling this app wrote.
    for (auto it = m_settings.begin(); it != m_settings.end();) {
        std::string key = it->first;
        for (char& c : key) c = (char)std::tolower((unsigned char)c);
        if (key == "darkmode" || key == "showlatency") {
            it = m_settings.erase(it);
        } else {
            ++it;
        }
    }

    migrateUserAgent();
    return true;
}

// The user agent is a persisted setting, so a value already stored in
// settings.ini always wins over the default. Installations created before the
// rename would therefore keep reporting the old agent forever, so swap the
// old naming scheme for the current one on load.
void SettingsManager::migrateUserAgent() {
    std::string agent = getUserAgent();

    // Old scheme looked like "FTorrent/0.1.0"
    bool isLegacy = agent.empty() || agent.compare(0, 8, "FTorrent") == 0;

    if (isLegacy) {
        setUserAgent(DEFAULT_USER_AGENT);
        save();
    }
}

bool SettingsManager::save() {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    namespace fs = std::filesystem;
    const fs::path target(m_settingsPath);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);

    // Written beside the real file and renamed over it: a crash halfway
    // through a write would otherwise leave a truncated settings.ini, which
    // reads as "every setting is missing" on the next start.
    const fs::path temporary = target.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return false;
        }

        file << "# FTorrent Settings\n\n";
        for (const auto& pair : m_settings) {
            file << pair.first << "=" << pair.second << "\n";
        }
        file.flush();
        if (!file) {
            file.close();
            fs::remove(temporary, ec);
            return false;
        }
    }

#ifndef _WIN32
    // Nothing secret is stored here, but the file names the user's folders
    // and preferences; the config directory is already 0700, and this keeps
    // the file itself from being wider if it is ever moved.
    fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, ec);
#endif

    // rename() replaces an existing file on POSIX; the C++ filesystem
    // implementation used here maps it to MoveFileEx with replace on Windows.
    fs::rename(temporary, target, ec);
    if (ec) {
        fs::remove(temporary, ec);
        return false;
    }
    return true;
}

void SettingsManager::setDefaults() {
    // General
    setDefaultSavePath(SystemUtils::getDefaultDownloadsDir());
    setProtectedDownloadFolder("");
    setProtectedDownloadEnabled(false);
    setStartWithSystem(false);
    setMinimizeToTray(false);

    // Network
    setMaxDownloadRate(0); // Unlimited
    setMaxUploadRate(0);   // Unlimited
    setMaxConnections(200);
    setListenPort(6881);

    // Proxy. ProxyConfig owns these keys and stores the password separately
    // in SecretStore; there is deliberately no ProxyPassword entry here.
    setInt("ProxyType", 0);
    setString("ProxyHost", "");
    setInt("ProxyPort", 1080);
    setString("ProxyUsername", "");
    setBool("ProxyKillSwitch", false);

    // IP blocklist. IpBlocklist owns the parsing and fail-closed behaviour;
    // only the flag and the file path live here.
    setBool("IpBlocklistEnabled", false);
    setString("IpBlocklistPath", "");

    // Network interface binding. NetworkBinding owns the mapping to libtorrent;
    // an empty interface means any interface. NetworkBinding also lists the
    // adapters so the stored value is the identifier libtorrent resolves.
    setString("NetworkInterface", "");

    // BitTorrent
    setDHTEnabled(true);
    setPEXEnabled(true);
    setLSDEnabled(true);
    setUPnPEnabled(true);
    setNATPMPEnabled(true);
    setPeerEncryptionPolicy(1);

    // Download queue. QueuePolicy owns the defaults; an older settings file
    // without these keys falls back to the same values in the getters below.
    const QueuePolicy::Settings queueDefaults = QueuePolicy::defaults();
    setMaxActiveDownloads(queueDefaults.activeDownloads);
    setMaxActiveSeeds(queueDefaults.activeSeeds);
    setMaxActiveTorrents(queueDefaults.activeTorrents);
    setSeedRatioLimitPercent(queueDefaults.shareRatioPercent);
    setSeedTimeLimitMinutes(queueDefaults.seedTimeMinutes);

    // UI
    setWindowWidth(1024);
    setWindowHeight(768);
    setWindowX(100);
    setWindowY(100);
    setWindowMaximized(false);
    setRamMode(1); // Normal (Default)
    setIpCensored(false);
    // Off by default: showing the IP makes the app look it up on an external
    // service (see TorrentManager's periodic check), so a fresh install should
    // not contact anything until the user asks for it. The checkbox in
    // Preferences turns it on.
    setShowPublicIp(false);

    // Advanced
    setUserAgent(DEFAULT_USER_AGENT);
}

std::string SettingsManager::getConfigPath() const {
    std::string dir = SystemUtils::getConfigDir();
    std::string filename =
        SystemUtils::isWindows() ? "\\settings.ini" : "/settings.ini";
    return dir + filename;
}

void SettingsManager::parseLine(const std::string& line) {
    std::string trimmed = trim(line);

    // Skip empty lines and comments
    if (trimmed.empty() || trimmed[0] == '#') {
        return;
    }

    // Find '=' separator
    size_t pos = trimmed.find('=');
    if (pos == std::string::npos) {
        return;
    }

    std::string key = trim(trimmed.substr(0, pos));
    std::string value = trim(trimmed.substr(pos + 1));

    m_settings[key] = value;
}

std::string SettingsManager::trim(const std::string& str) const {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }

    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, last - first + 1);
}

// Generic getters/setters
std::string SettingsManager::getString(const std::string& key,
                                       const std::string& defaultValue) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    auto it = m_settings.find(key);
    return (it != m_settings.end()) ? it->second : defaultValue;
}

void SettingsManager::setString(const std::string& key,
                                const std::string& value) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_settings[key] = value;
}

int SettingsManager::getInt(const std::string& key, int defaultValue) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::string value = getString(key);
    if (value.empty()) {
        return defaultValue;
    }
    // A hand-edited or corrupted file must not make the application throw
    // during startup; a value that is not a whole number is the default.
    int parsed = 0;
    const char* first = value.data();
    const char* last = first + value.size();
    const auto result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc() || result.ptr != last) {
        return defaultValue;
    }
    return parsed;
}

void SettingsManager::setInt(const std::string& key, int value) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_settings[key] = std::to_string(value);
}

bool SettingsManager::getBool(const std::string& key, bool defaultValue) const {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::string value = getString(key);
    if (value.empty()) {
        return defaultValue;
    }
    return value == "true" || value == "1";
}

void SettingsManager::setBool(const std::string& key, bool value) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_settings[key] = value ? "true" : "false";
}

// Specific getters/setters
std::string SettingsManager::getDefaultSavePath() const {
    return getString("DefaultSavePath");
}

void SettingsManager::setDefaultSavePath(const std::string& path) {
    setString("DefaultSavePath", path);
}

std::string SettingsManager::getProtectedDownloadFolder() const {
    return getString("ProtectedDownloadFolder");
}

void SettingsManager::setProtectedDownloadFolder(const std::string& path) {
    setString("ProtectedDownloadFolder", path);
}

bool SettingsManager::getProtectedDownloadEnabled() const {
    return getBool("ProtectedDownloadEnabled", false);
}

void SettingsManager::setProtectedDownloadEnabled(bool enabled) {
    setBool("ProtectedDownloadEnabled", enabled);
}

bool SettingsManager::getStartWithSystem() const {
    return getBool("StartWithSystem");
}

void SettingsManager::setStartWithSystem(bool value) {
    setBool("StartWithSystem", value);
}

bool SettingsManager::getMinimizeToTray() const {
    return getBool("MinimizeToTray");
}

void SettingsManager::setMinimizeToTray(bool value) {
    setBool("MinimizeToTray", value);
}

int SettingsManager::getMaxDownloadRate() const {
    return getInt("MaxDownloadRate");
}

void SettingsManager::setMaxDownloadRate(int rate) {
    setInt("MaxDownloadRate", rate);
}

int SettingsManager::getMaxUploadRate() const {
    return getInt("MaxUploadRate");
}

void SettingsManager::setMaxUploadRate(int rate) {
    setInt("MaxUploadRate", rate);
}

int SettingsManager::getMaxConnections() const {
    return getInt("MaxConnections");
}

void SettingsManager::setMaxConnections(int connections) {
    setInt("MaxConnections", connections);
}

int SettingsManager::getListenPort() const {
    return getInt("ListenPort");
}

void SettingsManager::setListenPort(int port) {
    setInt("ListenPort", port);
}

bool SettingsManager::getDHTEnabled() const {
    return getBool("DHTEnabled");
}

void SettingsManager::setDHTEnabled(bool enabled) {
    setBool("DHTEnabled", enabled);
}

bool SettingsManager::getPEXEnabled() const {
    return getBool("PEXEnabled");
}

void SettingsManager::setPEXEnabled(bool enabled) {
    setBool("PEXEnabled", enabled);
}

bool SettingsManager::getLSDEnabled() const {
    return getBool("LSDEnabled");
}

void SettingsManager::setLSDEnabled(bool enabled) {
    setBool("LSDEnabled", enabled);
}

bool SettingsManager::getUPnPEnabled() const {
    return getBool("UPnPEnabled");
}

void SettingsManager::setUPnPEnabled(bool enabled) {
    setBool("UPnPEnabled", enabled);
}

bool SettingsManager::getNATPMPEnabled() const {
    // Matches setDefaults(): a settings file that predates the key behaves
    // like a fresh install, which had NAT-PMP on.
    return getBool("NATPMPEnabled", true);
}

void SettingsManager::setNATPMPEnabled(bool enabled) {
    setBool("NATPMPEnabled", enabled);
}

int SettingsManager::getPeerEncryptionPolicy() const {
    // Same fallback as setDefaults(): an older settings file without the key
    // keeps libtorrent's prefer-encryption default.
    return getInt("PeerEncryptionPolicy", 1);
}

void SettingsManager::setPeerEncryptionPolicy(int policy) {
    setInt("PeerEncryptionPolicy", policy);
}

// Download queue. The fallback is the default a fresh install gets; QueuePolicy
// is the owner of the range and of the mapping to libtorrent.
int SettingsManager::getMaxActiveDownloads() const {
    return getInt("MaxActiveDownloads",
                  QueuePolicy::defaults().activeDownloads);
}

void SettingsManager::setMaxActiveDownloads(int active) {
    setInt("MaxActiveDownloads", active);
}

int SettingsManager::getMaxActiveSeeds() const {
    return getInt("MaxActiveSeeds", QueuePolicy::defaults().activeSeeds);
}

void SettingsManager::setMaxActiveSeeds(int active) {
    setInt("MaxActiveSeeds", active);
}

int SettingsManager::getMaxActiveTorrents() const {
    return getInt("MaxActiveTorrents", QueuePolicy::defaults().activeTorrents);
}

void SettingsManager::setMaxActiveTorrents(int active) {
    setInt("MaxActiveTorrents", active);
}

int SettingsManager::getSeedRatioLimitPercent() const {
    return getInt("SeedRatioLimitPercent",
                  QueuePolicy::defaults().shareRatioPercent);
}

void SettingsManager::setSeedRatioLimitPercent(int percent) {
    setInt("SeedRatioLimitPercent", percent);
}

int SettingsManager::getSeedTimeLimitMinutes() const {
    return getInt("SeedTimeLimitMinutes",
                  QueuePolicy::defaults().seedTimeMinutes);
}

void SettingsManager::setSeedTimeLimitMinutes(int minutes) {
    setInt("SeedTimeLimitMinutes", minutes);
}

int SettingsManager::getWindowWidth() const {
    return getInt("WindowWidth");
}

void SettingsManager::setWindowWidth(int width) {
    setInt("WindowWidth", width);
}

int SettingsManager::getWindowHeight() const {
    return getInt("WindowHeight");
}

void SettingsManager::setWindowHeight(int height) {
    setInt("WindowHeight", height);
}

int SettingsManager::getWindowX() const {
    return getInt("WindowX");
}

void SettingsManager::setWindowX(int x) {
    setInt("WindowX", x);
}

int SettingsManager::getWindowY() const {
    return getInt("WindowY");
}

void SettingsManager::setWindowY(int y) {
    setInt("WindowY", y);
}

bool SettingsManager::getWindowMaximized() const {
    return getBool("WindowMaximized");
}

void SettingsManager::setWindowMaximized(bool maximized) {
    setBool("WindowMaximized", maximized);
}

int SettingsManager::getRamMode() const {
    return getInt("RamMode", 1); // Default to Normal (1)
}

void SettingsManager::setRamMode(int mode) {
    setInt("RamMode", mode);
}

bool SettingsManager::getIpCensored() const {
    return getBool("IpCensored", false);
}

void SettingsManager::setIpCensored(bool censored) {
    setBool("IpCensored", censored);
}

bool SettingsManager::getShowPublicIp() const {
    // The fallback has to match setDefaults(), or a settings file missing the
    // key would come up with a different answer than a fresh one.
    return getBool("ShowPublicIp", false);
}

void SettingsManager::setShowPublicIp(bool show) {
    setBool("ShowPublicIp", show);
}

std::string SettingsManager::getUserAgent() const {
    return getString("UserAgent");
}

void SettingsManager::setUserAgent(const std::string& agent) {
    setString("UserAgent", agent);
}
