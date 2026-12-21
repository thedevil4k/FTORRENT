#ifndef REPUTATION_H
#define REPUTATION_H

#include "SecurityTypes.h"

#include <atomic>
#include <string>

/**
 * @brief One external reputation service, queried by hash only.
 *
 * Providers never receive a file, a name or a BitTorrent infohash: only the
 * 64 lowercase hex characters of a whole-file SHA-256. Nothing is uploaded and
 * nothing is queried unless the user asked for it.
 */
class ReputationProvider {
public:
    virtual ~ReputationProvider() = default;

    virtual std::string name() const = 0;

    // True when the provider cannot answer without an API key.
    virtual bool requiresKey() const = 0;

    // Looks one hash up. Never throws and never blocks for longer than the
    // HTTP timeout. 'cancel' is polled while the request runs.
    virtual ProviderVerdict query(const std::string& sha256,
                                  const std::string& apiKey,
                                  const std::atomic<bool>& cancel) const = 0;
};

/**
 * @brief The answer to an explicit "upload this file to VirusTotal" action.
 *
 * A hash lookup and a file upload are different promises. The first sends 64
 * characters; the second sends the bytes themselves. Nothing here runs on its
 * own, and the message never claims the file is clean.
 */
struct UploadResult {
    bool ok = false;
    std::string message; // Ready to display
    // VirusTotal's analysis id, when the answer carries one. The dialog polls
    // it until the report is ready; empty means there is nothing to poll.
    std::string analysisId;
};

/** @brief What a /api/v3/analyses/<id> answer says about the analysis. */
enum class AnalysisStatus { Unreadable, Queued, InProgress, Completed, Failed };

/** @brief The end of a bounded wait for a VirusTotal analysis. */
struct AnalysisOutcome {
    bool completed = false;    // The report can be read now.
    bool stillRunning = false; // Not seen complete within the budget.
    std::string message;       // Ready to show when completed is false.
};

/** @brief True for exactly 64 hexadecimal characters. */
bool isSha256Hex(const std::string& text);

/** @brief Lowercases a hash this app produced. */
std::string normalizeSha256(const std::string& text);

class VirusTotalProvider : public ReputationProvider {
public:
    std::string name() const override { return "VirusTotal"; }
    bool requiresKey() const override { return true; }

    ProviderVerdict query(const std::string& sha256, const std::string& apiKey,
                          const std::atomic<bool>& cancel) const override;

    // Parses a /api/v3/files/<hash> body. Public so the parsing can be tested
    // against canned answers without touching the network.
    static ProviderVerdict parseReport(const std::string& body);

    // https://www.virustotal.com/gui/file/<hash>, empty for a bad hash.
    static std::string reportPageUrl(const std::string& sha256);

    // VirusTotal's direct upload endpoint takes files up to 32 MiB. Larger
    // files are not refused any more: they go through its upload-URL flow,
    // which asks the API where to post the bytes and then posts them there.
    // The constant is the boundary between the two paths, not a cap.
    static constexpr std::int64_t kMaxUploadBytes = 32 * 1024 * 1024;

    // The largest file this build will upload at all. VirusTotal itself warns
    // that files over 650 MB are bundles whose inner files are the useful
    // thing to submit, so the flow stops there rather than pushing a DVD image
    // through it. Named because it protects a transfer, not a preference.
    static constexpr std::int64_t kLargestUploadBytes = 650LL * 1024 * 1024;

    // Sends a file to VirusTotal for analysis. Only ever called because the
    // user pressed the upload button or confirmed the automatic-upload
    // checkbox: the file itself leaves the machine, so the permission is
    // explicit and never inferred.
    static UploadResult uploadFile(const std::string& path,
                                   const std::string& apiKey,
                                   const std::atomic<bool>& cancel);

    // Turns an HTTP answer to the upload into a result, so the parsing can be
    // tested against canned bodies without touching the network.
    static UploadResult parseUploadAnswer(long httpStatus,
                                          const std::string& body);

    // Reads data from an /api/v3/files/upload_url answer. Returns false and
    // fills 'reason' when the answer carries no usable URL, including the case
    // where the URL is not an HTTPS VirusTotal host: that URL is where the
    // user's file would be posted, so it is checked rather than trusted.
    static bool parseUploadUrlAnswer(long httpStatus, const std::string& body,
                                     std::string& url, std::string& reason);

    // Reads data.attributes.status from a /api/v3/analyses/<id> answer.
    static AnalysisStatus parseAnalysisStatus(const std::string& body);

    // https://www.virustotal.com/api/v3/analyses/<id>, empty for a bad id.
    static std::string analysisUrl(const std::string& analysisId);

    // Waits, in a bounded loop, for VirusTotal to finish the analysis of a file
    // this app just uploaded. Four samples, one every 25 s: the free API allows
    // four requests a minute, so the samples plus the report lookup that
    // follows stay inside it. The four waits alone are 100 s.
    static AnalysisOutcome waitForAnalysis(const std::string& analysisId,
                                           const std::string& apiKey,
                                           const std::atomic<bool>& cancel);
    static constexpr int kAnalysisPollSeconds = 25;
    static constexpr int kAnalysisPollAttempts = 4;
};

class MalwareBazaarProvider : public ReputationProvider {
public:
    std::string name() const override { return "MalwareBazaar"; }
    // abuse.ch requires an Auth-Key on every query; without one the API answers
    // HTTP 401. That was found by asking it, not by reading its documentation.
    bool requiresKey() const override { return true; }

    ProviderVerdict query(const std::string& sha256, const std::string& apiKey,
                          const std::atomic<bool>& cancel) const override;

    // Parses a get_info answer (query_status ok / hash_not_found / ...).
    static ProviderVerdict parseReport(const std::string& body);
};

#endif // REPUTATION_H
