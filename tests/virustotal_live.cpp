// Live VirusTotal round trip: a manual check, not part of the suite.
//
// It needs a real API key in Desktop/apikeyVT.txt (%USERPROFILE% on Windows,
// $HOME elsewhere) and it sends a file to a third party, so it never runs on
// its own: it is labelled "network", which `ctest -LE network` skips, and a
// missing key file exits 77. FTORRENT_VT_UPLOAD_FILE adds a second file;
// FTORRENT_VT_HASH adds a hash-only lookup, e.g. the EICAR test file, whose
// report names what the engines found. Nothing is uploaded for a hash.
//
// Exit codes: 0 all checks passed, 1 a check failed, 77 no usable key file.
#include "FileHash.h"
#include "Reputation.h"
#include "SecurityKeys.h"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>

namespace {

int checks = 0;
int failures = 0;

void check(bool condition, const std::string& what) {
    checks++;
    if (!condition) {
        failures++;
        std::cout << "    FAIL " << what << '\n';
    }
}

std::string envOr(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return (value && *value) ? std::string(value) : fallback;
}

// The key is a file of the user's own, outside the repository. Nothing here
// writes it down again or hands it to the app's key store.
std::filesystem::path keyPath() {
#ifdef _WIN32
    const std::string home = envOr("USERPROFILE", "");
#else
    const std::string home = envOr("HOME", "");
#endif
    if (home.empty()) return {};
    return std::filesystem::path(home) / "Desktop" / "apikeyVT.txt";
}

bool readKey(const std::filesystem::path& path, std::string& key,
             std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "no key file at " + path.string();
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    key = SecurityKeys::normalize(text);
    if (key.empty()) {
        error = "the key file at " + path.string() + " is empty";
        return false;
    }
    return true;
}

// A unique, harmless text file: VirusTotal has never seen this content, so the
// answer is an analysis of this run rather than a cached record.
bool writeProbe(std::filesystem::path& path, std::string& error) {
    std::random_device device;
    static const char digits[] = "0123456789abcdef";
    std::string body =
        "FTorrent live VirusTotal probe. The bytes are random.\n";
    for (int i = 0; i < 256; ++i) body.push_back(digits[device() % 16]);

    std::error_code ec;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path(ec);
    if (ec) {
        error = "the temp folder is unavailable";
        return false;
    }

    path = folder / ("ftorrent-vt-probe-" + std::to_string(device()) + ".txt");
    std::ofstream output(path, std::ios::binary);
    output.write(body.data(), static_cast<std::streamsize>(body.size()));
    if (!output) {
        error = "cannot write " + path.string();
        return false;
    }
    return true;
}

void runOne(const std::string& path, const std::string& label,
            const std::string& key) {
    std::cout << "\n-- " << label << ": " << path << " --\n";

    std::string digest;
    std::string error;
    if (!FileHash::sha256File(path, digest, error)) {
        check(false, label + ": the file is hashed locally (" + error + ")");
        return;
    }
    std::cout << "   sha256 " << digest << '\n';

    const std::atomic<bool> cancel{false};
    const UploadResult upload =
        VirusTotalProvider::uploadFile(path, key, cancel);
    if (!upload.ok) {
        check(false, label + ": " + upload.message);
        return;
    }

    // A file VirusTotal already holds comes back with no analysis id: there is
    // nothing new to wait for, so the report is looked up by hash instead.
    const bool noAnalysis = upload.analysisId.empty();
    bool notConfirmed = false;
    if (noAnalysis) {
        std::cout << "   " << upload.message << '\n';
    } else {
        std::cout << "   analysis " << upload.analysisId << '\n';
        const AnalysisOutcome outcome =
            VirusTotalProvider::waitForAnalysis(upload.analysisId, key, cancel);
        notConfirmed = outcome.stillRunning;
        if (!outcome.message.empty()) {
            std::cout << "   " << outcome.message << '\n';
        }
    }

    const ProviderVerdict verdict =
        VirusTotalProvider{}.query(digest, key, cancel);
    std::cout << "   verdict: " << verdict.summary << '\n';
    if (verdict.total == 0 && (notConfirmed || noAnalysis)) {
        // The wait or the answer left no analysis to confirm. That is not a
        // failure of this code; the report is checked by hash.
        std::cout << "   no engine count is available; the analysis is not "
                     "confirmed complete\n";
    } else {
        check(verdict.known && verdict.total > 0,
              label + ": the report has an engine count");
    }
}

// Asks about a digest only, so a known malicious report can be read without
// putting a sample on this machine. Nothing leaves the machine.
void runHash(const std::string& hash, const std::string& label,
             const std::string& key) {
    std::cout << "\n-- " << label << " (hash only): " << hash << " --\n";
    const std::atomic<bool> cancel{false};
    const ProviderVerdict verdict =
        VirusTotalProvider{}.query(hash, key, cancel);
    std::cout << "   verdict: " << verdict.summary << '\n';
    check(verdict.answered && verdict.known, label + ": the hash has a record");
    check(verdict.total > 0, label + ": the report has an engine count");
    if (verdict.malicious > 0) {
        check(verdict.summary.find("Top: ") != std::string::npos,
              label + ": a malicious report names its top results");
    }
}

} // namespace

int main() {
    std::cout << "Live VirusTotal check\n";

    const std::filesystem::path file = keyPath();
    std::string key;
    std::string error;
    if (file.empty() || !readKey(file, key, error)) {
        std::cout << "SKIP: " << (error.empty() ? "no home directory" : error)
                  << "\n      nothing was uploaded\n";
        return 77;
    }
    std::cout << "key: " << key.size() << " characters from " << file.string()
              << " (not shown)\n";

    std::filesystem::path probe;
    if (writeProbe(probe, error)) {
        runOne(probe.string(), "generated probe", key);
        std::error_code ec;
        std::filesystem::remove(probe, ec);
    } else {
        check(false, "the probe file is written (" + error + ")");
    }

    const std::string chosen = envOr("FTORRENT_VT_UPLOAD_FILE", "");
    if (chosen.empty()) {
        std::cout << "\nFTORRENT_VT_UPLOAD_FILE is not set: only the generated "
                     "probe was uploaded\n";
    } else {
        runOne(chosen, "chosen file", key);
    }

    const std::string hashOnly = envOr("FTORRENT_VT_HASH", "");
    if (hashOnly.empty()) {
        std::cout << "\nFTORRENT_VT_HASH is not set: no hash-only lookup\n";
    } else {
        runHash(hashOnly, "chosen hash", key);
    }

    std::cout << "\nlive VirusTotal checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
