// Reading a quarantined archive in a helper process.
//
// The promise this module makes is not "the archive is safe": it is that the
// parser runs somewhere else, so a memory-safety bug in libarchive costs a
// report instead of the application. This suite pins the parts that can be
// checked without a hostile archive:
//   - the report survives the round trip through the file format, including
//     names with the separator and newlines in them;
//   - a real archive is read through the helper and the answer matches what
//     the in-process reader produces, which is what makes the split invisible
//     to the rest of the product;
//   - a helper that cannot produce a report is reported as "not read" instead
//     of being mistaken for an empty archive.
#include "ArchiveSandbox.h"
#include "QuarantineArchive.h"
#include "test_support.h"

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

namespace fs = std::filesystem;

#ifdef FTORRENT_ARCHIVE_FIXTURES
const fs::path kFixtures(FTORRENT_ARCHIVE_FIXTURES);
#else
const fs::path kFixtures;
#endif

fs::path fixture(const char* name) {
    return kFixtures / name;
}

// Setting an environment variable from a C++ test has to work on both
// platforms: setenv/unsetenv are POSIX and _putenv_s is Windows.
void setMarker(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

void clearMarker(const char* name) {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

} // namespace

int main(int argc, char** argv) {
    // This binary is both the test and, when the flag is there, the helper the
    // test asks for. Without this check it would re-run the whole suite as its
    // own child, and each of those children would do the same: that is exactly
    // the fork bomb this module now refuses to start, and the guard below is
    // what keeps it impossible even if this check were ever removed.
    if (ArchiveSandbox::isHelperInvocation(argc, argv)) {
        return ArchiveSandbox::runHelper(argc, argv);
    }

    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // First, before anything spawns: the guard that caps every chain at one
    // child. It is checked without starting a process at all, so a broken
    // guard fails here instead of on the tester's machine.
    testsupport::section("a helper refuses to start another helper");
    {
        const char* marker = ArchiveSandbox::helperMarkerEnv();
        setMarker(marker, "1");
        std::error_code ec;
        const fs::path dir =
            fs::temp_directory_path() / "ftorrent-sandbox-guard";
        fs::create_directories(dir, ec);
        const QuarantineArchiveReport report = ArchiveSandbox::inspect(
            (dir / "anything.zip").string(), dir.string());
        clearMarker(marker);

        testsupport::ok(!report.inspected, "inside a helper nothing is read");
        testsupport::ok(report.message.find("refused") != std::string::npos,
                        "the refusal says it refused, so a chain is visible");
        fs::remove_all(dir, ec);
    }

    testsupport::section("the report survives the round trip");
    {
        QuarantineArchiveReport original;
        original.inspected = true;
        original.passwordProtected = false;
        original.partial = true;
        original.message = "a message\nwith a newline|and a separator";
        QuarantineArchiveFile file;
        // A name that holds the field separator and a CR: the format has to
        // carry it without splitting the record.
        file.path = "weird|name\r\nwith breaks.exe";
        file.diskPath = "C:/temp/extracted/1-weird.exe";
        file.size = 1234;
        file.sha256 = "abc";
        file.skipped = "";
        original.files.push_back(file);

        QuarantineArchiveFile skipped;
        skipped.path = "second.bin";
        skipped.size = 0;
        skipped.skipped = "empty";
        original.files.push_back(skipped);

        const std::string text = ArchiveSandbox::serialise(original);
        QuarantineArchiveReport restored;
        testsupport::ok(ArchiveSandbox::deserialise(text, restored),
                        "the serialised report parses back");
        testsupport::ok(restored.inspected && !restored.passwordProtected &&
                            restored.partial,
                        "the flags survive the round trip");
        testsupport::ok(
            restored.message == original.message,
            "the message survives, newlines and separator included");
        testsupport::ok(restored.files.size() == 2, "both entries come back");
        if (restored.files.size() == 2) {
            testsupport::ok(restored.files[0].path == file.path,
                            "a name with a separator and a CR survives");
            testsupport::ok(restored.files[0].size == 1234 &&
                                restored.files[0].sha256 == "abc",
                            "the size and digest survive");
            testsupport::ok(restored.files[1].skipped == "empty",
                            "a skipped entry keeps its reason");
        }
    }

    testsupport::section("a report that is not one is refused");
    {
        QuarantineArchiveReport report;
        testsupport::ok(!ArchiveSandbox::deserialise("", report),
                        "an empty report is not accepted");
        testsupport::ok(
            !ArchiveSandbox::deserialise("file=a|b|1|c|d\n", report),
            "a report with no header is not accepted");
        testsupport::ok(!ArchiveSandbox::deserialise(
                            "inspected=1\nfile=only-three|fields|1\n", report),
                        "a truncated entry is refused rather than half-read");
    }

    testsupport::section("a real archive reads the same through the helper");
    {
        const fs::path archive = fixture("setup.zip");
        if (!fs::is_regular_file(archive)) {
            std::printf("    setup.zip not available; skipping\n");
        } else {
            std::error_code ec;
            const fs::path directDir =
                fs::temp_directory_path() / "ftorrent-sandbox-direct";
            fs::remove_all(directDir, ec);
            fs::create_directories(directDir, ec);
            const QuarantineArchiveReport direct =
                QuarantineArchive::inspectInProcess(archive.string(),
                                                    directDir.string());

            const fs::path helperDir =
                fs::temp_directory_path() / "ftorrent-sandbox-helper";
            fs::remove_all(helperDir, ec);
            fs::create_directories(helperDir, ec);
            const QuarantineArchiveReport isolated =
                ArchiveSandbox::inspect(archive.string(), helperDir.string());

            testsupport::ok(
                isolated.inspected == direct.inspected,
                "the helper agrees on whether the archive was read");
            testsupport::ok(isolated.files.size() == direct.files.size(),
                            "the helper lists the same number of entries");
            if (isolated.files.size() == direct.files.size()) {
                bool sameNames = true;
                bool sameSizes = true;
                for (std::size_t i = 0; i < isolated.files.size(); ++i) {
                    if (isolated.files[i].path != direct.files[i].path) {
                        sameNames = false;
                    }
                    if (isolated.files[i].size != direct.files[i].size) {
                        sameSizes = false;
                    }
                }
                testsupport::ok(sameNames, "the entry names are the same");
                testsupport::ok(sameSizes, "the entry sizes are the same");
            }
            fs::remove_all(directDir, ec);
            fs::remove_all(helperDir, ec);
        }
    }

    testsupport::section(
        "a helper that cannot answer is reported, not guessed");
    {
        std::error_code ec;
        const fs::path dir =
            fs::temp_directory_path() / "ftorrent-sandbox-fail";
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        const QuarantineArchiveReport report = ArchiveSandbox::inspect(
            (dir / "no-such.zip").string(), dir.string());
        // 'inspected' means "this is a format we open", decided from the name:
        // it is not a claim that the read happened. What has to be true is
        // that no entries are invented for a file that is not there.
        testsupport::ok(report.files.empty(),
                        "a missing archive produces no entries");
        testsupport::ok(!report.partial,
                        "a failed read is not reported as a partial list");
        fs::remove_all(dir, ec);
    }

    testsupport::section(
        "the helper answers an unreadable input with a report");
    {
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() / "ftorrent-sandbox-bad";
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        const fs::path fake = dir / "fake.zip";
        {
            std::ofstream out(fake, std::ios::binary);
            out << "this is not an archive at all";
        }
        const QuarantineArchiveReport report =
            ArchiveSandbox::inspect(fake.string(), dir.string());
        // Bytes that are not a ZIP have to produce an empty list and a reason,
        // never entries and never silence.
        testsupport::ok(report.files.empty(),
                        "a file that is not an archive yields no entries");
        testsupport::ok(!report.message.empty(),
                        "an unreadable archive says why it was not read");
        fs::remove_all(dir, ec);
    }

    return testsupport::report("archive_sandbox");
}
