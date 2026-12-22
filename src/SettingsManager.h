#ifndef SETTINGSMANAGER_H
#define SETTINGSMANAGER_H

#include <string>
#include <map>
#include <memory>
#include <mutex>

/**
 * @brief Application settings manager
 *
 * Handles loading, saving and access to FTorrent settings.
 * Uses a simple INI file to store user preferences.
 */
class SettingsManager {
public:
    // Singleton pattern
    static SettingsManager& instance();

    // Load/Save settings
    bool load();
    bool save();

    // General settings
    std::string getDefaultSavePath() const;
    void setDefaultSavePath(const std::string& path);

    // The folder the Security window created and denied execution on. When it
    // is enabled it is the preferred save path; the Add Torrent dialog can
    // still override it for one download. Empty or disabled means the default
    // save path is used.
    std::string getProtectedDownloadFolder() const;
    void setProtectedDownloadFolder(const std::string& path);
    bool getProtectedDownloadEnabled() const;
    void setProtectedDownloadEnabled(bool enabled);

    bool getStartWithSystem() const;
    void setStartWithSystem(bool value);

    bool getMinimizeToTray() const;
    void setMinimizeToTray(bool value);

    // Network settings
    int getMaxDownloadRate() const; // KB/s, 0 = unlimited
    void setMaxDownloadRate(int rate);

    int getMaxUploadRate() const; // KB/s, 0 = unlimited
    void setMaxUploadRate(int rate);

    int getMaxConnections() const;
    void setMaxConnections(int connections);

    int getListenPort() const;
    void setListenPort(int port);

    // BitTorrent settings
    bool getDHTEnabled() const;
    void setDHTEnabled(bool enabled);

    bool getPEXEnabled() const;
    void setPEXEnabled(bool enabled);

    bool getLSDEnabled() const;
    void setLSDEnabled(bool enabled);

    bool getUPnPEnabled() const;
    void setUPnPEnabled(bool enabled);

    bool getNATPMPEnabled() const;
    void setNATPMPEnabled(bool enabled);

    // Peer protocol encryption: 0 = off, 1 = prefer (default), 2 = require.
    // The mapping to libtorrent's encryption settings lives in PeerEncryption.
    int getPeerEncryptionPolicy() const;
    void setPeerEncryptionPolicy(int policy);

    // Download queue. QueuePolicy owns the meaning of these values, their
    // defaults and their mapping to libtorrent; here they are only stored.
    // 0 disables the limit: unlimited active torrents, no ratio limit or no
    // seed-time limit.
    int getMaxActiveDownloads() const;
    void setMaxActiveDownloads(int active);
    int getMaxActiveSeeds() const;
    void setMaxActiveSeeds(int active);
    int getMaxActiveTorrents() const;
    void setMaxActiveTorrents(int active);
    int getSeedRatioLimitPercent() const;
    void setSeedRatioLimitPercent(int percent);
    int getSeedTimeLimitMinutes() const;
    void setSeedTimeLimitMinutes(int minutes);

    // UI settings
    int getWindowWidth() const;
    void setWindowWidth(int width);

    int getWindowHeight() const;
    void setWindowHeight(int height);

    int getWindowX() const;
    void setWindowX(int x);

    int getWindowY() const;
    void setWindowY(int y);

    bool getWindowMaximized() const;
    void setWindowMaximized(bool maximized);

    int getRamMode() const; // 0=Low, 1=Normal, 2=Turbo
    void setRamMode(int mode);

    bool getIpCensored() const;
    void setIpCensored(bool censored);

    bool getShowPublicIp() const;
    void setShowPublicIp(bool show);

    // Advanced settings
    std::string getUserAgent() const;
    void setUserAgent(const std::string& agent);

    // Generic getter/setter for custom values
    std::string getString(const std::string& key,
                          const std::string& defaultValue = "") const;
    void setString(const std::string& key, const std::string& value);

    int getInt(const std::string& key, int defaultValue = 0) const;
    void setInt(const std::string& key, int value);

    bool getBool(const std::string& key, bool defaultValue = false) const;
    void setBool(const std::string& key, bool value);

private:
    SettingsManager();
    ~SettingsManager();

    // Replaces a stored user agent from an older naming scheme with the current
    // one
    void migrateUserAgent();

    // Prevent copying
    SettingsManager(const SettingsManager&) = delete;
    SettingsManager& operator=(const SettingsManager&) = delete;

    // Worker threads read settings while the UI can change them (a probe
    // session asks for the proxy configuration). Recursive because several
    // convenience getters delegate to the generic ones.
    mutable std::recursive_mutex m_mutex;
    std::string m_settingsPath;
    std::map<std::string, std::string> m_settings;

    void setDefaults();
    std::string getConfigPath() const;

    // Helper methods
    void parseLine(const std::string& line);
    std::string trim(const std::string& str) const;
};

#endif // SETTINGSMANAGER_H
