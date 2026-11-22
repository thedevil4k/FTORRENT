#include "Quarantine.h"

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32

std::wstring toWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
    if (size <= 0) return std::wstring();
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        wide.data(), size);
    return wide;
}

// Adds a deny-execute ACE for Everyone. 'inheritToChildren' makes the rule
// apply to files created later; a file gets the ACE directly with no
// inheritance so the deny cannot spread beyond it.
bool denyOnObject(const std::wstring& path, bool inheritToChildren,
                  std::string& error) {
    PSID everyone = nullptr;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_WORLD_SID_AUTHORITY;
    if (!AllocateAndInitializeSid(&authority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0,
                                 0, 0, 0, &everyone)) {
        error = "could not build the Everyone group identifier";
        return false;
    }

    PACL oldAcl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    DWORD status = GetNamedSecurityInfoW(
        const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION, nullptr, nullptr, &oldAcl, nullptr,
        &descriptor);
    if (status != ERROR_SUCCESS) {
        FreeSid(everyone);
        error = "could not read the folder permissions (error " +
                std::to_string(static_cast<unsigned long>(status)) + ")";
        return false;
    }

    EXPLICIT_ACCESSW entry{};
    entry.grfAccessPermissions = FILE_EXECUTE;
    entry.grfAccessMode = DENY_ACCESS;
    // INHERIT_ONLY: a directory needs FILE_EXECUTE to be traversable, so
    // denying it on the folder itself would lock the app out of its own
    // quarantine. The rule belongs to the files inside.
    //
    // CONTAINER_INHERIT_ACE as well as OBJECT_INHERIT_ACE: libtorrent writes
    // the torrent's own folder tree, so a torrent whose file is
    // "pack/setup.exe" creates a subdirectory. A file-only rule stops at that
    // directory and the executable inside would inherit nothing. With both
    // flags the deny is inherited through every level and only ever applies to
    // files, which is what "no execute anywhere in quarantine" means.
    entry.grfInheritance =
        inheritToChildren
            ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE)
            : NO_INHERITANCE;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    entry.Trustee.ptstrName = static_cast<LPWSTR>(everyone);

    PACL updated = nullptr;
    status = SetEntriesInAclW(1, &entry, oldAcl, &updated);
    if (status == ERROR_SUCCESS) {
        status = SetNamedSecurityInfoW(
            const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION, nullptr, nullptr, updated, nullptr);
    }
    if (updated) LocalFree(updated);
    if (descriptor) LocalFree(descriptor);
    FreeSid(everyone);

    if (status != ERROR_SUCCESS) {
        error = "could not deny execute permission (error " +
                std::to_string(static_cast<unsigned long>(status)) + ")";
        return false;
    }
    return true;
}

bool denyExecutionOnFile(const std::string& path) {
    // Asks the operating system the same question an exec would ask. A denied
    // ACE makes CreateFileW fail with ERROR_ACCESS_DENIED; a file that can be
    // opened with GENERIC_EXECUTE is a file that can still run. This is the
    // check that proves the promise instead of trusting the ACL that was set.
    const std::wstring wide = toWide(path);
    if (wide.empty()) return false;
    const HANDLE handle = CreateFileW(
        wide.c_str(), GENERIC_EXECUTE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return true;
    CloseHandle(handle);
    return false;
}

bool applyPermissions(const std::string& path, std::string& error) {
    std::error_code ec;
    bool ok = true;
    std::string firstError;

    auto apply = [&](const fs::path& target, bool directory) {
        const bool deny = denyOnObject(toWide(target.string()),
                                       directory, firstError);
        if (!deny && ok) {
            ok = false;
        }
        (void)ec;
    };

    apply(fs::path(path), true);
    if (fs::is_directory(path, ec)) {
        fs::recursive_directory_iterator it(path, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const bool directory = it->is_directory(ec);
            if (ec) break;
            apply(it->path(), directory);
        }
    }

    // The ACE being present is not the same as the rule holding: an inherited
    // ACE can be overridden by a later grant, and a file created by another
    // thread may have slipped in between. Every regular file is asked whether
    // it can still be opened for execution, and one that can is a failure.
    if (ok) {
        fs::recursive_directory_iterator it(path, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const bool directory = it->is_directory(ec);
            if (ec) break;
            if (directory) continue;
            if (!denyExecutionOnFile(it->path().string())) {
                ok = false;
                error = "quarantine still allows execution: " +
                        it->path().string();
                break;
            }
        }
        if (ec && ok) {
            ok = false;
            error = "could not verify the quarantine permissions: " +
                    ec.message();
        }
    }
    if (!ok && error.empty()) error = firstError;
    return ok;
}

bool executionAllowedImpl(const std::string& path) {
    return !denyExecutionOnFile(path);
}

#else

bool applyPermissions(const std::string& path, std::string& error) {
    std::error_code ec;
    fs::permissions(path,
                    fs::perms::owner_all | fs::perms::group_none |
                        fs::perms::others_none,
                    fs::perm_options::replace, ec);
    if (ec) {
        error = "could not restrict the quarantine folder: " + ec.message();
        return false;
    }

    fs::recursive_directory_iterator it(path, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const bool directory = it->is_directory(ec);
        if (ec) break;
        const fs::perms mode = directory
                                   ? (fs::perms::owner_all |
                                      fs::perms::group_none |
                                      fs::perms::others_none)
                                   : (fs::perms::owner_read |
                                      fs::perms::owner_write |
                                      fs::perms::group_none |
                                      fs::perms::others_none);
        fs::permissions(it->path(), mode, fs::perm_options::replace, ec);
        if (ec) break;
    }
    if (ec) {
        error = "could not restrict the files in quarantine: " + ec.message();
        return false;
    }

    // 0600 removes every execute bit; ask the same question the loader would
    // ask so the answer is the operating system's, not an inference from the
    // mode that was requested.
    fs::recursive_directory_iterator check(path, ec), checkEnd;
    for (; !ec && check != checkEnd; check.increment(ec)) {
        const bool directory = check->is_directory(ec);
        if (ec) break;
        if (directory) continue;
        if (::access(check->path().string().c_str(), X_OK) == 0) {
            error = "quarantine still allows execution: " +
                    check->path().string();
            return false;
        }
    }
    if (ec) {
        error = "could not verify the quarantine permissions: " + ec.message();
        return false;
    }
    return true;
}

bool executionAllowedImpl(const std::string& path) {
    return ::access(path.c_str(), X_OK) == 0;
}

#endif

} // namespace

bool Quarantine::create(std::string& path, std::string& error) {
    path.clear();
    error.clear();

    std::random_device device;
    static const char digits[] = "0123456789abcdef";
    for (int attempt = 0; attempt < 8; ++attempt) {
        std::string name = "ftorrent-quarantine-";
        for (int i = 0; i < 16; ++i) {
            name.push_back(digits[device() % 16]);
        }

        std::error_code ec;
        const fs::path candidate = fs::temp_directory_path(ec) / name;
        if (ec) {
            error = "could not find the temporary folder: " + ec.message();
            return false;
        }
        if (!fs::create_directory(candidate, ec)) {
            if (ec) {
                error = "could not create the quarantine folder: " +
                        ec.message();
                return false;
            }
            continue; // the name already existed; try another one
        }
        path = candidate.string();
        break;
    }

    if (path.empty()) {
        error = "could not create a quarantine folder";
        return false;
    }

    std::string permissionError;
    if (!applyPermissions(path, permissionError)) {
        remove(path);
        path.clear();
        error = permissionError;
        return false;
    }
    return true;
}

bool Quarantine::denyExecution(const std::string& path, std::string& error) {
    error.clear();
    std::error_code ec;
    if (path.empty() || !fs::is_directory(path, ec)) {
        error = "the quarantine folder is gone";
        return false;
    }
    return applyPermissions(path, error);
}

void Quarantine::remove(const std::string& path) {
    if (path.empty()) return;
    std::error_code ec;
    fs::remove_all(path, ec);
}

bool Quarantine::exists(const std::string& path) {
    std::error_code ec;
    return !path.empty() && fs::is_directory(path, ec);
}

bool Quarantine::executionAllowed(const std::string& path) {
    if (path.empty()) return false;
    return executionAllowedImpl(path);
}

bool Quarantine::isInsideTemp(const std::string& path) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::temp_directory_path(ec), ec);
    if (ec) return false;
    const fs::path target = fs::weakly_canonical(fs::path(path), ec);
    if (ec) return false;

    auto rootIt = root.begin();
    auto targetIt = target.begin();
    for (; rootIt != root.end(); ++rootIt, ++targetIt) {
        if (targetIt == target.end() || *rootIt != *targetIt) return false;
    }
    return true;
}
