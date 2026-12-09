#ifndef ANTIVIRUSEXCLUSION_H
#define ANTIVIRUSEXCLUSION_H

#include <string>
#include <vector>

/**
 * @brief Whether the download folder is excluded from antivirus scanning.
 *
 * Read-only and best effort: it never changes a setting. Windows Defender is
 * the one product with a documented, readable exclusion list (the registry);
 * third-party products and other platforms have no interface this app can
 * trust, so the answer is "not available" rather than a guess.
 */
namespace AntivirusExclusion {

struct ExclusionStatus {
    bool available = false; // false: nothing on this platform can be asked
    bool excluded = false;
    std::string product; // "Windows Defender" when available
    // Why the question could not be answered, when available is false.
    std::string reason;
};

// Asks the platform about 'path' (UTF-8). On Windows it reads Defender's
// exclusion list from the registry; elsewhere it reports unavailable.
ExclusionStatus forPath(const std::string& path);

// Pure helper, exposed for the test: true when 'path' is an exclusion or lies
// below one. Matching is by whole path component, so "C:\Download" is not
// inside "C:\Downloads", and it is case-insensitive when asked (Windows).
bool matches(const std::string& path,
             const std::vector<std::string>& exclusions, bool caseInsensitive);

} // namespace AntivirusExclusion

#endif // ANTIVIRUSEXCLUSION_H
