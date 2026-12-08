#include "SingleInstance.h"
#include "SystemUtils.h"

#include <cstdint>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {

#ifdef _WIN32
HANDLE g_mutex = nullptr;

// A deterministic hash of the configuration directory, so two profiles (or
// two test runs) never share one mutex. The object name cannot contain a
// backslash, which a raw path would.
std::wstring mutexName() {
    const std::string dir = SystemUtils::getConfigDir();
    std::uint64_t hash = 1469598103934665603ull;
    for (const unsigned char byte : dir) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return L"FTorrent-single-instance-" + std::to_wstring(hash);
}
#else
int g_lockFd = -1;

std::filesystem::path lockPath() {
    return std::filesystem::path(SystemUtils::getConfigDir()) / "ftorrent.lock";
}
#endif

} // namespace

bool SingleInstance::acquire(std::string& error) {
    error.clear();

#ifdef _WIN32
    if (g_mutex) {
        error = "Another FTorrent is already running.";
        return false;
    }

    const std::wstring name = mutexName();
    g_mutex = CreateMutexW(nullptr, TRUE, name.c_str());
    if (!g_mutex) {
        error = "The instance lock could not be created.";
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_mutex);
        g_mutex = nullptr;
        error = "Another FTorrent is already running.";
        return false;
    }
    return true;
#else
    if (g_lockFd >= 0) {
        error = "Another FTorrent is already running.";
        return false;
    }

    const std::filesystem::path path = lockPath();
    const int fd =
        ::open(path.string().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        error = "The instance lock could not be opened.";
        return false;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        error = "Another FTorrent is already running.";
        return false;
    }
    g_lockFd = fd;
    return true;
#endif
}
