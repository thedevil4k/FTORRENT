#include "NoExecute.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32

// Adds a deny-execute ACE for Everyone. 'inheritToChildren' makes the rule
// apply to files created later; a file gets the ACE directly with no
// inheritance so the deny cannot spread beyond it.
bool denyOnObject(const fs::path& path, bool inheritToChildren,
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
    const std::wstring wide = path.wstring();
    DWORD status =
        GetNamedSecurityInfoW(const_cast<LPWSTR>(wide.c_str()), SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION, nullptr, nullptr,
                              &oldAcl, nullptr, &descriptor);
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
    // denying it on the folder itself would lock the app out of its own files.
    // The rule belongs to the files inside.
    //
    // CONTAINER_INHERIT_ACE as well as OBJECT_INHERIT_ACE: a torrent writes
    // its own folder tree, so a file such as "pack/setup.exe" creates a
    // subdirectory. A file-only rule stops at that directory and the
    // executable inside would inherit nothing. With both flags the deny is
    // inherited through every level and only ever applies to files, which is
    // what "no execute anywhere in this folder" means.
    entry.grfInheritance =
        inheritToChildren
            ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE)
            : NO_INHERITANCE;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    entry.Trustee.ptstrName = static_cast<LPWSTR>(everyone);

    // Re-applying the rule on a repair pass must not pile up duplicate deny
    // ACEs. Remove only the explicit Everyone/FILE_EXECUTE deny ACEs this
    // function wrote, keeping every allow ACE and inherited entry untouched.
    PACL existing = oldAcl;
    PACL pruned = nullptr;
    if (oldAcl && oldAcl->AceCount > 0) {
        const DWORD wantFlags =
            inheritToChildren
                ? (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE)
                : 0u;
        std::vector<BYTE> buffer(oldAcl->AclSize);
        ACL* clean = reinterpret_cast<ACL*>(buffer.data());
        if (InitializeAcl(clean, static_cast<DWORD>(buffer.size()),
                          ACL_REVISION)) {
            for (WORD i = 0; i < oldAcl->AceCount; ++i) {
                ACE_HEADER* header = nullptr;
                if (!GetAce(oldAcl, i, reinterpret_cast<void**>(&header))) {
                    continue;
                }
                const bool ours =
                    header->AceType == ACCESS_DENIED_ACE_TYPE &&
                    header->AceFlags == wantFlags &&
                    EqualSid(
                        reinterpret_cast<PSID>(
                            reinterpret_cast<ACCESS_DENIED_ACE*>(header) + 1),
                        everyone);
                if (!ours) {
                    (void)AddAce(clean, ACL_REVISION, MAXDWORD, header,
                                 header->AceSize);
                }
            }
            pruned = static_cast<PACL>(LocalAlloc(LMEM_FIXED, clean->AclSize));
            if (pruned) std::memcpy(pruned, clean, clean->AclSize);
            existing = pruned ? pruned : oldAcl;
        }
    }

    PACL updated = nullptr;
    status = SetEntriesInAclW(1, &entry, existing, &updated);
    if (pruned) LocalFree(pruned);
    if (status == ERROR_SUCCESS) {
        status = SetNamedSecurityInfoW(
            const_cast<LPWSTR>(wide.c_str()), SE_FILE_OBJECT,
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

bool denyExecutionOnFile(const fs::path& path) {
    // Asks the operating system the same question an exec would ask. A denied
    // ACE makes CreateFileW fail with ERROR_ACCESS_DENIED; a file that can be
    // opened with GENERIC_EXECUTE is a file that can still run. This is the
    // check that proves the promise instead of trusting the ACL that was set.
    const std::wstring wide = path.wstring();
    if (wide.empty()) return false;
    const HANDLE handle =
        CreateFileW(wide.c_str(), GENERIC_EXECUTE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return true;
    CloseHandle(handle);
    return false;
}

bool applyPermissions(const fs::path& root, std::string& error) {
    std::error_code ec;
    bool ok = true;
    std::string firstError;

    auto apply = [&](const fs::path& target, bool directory) {
        const bool deny = denyOnObject(target, directory, firstError);
        if (!deny && ok) {
            ok = false;
        }
    };

    apply(root, true);
    if (fs::is_directory(root, ec)) {
        fs::recursive_directory_iterator it(root, ec), end;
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
        fs::recursive_directory_iterator it(root, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            const bool directory = it->is_directory(ec);
            if (ec) break;
            if (directory) continue;
            const std::filesystem::path entryPath = it->path();
            // A symlink points outside the sealed tree: refusing to follow it
            // keeps the rule from chmod-ing or denying an unrelated file.
            if (it->symlink_status(ec).type() ==
                std::filesystem::file_type::symlink) {
                ok = false;
                error = "the folder contains a symbolic link: " +
                        entryPath.string();
                break;
            }
            if (ec) break;
            if (!denyExecutionOnFile(entryPath)) {
                ok = false;
                error =
                    "the folder still allows execution: " + entryPath.string();
                break;
            }
        }
        if (ec && ok) {
            ok = false;
            error = "could not verify the folder permissions: " + ec.message();
        }
    }
    if (!ok && error.empty()) error = firstError;
    return ok;
}

bool executionAllowedImpl(const fs::path& path) {
    return !denyExecutionOnFile(path);
}

#else

bool applyPermissions(const fs::path& root, std::string& error) {
    std::error_code ec;
    fs::permissions(root, fs::perms::owner_all, fs::perm_options::replace, ec);
    if (ec) {
        error = "could not restrict the folder: " + ec.message();
        return false;
    }

    fs::recursive_directory_iterator it(root, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        // A symlink is not an object we own: changing its target would alter
        // a file outside the sealed folder.
        if (it->symlink_status(ec).type() ==
            std::filesystem::file_type::symlink) {
            error = "the folder contains a symbolic link: " + it->path().string();
            return false;
        }
        if (ec) break;
        const bool directory = it->is_directory(ec);
        if (ec) break;
        const fs::perms mode =
            directory ? fs::perms::owner_all
                      : (fs::perms::owner_read | fs::perms::owner_write);
        fs::permissions(it->path(), mode, fs::perm_options::replace, ec);
        if (ec) break;
    }
    if (ec) {
        error = "could not restrict the files in the folder: " + ec.message();
        return false;
    }

    // 0600 removes every execute bit; ask the same question the loader would
    // ask so the answer is the operating system's, not an inference from the
    // mode that was requested.
    fs::recursive_directory_iterator check(root, ec), checkEnd;
    for (; !ec && check != checkEnd; check.increment(ec)) {
        const bool directory = check->is_directory(ec);
        if (ec) break;
        if (directory) continue;
        if (::access(check->path().string().c_str(), X_OK | F_OK) == 0) {
            error =
                "the folder still allows execution: " + check->path().string();
            return false;
        }
    }
    if (ec) {
        error = "could not verify the folder permissions: " + ec.message();
        return false;
    }
    return true;
}

bool executionAllowedImpl(const fs::path& path) {
    return ::access(path.string().c_str(), X_OK | F_OK) == 0;
}

#endif

} // namespace

bool NoExecute::seal(const fs::path& path, std::string& error) {
    error.clear();
    std::error_code ec;
    if (path.empty() || !fs::is_directory(path, ec)) {
        error = "the folder does not exist";
        return false;
    }
    return applyPermissions(path, error);
}

bool NoExecute::executionAllowed(const fs::path& path) {
    if (path.empty()) return false;
    return executionAllowedImpl(path);
}
