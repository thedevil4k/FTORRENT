// Protected download folder checks.
//
// A folder the Security window offers as the preferred home for every torrent:
// it must be new or empty, the files inside must be denied execution, and a
// folder that disappeared must be recreated and sealed rather than silently
// used without the rule.
#include "NoExecute.h"
#include "ProtectedDownload.h"
#include "SettingsManager.h"
#include "test_support.h"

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

std::filesystem::path testRoot() {
    return std::filesystem::temp_directory_path() /
           "ftorrent-protected-download-test";
}

// The POSIX probe asks access(X_OK), and a file written by ofstream has no
// execute bit. Setting it makes the check meaningful: without it, "cannot run"
// would be true even if sealing did nothing. On Windows the call is harmless;
// the file is executable anyway.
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
    testsupport::useScratchConfig("protected_download");

    std::error_code ec;
    fs::remove_all(testRoot(), ec);
    fs::create_directories(testRoot(), ec);

    std::cout << "\n== only a new or empty folder is accepted ==\n";
    const fs::path occupied = testRoot() / "occupied";
    fs::create_directories(occupied, ec);
    const fs::path occupiedFile = occupied / "setup.exe";
    {
        std::ofstream out(occupiedFile, std::ios::binary);
        out << "MZ already here";
    }
    makeExecutable(occupiedFile);
    std::string path;
    std::string error;
    ok(!ProtectedDownload::create(occupied.string(), path, error),
       "a folder with files is refused");
    ok(path.empty(), "no path is returned for a refused folder");
    ok(NoExecute::executionAllowed(occupiedFile),
       "the files already in it keep their execute permission");

    const fs::path fresh = testRoot() / "fresh";
    ok(ProtectedDownload::create(fresh.string(), path, error),
       "a new folder can be protected");
    ok(!path.empty() && fs::is_directory(path),
       "the returned path names the folder");
    const fs::path marker = fresh / ".ftorrent-protected";
    ok(fs::is_regular_file(marker),
       "the protection marker is written inside the folder");
    ok(!NoExecute::executionAllowed(marker),
       "and the marker itself is covered by the no-execute rule");

    error.clear();
    ok(ProtectedDownload::reseal(fresh.string(), error),
       "the protected folder can be repaired in place");

    std::cout << "\n== a populated folder without a marker is never silently "
                 "resealed ==\n";
    const fs::path unmarkedOccupied = testRoot() / "unmarked-occupied";
    fs::create_directories(unmarkedOccupied, ec);
    const fs::path unmarkedOccupiedFile = unmarkedOccupied / "my-app.exe";
    {
        std::ofstream out(unmarkedOccupiedFile, std::ios::binary);
        out << "MZ the user's own program";
    }
    makeExecutable(unmarkedOccupiedFile);
    error.clear();
    ok(!ProtectedDownload::reseal(unmarkedOccupied.string(), error),
       "a populated folder without the marker is refused");
    ok(NoExecute::executionAllowed(unmarkedOccupiedFile),
       "its existing program is still allowed to run");

    std::cout << "\n== a file written afterwards inherits the rule ==\n";
    const fs::path setup = fresh / "setup.exe";
    {
        std::ofstream out(setup, std::ios::binary);
        out << "MZ new payload";
    }
    makeExecutable(setup);
#ifndef _WIN32
    // POSIX mode bits do not inherit; the app re-seals the stored folder before
    // using it. Windows gets the deny ACE through inheritance instead.
    ok(ProtectedDownload::reseal(fresh.string(), error),
       "the folder is sealed again before reading");
#endif
    ok(fs::is_regular_file(setup), "the file was written");
    ok(!NoExecute::executionAllowed(setup),
       "a file created after sealing cannot be opened for execution");
    const fs::path nested = fresh / "pack" / "setup.exe";
    fs::create_directories(nested.parent_path(), ec);
    {
        std::ofstream out(nested, std::ios::binary);
        out << "MZ nested payload";
    }
    makeExecutable(nested);
#ifndef _WIN32
    ok(ProtectedDownload::reseal(fresh.string(), error),
       "the tree is sealed again before reading");
#endif
    ok(!NoExecute::executionAllowed(nested),
       "the rule reaches a file in a subdirectory made later");

    std::cout << "\n== resealing repairs an existing protected folder ==\n";
    error.clear();
    ok(ProtectedDownload::reseal(fresh.string(), error),
       "the stored protected folder can be sealed again");
    ok(!NoExecute::executionAllowed(setup),
       "the existing file is still sealed after the reseal");

    std::cout << "\n== the preferred save path uses the protected folder ==\n";
    auto& settings = SettingsManager::instance();
    settings.load();
    const fs::path normal = testRoot() / "normal";
    fs::create_directories(normal, ec);
    settings.setDefaultSavePath(normal.string());
    settings.setProtectedDownloadFolder(fresh.string());
    settings.setProtectedDownloadEnabled(true);
    settings.save();

    error.clear();
    ok(ProtectedDownload::defaultSavePath(error) == fresh.string(),
       "enabled: the protected folder is the save path");
    ok(error.empty(), "no error was reported");

    std::cout
        << "\n== a populated folder without the marker is not trusted ==\n";
    const fs::path unmarked = testRoot() / "unmarked";
    fs::create_directories(unmarked, ec);
    const fs::path unmarkedFile = unmarked / "kept.exe";
    {
        std::ofstream out(unmarkedFile, std::ios::binary);
        out << "MZ the user's own file";
    }
    makeExecutable(unmarkedFile);
    settings.setProtectedDownloadFolder(unmarked.string());
    error.clear();
    ok(ProtectedDownload::defaultSavePath(error) == normal.string(),
       "an unmarked populated folder falls back to the normal path");
    ok(!error.empty(), "and the refusal is explained");
    ok(NoExecute::executionAllowed(unmarkedFile),
       "its files keep their execute permission: nothing was sealed");

    settings.setProtectedDownloadFolder(fresh.string());
    settings.setProtectedDownloadEnabled(false);
    error.clear();
    ok(ProtectedDownload::defaultSavePath(error) == normal.string(),
       "disabled: the normal download path is used");

    std::cout << "\n== a deleted protected folder is recreated and sealed ==\n";
    settings.setProtectedDownloadEnabled(true);
    fs::remove_all(fresh, ec);
    error.clear();
    ok(ProtectedDownload::defaultSavePath(error) == fresh.string(),
       "the protected path is handed back");
    ok(error.empty(), "and it could be recreated without an error");
    ok(fs::is_directory(fresh), "the folder exists again");
    ok(fs::is_regular_file(fresh / ".ftorrent-protected"),
       "the recreated folder carries the protection marker");
    const fs::path recreated = fresh / "game.exe";
    {
        std::ofstream out(recreated, std::ios::binary);
        out << "MZ recreated payload";
    }
    makeExecutable(recreated);
#ifndef _WIN32
    ok(ProtectedDownload::reseal(fresh.string(), error),
       "the recreated folder is sealed again before reading");
#endif
    ok(!NoExecute::executionAllowed(recreated),
       "the recreated folder is sealed before a torrent lands there");

    settings.setProtectedDownloadEnabled(false);
    settings.setProtectedDownloadFolder("");
    settings.save();
    fs::remove_all(testRoot(), ec);
    testsupport::removeScratchConfig("protected_download");
    std::cout << "\nprotected_download checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
