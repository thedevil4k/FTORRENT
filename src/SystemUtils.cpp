#include "SystemUtils.h"
#include "HttpClient.h"
#include "Version.h"
#include <sstream>
#include <iomanip>
#include <cstdlib>
#include <cctype>
#include <filesystem>
#include <system_error>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <wininet.h>
#ifdef _MSC_VER
// MSVC links these from the pragma; other compilers link them through
// CMake, and do not know what a #pragma comment is.
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "wininet.lib")
#endif
#elif __APPLE__
#include <mach/mach.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <pwd.h>
#else
#include <unistd.h>
#include <sys/types.h>
#include <sys/param.h>
#include <sys/wait.h>
#include <pwd.h>
#include <fstream>
#endif

std::string SystemUtils::getRamUsage() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof(pmc))) {
        // En Windows, WorkingSetSize incluye el caché de archivos mapeados por
        // el SO. PrivateUsage representa lo que el programa tiene asignado de
        // forma real y privada (Commit Size).
        double memMB = pmc.PrivateUsage / (1024.0 * 1024.0);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << memMB << " MB";
        return oss.str();
    }
#elif __APPLE__
    struct mach_task_basic_info info;
    mach_msg_type_number_t infoCount = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info,
                  &infoCount) == KERN_SUCCESS) {
        double memMB = info.resident_size / (1024.0 * 1024.0);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1) << memMB << " MB";
        return oss.str();
    }
#else
    // Linux /proc/self/status
    std::ifstream file("/proc/self/status");
    std::string line;
    while (std::getline(file, line)) {
        if (line.compare(0, 6, "VmRSS:") == 0) {
            std::string val = line.substr(7);
            // val is in kB
            long kb = std::stol(val);
            double memMB = kb / 1024.0;
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(1) << memMB << " MB";
            return oss.str();
        }
    }
#endif
    return "0.0 MB";
}

std::string SystemUtils::getConfigDir() {
    // An explicit directory wins on every platform. Tests use it so their key
    // store and settings can never touch the real profile; SHGetFolderPath()
    // does not follow a runtime change to APPDATA, which is how a test once
    // wrote into -- and then removed -- a developer's real key.
    const char* overrideDir = getenv("FTORRENT_CONFIG_DIR");
    std::string path;
    if (overrideDir && *overrideDir) {
        path = overrideDir;
    } else {
#ifdef _WIN32
        char buffer[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, buffer))) {
            path = std::string(buffer) + "\\FTorrent";
        } else {
            path = ".";
        }
#elif __APPLE__
        const char* home = getenv("HOME");
        if (home) {
            path = std::string(home) + "/Library/Application Support/FTorrent";
        } else {
            path = ".";
        }
#else
        // Linux XDG_CONFIG_HOME
        const char* configHome = getenv("XDG_CONFIG_HOME");
        if (configHome) {
            path = std::string(configHome) + "/ftorrent";
        } else {
            const char* home = getenv("HOME");
            if (home) {
                path = std::string(home) + "/.config/ftorrent";
            } else {
                path = ".";
            }
        }
#endif
    }

    // One owner creates the directory every caller shares: settings, resume
    // data and the Security key store all live below it. Without this a fresh
    // Linux install had nothing to write settings.ini into and saved nothing.
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
#ifndef _WIN32
    // It holds settings and torrent state; keep it to this user. The "." case
    // is the no-home fallback, where changing the current directory's mode
    // would touch something that is not ours.
    if (path != ".") {
        std::filesystem::permissions(path, std::filesystem::perms::owner_all,
                                     std::filesystem::perm_options::replace,
                                     ec);
    }
#endif
    return path;
}

std::string SystemUtils::getDefaultDownloadsDir() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, buffer))) {
        return std::string(buffer) + "\\Downloads";
    }
    return "C:\\Downloads";
#else
    const char* home = getenv("HOME");
    if (home) {
        return std::string(home) + "/Downloads";
    }
    return "/tmp";
#endif
}

bool SystemUtils::isWindows() {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

bool SystemUtils::isLinux() {
#ifdef __linux__
    return true;
#else
    return false;
#endif
}

bool SystemUtils::isMacOS() {
#ifdef __APPLE__
    return true;
#else
    return false;
#endif
}

#ifndef _WIN32
namespace {

// Starts the system opener without a shell and without leaving a zombie. The
// intermediate child exits at once and is reaped here; the grandchild execs
// the opener and is reparented, so the UI thread never waits for a browser.
void launchOpener(const char* program, const std::string& argument) {
    const pid_t pid = fork();
    if (pid == 0) {
        const pid_t grandchild = fork();
        if (grandchild != 0) _exit(grandchild < 0 ? 1 : 0);
        execlp(program, program, argument.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    if (pid > 0) {
        int status = 0;
        waitpid(pid, &status, 0);
    }
}

} // namespace
#endif

void SystemUtils::openFolder(const std::string& path) {
#ifdef _WIN32
    ShellExecuteA(NULL, "open", path.c_str(), NULL, NULL, SW_SHOWNORMAL);
#elif __APPLE__
    launchOpener("open", path);
#else
    launchOpener("xdg-open", path);
#endif
}

void SystemUtils::openUrl(const std::string& url) {
    // Only ever called with the address we ship, never with user input, and
    // the argument is passed to the opener directly: no shell sees it.
#ifdef _WIN32
    ShellExecuteA(NULL, "open", url.c_str(), NULL, NULL, SW_SHOWNORMAL);
#elif __APPLE__
    launchOpener("open", url);
#else
    launchOpener("xdg-open", url);
#endif
}

void SystemUtils::setProcessPriority(bool high) {
#ifdef _WIN32
    SetPriorityClass(GetCurrentProcess(),
                     high ? HIGH_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
#else
    // Nice value for Linux/Mac. Raising the priority of an unprivileged
    // process fails with EPERM, which is the normal case, so nice() declares
    // its result warn_unused_result and the status is captured here only to
    // be deliberately ignored.
    const int status = nice(high ? -10 : 0);
    (void)status;
#endif
}

std::string SystemUtils::getArchitecture() {
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) return "x64";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) return "x86";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64)
        return "arm64";
    return "unknown";
#else
    // Linux/Mac architecture is usually determined at compile time or via uname
#if defined(__x86_64__) || defined(_M_X64)
    return "x64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#else
    return "unknown";
#endif
#endif
}

void SystemUtils::fetchPublicIpAndCountry(
    std::function<void(std::string, std::string)> callback) {
    if (!callback) return;

    std::thread([callback]() {
        std::string ip;
        std::string country;
        // HTTPS: the answer names the user's address, so it never travels in
        // the clear. Redirects are not followed, so no answer can come from a
        // host we did not choose.
        HttpClient::Response res =
            HttpClient::get("https://ipinfo.io/json", Version::httpUserAgent(),
                            15, nullptr, nullptr, 10, {}, false);
        if (res.ok) parsePublicIpAnswer(res.body, ip, country);
        callback(ip, country);
    }).detach();
}

bool SystemUtils::parsePublicIpAnswer(const std::string& body, std::string& ip,
                                      std::string& country) {
    ip.clear();
    country.clear();

    const auto field = [&body](const char* key) -> std::string {
        const std::string quoted = std::string("\"") + key + "\"";
        std::size_t at = body.find(quoted);
        if (at == std::string::npos) return {};
        at = body.find(':', at + quoted.size());
        if (at == std::string::npos) return {};
        at = body.find('"', at + 1);
        if (at == std::string::npos) return {};
        const std::size_t end = body.find('"', at + 1);
        if (end == std::string::npos) return {};
        return body.substr(at + 1, end - at - 1);
    };

    // The address is shown in the status bar and comes from the network, so
    // only something shaped like an address is kept.
    const std::string candidateIp = field("ip");
    bool validIp = !candidateIp.empty() && candidateIp.size() <= 45;
    for (const char c : candidateIp) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' &&
            c != ':') {
            validIp = false;
            break;
        }
    }
    if (validIp) ip = candidateIp;

    std::string candidateCountry = field("country");
    if (candidateCountry.size() == 2 &&
        std::isalpha(static_cast<unsigned char>(candidateCountry[0])) &&
        std::isalpha(static_cast<unsigned char>(candidateCountry[1]))) {
        for (char& c : candidateCountry) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        country = candidateCountry;
    }
    return !ip.empty();
}
