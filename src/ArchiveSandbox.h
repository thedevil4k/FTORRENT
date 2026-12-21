#ifndef ARCHIVESANDBOX_H
#define ARCHIVESANDBOX_H

#include "QuarantineArchive.h"

#include <atomic>
#include <cstddef>
#include <string>

/**
 * @brief Reads an archive in a separate, throwaway process.
 *
 * libarchive is a C parser fed by whoever made the archive, and the contents of
 * a quarantined archive are by definition unknown until it has been read. Until
 * this module existed, that parse ran in the UI process with the user's full
 * rights: a memory-safety bug in the reader was a bug in FTorrent itself.
 *
 * Now the read happens in a helper process that this class starts and reaps.
 * The helper is the same binary with a flag, so there is one build and one
 * parser, and the parent only ever sees the report the helper wrote. A crash in
 * the helper costs a report, not the application.
 *
 * The helper also drops the network where the platform allows it: on Linux the
 * child enters a network namespace of its own (user + net), so it keeps no
 * socket to the outside even if the reader were convinced to open one. Where
 * that is not possible, `networkIsolated` in the report says so plainly rather
 * than the claim being made anyway.
 *
 * The report travels through a file the parent names, not through a pipe: one
 * small file inside the quarantine folder is the same code on both platforms,
 * and it cannot deadlock on a full pipe while the child is still writing.
 */
class ArchiveSandbox {
public:
    // True when this process was started as the archive helper. main() checks
    // it before anything else, including the single-instance lock: the helper
    // must not become a second instance of the application.
    static bool isHelperInvocation(int argc, char** argv);

    // Runs the helper and returns the process exit code. Writes the report to
    // the path named on the command line. Never returns to the caller in
    // normal use: main() returns this value.
    static int runHelper(int argc, char** argv);

    /**
     * @brief Inspects 'archivePath' in a helper process.
     *
     * The report is the same structure the in-process reader produces, so the
     * two paths cannot disagree about what an archive holds. When the helper
     * cannot be started or dies without writing a report, the returned report
     * has inspected=false and a message saying the archive was not read.
     */
    static QuarantineArchiveReport
    inspect(const std::string& archivePath, const std::string& quarantineDir,
            const std::atomic<bool>* cancelled = nullptr);

    // The path of this executable, so the helper is the same build. Empty when
    // it cannot be determined, which makes inspect() report a failure rather
    // than falling back to reading the archive in this process.
    static std::string executablePath();

    // How long the helper may take before it is killed and its report
    // discarded. A read of a quarantined archive is bounded by the entry and
    // size caps; this is the outer guard against a reader that never returns.
    static constexpr int kHelperTimeoutMs = 120000;

    // What a helper may allocate. The archive caps bound how much a
    // well-behaved read touches; this bounds what a bug or a crafted archive
    // can. Enforced by the helper on itself (RLIMIT_AS) and, on Windows, by a
    // job object, so the machine's swap is never the limit.
    static constexpr std::size_t kHelperMemoryLimitBytes = 512u * 1024u * 1024u;

    // Set in a helper's environment before it starts. A process that finds it
    // already set is a second-generation helper and refuses to start another,
    // which caps every chain at one child no matter what the child does with
    // its arguments. Exposed so a test can refuse to run at all inside one.
    static const char* helperMarkerEnv();

    // Serialisation, exposed so a test can check the round trip without
    // starting a process.
    static std::string serialise(const QuarantineArchiveReport& report);
    static bool deserialise(const std::string& text,
                            QuarantineArchiveReport& report);
};

#endif // ARCHIVESANDBOX_H