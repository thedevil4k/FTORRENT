// Folder access checks.
//
// The Preferences window shows what the operating system lets the user do with
// the download folder (read, write, execute). These checks pin the probe it
// uses: a real folder answers yes, a sealed file answers "no execute" while
// staying readable, and a path that is not there is not guessed at.
#include "FolderAccess.h"
#include "NoExecute.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

void makeExecutable(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::permissions(file,
                                 std::filesystem::perms::owner_exec |
                                     std::filesystem::perms::owner_read |
                                     std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::add, ec);
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-folder-access-test";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    std::cout << "\n== a real folder answers for itself ==\n";
    FolderAccess::Permissions folder = FolderAccess::inspect(root.string());
    ok(folder.exists, "the folder exists");
    ok(folder.isDirectory, "and it is a directory");
    ok(folder.readable, "it can be read");
    ok(folder.writable, "it can be written");
    ok(folder.executable, "it can be entered (execute on a folder)");

    std::cout << "\n== nothing is invented for a missing path ==\n";
    const FolderAccess::Permissions missing =
        FolderAccess::inspect((root / "not-there").string());
    ok(!missing.exists, "a missing path does not exist");
    ok(!missing.readable && !missing.writable && !missing.executable,
       "and it claims no permission");
    ok(!FolderAccess::inspect("").exists, "an empty path names nothing");

    std::cout << "\n== a sealed file is readable but cannot run ==\n";
    const fs::path vault = root / "vault";
    fs::create_directories(vault, ec);
    std::string error;
    ok(NoExecute::seal(vault, error), "the folder can be sealed");
    const fs::path payload = vault / "setup.exe";
    {
        std::ofstream out(payload, std::ios::binary);
        out << "MZ payload written after sealing";
    }
    makeExecutable(payload);
#ifndef _WIN32
    // POSIX mode bits are not inherited by files created later, so the app
    // seals the folder again before reading anything in it. Do the same here.
    ok(NoExecute::seal(vault, error),
       "the folder can be sealed again before reading");
#endif
    const FolderAccess::Permissions sealed =
        FolderAccess::inspect(payload.string());
    ok(sealed.exists, "the sealed file exists");
    ok(!sealed.isDirectory, "it is a file");
    ok(sealed.readable, "it can still be read (so it can be hashed)");
    ok(sealed.writable, "it can still be written by its owner");
    ok(!sealed.executable, "but the operating system refuses to run it");

    // The same probe has to be able to answer yes, or the check above would
    // pass even if it never opened anything for execution.
    std::cout << "\n== the probe can still say yes ==\n";
    const fs::path control = root / "control.exe";
    {
        std::ofstream out(control, std::ios::binary);
        out << "an ordinary file outside the sealed folder";
    }
    makeExecutable(control);
    ok(FolderAccess::inspect(control.string()).executable,
       "an ordinary executable file is reported as executable");

    fs::remove_all(root, ec);
    std::cout << "\nfolder_access checks=" << checks << " failures=" << failures
              << '\n';
    return failures ? 1 : 0;
}
