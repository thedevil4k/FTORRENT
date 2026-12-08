// The system opener receives a path, not a shell command.
//
// openFolder() used to build "xdg-open \"<path>\"" and hand it to system().
// A download folder whose name contains $(...) would then be executed by the
// shell. This test puts a fake xdg-open first in PATH, asks for a folder whose
// name is a shell substitution, and checks both what the opener received and
// that nothing ran it.
#include "SystemUtils.h"
#include "test_support.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#if defined(_WIN32) || defined(__APPLE__)
    // Windows uses ShellExecute, and there is no macOS job to run a fake
    // "open" in; the code path under test is POSIX xdg-open.
    std::cout << "\nopen_folder: skipped on this platform\n";
    return 0;
#else
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-open-folder-test";
    fs::remove_all(root, ec);
    fs::create_directories(root / "bin", ec);

    const fs::path log = root / "argument.txt";
    const fs::path fakeOpener = root / "bin" / "xdg-open";
    {
        std::ofstream script(fakeOpener);
        script << "#!/bin/sh\n";
        script << "printf '%s' \"$1\" > \"" << log.string() << "\"\n";
    }
    fs::permissions(fakeOpener,
                    fs::perms::owner_read | fs::perms::owner_write |
                        fs::perms::owner_exec,
                    fs::perm_options::replace, ec);

    const char* previousPath = std::getenv("PATH");
    const std::string savedPath = previousPath ? previousPath : "";
    setenv("PATH", ((root / "bin").string() + ":" + savedPath).c_str(), 1);

    // The substitution would create this file if a shell ever parsed the path.
    const fs::path target = root / "a folder $(touch pwned)";
    fs::create_directories(target, ec);

    // The fake opener runs with the current directory, so an injection would
    // land inside the test's own tree rather than in the repository.
    const fs::path savedCwd = fs::current_path();
    fs::current_path(root, ec);
    SystemUtils::openFolder(target.string());

    bool written = false;
    for (int i = 0; i < 100 && !written; ++i) {
        written = fs::exists(log, ec);
        if (!written) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    fs::current_path(savedCwd, ec);
    setenv("PATH", savedPath.c_str(), 1);

    testsupport::ok(written, "the opener was started and received an argument");
    if (written) {
        std::ifstream in(log);
        const std::string received((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
        testsupport::ok(received == target.string(),
                        "the path arrives as one literal argument");
    }
    testsupport::ok(!fs::exists(root / "pwned"),
                    "no shell interpreted the path");

    fs::remove_all(root, ec);
    return testsupport::report("open_folder");
#endif
}
