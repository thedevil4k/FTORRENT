// Antivirus exclusion matching.
//
// The registry read is best effort, but the decision it feeds is not: a folder
// must count as excluded only when it is the excluded path or lies below it,
// never because two names share a prefix. These checks pin that, and the
// platform probe is only asked not to lie about being unavailable.
#include "AntivirusExclusion.h"
#include "test_support.h"

#include <filesystem>
#include <iostream>

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("a path matches itself and what is below it");
    testsupport::ok(
        AntivirusExclusion::matches("C:\\Downloads", {"C:\\Downloads"}, true),
        "the excluded folder itself matches");
    testsupport::ok(
        AntivirusExclusion::matches("C:\\Downloads\\Game\\setup.exe",
                                    {"C:\\Downloads"}, true),
        "a file below the excluded folder matches");
    testsupport::ok(
        !AntivirusExclusion::matches("C:\\Download", {"C:\\Downloads"}, true),
        "a shared prefix is not a subfolder");
    testsupport::ok(
        !AntivirusExclusion::matches("C:\\Downloads2", {"C:\\Downloads"}, true),
        "a longer sibling name is not a subfolder");

    testsupport::section("separators and case");
    testsupport::ok(
        AntivirusExclusion::matches("C:/Downloads/Game", {"C:\\Downloads\\"},
                                    true),
        "slashes and a trailing separator do not change the answer");
    testsupport::ok(
        AntivirusExclusion::matches("c:\\downloads", {"C:\\Downloads"}, true),
        "Windows compares case-insensitively");
    testsupport::ok(
        !AntivirusExclusion::matches("c:\\downloads", {"C:\\Downloads"}, false),
        "POSIX paths keep their case");
    testsupport::ok(!AntivirusExclusion::matches("", {"C:\\Downloads"}, true),
                    "an empty path matches nothing");

    testsupport::section("the platform probe");
    const AntivirusExclusion::ExclusionStatus status =
        AntivirusExclusion::forPath(
            std::filesystem::temp_directory_path().string());
#ifdef _WIN32
    if (status.available) {
        testsupport::ok(status.product == "Windows Defender",
                        "the product it read is named");
    } else {
        testsupport::ok(!status.reason.empty(),
                        "an unavailable answer says why");
        std::cout << "  (Windows Defender exclusions: " << status.reason
                  << ")\n";
    }
#else
    testsupport::ok(!status.available,
                    "no trusted exclusion query exists on this platform");
    testsupport::ok(!status.reason.empty(), "and the answer says why");
#endif

    return testsupport::report("antivirus_exclusion");
}
