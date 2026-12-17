// Settings storage.
//
// Everything the app remembers lives under one directory. These checks pin the
// parts that used to be assumptions: the directory exists, a save is complete
// or absent (never a truncated file), the file is private on POSIX, and what
// was written is what is read back.
#include "SettingsManager.h"
#include "SystemUtils.h"
#include "test_support.h"

#include <filesystem>
#include <string>

#ifndef _WIN32
#include <sys/stat.h>
#endif

int main() {
    namespace fs = std::filesystem;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("settings_manager");

    const fs::path dir = SystemUtils::getConfigDir();
    testsupport::section("one configuration directory");
    testsupport::ok(fs::is_directory(dir),
                    "the configuration directory exists");
    testsupport::ok(dir == fs::path(SystemUtils::getConfigDir()),
                    "asking twice returns the same directory");

    auto& settings = SettingsManager::instance();
    settings.load();
    settings.setDefaultSavePath("C:/ftorrent-review/downloads");
    testsupport::section("a save is all or nothing");
    testsupport::ok(settings.save(), "saving the settings succeeded");
    const fs::path ini = dir / "settings.ini";
    testsupport::ok(fs::exists(ini), "settings.ini is in that directory");
    testsupport::ok(!fs::exists(dir / "settings.ini.tmp"),
                    "the temporary file was renamed, not left behind");

    settings.load();
    testsupport::ok(settings.getDefaultSavePath() ==
                        "C:/ftorrent-review/downloads",
                    "the saved value is read back");

    testsupport::section("a malformed number falls back to the default");
    settings.setString("MalformedInt", "abc");
    testsupport::ok(settings.getInt("MalformedInt", 7) == 7,
                    "a non-numeric value is the default");
    settings.setString("MalformedInt", "12abc");
    testsupport::ok(settings.getInt("MalformedInt", 7) == 7,
                    "trailing characters are not silently ignored");
    settings.setString("MalformedInt", "12");
    testsupport::ok(settings.getInt("MalformedInt", 7) == 12,
                    "a valid number is still read");

#ifndef _WIN32
    testsupport::section("the files are private to this user");
    struct stat info{};
    if (stat(ini.string().c_str(), &info) == 0) {
        testsupport::ok((info.st_mode & 0777) == 0600, "settings.ini is 0600");
    } else {
        testsupport::ok(false, "settings.ini can be inspected");
    }
    if (stat(dir.string().c_str(), &info) == 0) {
        testsupport::ok((info.st_mode & 0777) == 0700,
                        "the configuration directory is 0700");
    } else {
        testsupport::ok(false, "the configuration directory can be inspected");
    }
#endif

    testsupport::removeScratchConfig("settings_manager");
    return testsupport::report("settings_manager");
}
