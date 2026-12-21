// Authenticode signatures, read without running the file.
//
// The product promise is narrow and this suite pins exactly it: the check
// reads a signature from disk, never executes the file, and never turns a
// question about a file into a network request. What it reports is a statement
// about the signature ("signed by X, and it matches this file"), never a
// verdict about the program.
//
// The fixtures are the operating system's own binaries, so the test needs no
// downloaded sample and cannot rot: on Windows every DLL in System32 is signed
// by Microsoft, and one of them also proves that a self-made file is Unsigned.
#include "Authenticode.h"
#include "test_support.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

namespace fs = std::filesystem;

// Writes a small file with no signature at all.
fs::path writeUnsignedFile(const fs::path& root) {
    std::error_code ec;
    fs::create_directories(root, ec);
    const fs::path path = root / "unsigned.bin";
    std::ofstream out(path, std::ios::binary);
    out << "this file has no signature";
    return path;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("authenticode");

    std::error_code ec;
    const fs::path root =
        fs::temp_directory_path() / "ftorrent-authenticode-test";
    fs::remove_all(root, ec);

    testsupport::section(
        "what the check says about a missing or unsigned file");
    {
        Authenticode::Result missing =
            Authenticode::inspect((root / "does-not-exist.exe").string());
        testsupport::ok(missing.state == Authenticode::State::Missing,
                        "a file that is not there is reported as Missing");
        testsupport::ok(!missing.summary.empty(),
                        "a missing file still explains itself");

        const fs::path unsignedPath = writeUnsignedFile(root);
        Authenticode::Result plain =
            Authenticode::inspect(unsignedPath.string());
#ifdef _WIN32
        testsupport::ok(plain.state == Authenticode::State::Unsigned,
                        "a file with no signature is Unsigned, not Trusted");
        testsupport::ok(
            Authenticode::describe(plain).find("not evidence") !=
                std::string::npos,
            "an unsigned file says that being unsigned proves nothing");
#else
        // The same file on a platform with no Authenticode: the honest answer
        // is Unsupported, not "unsigned", because this build cannot tell.
        testsupport::ok(
            plain.state == Authenticode::State::Unsupported,
            "an unsigned file on a platform without Authenticode is "
            "Unsupported, not Unsigned");
        testsupport::ok(
            Authenticode::describe(plain).find("cannot read") !=
                std::string::npos,
            "the unsupported answer says the platform cannot read one");
#endif

        // The empty path must not be mistaken for a file called "". It is the
        // shape a caller passes when it has no quarantine file yet.
        testsupport::ok(Authenticode::inspect("").state ==
                            Authenticode::State::Missing,
                        "an empty path is Missing rather than a crash");
    }

    testsupport::section("the platform answer");
    {
#ifdef _WIN32
        testsupport::ok(Authenticode::isSupported(),
                        "Windows reports Authenticode as supported");

        // A real signed binary that ships with the OS. If this machine's
        // certificates are healthy it is Trusted; what matters for the test is
        // that it is neither Unsigned nor Unknown, because the file does carry
        // a signature.
        const fs::path system32 = "C:\\Windows\\System32";
        const char* candidates[] = {"kernel32.dll", "advapi32.dll",
                                    "shell32.dll"};
        bool inspected = false;
        for (const char* name : candidates) {
            const fs::path path = system32 / name;
            if (!fs::is_regular_file(path, ec)) continue;
            const Authenticode::Result signedFile =
                Authenticode::inspect(path.string());
            inspected = true;
            std::printf("    %s -> %s\n", name,
                        Authenticode::describe(signedFile).c_str());
            testsupport::ok(signedFile.state != Authenticode::State::Unsigned,
                            "an OS binary is recognised as carrying a "
                            "signature");
            testsupport::ok(signedFile.state != Authenticode::State::Unknown,
                            "the OS binary's signature could be checked");
            if (signedFile.state == Authenticode::State::Trusted) {
                testsupport::ok(!signedFile.signer.empty(),
                                "a trusted signature names its signer");
            }
            break;
        }
        testsupport::ok(inspected,
                        "a signed system binary was available to inspect");
#else
        testsupport::ok(!Authenticode::isSupported(),
                        "this platform reports Authenticode as unsupported");
        const fs::path unsignedPath = writeUnsignedFile(root);
        testsupport::ok(Authenticode::inspect(unsignedPath.string()).state ==
                            Authenticode::State::Unsupported,
                        "on this platform every path answers Unsupported");
#endif
    }

    testsupport::section("the wording never calls a file safe");
    {
        Authenticode::Result trusted;
        trusted.state = Authenticode::State::Trusted;
        trusted.signer = "Example Publisher";
        const std::string text = Authenticode::describe(trusted);
        testsupport::ok(text.find("Example Publisher") != std::string::npos,
                        "the signer is named in the sentence");
        testsupport::ok(text.find("safe") == std::string::npos,
                        "a trusted signature never says the file is safe");

        Authenticode::Result bad;
        bad.state = Authenticode::State::BadSignature;
        testsupport::ok(Authenticode::describe(bad).find("modified") !=
                            std::string::npos,
                        "a broken signature says the file was modified");
    }

    fs::remove_all(root, ec);
    testsupport::removeScratchConfig("authenticode");
    return testsupport::report("authenticode");
}
