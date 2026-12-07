#include "FolderAccess.h"

#include <filesystem>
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
#else
    struct stat info{};
    if (stat(path.c_str(), &info) != 0) return permissions;

    permissions.exists = true;
    permissions.isDirectory = S_ISDIR(info.st_mode);
    permissions.readable = access(path.c_str(), R_OK) == 0;
    permissions.writable = access(path.c_str(), W_OK) == 0;
    permissions.executable = access(path.c_str(), X_OK) == 0;
#endif

    return permissions;
}
