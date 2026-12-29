#include "FolderAccess.h"

#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32

fs::path pathFromUtf8(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

// True when the operating system would let this process open the path with
// 'access'. That is the same question CreateFile asks when a program runs, so
// the answer is a fact about the ACL rather than an inference from it.
bool canOpen(const std::wstring& path, DWORD access) {
    const HANDLE handle = CreateFileW(
        path.c_str(), access,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    CloseHandle(handle);
    return true;
}

// A directory needs traverse permission, so asking it about GENERIC_EXECUTE
// always says "yes" on a correctly sealed one. The question users care about
// is whether a file dropped in here could run: ask that of a short-lived,
// sealed file in the folder, respecting the inherited rule.
bool filesRunnableIn(const fs::path& folder) {
    const fs::path probe = folder / ".ftorrent-execute-probe";
    std::error_code ec;
    if (fs::exists(probe, ec)) {
        // A pre-existing probe file is not ours; read the folder's answer
        // from it without writing anything.
        return canOpen(probe.wstring(), GENERIC_EXECUTE);
    }
    {
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        if (!out) return false;
    }
    const bool runnable = canOpen(probe.wstring(), GENERIC_EXECUTE);
    fs::remove(probe, ec);
    return runnable;
}

#endif

} // namespace

FolderAccess::Permissions FolderAccess::inspect(const std::string& path) {
    Permissions permissions;
    if (path.empty()) return permissions;

#ifdef _WIN32
    const fs::path target = pathFromUtf8(path);
    const std::wstring wide = target.wstring();
    const DWORD attributes = GetFileAttributesW(wide.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return permissions;

    permissions.exists = true;
    permissions.isDirectory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    // A directory needs list permission to be read and FILE_ADD_FILE to be
    // written into; asking for GENERIC_READ/GENERIC_WRITE instead would report
    // a folder as unwritable even when a download could be saved there.
    permissions.readable = canOpen(
        wide, permissions.isDirectory ? FILE_LIST_DIRECTORY : GENERIC_READ);
    permissions.writable =
        canOpen(wide, permissions.isDirectory ? FILE_ADD_FILE : GENERIC_WRITE);
    permissions.executable = canOpen(wide, GENERIC_EXECUTE);
    permissions.filesRunnable = permissions.isDirectory
                                    ? filesRunnableIn(target)
                                    : permissions.executable;
#else
    const fs::path target(path);
    struct stat info{};
    if (stat(path.c_str(), &info) != 0) return permissions;

    permissions.exists = true;
    permissions.isDirectory = S_ISDIR(info.st_mode);
    permissions.readable = access(path.c_str(), R_OK) == 0;
    permissions.writable = access(path.c_str(), W_OK) == 0;
    permissions.executable = access(path.c_str(), X_OK) == 0;
    if (permissions.isDirectory) {
        // Mode bits are not inherited on POSIX, so the OS answer for a future
        // file is what a freshly created file gets; a sealed folder only
        // stays sealed while the app re-seals it after a download.
        const fs::path probe = target / ".ftorrent-execute-probe";
        std::error_code ec;
        if (!fs::exists(probe, ec)) {
            std::ofstream out(probe, std::ios::binary | std::ios::trunc);
            if (out) {
                permissions.filesRunnable =
                    access(probe.string().c_str(), X_OK | F_OK) == 0;
                fs::remove(probe, ec);
            }
        } else {
            permissions.filesRunnable =
                access(probe.string().c_str(), X_OK | F_OK) == 0;
        }
    } else {
        permissions.filesRunnable = permissions.executable;
    }
#endif

    return permissions;
}

std::string FolderAccess::describePermissions(const Permissions& permissions,
                                              const std::string& path) {
    if (path.empty()) return "Permissions: no folder selected.";
    if (!permissions.exists) {
        return "Permissions: the folder does not exist.";
    }
    std::string allowed;
    const auto add = [&allowed](const char* name) {
        if (!allowed.empty()) allowed += ", ";
        allowed += name;
    };
    if (permissions.readable) add("read");
    if (permissions.writable) add("write");
    if (permissions.executable) {
        add(permissions.isDirectory ? "enter" : "execute");
    }
    if (allowed.empty()) allowed = "none";
    std::string line = "Permissions: " + allowed;
    line += permissions.isDirectory ? " (folder)" : " (file)";
    if (permissions.isDirectory) {
        line += permissions.filesRunnable ? " - files here can run"
                                          : " - files here cannot run";
    } else if (!permissions.executable) {
        line += " - execute denied";
    }
    return line;
}
