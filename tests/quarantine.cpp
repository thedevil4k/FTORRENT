// Quarantine folder checks.
//
// The product promise is that a file downloaded for inspection is written
// somewhere it cannot run, and that the same bytes can still be read and
// hashed. These checks exercise the filesystem side of that: a fresh folder
// under the temp directory, files writable, the no-execute rule applied, and
// the folder removed completely afterwards.
#include "Quarantine.h"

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

} // namespace

int main() {
    std::string first;
    std::string second;
    std::string error;

    std::cout << "\n== creation ==\n";
    ok(Quarantine::create(first, error), "a quarantine folder can be created");
    if (first.empty()) {
        std::cout << "  error: " << error << '\n';
        std::cout << "\nquarantine checks=" << checks
                  << " failures=" << failures << '\n';
        return 1;
    }
    ok(Quarantine::exists(first), "the folder exists");
    ok(Quarantine::isInsideTemp(first),
       "the folder lives under the system temporary directory");
    ok(Quarantine::create(second, error),
       "a second quarantine folder can be created");
    ok(!second.empty() && second != first,
       "each quarantine folder gets its own name");

    std::cout << "\n== a file inside can be written, read and hashed ==\n";
    const std::filesystem::path file =
        std::filesystem::path(first) / "sample.bin";
    {
        std::ofstream out(file, std::ios::binary);
        out << "not executable, just bytes";
    }
    ok(std::filesystem::is_regular_file(file), "the file was written");

    ok(Quarantine::denyExecution(first, error),
       "the no-execute rule can be applied after a download");
    ok(!Quarantine::executionAllowed(file.string()),
       "the sealed file cannot be opened for execution");
    // The same probe must answer yes for an ordinary file, or the check above
    // would pass even if it could never open anything.
    const std::filesystem::path control =
        std::filesystem::temp_directory_path() /
        "ftorrent-quarantine-control.exe";
    {
        std::ofstream out(control, std::ios::binary);
        out << "an ordinary file outside quarantine";
    }
    // A freshly written file has no execute bit on POSIX; give it one so the
    // probe is asked a question that can actually be answered "yes".
    std::error_code controlPermEc;
    std::filesystem::permissions(control, std::filesystem::perms::owner_exec,
                                 std::filesystem::perm_options::add,
                                 controlPermEc);
    ok(Quarantine::executionAllowed(control.string()),
       "a file outside quarantine can still be opened for execution");
    std::error_code controlEc;
    std::filesystem::remove(control, controlEc);
    {
        std::ifstream in(file, std::ios::binary);
        std::string body;
        in >> std::noskipws;
        char ch = 0;
        while (in.get(ch)) body.push_back(ch);
        ok(body == "not executable, just bytes",
           "the denied file can still be read, so it can still be hashed");
    }

    // libtorrent writes the torrent's own folder tree, so the no-execute rule
    // has to reach a file one level down. A file-only rule stopped at the
    // directory and left that file executable.
    std::cout << "\n== a nested file is still sealed ==\n";
    const std::filesystem::path nestedDir =
        std::filesystem::path(first) / "pack";
    std::error_code nestedEc;
    std::filesystem::create_directories(nestedDir, nestedEc);
    const std::filesystem::path nested = nestedDir / "setup.exe";
    {
        std::ofstream out(nested, std::ios::binary);
        out << "MZ fake payload";
    }
    ok(Quarantine::denyExecution(first, error),
       "the rule can be applied to a folder tree");
    ok(!Quarantine::executionAllowed(nested.string()),
       "a file in a subdirectory of quarantine cannot be executed");
    ok(!Quarantine::executionAllowed(file.string()),
       "the direct file is still sealed after the tree check");

    std::cout << "\n== removal ==\n";
    Quarantine::remove(first);
    Quarantine::remove(second);
    ok(!Quarantine::exists(first), "the first folder is gone");
    ok(!Quarantine::exists(second), "the second folder is gone");
    ok(!std::filesystem::exists(file), "the file went with its folder");

    std::cout << "\nquarantine checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
