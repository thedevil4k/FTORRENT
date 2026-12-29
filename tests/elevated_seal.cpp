// ElevatedSeal checks: the optional one-shot helper that seals a folder with
// administrator/root rights, while the app itself stays unprivileged.
//
// Windows is the full end-to-end path here: spawn this project's real
// FTorrent.exe with --elevated-seal, then verify the marker, the inherited
// deny-execute rule, and that a file written there is readable but cannot run.
// Linux needs root/polkit for the noexec mount, so the portable checks cover
// the helper flag and the second-generation marker; the mount itself is
// exercised by hand on a desktop Linux install.
#include "ElevatedSeal.h"
#include "FolderAccess.h"
#include "NoExecute.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

int checks = 0;
int failures = 0;

void ok(bool condition, const char* what) {
    checks++;
    if (!condition) {
        failures++;
        std::cout << "    FAIL " << what << '\n';
    }
}

void section(const char* title) {
    std::cout << "\n== " << title << " ==\n";
}

#ifdef _WIN32
std::string utf8Path(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}
#endif

const char* markerName() {
    return "FTORRENT_ELEVATED_SEAL_HELPER";
}

bool hasEnv(const char* name) {
    return std::getenv(name) != nullptr;
}

std::string envValue(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

void setEnv(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

void unsetEnv(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

struct ScopedEnv {
    ScopedEnv()
        : had(hasEnv(markerName()))
        , value(envValue(markerName())) {}
    ~ScopedEnv() {
        if (had) setEnv(markerName(), value);
        else unsetEnv(markerName());
    }
    bool had = false;
    std::string value;
};

#ifdef _WIN32
int runAppHelper(const std::wstring& app, const fs::path& folder) {
    std::wstring command =
        L"\"" + app + L"\" --elevated-seal \"" + folder.wstring() + L"\"";
    std::vector<wchar_t> buffer(command.begin(), command.end());
    buffer.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(app.c_str(), buffer.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &process)) {
        return -1;
    }
    const DWORD waited = WaitForSingleObject(process.hProcess, 30000);
    DWORD exitCode = 0;
    if (waited == WAIT_OBJECT_0)
        (void)GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return waited == WAIT_OBJECT_0 ? static_cast<int>(exitCode) : -2;
}
#endif

} // namespace

int main() {
    section("the helper flag and recursion marker");
    {
        char arg0[] = "FTorrent";
        char arg1[] = "--elevated-seal";
        char arg2[] = "--other";
        char* helperArgs[] = {arg0, arg1, nullptr};
        char* normalArgs[] = {arg0, arg2, nullptr};
        ok(ElevatedSeal::isHelperInvocation(2, helperArgs),
           "the helper flag is recognized before the UI starts");
        ok(!ElevatedSeal::isHelperInvocation(2, normalArgs),
           "an ordinary invocation is not the helper");
        ok(!ElevatedSeal::isHelperInvocation(0, nullptr),
           "a null argv is not the helper");

        ScopedEnv environment;
        setEnv(markerName(), "1");
        char arg3[] = "/tmp/ftorrent-folder";
        char* withFolder[] = {arg0, arg1, arg3, nullptr};
        ok(ElevatedSeal::runHelper(3, withFolder) == 3,
           "a second-generation helper refuses to run again");
    }

#ifdef _WIN32
    section("the Windows helper seals an empty folder end to end");
    {
        ScopedEnv environment;
        unsetEnv(markerName());
        const fs::path base =
            fs::temp_directory_path() /
            ("ftorrent-elevated-seal-test-" +
             std::to_string(static_cast<unsigned long>(GetCurrentProcessId())));
        const fs::path folder = base / "empty";
        const fs::path nonEmpty = base / "busy";
        std::error_code ec;
        fs::remove_all(base, ec);
        fs::create_directories(folder, ec);
        fs::create_directories(nonEmpty, ec);
        {
            std::ofstream out(nonEmpty / "existing.txt");
            out << "already here";
        }
        ok(!ec, "the test folders are created");

        const std::u8string appUtf8(
            reinterpret_cast<const char8_t*>(FTORRENT_APP_PATH));
        const fs::path app(appUtf8);
        ok(fs::is_regular_file(app, ec),
           "the built FTorrent.exe exists for the helper invocation");
        const int sealed = runAppHelper(app.wstring(), folder);
        ok(sealed == 0, "the helper exits 0 after sealing an empty folder");

        std::error_code markerEc;
        const fs::path marker = folder / ".ftorrent-protected";
        ok(fs::is_regular_file(marker, markerEc),
           "the helper leaves the protection marker behind");
        const FolderAccess::Permissions permissions =
            FolderAccess::inspect(utf8Path(folder));
        ok(permissions.exists && permissions.filesRunnable == false,
           "the OS reports that files dropped here cannot run");

        const fs::path probe = folder / "probe.exe";
        fs::copy_file(app, probe, fs::copy_options::overwrite_existing, ec);
        ok(!ec && fs::file_size(probe, ec) == fs::file_size(app, ec),
           "a file written after sealing is readable and complete");
        ok(!NoExecute::executionAllowed(probe),
           "the OS refuses GENERIC_EXECUTE on the new file");

        const fs::path busy = nonEmpty;
        ok(runAppHelper(app.wstring(), busy) == 4,
           "a populated folder is refused by the helper");
        fs::remove_all(base, ec);
    }
#else
    std::cout << "    (Linux mount test is skipped: it needs a root/polkit "
                 "session)\n";
#endif

    std::cout << "\nelevated_seal checks=" << checks << " failures=" << failures
              << '\n';
    return failures ? 1 : 0;
}
