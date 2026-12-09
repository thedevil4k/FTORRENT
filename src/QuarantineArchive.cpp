#include "QuarantineArchive.h"

#include "ArchiveInspector.h"
#include "FileHash.h"
#include "Format.h"
#include "Quarantine.h"
#include "SecurityAnalyzer.h"
#include "SecurityTypes.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <system_error>

#ifdef FTORRENT_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace fs = std::filesystem;

namespace {

// The extraction caps. They are far above a normal installer, so a real
// archive is never truncated by them; they exist to stop a hostile one from
// turning a click into gigabytes of decompressed data.
constexpr int MAX_EXTRACTED_FILES = 8;
constexpr std::int64_t MAX_EXTRACTED_BYTES = 64 * 1024 * 1024;
constexpr std::int64_t MAX_TOTAL_BYTES = 256 * 1024 * 1024;
constexpr int MAX_ENTRIES = 200000;

bool cancelled(const std::atomic<bool>* flag) {
    return flag && flag->load();
}

#ifdef FTORRENT_HAVE_LIBARCHIVE

#ifdef _WIN32
std::filesystem::path pathFromUtf8(const std::string& text) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(text.data()), text.size()));
#else
    return std::filesystem::u8path(text);
#endif
}
#endif // _WIN32

struct ArchiveCloser {
    void operator()(archive* value) const {
        if (value) archive_read_free(value);
    }
};

using ArchivePtr = std::unique_ptr<archive, ArchiveCloser>;

std::string archiveError(archive* value, const char* fallback) {
    const char* message = value ? archive_error_string(value) : nullptr;
    return message ? std::string(message) : std::string(fallback);
}

// libarchive's own words for "these headers or this entry need a password".
// The check only ever turns a readable archive into a protected one, never the
// other way around.
bool looksEncrypted(const std::string& message) {
    std::string lower = message;
    std::transform(
        lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower.find("encrypt") != std::string::npos ||
           lower.find("passphrase") != std::string::npos ||
           lower.find("password") != std::string::npos;
}

bool openArchive(archive* value, const std::string& path, std::string& error) {
    archive_read_support_filter_none(value);
    archive_read_support_format_rar(value);
#if ARCHIVE_VERSION_NUMBER >= 3004000
    archive_read_support_format_rar5(value);
#endif
    archive_read_support_format_zip(value);

#ifdef _WIN32
    const int status = archive_read_open_filename_w(
        value, pathFromUtf8(path).c_str(), 64 * 1024);
#else
    const int status =
        archive_read_open_filename(value, path.c_str(), 64 * 1024);
#endif
    if (status != ARCHIVE_OK) {
        error = archiveError(value, "could not open the archive");
        return false;
    }
    return true;
}

std::string entryName(archive_entry* entry) {
    const char* name = archive_entry_pathname_utf8(entry);
    if (!name) name = archive_entry_pathname(entry);
    return name ? std::string(name) : std::string();
}

bool isRegularFileEntry(archive_entry* entry) {
    return archive_entry_filetype(entry) == AE_IFREG &&
           archive_entry_hardlink(entry) == nullptr &&
           archive_entry_symlink(entry) == nullptr;
}

bool isEncryptedEntry(archive_entry* entry) {
#if ARCHIVE_VERSION_NUMBER >= 3004000
    return archive_entry_is_encrypted(entry) != 0;
#else
    (void)entry;
    return false;
#endif
}

// The only part of an entry name that is ever used as a path. Taking the base
// name is what makes "../evil.exe" and "C:\\evil.exe" harmless: the result is
// a plain file name in the extraction folder. The numeric prefix the caller
// adds keeps two entries with the same base name apart.
std::string baseNameForDisk(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    std::string name =
        separator == std::string::npos ? path : path.substr(separator + 1);
    if (name.empty() || name == "." || name == "..") name = "entry";

    for (char& ch : name) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte < 32 || ch == '<' || ch == '>' || ch == ':' || ch == '"' ||
            ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*') {
            ch = '_';
        }
    }
    // Windows drops trailing dots and spaces from a name, which would let two
    // entries collide. Do it here so the name on disk is the name written.
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) {
        name.pop_back();
    }
    if (name.empty()) name = "entry";
    if (name.size() > 96) name.resize(96);
    return name;
}

#endif // FTORRENT_HAVE_LIBARCHIVE

} // namespace

bool QuarantineArchive::canInspect(const std::string& path) {
    return ArchiveInspector::isAvailable() &&
           ArchiveInspector::canListBeforeDownload(path);
}

QuarantineArchiveReport QuarantineArchive::inspect(
    const std::string& archivePath, const std::string& quarantineDir,
    const std::atomic<bool>* cancel) {
    QuarantineArchiveReport report;
    if (!canInspect(archivePath)) return report;

    report.inspected = true;
#ifndef FTORRENT_HAVE_LIBARCHIVE
    (void)quarantineDir;
    (void)cancel;
    report.message = "Archive support is not available in this build.";
    return report;
#else
    if (quarantineDir.empty()) {
        report.message = "The archive has no quarantine folder to be read in.";
        return report;
    }
    if (cancelled(cancel)) {
        report.message = "cancelled";
        return report;
    }

    ArchivePtr reader(archive_read_new());
    if (!reader) {
        report.message = "The archive reader could not be created.";
        return report;
    }
    std::string error;
    if (!openArchive(reader.get(), archivePath, error)) {
        if (looksEncrypted(error)) {
            report.passwordProtected = true;
            report.message =
                "The archive is password-protected, so its contents cannot "
                "be inspected or hashed.";
        } else {
            report.message = "The archive could not be opened: " + error;
        }
        return report;
    }

    const fs::path extractDir = fs::path(quarantineDir) / "extracted";
    bool extractDirReady = false;
    int extracted = 0;
    int entryIndex = 0;
    std::int64_t totalBytes = 0;
    bool stopped = false;

    archive_entry* entry = nullptr;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(reader.get(), &entry)) ==
           ARCHIVE_OK) {
        ++entryIndex;
        if (cancelled(cancel)) {
            error = "cancelled";
            stopped = true;
            break;
        }
        if (entryIndex > MAX_ENTRIES) {
            report.partial = true;
            break;
        }

        if (!isRegularFileEntry(entry)) {
            archive_read_data_skip(reader.get());
            continue;
        }

        const std::string name = entryName(entry);
        if (name.empty()) {
            archive_read_data_skip(reader.get());
            continue;
        }

        SecurityFile candidate;
        candidate.path = name;
        const la_int64_t declared = archive_entry_size(entry);
        const bool sizeKnown =
            archive_entry_size_is_set(entry) && declared >= 0;
        if (sizeKnown) candidate.size = declared;

        // A single encrypted entry is enough to stop: its payload cannot be
        // read without a password, and asking for one is not this app's job.
        if (isEncryptedEntry(entry)) {
            report.passwordProtected = true;
            stopped = true;
            break;
        }

        // The same predicate the file list and the badges use. Archives and
        // disk images are containers, not code, so they are not extracted.
        if (!SecurityAnalyzer::isRunnable(candidate)) {
            archive_read_data_skip(reader.get());
            continue;
        }

        QuarantineArchiveFile found;
        found.path = name;
        found.size = candidate.size;

        if (extracted >= MAX_EXTRACTED_FILES) {
            found.skipped = "the runnable-file extraction cap was reached";
            report.partial = true;
            report.files.push_back(std::move(found));
            archive_read_data_skip(reader.get());
            continue;
        }
        if (sizeKnown && candidate.size > MAX_EXTRACTED_BYTES) {
            found.skipped = "larger than the 64 MiB extraction cap";
            report.files.push_back(std::move(found));
            archive_read_data_skip(reader.get());
            continue;
        }
        if (totalBytes >= MAX_TOTAL_BYTES) {
            found.skipped = "the 256 MiB extraction cap was reached";
            report.partial = true;
            report.files.push_back(std::move(found));
            archive_read_data_skip(reader.get());
            continue;
        }

        if (!extractDirReady) {
            std::error_code ec;
            fs::create_directories(extractDir, ec);
            if (ec) {
                error = "could not create the extraction folder: " +
                        ec.message();
                stopped = true;
                break;
            }
            extractDirReady = true;
        }

        const std::string diskName =
            std::to_string(entryIndex) + "-" + baseNameForDisk(name);
        const fs::path target = extractDir / fs::path(diskName);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) {
            found.skipped = "could not be written in the quarantine folder";
            report.files.push_back(std::move(found));
            archive_read_data_skip(reader.get());
            continue;
        }

        FileHash::Sha256 hasher;
        std::array<char, 64 * 1024> buffer{};
        std::int64_t written = 0;
        bool overCap = false;
        bool readError = false;
        std::string readMessage;
        while (true) {
            const la_ssize_t got =
                archive_read_data(reader.get(), buffer.data(), buffer.size());
            if (got == 0) break;
            if (got < 0) {
                readError = true;
                readMessage =
                    archiveError(reader.get(), "the entry could not be read");
                break;
            }
            if (written + got > MAX_EXTRACTED_BYTES ||
                totalBytes + written + got > MAX_TOTAL_BYTES) {
                overCap = true;
                break;
            }
            out.write(buffer.data(), static_cast<std::streamsize>(got));
            if (!out) {
                readError = true;
                readMessage = "the entry could not be written";
                break;
            }
            hasher.update(
                reinterpret_cast<const unsigned char*>(buffer.data()),
                static_cast<size_t>(got));
            written += got;
        }
        out.close();

        if (overCap) {
            std::error_code ec;
            fs::remove(target, ec);
            found.skipped = "larger than the extraction cap";
            report.partial = true;
        } else if (readError) {
            std::error_code ec;
            fs::remove(target, ec);
            if (looksEncrypted(readMessage)) {
                report.passwordProtected = true;
                stopped = true;
                break;
            }
            found.skipped = "could not be read: " + readMessage;
            stopped = true;
        } else {
            found.diskPath = target.string();
            found.size = written;
            found.sha256 = hasher.finalHex();
            ++extracted;
            totalBytes += written;
        }
        report.files.push_back(std::move(found));

        if (stopped) break;
    }

    if (!stopped && status != ARCHIVE_EOF && error.empty()) {
        error = archiveError(reader.get(), "the archive ended early");
    }

    if (report.passwordProtected) {
        report.message =
            "The archive is password-protected, so its contents cannot be "
            "inspected or hashed.";
    } else if (error == "cancelled") {
        report.message = "cancelled";
    } else if (!error.empty() && report.files.empty()) {
        report.message = "The archive could not be read: " + error;
    } else if (report.files.empty()) {
        report.message =
            "The archive lists no executable, script or installer to hash.";
    } else if (extracted == 0) {
        report.message = "The archive lists runnable entries, but none could "
                         "be extracted safely.";
    } else {
        report.message = std::to_string(extracted) +
                         (extracted == 1 ? " executable file was extracted "
                                           "in quarantine and hashed."
                                         : " executable files were extracted "
                                           "in quarantine and hashed.");
    }
    if (report.partial) {
        report.message += " The extraction cap stopped the list early.";
    }

    if (!error.empty() && !report.passwordProtected &&
        error != "cancelled" && !report.files.empty()) {
        // The names read so far are still worth showing; the fact that the
        // walk stopped is part of the answer.
        report.partial = true;
        report.message += " The archive walk stopped early: " + error + ".";
    }

    // The files were written seconds ago. Apply the rule again and verify it:
    // this is the moment the promise is either true or the answer is a
    // failure, never a file that can run.
    if (extractDirReady) {
        std::string sealError;
        if (!Quarantine::denyExecution(quarantineDir, sealError)) {
            // A file that might run is worse than a digest nobody can use.
            // The bytes and their hashes go, and the answer says why.
            std::error_code ec;
            fs::remove_all(extractDir, ec);
            for (QuarantineArchiveFile& file : report.files) {
                file.diskPath.clear();
                file.sha256.clear();
                file.skipped =
                    "removed because quarantine could not deny execution";
            }
            report.partial = true;
            report.message =
                "The archive was read, but quarantine could not deny "
                "execution, so the extracted files were removed: " +
                sealError;
        }
    }
    return report;
#endif
}
