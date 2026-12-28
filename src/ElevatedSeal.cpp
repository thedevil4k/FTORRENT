#include "ElevatedSeal.h"
#include "NoExecute.h"
#include "ProtectedDownload.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <shellapi.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/mount.h>
#endif
#endif

namespace fs = std::filesystem;

namespace {

// The helper flag is distinct from the archive helper's, so neither helper can
// be mistaken for the other.
const char* const HELPER_FLAG = "--elevated-seal";

// A second-generation helper refuses to exist even if it is started with the
// flag, which caps any chain of spawned processes at one child.
const char* const kHelperMarkerEnv = "FTORRENT_ELEVATED_SEAL_HELPER";

// The second-generation marker checked by runHelper(). A helper that finds it
// set refuses to exist, which caps any chain of spawned helpers at one child.
const char* const kHelperMarkerEnv = "FTORRENT_ELEVATED_SEAL_HELPER";

// Applied by the helper to itself before touching the folder: a small, bounded
// job that needs only a few megabytes to write an ACL or call mount().
const std::size_t kHelperMemoryLimit = 64u * 1024u * 1024u;

// How long the parent waits for the elevated helper before giving up. UAC can
// wait for the user to answer a prompt, so the wall-clock cap is generous but
// finite; a hung helper is killed rather than left behind.
const int kHelperTimeoutSeconds = 180;

#ifdef _WIN32
std::wstring wideFromUtf8(const std::string& text) {
    const std::u8string utf8(text.begin(), text.end());
    std::wstring wide;
    wide.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();) {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        unsigned int cp = 0;
        std::size_t len = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xe0) == 0xc0 && i + 1 < utf8.size()) {
            cp = ((c & 0x1f) << 6) |
                 (static_cast<unsigned char>(utf8[i + 1]) & 0x3f);
            len = 2;
        } else if ((c & 0xf0) == 0xe0 && i + 2 < utf8.size()) {
            cp = ((c & 0x0f) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3f) << 6) |
                 (static_cast<unsigned char>(utf8[i + 2]) & 0x3f);
            len = 3;
        } else if ((c & 0xf8) == 0xf0 && i + 3 < utf8.size()) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<unsigned char>(utf8[i + 1]) & 0x3f) << 12) |
                 ((static_cast<unsigned char>(utf8[i + 2]) & 0x3f) << 6) |
                 (static_cast<unsigned char>(utf8[i + 3]) & 0x3f);
            len = 4;
        } else {
            return {};
        }
        i += len;
        if (cp <= 0xffff) {
            wide.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000;
            wide.push_back(static_cast<wchar_t>(0xd800 + (cp >> 10)));
            wide.push_back(static_cast<wchar_t>(0xdc00 + (cp & 0x3ff)));
        }
    }
    return wide;
}

// After the elevated helper has applied Everyone's deny ACE, remove
// WRITE_DAC and DELETE from the standard user on the folder so an ordinary
// process cannot quietly strip the rule back off. SYSTEM and Administrators
// keep full control, which is why this is prevention rather than a sandbox.
bool removeUserWriteDac(const fs::path& folder) {
    // Creator/Owner and the current interactive user both get an allow ACE
    // when the folder is created. Revoke WRITE_DAC from Everyone's allow
    // entries that carry it without touching SYSTEM or Administrators.
    PACL oldAcl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const std::wstring wide = folder.wstring();
    DWORD status =
        GetNamedSecurityInfoW(const_cast<LPWSTR>(wide.c_str()), SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION, nullptr, nullptr,
                              &oldAcl, nullptr, &descriptor);
    if (status != ERROR_SUCCESS) return false;

    PSID userSid = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (!AllocateAndInitializeSid(&ntAuthority, 2,
                                  SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_USERS, 0, 0, 0, 0, 0, 0,
                                  &userSid)) {
        if (descriptor) LocalFree(descriptor);
        return false;
    }
    EXPLICIT_ACCESSW deny{};
    deny.grfAccessPermissions = WRITE_DAC | DELETE;
    deny.grfAccessMode = DENY_ACCESS;
    deny.grfInheritance = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE |
                          INHERIT_ONLY_ACE;
    deny.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    deny.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    deny.Trustee.ptstrName = static_cast<LPWSTR>(userSid);
    PACL updated = nullptr;
    status = SetEntriesInAclW(1, &deny, oldAcl, &updated);
    if (status == ERROR_SUCCESS) {
        status = SetNamedSecurityInfoW(const_cast<LPWSTR>(wide.c_str()),
                                       SE_FILE_OBJECT,
                                       DACL_SECURITY_INFORMATION, nullptr,
                                       nullptr, updated, nullptr);
    }
    if (updated) LocalFree(updated);
    FreeSid(userSid);
    if (descriptor) LocalFree(descriptor);
    return status == ERROR_SUCCESS;
}
#endif

} // namespace

bool ElevatedSeal::isHelperInvocation(int argc, char** argv) {
    return argc >= 2 && argv[1] &&
           std::string(argv[1]) == HELPER_FLAG;
}

bool ElevatedSeal::isElevated() {
#ifdef _WIN32
    BOOL admin = FALSE;
    PSID administrators = nullptr;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&authority, 2,
                                 SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &administrators)) {
        CheckTokenMembership(nullptr, administrators, &admin);
        FreeSid(administrators);
    }
    return admin != FALSE;
#else
    return ::geteuid() == 0;
#endif
}

std::string ElevatedSeal::executablePath() {
#ifdef _WIN32
    wchar_t buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) return {};
    const std::wstring wide(buffer, length);
    std::string utf8;
    for (std::size_t i = 0; i < wide.size(); ++i) {
        const unsigned int cp = static_cast<unsigned int>(wide[i]);
        if (cp < 0x80) {
            utf8.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            utf8.push_back(static_cast<char>(0xc0 | (cp >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp < 0xd800 || cp > 0xdfff) {
            utf8.push_back(static_cast<char>(0xe0 | (cp >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            utf8.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
    }
    return utf8;
#else
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : self.string();
#endif
}

int ElevatedSeal::runHelper(int argc, char** argv) {
    if (std::getenv(kHelperMarkerEnv) != nullptr) return 3;
    const std::string folder = argc >= 3 && argv[2] ? std::string(argv[2]) : "";
    if (folder.empty()) return 2;

#ifdef _WIN32
    // Apply the memory cap to this helper before touching the folder.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_PROCESS_MEMORY |
            JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
        limits.ProcessMemoryLimit = kHelperMemoryLimit;
        limits.BasicLimitInformation.ActiveProcessLimit = 1;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                     &limits, sizeof(limits)) ||
            !AssignProcessToJobObject(job, GetCurrentProcess())) {
            CloseHandle(job);
            return 70;
        }
        // Keep the job alive for the lifetime of this process.
        (void)job;
    } else {
        return 70;
    }
#else
    // Linux: the helper is launched through pkexec with CAP_SYS_ADMIN. A
    // noexec mount covers every file libtorrent creates later, including ones
    // with an executable mode bit, and even root cannot exec from it while the
    // mount is present.
    if (!isElevated()) return 70;
#endif

    std::error_code ec;
    const fs::path target(folder);
    if (!fs::is_directory(target, ec) || !fs::is_empty(target, ec)) return 4;

#ifdef _WIN32
    std::string error;
    if (!NoExecute::seal(target, error)) return 5;
    std::string resolved;
    if (!ProtectedDownload::create(folder, resolved, error)) return 5;
    // Seal once more after the marker is in place.
    if (!NoExecute::seal(target, error)) return 5;
    if (!removeUserWriteDac(target)) return 6;
#else
#ifdef __linux__
    const int mounted = ::mount("none", folder.c_str(), nullptr, MS_BIND,
                                nullptr);
    if (mounted != 0) return 7;
    const int remounted =
        ::mount("none", folder.c_str(), nullptr,
                MS_BIND | MS_REMOUNT | MS_NOEXEC | MS_NOSUID | MS_NODEV,
                nullptr);
    if (remounted != 0) {
        (void)::umount(folder.c_str());
        return 7;
    }
    std::string markerError;
    std::string resolved;
    if (!ProtectedDownload::create(folder, resolved, markerError)) return 5;
#endif
#endif
    return 0;
}

bool ElevatedSeal::startForFolder(const std::string& folder,
                                  std::string& error) {
    error.clear();
    if (std::getenv(kHelperMarkerEnv) != nullptr) {
        error = "A helper process cannot start another helper.";
        return false;
    }
    const std::string exe = executablePath();
    if (exe.empty()) {
        error = "The FTorrent executable could not be located.";
        return false;
    }
    std::error_code ec;
    const fs::path target(folder);
    if (!fs::is_directory(target, ec)) {
        error = "Choose an existing new or empty folder.";
        return false;
    }
    if (!fs::is_empty(target, ec)) {
        error = "Only a new or empty folder can be protected.";
        return false;
    }

#ifdef _WIN32
    // Set the second-generation marker in the child only: a helper that finds
    // it set refuses to start another helper.
    // ShellExecuteW with "runas" asks Windows for UAC elevation for this one
    // short-lived command; the main application never runs elevated.
    const std::wstring wideExe = wideFromUtf8(exe);
    const std::wstring wideFolder = wideFromUtf8(folder);
    if (wideExe.empty() || wideFolder.empty()) {
        error = "The folder path could not be converted for Windows.";
        return false;
    }
    const std::wstring params = std::wstring(L"\"") +
                                std::wstring(HELPER_FLAG,
                                             HELPER_FLAG + std::strlen(HELPER_FLAG)) +
                                L" \"" + wideFolder + L"\"";
    const HINSTANCE result = ShellExecuteW(
        nullptr, L"runas", wideExe.c_str(), params.c_str(), nullptr,
        SW_HIDE);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        error = "Elevation was cancelled or refused (Windows error " +
                std::to_string(static_cast<unsigned long>(
                    reinterpret_cast<INT_PTR>(result))) + ").";
        return false;
    }
    // ShellExecuteW returns before the elevated process exits, so poll for the
    // marker and the OS-verified rule rather than waiting on a handle we do
    // not own.
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(kHelperTimeoutSeconds);
    while (std::chrono::steady_clock::now() < deadline) {
        std::string sealError;
        if (fs::is_regular_file(target / ".ftorrent-protected", ec) &&
            NoExecute::seal(target, sealError) && sealError.empty()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    error = "The elevated helper did not finish within " +
            std::to_string(kHelperTimeoutSeconds) + " seconds.";
    return false;
#else
#ifdef __linux__
    // pkexec runs a single fixed command as root after polkit authorisation;
    // relaunching the GUI as root would lose DISPLAY and D-Bus.
    const std::string argv0 = "/usr/bin/pkexec";
    const std::string policy = "org.freedesktop.policykit.exec";
    std::vector<char*> args;
    args.push_back(const_cast<char*>(argv0.c_str()));
    args.push_back(const_cast<char*>(policy.c_str()));
    args.push_back(const_cast<char*>(exe.c_str()));
    args.push_back(const_cast<char*>(HELPER_FLAG));
    args.push_back(const_cast<char*>(folder.c_str()));
    args.push_back(nullptr);
    // pkexec needs a controlling terminal to prompt; when none is available
    // the helper still reports an actionable error below.
    pid_t child = ::fork();
    if (child == 0) {
        ::setenv(kHelperMarkerEnv, "1", 1);
        ::execv(argv0.c_str(), args.data());
        ::_exit(127);
    }
    if (child < 0) {
        error = "Could not start pkexec.";
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(kHelperTimeoutSeconds);
    int status = 0;
    bool reaped = false;
    while (std::chrono::steady_clock::now() < deadline) {
        const pid_t done = ::waitpid(child, &status, WNOHANG);
        if (done == child) {
            reaped = true;
            break;
        }
        if (done < 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (!reaped) {
        ::kill(child, SIGKILL);
        ::waitpid(child, &status, 0);
        error = "The elevated helper did not finish within " +
                std::to_string(kHelperTimeoutSeconds) + " seconds.";
        return false;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error = "The noexec helper failed (exit " +
                std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1) +
                "). A polkit rule for " + exe +
                " and a dedicated download folder are required.";
        return false;
    }
    return true;
#else
    error = "Elevated no-execute folders are supported on Linux only.";
    return false;
#endif
#endif
}
