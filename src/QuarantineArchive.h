#ifndef QUARANTINEARCHIVE_H
#define QUARANTINEARCHIVE_H

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief What a quarantined archive holds, once there is one on disk.
 *
 * The pre-download check answers "what names does this archive's index show"
 * before anything is downloaded. This module answers the next question, and
 * only once the user has asked for the file: the archive is already in the
 * quarantine folder, so its runnable entries (and opaque data files that sit
 * beside them, such as an installer's .bin payload) can be read out and
 * hashed, and each digest can then be asked about.
 *
 * Nothing extracted here is ever run. Every file is written inside the
 * quarantine folder, whose no-execute rule is inherited by new files (and is
 * applied again, and verified, before this function returns). Entry names are
 * never used as paths: a name like "../../evil.exe" becomes a file called
 * "N-evil.exe" in the extraction folder, or is skipped entirely.
 *
 * The cap exists to keep a hostile archive from turning one click into an
 * unbounded decompression: at most a handful of entries (runnable entries and
 * accompanying opaque data share the same cap), each at most 64 MiB, 256 MiB
 * in total. A report that stopped at a cap says so.
 */
struct QuarantineArchiveFile {
    std::string path;     // Name inside the archive, as stored (display only)
    std::string diskPath; // Where it was written, empty when nothing was
    std::int64_t size = 0;
    std::string sha256; // Digest of the extracted bytes, empty when skipped
    // Why this entry was not extracted. Empty when it was. A skipped entry is
    // still listed, because its name is what the user needs to know about.
    std::string skipped;
};

struct QuarantineArchiveReport {
    // True when the file was a RAR/ZIP this build can read. False means the
    // file is not an archive, or this build has no archive reader.
    bool inspected = false;
    bool passwordProtected = false;
    // The entry cap or the size cap stopped the walk; the list is short.
    bool partial = false;
    // Ready to display. Never says the archive or its contents are harmless.
    std::string message;
    // Every hashable entry that was seen, extracted or not: runnable entries
    // and, when the archive holds a runnable entry, its opaque data files.
    std::vector<QuarantineArchiveFile> files;
};

namespace QuarantineArchive {

// True for the formats this build can open here. It is the same rule the
// pre-download check uses, so the two surfaces cannot disagree about which
// archives are understood.
bool canInspect(const std::string& path);

/**
 * @brief Lists a RAR/ZIP on disk, extracts its runnable entries and their
 *        accompanying opaque data into '<quarantineDir>/extracted' and hashes
 *        each one as it is written.
 *
 * Opacity alone is not a reason to unpack: an archive with nothing runnable
 * reports that it has no executable, script or installer to hash. The archive
 * itself is never executed and no entry can escape the folder: the writer only
 * ever uses a sanitised base name. A password-protected entry (or encrypted
 * headers) stops the walk and sets passwordProtected; the user has to be told,
 * and no password is guessed or asked for.
 */
// Reads the archive in this process. It is the helper's own entry point and
// what the tests exercise; the application calls inspect() below, which runs
// this inside the sandbox so a parser bug cannot take the window down.
QuarantineArchiveReport
inspectInProcess(const std::string& archivePath,
                 const std::string& quarantineDir,
                 const std::atomic<bool>* cancelled = nullptr);

/**
 * @brief Inspects a quarantined archive in a helper process.
 *
 * Same report as inspectInProcess(), read out of a throwaway process: the
 * archive is the one file whose contents are unknown by definition, and
 * libarchive should not be parsing it inside the window's own process. See
 * ArchiveSandbox for the split and for what the isolation covers.
 */
QuarantineArchiveReport inspect(const std::string& archivePath,
                                const std::string& quarantineDir,
                                const std::atomic<bool>* cancelled = nullptr);

} // namespace QuarantineArchive

#endif // QUARANTINEARCHIVE_H
