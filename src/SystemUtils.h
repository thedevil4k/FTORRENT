#ifndef SYSTEM_UTILS_H
#define SYSTEM_UTILS_H

#include <string>
#include <vector>
#include <functional>

/**
 * @brief Cross-platform system utilities for FTorrent
 */
class SystemUtils {
public:
    /**
     * @brief Get the current process RAM usage as a formatted string
     */
    static std::string getRamUsage();

    /**
     * @brief Async fetch public IP and country code.
     * @param callback Called with (ip, countryCode). E.g. ("x.y.z.w", "ES")
     */
    static void fetchPublicIpAndCountry(
        std::function<void(std::string, std::string)> callback);

    // Reads the ip and country fields out of an ipinfo.io-style answer.
    // Exposed for the test; an empty field means the answer did not carry a
    // usable one.
    static bool parsePublicIpAnswer(const std::string& body, std::string& ip,
                                    std::string& country);

    /**
     * @brief Get the standard configuration directory for the current OS
     */
    static std::string getConfigDir();

    /**
     * @brief Get the default downloads directory for the current OS
     */
    static std::string getDefaultDownloadsDir();

    /**
     * @brief Check if the current OS is Windows
     */
    static bool isWindows();

    /**
     * @brief Check if the current OS is Linux
     */
    static bool isLinux();

    /**
     * @brief Check if the current OS is macOS
     */
    static bool isMacOS();

    /**
     * @brief Open a folder in the system file explorer
     */
    static void openFolder(const std::string& path);
    // Opens a web address in the default browser. The address must already be
    // one we trust, since it is handed to the shell.
    static void openUrl(const std::string& url);

    /**
     * @brief Set the process priority (CPU/IO)
     * @param high True for high priority, false for normal
     */
    static void setProcessPriority(bool high);

    /**
     * @brief Get system architecture (x86, x64, arm, etc.)
     */
    static std::string getArchitecture();
};

#endif // SYSTEM_UTILS_H
