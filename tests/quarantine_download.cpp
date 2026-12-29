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
#include "TorrentFileList.h"

#include <libtorrent/error_code.hpp>
#include <libtorrent/magnet_uri.hpp>

#ifdef FTORRENT_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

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

const QuarantineArchiveFile*
findByPath(const std::vector<QuarantineArchiveFile>& files,
           const std::string& path) {
    for (const QuarantineArchiveFile& file : files) {
        if (file.path == path) return &file;
    }
    return nullptr;
}

std::string sha256OfBytes(const std::string& bytes) {
    FileHash::Sha256 hasher;
    hasher.update(reinterpret_cast<const unsigned char*>(bytes.data()),
                  bytes.size());
    return hasher.finalHex();
}

#ifdef FTORRENT_HAVE_LIBARCHIVE
bool writeZip(const std::filesystem::path& path,
              const std::vector<std::pair<std::string, std::string>>& entries) {
    archive* writer = archive_write_new();
    if (!writer) return false;
    bool good = archive_write_set_format_zip(writer) == ARCHIVE_OK;
#ifdef _WIN32
    if (good) {
        good =
            archive_write_open_filename_w(writer, path.c_str()) == ARCHIVE_OK;
    }
#else
    if (good) {
        good = archive_write_open_filename(writer, path.c_str()) == ARCHIVE_OK;
    }
#endif
    for (const auto& spec : entries) {
        if (!good) break;
        archive_entry* entry = archive_entry_new();
        if (!entry) {
            good = false;
            break;
        }
        archive_entry_set_pathname(entry, spec.first.c_str());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        archive_entry_set_size(entry,
                               static_cast<la_int64_t>(spec.second.size()));
        if (archive_write_header(writer, entry) != ARCHIVE_OK) {
            good = false;
        } else if (!spec.second.empty()) {
            const la_ssize_t written = archive_write_data(
                writer, spec.second.data(), spec.second.size());
            if (written != static_cast<la_ssize_t>(spec.second.size())) {
                good = false;
            }
        }
        archive_entry_free(entry);
    }
    if (archive_write_close(writer) != ARCHIVE_OK) good = false;
    archive_write_free(writer);
    return good;
}
#endif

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
        lt::add_torrent_params params =
            lt::parse_magnet_uri("magnet:?xt=urn:btih:"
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
        const std::vector<std::string> defaults =
            TorrentFileList::defaultTrackers();
        bool hasDefaults = !defaults.empty();
        for (const std::string& tracker : defaults) {
            if (std::find(params.trackers.begin(), params.trackers.end(),
                          tracker) == params.trackers.end()) {
                hasDefaults = false;
                break;
            }
        }
        ok(hasDefaults,
           "a bare magnet gets the default trackers before its first click");
    }

    section("a retry after a failed or cancelled attempt is idempotent");
    {
        lt::error_code ec;
        lt::add_torrent_params params =
            lt::parse_magnet_uri("magnet:?xt=urn:btih:"
                                 "0123456789abcdef0123456789abcdef01234567",
                                 ec);
        ok(!ec, "the retry magnet parses");
        TorrentFileHashTask::prepareForDownload(params);
        TorrentFileHashTask::prepareForDownload(params);
        const std::vector<std::string> defaults =
            TorrentFileList::defaultTrackers();
        bool eachOnce = !defaults.empty();
        for (const std::string& tracker : defaults) {
            if (std::count(params.trackers.begin(), params.trackers.end(),
                           tracker) != 1) {
                eachOnce = false;
                break;
            }
        }
        ok(eachOnce,
           "preparing the same parameters twice does not duplicate trackers");
        ok(!static_cast<bool>(params.flags & lt::torrent_flags::paused) &&
               !static_cast<bool>(params.flags &
                                  lt::torrent_flags::auto_managed),
           "the retry still starts unpaused and unmanaged");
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
        QuarantineArchive::inspectInProcess(archive.string(), quarantineDir);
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

#ifdef FTORRENT_HAVE_LIBARCHIVE
    section("opaque data beside an installer is extracted and hashed");
    std::string dataDir;
    ok(Quarantine::create(dataDir, error),
       "a second quarantine folder can be created");
    if (!dataDir.empty()) {
        const std::filesystem::path paired =
            std::filesystem::path(dataDir) / "repack.zip";
        const std::string setupBytes = "synthetic setup payload";
        const std::string binBytes = "synthetic installer data stream";
        const std::string datBytes = "more synthetic installer data";
        const std::string escapeBytes = "traversal data payload";
        ok(writeZip(paired, {{"setup.exe", setupBytes},
                             {"fg-01.bin", binBytes},
                             {"payload.dat", datBytes},
                             {"../escape_opaque_payload.bin", escapeBytes},
                             {"docs/readme.txt", "not a candidate"}}),
           "the archive with opaque data was written");

        const QuarantineArchiveReport dataReport =
            QuarantineArchive::inspectInProcess(paired.string(), dataDir);
        ok(dataReport.inspected, "the repack archive is recognised");
        ok(!dataReport.passwordProtected,
           "the repack archive is not password-protected");
        ok(dataReport.files.size() == 4,
           "the installer and three opaque payloads, but not the readme, "
           "are listed");

        const QuarantineArchiveFile* setup =
            findByPath(dataReport.files, "setup.exe");
        const QuarantineArchiveFile* bin =
            findByPath(dataReport.files, "fg-01.bin");
        const QuarantineArchiveFile* dat =
            findByPath(dataReport.files, "payload.dat");
        const QuarantineArchiveFile* escape =
            findByPath(dataReport.files, "../escape_opaque_payload.bin");
        ok(setup && setup->sha256 == sha256OfBytes(setupBytes),
           "setup.exe is still hashed from its bytes");
        ok(bin && bin->sha256 == sha256OfBytes(binBytes),
           "the .bin payload beside the installer is extracted and hashed");
        ok(dat && dat->sha256 == sha256OfBytes(datBytes),
           "the .dat payload is extracted and hashed too");
        if (bin) {
            ok(!bin->diskPath.empty() && sha256Of(bin->diskPath) == bin->sha256,
               "the opaque digest belongs to the bytes on disk");
            ok(!Quarantine::executionAllowed(bin->diskPath),
               "the extracted opaque payload cannot be executed");
        }
        ok(escape != nullptr,
           "a traversal-style opaque name is still reported verbatim");
        if (escape) {
            ok(!escape->diskPath.empty(),
               "it is extracted under a safe name, not used as a path");
            const std::filesystem::path disk(escape->diskPath);
            ok(disk.filename().string().find("..") == std::string::npos,
               "the opaque name on disk carries no parent segment");
            ok(!std::filesystem::exists(
                   std::filesystem::path(dataDir).parent_path() /
                       "escape_opaque_payload.bin",
                   ec),
               "nothing opaque was written next to the quarantine folder");
            ok(!Quarantine::executionAllowed(escape->diskPath),
               "the sanitised opaque entry cannot be executed either");
        }

        int dataOnDisk = 0;
        for (std::filesystem::directory_iterator
                 it(std::filesystem::path(dataDir) / "extracted", ec),
             end;
             !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec)) ++dataOnDisk;
        }
        ok(dataOnDisk == 4,
           "exactly the installer and its opaque payloads were written");
    }
    Quarantine::remove(dataDir);

    section("opaque data alone is not unpacked without something runnable");
    std::string opaqueDir;
    ok(Quarantine::create(opaqueDir, error),
       "a third quarantine folder can be created");
    if (!opaqueDir.empty()) {
        const std::filesystem::path dataOnly =
            std::filesystem::path(opaqueDir) / "data.zip";
        ok(writeZip(dataOnly,
                    {{"fg-01.bin", "payload"}, {"notes.txt", "text"}}),
           "the data-only archive was written");
        const QuarantineArchiveReport dataOnlyReport =
            QuarantineArchive::inspectInProcess(dataOnly.string(), opaqueDir);
        ok(dataOnlyReport.inspected, "the data-only archive is recognised");
        ok(dataOnlyReport.files.empty(),
           "opaque data alone is not listed or extracted");
        ok(dataOnlyReport.message.find("no executable") != std::string::npos,
           "and the answer says there is nothing runnable to hash");
        ok(!std::filesystem::exists(
               std::filesystem::path(opaqueDir) / "extracted", ec),
           "no extraction folder is created for a data-only archive");
    }
    Quarantine::remove(opaqueDir);

    section("the extraction cap covers opaque data as well");
    std::string capDir;
    ok(Quarantine::create(capDir, error),
       "a fourth quarantine folder can be created");
    if (!capDir.empty()) {
        const std::filesystem::path capped =
            std::filesystem::path(capDir) / "many.zip";
        std::vector<std::pair<std::string, std::string>> entries = {
            {"setup.exe", "synthetic setup"}};
        for (int i = 0; i < 8; ++i) {
            entries.emplace_back("fg-0" + std::to_string(i) + ".bin",
                                 "payload " + std::to_string(i));
        }
        ok(writeZip(capped, entries),
           "the archive with nine candidates was written");
        const QuarantineArchiveReport capReport =
            QuarantineArchive::inspectInProcess(capped.string(), capDir);
        ok(capReport.partial, "the report says the extraction cap was hit");
        ok(capReport.files.size() == 9, "all nine candidates are listed");
        const QuarantineArchiveFile* last =
            findByPath(capReport.files, "fg-07.bin");
        ok(last != nullptr, "the ninth candidate is listed");
        if (last) {
            ok(!last->skipped.empty(), "the ninth candidate is skipped");
            ok(last->sha256.empty(), "and has no digest");
            ok(last->skipped.find("cap") != std::string::npos,
               "the skip reason names the extraction cap");
        }
        int capOnDisk = 0;
        for (std::filesystem::directory_iterator
                 it(std::filesystem::path(capDir) / "extracted", ec),
             end;
             !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec)) ++capOnDisk;
        }
        ok(capOnDisk == 8,
           "eight files are kept on disk, including opaque data");
    }
    Quarantine::remove(capDir);
#endif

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
            QuarantineArchive::inspectInProcess(encrypted.string(),
                                                quarantineDir);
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
        QuarantineArchive::inspectInProcess(fake.string(), quarantineDir);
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
