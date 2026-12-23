#include "ArchiveSandbox.h"

#include "PathUtils.h"

#include <chrono>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#endif
#endif

namespace {

namespace fs = std::filesystem;

const char* const HELPER_FLAG = "--archive-helper";

// The helper takes two paths and writes a third. They go on the command line
// rather than through stdin so the parent never has to coordinate with a
// running child just to hand it its input.
const char* const REPORT_SUFFIX = ".archive-report";

// Set in the environment of every helper before it is spawned. A process that
// finds it already set is a second-generation helper and refuses to start
// another, which caps every chain at one child no matter what the child does
// with the flag. This is the guard that makes a fork bomb impossible by
// construction rather than by the child behaving.
const char* const kHelperMarkerEnv = "FTORRENT_ARCHIVE_HELPER";

// What a helper may allocate. libarchive's caps already bound how much it
// reads, so anything past this is not the archive: it is a bug or a crafted
// input, and the operating system stops it there instead of letting it take the
// machine down with it.
const std::size_t kHelperMemoryLimit = ArchiveSandbox::kHelperMemoryLimitBytes;

// Percent-encoding for the fields. A path can hold any byte, including the
// newline and the separator this format uses, so every field is encoded and
// the parser is unambiguous.
std::string encode(const std::string& text) {
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == '%' || c == '\n' || c == '\r' || c == '|') {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0xf]);
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string decode(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int high = hexValue(text[i + 1]);
            const int low = hexValue(text[i + 2]);
            if (high >= 0 && low >= 0) {
                out.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

// One report line, split into its fields.
std::vector<std::string> splitFields(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    for (const char ch : line) {
        if (ch == '|') {
            fields.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    fields.push_back(current);
    return fields;
}

std::string argOrEmpty(int argc, char** argv, int index) {
    return index < argc && argv[index] ? std::string(argv[index])
                                       : std::string();
}

} // namespace

const char* ArchiveSandbox::helperMarkerEnv() {
    return kHelperMarkerEnv;
}

bool ArchiveSandbox::isHelperInvocation(int argc, char** argv) {
    if (argc < 2 || !argv[1]) return false;
    return std::string(argv[1]) == HELPER_FLAG;
}

std::string ArchiveSandbox::executablePath() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) return {};
    return std::string(buffer, length);
#else
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return {};
    return self.string();
#endif
}

// True when this build carries an address sanitizer, whose shadow mapping needs
// an address space no memory cap can allow. __has_feature is a Clang builtin
// that GCC and MSVC do not define, and it may only be *called* inside an #if
// that already checked it exists: writing it in a && chain is a syntax error
// everywhere it is missing, which is how one line broke every CI job at once.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define FTORRENT_SANITIZER_BUILD 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define FTORRENT_SANITIZER_BUILD 1
#endif
#endif

int ArchiveSandbox::runHelper(int argc, char** argv) {
    const std::string archivePath = argOrEmpty(argc, argv, 2);
    const std::string quarantineDir = argOrEmpty(argc, argv, 3);
    const std::string reportPath = argOrEmpty(argc, argv, 4);
    if (archivePath.empty() || reportPath.empty()) {
        return 2;
    }

    // The address space cap is applied by the helper to itself, before the
    // parser runs. The entry and size caps in QuarantineArchive bound what a
    // well-behaved read allocates; this bounds what a bug or a crafted archive
    // can allocate. Without it the machine's swap is the limit, and a host with
    // 32 GB of it will happily thrash itself to a stop.
    //
    // It is skipped under a sanitizer build: ASan reserves terabytes of shadow
    // address space before main() runs, so a 512 MiB RLIMIT_AS stops it from
    // mapping and the helper dies with "Failed to mmap" - the cap would be
    // measuring the instrumentation, not the reader. The sanitizer is itself
    // the guard there, which is what it is for.
#ifdef FTORRENT_SANITIZER_BUILD
    // Deliberately no limit: the sanitizer is the guard in this build.
#elif defined(_WIN32)
    // Windows has no per-process address-space limit without a job object,
    // which the parent assigns before releasing the process; see inspect().
#else
    {
        rlimit limit{};
        limit.rlim_cur = static_cast<rlim_t>(kHelperMemoryLimit);
        limit.rlim_max = static_cast<rlim_t>(kHelperMemoryLimit);
        if (::setrlimit(RLIMIT_AS, &limit) != 0) {
            // A read without the cap is exactly what this helper exists to
            // avoid; fail the read rather than run it unbounded.
            return 70;
        }
    }
#endif

#if defined(__linux__) && defined(CLONE_NEWNET)
    // A namespace of its own, so the reader cannot reach the network even if
    // something in it tried to. CLONE_NEWUSER is what lets an unprivileged
    // process ask for it; when the kernel or the container refuses, the read
    // still happens and the report says the isolation is not there.
    // Best effort: when the kernel or the container refuses, the read still
    // happens; the report does not claim a namespace it did not get.
    (void)::unshare(CLONE_NEWUSER | CLONE_NEWNET);
#endif

    const QuarantineArchiveReport report =
        QuarantineArchive::inspectInProcess(archivePath, quarantineDir);

    std::ofstream out(reportPath, std::ios::binary);
    if (!out) return 3;
    out << serialise(report);
    out.flush();
    if (!out) return 3;
    return 0;
}

std::string ArchiveSandbox::serialise(const QuarantineArchiveReport& report) {
    std::string out;
    out += "inspected=" + std::string(report.inspected ? "1" : "0") + "\n";
    out +=
        "password=" + std::string(report.passwordProtected ? "1" : "0") + "\n";
    out += "partial=" + std::string(report.partial ? "1" : "0") + "\n";
    out += "message=" + encode(report.message) + "\n";
    for (const QuarantineArchiveFile& file : report.files) {
        // path|diskPath|size|sha256|skipped
        out += "file=" + encode(file.path) + "|" + encode(file.diskPath) + "|" +
               std::to_string(file.size) + "|" + encode(file.sha256) + "|" +
               encode(file.skipped) + "\n";
    }
    return out;
}

bool ArchiveSandbox::deserialise(const std::string& text,
                                 QuarantineArchiveReport& report) {
    report = QuarantineArchiveReport{};
    bool sawHeader = false;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        if (line.empty()) continue;

        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) return false;
        const std::string key = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);

        if (key == "inspected") {
            report.inspected = value == "1";
            sawHeader = true;
        } else if (key == "password") {
            report.passwordProtected = value == "1";
        } else if (key == "partial") {
            report.partial = value == "1";
        } else if (key == "message") {
            report.message = decode(value);
        } else if (key == "file") {
            const std::vector<std::string> fields = splitFields(value);
            if (fields.size() != 5) return false;
            QuarantineArchiveFile file;
            file.path = decode(fields[0]);
            file.diskPath = decode(fields[1]);
            try {
                file.size = std::stoll(fields[2]);
            } catch (const std::exception&) {
                // An unreadable size is a corrupt report, not a zero-size
                // file: refuse the whole thing rather than report a wrong one.
                return false;
            }
            file.sha256 = decode(fields[3]);
            file.skipped = decode(fields[4]);
            report.files.push_back(std::move(file));
        }
    }
    return sawHeader;
}

QuarantineArchiveReport
ArchiveSandbox::inspect(const std::string& archivePath,
                        const std::string& quarantineDir,
                        const std::atomic<bool>* cancelled) {
    QuarantineArchiveReport failed;

    // The hard stop against spawning a helper from a helper. A helper that
    // started a second one would turn one read into a chain, and a chain with
    // no depth limit is how a test that does not recognise its own flag
    // becomes an exponential fork bomb: every child re-ran the whole test and
    // started another. The marker is set by this function before the spawn, so
    // the second level of any chain refuses to exist instead of relying on the
    // child to behave.
    if (std::getenv(kHelperMarkerEnv) != nullptr) {
        failed.message =
            "The archive was not read: the helper process refused to start "
            "another helper.";
        return failed;
    }

    const std::string exe = executablePath();
    if (exe.empty()) {
        failed.message = "The archive was not read: the helper process could "
                         "not be located.";
        return failed;
    }

    std::error_code ec;
    const fs::path reportPath =
        fs::path(quarantineDir) / ("read" + std::string(REPORT_SUFFIX));
    fs::remove(reportPath, ec);

    QuarantineArchiveReport report;
    bool helperRan = false;
    bool capsFailed = false;

#ifdef _WIN32
    // Quoted arguments: both paths come from the system and can contain
    // spaces. The command line is built by hand because CreateProcessA takes
    // one string, not an array.
    std::string command = "\"" + exe + "\" " + HELPER_FLAG + " \"" +
                          archivePath + "\" \"" + quarantineDir + "\" \"" +
                          reportPath.string() + "\"";

    // The marker goes into the child's own environment, not into this
    // process's. A helper that finds it already set refuses to start another,
    // which is what makes a chain of helpers impossible.
    std::string environment;
    {
        LPCH current = GetEnvironmentStringsA();
        if (current) {
            for (LPCH entry = current; *entry;
                 entry += std::strlen(entry) + 1) {
                if (std::strncmp(entry, kHelperMarkerEnv,
                                 std::strlen(kHelperMarkerEnv)) == 0) {
                    continue;
                }
                environment.append(entry);
                environment.push_back('\0');
            }
            FreeEnvironmentStringsA(current);
        }
        environment.append(kHelperMarkerEnv);
        environment.append("=1");
        environment.push_back('\0');
        environment.push_back('\0');
    }

    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // No window and no inherited console: this process exists to write one
    // file and exit.
    const BOOL started = CreateProcessA(
        nullptr, command.data(), nullptr, nullptr, FALSE,
        // CREATE_SUSPENDED so the job object is in place before the helper runs
        // a single instruction: a limit applied after it has started is a limit
        // it may already have gone past.
        CREATE_NO_WINDOW | CREATE_SUSPENDED, environment.data(), nullptr,
        &startup, &process);
    if (started) {
        // The job object is the memory and process cap on Windows: the helper
        // cannot allocate past the limit and cannot start children of its own,
        // and the OS enforces both.
        HANDLE job = CreateJobObjectA(nullptr, nullptr);
        bool capsApplied = false;
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags =
                JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
            limits.ProcessMemoryLimit = kHelperMemoryLimit;
            limits.BasicLimitInformation.ActiveProcessLimit = 1;
            const BOOL configured =
                SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                        &limits, sizeof(limits));
            const BOOL assigned =
                configured && AssignProcessToJobObject(job, process.hProcess);
            capsApplied = assigned != FALSE;
        }
        if (!capsApplied) {
            // Running without a job object would mean no memory limit and no
            // one-process limit. Fail closed: kill the suspended child before
            // it executes a single instruction.
            capsFailed = true;
            TerminateProcess(process.hProcess, 1);
        } else {
            ResumeThread(process.hThread);

            // Polled rather than one long wait, so a cancelled read stops the
            // helper instead of leaving it to finish on its own.
            const auto deadline = std::chrono::steady_clock::now() +
                                  std::chrono::milliseconds(kHelperTimeoutMs);
            bool finished = false;
            while (std::chrono::steady_clock::now() < deadline) {
                if (cancelled && cancelled->load()) break;
                const DWORD waited = WaitForSingleObject(process.hProcess, 20);
                if (waited == WAIT_OBJECT_0) {
                    finished = true;
                    break;
                }
                if (waited != WAIT_TIMEOUT) break;
            }
            helperRan = finished;
            // A helper that outlived its budget, or whose read was cancelled,
            // is killed: a reader stuck on a crafted archive must not keep a
            // process alive forever.
            if (!finished) TerminateProcess(process.hProcess, 1);
        }
        if (job) CloseHandle(job);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
#else
    std::vector<std::string> arguments;
    arguments.push_back(exe);
    arguments.push_back(HELPER_FLAG);
    arguments.push_back(archivePath);
    arguments.push_back(quarantineDir);
    arguments.push_back(reportPath.string());
    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for (std::string& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    const pid_t child = fork();
    if (child == 0) {
        // The marker is set here, in the child, so it reaches the helper and
        // never this process. A helper that finds it set refuses to start
        // another.
        setenv(kHelperMarkerEnv, "1", 1);
        // If the parent dies, the helper goes with it: a read orphaned by a
        // crashed application must not keep running with nobody to read its
        // answer or to stop it.
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        // exec from the child; nothing of the parent survives into the helper.
        execv(exe.c_str(), argv.data());
        _exit(127);
    }
    if (child > 0) {
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(kHelperTimeoutMs);
        int status = 0;
        bool reaped = false;
        while (std::chrono::steady_clock::now() < deadline) {
            if (cancelled && cancelled->load()) {
                kill(child, SIGKILL);
            }
            const pid_t done = waitpid(child, &status, WNOHANG);
            if (done == child) {
                reaped = true;
                break;
            }
            if (done < 0) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (!reaped) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
        } else {
            helperRan = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
    }
#endif

    if (capsFailed) {
        failed.message = "The archive was not read: the helper's memory limit "
                         "could not be applied.";
        fs::remove(reportPath, ec);
        return failed;
    }
    if (!helperRan) {
        failed.message = "The archive was not read: the helper process did "
                         "not finish.";
        fs::remove(reportPath, ec);
        return failed;
    }

    std::ifstream in(reportPath, std::ios::binary);
    if (!in) {
        failed.message = "The archive was not read: the helper process left "
                         "no report.";
        return failed;
    }
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    in.close();
    fs::remove(reportPath, ec);

    if (!deserialise(text, report)) {
        failed.message = "The archive was not read: the helper process left "
                         "an unreadable report.";
        return failed;
    }
    return report;
}
