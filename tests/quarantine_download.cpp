// The quarantine download and the archive it may leave behind.
//
// Two behaviours are pinned here. A torrent parsed from a magnet carries
// default_flags, which contain paused: the download used to be added like that
// and never contacted a peer, so it could only time out. And when the kept file
// is a RAR/ZIP, its runnable entries are extracted inside the quarantine folder
// and hashed; a traversal-style name must never become a path outside it.
#include "FileHash.h"
#include "Quarantine.h"
#include "QuarantineArchive.h"
#include "TorrentFileHashTask.h"

#include <libtorrent/error_code.hpp>
#include <libtorrent/magnet_uri.hpp>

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

void section(const char* name) {
    std::cout << "\n== " << name << " ==\n";
}

std::string sha256Of(const std::string& path) {
    std::string digest;
    std::string error;
    if (!FileHash::sha256File(path, digest, error)) return std::string();
    return digest;
}

const QuarantineArchiveFile* findByPath(
    const std::vector<QuarantineArchiveFile>& files, const std::string& path) {
    for (const QuarantineArchiveFile& file : files) {
        if (file.path == path) return &file;
    }
    return nullptr;
}

} // namespace

int main() {
#ifdef FTORRENT_ARCHIVE_FIXTURES
    const std::filesystem::path fixtures(FTORRENT_ARCHIVE_FIXTURES);
#else
    const std::filesystem::path fixtures;
#endif

    section("the download is not left paused");
    {
        lt::error_code ec;
        lt::add_torrent_params params = lt::parse_magnet_uri(
            "magnet:?xt=urn:btih:"
            "0123456789abcdef0123456789abcdef01234567",
            ec);
        ok(!ec, "the test magnet parses");
        ok(static_cast<bool>(params.flags & lt::torrent_flags::paused),
           "a freshly parsed magnet starts paused (the behaviour under test)");
        TorrentFileHashTask::prepareForDownload(params);
        ok(!static_cast<bool>(params.flags & lt::torrent_flags::paused),
           "the quarantine download clears the paused flag");
        ok(!static_cast<bool>(params.flags & lt::torrent_flags::auto_managed),
           "the quarantine download clears auto_managed");
    }

#ifndef FTORRENT_ARCHIVE_FIXTURES
    std::cout << "    SKIP archive checks: fixtures path is not compiled in\n";
#else
    section("a RAR/ZIP in quarantine is read in place");
    std::string quarantineDir;
    std::string error;
    ok(Quarantine::create(quarantineDir, error),
       "a quarantine folder can be created");
    if (quarantineDir.empty()) {
        std::cout << "  error: " << error << '\n';
        std::cout << "\nquarantine download checks=" << checks
                  << " failures=" << failures << '\n';
        return 1;
    }

    const std::filesystem::path archive =
        std::filesystem::path(quarantineDir) / "setup.zip";
    std::error_code ec;
    std::filesystem::copy_file(
        fixtures / "setup.zip", archive,
        std::filesystem::copy_options::overwrite_existing, ec);
    ok(!ec, "the hostile-name ZIP is in quarantine");

    const QuarantineArchiveReport report =
        QuarantineArchive::inspect(archive.string(), quarantineDir);
    ok(report.inspected, "the ZIP is recognised as an archive");
    ok(!report.passwordProtected, "the ZIP is not password-protected");
    ok(report.files.size() == 3,
       "the three runnable entries are listed and readme.txt is not");
    ok(report.message.find("extracted") != std::string::npos,
       "the answer says the entries were extracted and hashed");

    const QuarantineArchiveFile* setup = findByPath(report.files, "setup.exe");
    ok(setup != nullptr, "setup.exe is listed");
    if (setup) {
        ok(setup->skipped.empty(), "setup.exe was extracted");
        const std::string expectedDigest =
            "be1307d1e38db0d22f03095558630f1c748ca3451b48d0f252dce4ac2226b97d";
        ok(setup->sha256 == expectedDigest,
           "the digest is the one of the bytes in the archive");
        ok(!setup->diskPath.empty(), "setup.exe has a path on disk");
        ok(!Quarantine::executionAllowed(setup->diskPath),
           "the extracted setup.exe cannot be executed");

        // The file must live in '<quarantine>/extracted', not anywhere else.
        const std::filesystem::path extracted =
            std::filesystem::canonical(quarantineDir, ec) / "extracted";
        const std::filesystem::path disk =
            std::filesystem::weakly_canonical(setup->diskPath, ec);
        ok(!ec && disk.parent_path() == extracted,
           "the extracted file stays inside the quarantine folder");
    }

    const QuarantineArchiveFile* traversal =
        findByPath(report.files, "../escape.exe");
    ok(traversal != nullptr,
       "the traversal-style name is still reported as a name");
    if (traversal) {
        ok(!traversal->diskPath.empty(),
           "it is extracted under a safe name, not used as a path");
        const std::filesystem::path disk(traversal->diskPath);
        ok(disk.filename().string().find("..") == std::string::npos,
           "the name on disk carries no parent segment");
        ok(!std::filesystem::exists(
               std::filesystem::path(quarantineDir).parent_path() /
                   "escape.exe",
               ec),
           "nothing was written next to the quarantine folder");
        ok(!Quarantine::executionAllowed(traversal->diskPath),
           "the extracted traversal entry cannot be executed either");
    }

    const QuarantineArchiveFile* doubleExtension =
        findByPath(report.files, "invoice.pdf.exe");
    ok(doubleExtension != nullptr, "the double-extension entry is listed");
    if (doubleExtension) {
        ok(doubleExtension->sha256 == sha256Of(doubleExtension->diskPath),
           "the digest belongs to the extracted bytes");
        ok(!Quarantine::executionAllowed(doubleExtension->diskPath),
           "the double-extension entry cannot be executed");
    }

    const std::filesystem::path extractedDir =
        std::filesystem::path(quarantineDir) / "extracted";
    int onDisk = 0;
    for (std::filesystem::directory_iterator it(extractedDir, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec)) ++onDisk;
    }
    ok(onDisk == 3, "exactly the three runnable entries were written");

    section("a password-protected archive is reported, not guessed at");
    const std::filesystem::path encryptedSource =
        fixtures / "test_read_format_rar5_encrypted.rar";
    if (std::filesystem::is_regular_file(encryptedSource, ec)) {
        const std::filesystem::path encrypted =
            std::filesystem::path(quarantineDir) / "protected.rar";
        std::filesystem::copy_file(
            encryptedSource, encrypted,
            std::filesystem::copy_options::overwrite_existing, ec);
        const QuarantineArchiveReport guarded =
            QuarantineArchive::inspect(encrypted.string(), quarantineDir);
        ok(guarded.inspected, "the RAR is recognised as an archive");
        if (guarded.passwordProtected) {
            ok(guarded.files.empty(),
               "a password-protected archive has nothing extracted");
            ok(guarded.message.find("password") != std::string::npos,
               "the answer says a password is needed");
        } else {
            std::cout << "    libarchive could not flag this RAR5 build's "
                         "encryption; the fixture was not asserted\n";
        }
    } else {
        std::cout << "    SKIP encrypted RAR: fixture missing\n";
    }

    section("a file that is not an archive is refused");
    const std::filesystem::path fake =
        std::filesystem::path(quarantineDir) / "fake.rar";
    {
        std::ofstream out(fake, std::ios::binary);
        out << "this is not a RAR";
    }
    const QuarantineArchiveReport broken =
        QuarantineArchive::inspect(fake.string(), quarantineDir);
    ok(broken.inspected, "the .rar extension is still offered to the reader");
    ok(broken.files.empty(), "nothing is extracted from a broken archive");
    ok(!broken.message.empty(), "the refusal explains itself");

    Quarantine::remove(quarantineDir);
    ok(!Quarantine::exists(quarantineDir),
       "the quarantine folder, archive and extracted files are gone");
#endif

    std::cout << "\nquarantine download checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
