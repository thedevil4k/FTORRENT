// Fuzzes the metadata analyzer with arbitrary file names and flags.
//
// Every string here is attacker-controlled in a real torrent, and the analyzer
// walks them with extension tables, keyword matching and path rules.
#include "SecurityAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data,
                                      std::size_t size) {
    if (size > 64 * 1024) return 0;
    SecurityFile file;
    file.path = std::string(reinterpret_cast<const char*>(data), size);
    file.size = static_cast<std::int64_t>(size);
    file.executable = (size % 2) == 0;
    file.hidden = (size % 3) == 0;
    file.symlink = (size % 5) == 0;
    if (!file.path.empty()) {
        file.symlinkPath = file.path.substr(size / 2);
    }
    (void)SecurityAnalyzer::assessFile(file);

    std::vector<SecurityFile> files{file};
    (void)SecurityAnalyzer::analyze(files, file.path);
    return 0;
}
