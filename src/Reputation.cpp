#include "Reputation.h"
#include "HttpClient.h"
#include "Version.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

const std::string USER_AGENT = Version::httpUserAgent();

const char* const VIRUSTOTAL_FILE_API =
    "https://www.virustotal.com/api/v3/files/";
const char* const MALWAREBAZAAR_API = "https://mb-api.abuse.ch/api/v1/";
const char* const VIRUSTOTAL_FILES_API =
    "https://www.virustotal.com/api/v3/files";
const char* const VIRUSTOTAL_ANALYSIS_API =
    "https://www.virustotal.com/api/v3/analyses/";
// Asks VirusTotal where to send a file that is too big for the direct upload.
// The answer is a one-time URL on VirusTotal's own host; the file is posted
// there, not to the API endpoint.
const char* const VIRUSTOTAL_UPLOAD_URL_API =
    "https://www.virustotal.com/api/v3/files/upload_url";

// A 32 MiB upload over a slow link needs more than a lookup's 15 seconds.
// Named because it protects the transfer, not because it is a preference.
const int UPLOAD_TIMEOUT_SECONDS = 180;

// The engines whose names most users recognise, in the order they are
// preferred when a report is reduced to three results. VirusTotal returns its
// engines in no particular order, so without a fixed order the same report
// could name different engines on every run.
const char* const MAJOR_ENGINES[] = {
    "Microsoft", "Kaspersky", "ESET",   "BitDefender", "Avast",    "AVG",
    "Sophos",    "Fortinet",  "Dr.Web", "McAfee",      "Symantec",
};

int engineRank(const std::string& engine) {
    const int count =
        static_cast<int>(sizeof(MAJOR_ENGINES) / sizeof(MAJOR_ENGINES[0]));
    for (int i = 0; i < count; ++i) {
        if (engine == MAJOR_ENGINES[i]) return i;
    }
    return 1000;
}

// A tag or a signature is remote text. Control characters would let it break a
// label in two, so they are dropped before the string is ever shown.
std::string oneLine(const std::string& text, std::size_t maxLength = 120) {
    std::string out;
    out.reserve(std::min(text.size(), maxLength));
    for (char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte == 0x7f) {
            out.push_back(' ');
            continue;
        }
        out.push_back(ch);
        if (out.size() >= maxLength) break;
    }
    return out;
}

// ---------------------------------------------------------------------------
// A deliberately small JSON reader.
//
// Only what these two answers need: objects, arrays, strings, numbers, booleans
// and null. It is recursive but capped in depth, never trusts a length, and
// returns false on anything malformed, so a provider answering with garbage
// produces an error instead of a fabricated verdict.
// ---------------------------------------------------------------------------

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };

    // A member owns its value through a pointer: a std::pair<std::string, Json>
    // would need Json to be complete while Json is still being defined, which
    // GCC tolerates and Clang does not.
    struct Member {
        std::string key;
        std::unique_ptr<Json> value;
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<Member> members;

    const Json* member(const char* key) const {
        for (const Member& entry : members) {
            if (entry.key == key) return entry.value.get();
        }
        return nullptr;
    }

    double numberOr(double fallback) const {
        return type == Type::Number ? number : fallback;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& text)
        : m_text(text) {}

    bool parse(Json& out) {
        skipSpace();
        if (!value(out, 0)) return false;
        skipSpace();
        return m_pos == m_text.size();
    }

private:
    static const int MAX_DEPTH = 64;

    void skipSpace() {
        while (m_pos < m_text.size()) {
            const char ch = m_text[m_pos];
            if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r') break;
            ++m_pos;
        }
    }

    bool literal(const char* word) {
        const std::size_t length = std::char_traits<char>::length(word);
        if (m_text.compare(m_pos, length, word) != 0) return false;
        m_pos += length;
        return true;
    }

    bool value(Json& out, int depth) {
        if (depth > MAX_DEPTH || m_pos >= m_text.size()) return false;
        skipSpace();
        if (m_pos >= m_text.size()) return false;

        const char ch = m_text[m_pos];
        switch (ch) {
            case '{':
                return object(out, depth);
            case '[':
                return array(out, depth);
            case '"':
                out.type = Json::Type::String;
                return string(out.text);
            case 't':
                if (!literal("true")) return false;
                out.type = Json::Type::Bool;
                out.boolean = true;
                return true;
            case 'f':
                if (!literal("false")) return false;
                out.type = Json::Type::Bool;
                out.boolean = false;
                return true;
            case 'n':
                if (!literal("null")) return false;
                out.type = Json::Type::Null;
                return true;
            default:
                return number(out);
        }
    }

    bool object(Json& out, int depth) {
        out.type = Json::Type::Object;
        ++m_pos; // '{'
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') {
            ++m_pos;
            return true;
        }
        while (m_pos < m_text.size()) {
            skipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != '"') return false;
            std::string key;
            if (!string(key)) return false;
            skipSpace();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') return false;
            ++m_pos;
            Json child;
            if (!value(child, depth + 1)) return false;
            out.members.push_back(
                {std::move(key), std::make_unique<Json>(std::move(child))});
            skipSpace();
            if (m_pos >= m_text.size()) return false;
            if (m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_text[m_pos] == '}') {
                ++m_pos;
                return true;
            }
            return false;
        }
        return false;
    }

    bool array(Json& out, int depth) {
        out.type = Json::Type::Array;
        ++m_pos; // '['
        skipSpace();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') {
            ++m_pos;
            return true;
        }
        while (m_pos < m_text.size()) {
            Json child;
            if (!value(child, depth + 1)) return false;
            out.items.push_back(std::move(child));
            skipSpace();
            if (m_pos >= m_text.size()) return false;
            if (m_text[m_pos] == ',') {
                ++m_pos;
                continue;
            }
            if (m_text[m_pos] == ']') {
                ++m_pos;
                return true;
            }
            return false;
        }
        return false;
    }

    static void appendUtf8(std::string& out, unsigned int code) {
        if (code <= 0x7F) {
            out.push_back(static_cast<char>(code));
        } else if (code <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else if (code <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }

    bool hex4(unsigned int& out) {
        if (m_pos + 4 > m_text.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = m_text[m_pos + static_cast<std::size_t>(i)];
            unsigned int digit = 0;
            if (ch >= '0' && ch <= '9')
                digit = static_cast<unsigned int>(ch - '0');
            else if (ch >= 'a' && ch <= 'f')
                digit = static_cast<unsigned int>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F')
                digit = static_cast<unsigned int>(ch - 'A' + 10);
            else return false;
            out = (out << 4) | digit;
        }
        m_pos += 4;
        return true;
    }

    bool string(std::string& out) {
        if (m_pos >= m_text.size() || m_text[m_pos] != '"') return false;
        ++m_pos;
        out.clear();
        while (m_pos < m_text.size()) {
            const char ch = m_text[m_pos++];
            if (ch == '"') return true;
            if (ch != '\\') {
                out.push_back(ch);
                continue;
            }
            if (m_pos >= m_text.size()) return false;
            const char escape = m_text[m_pos++];
            switch (escape) {
                case '"':
                    out.push_back('"');
                    break;
                case '\\':
                    out.push_back('\\');
                    break;
                case '/':
                    out.push_back('/');
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    unsigned int code = 0;
                    if (!hex4(code)) return false;
                    // A surrogate pair is two escapes; combine them so a tag
                    // with an emoji does not turn into two broken halves.
                    if (code >= 0xD800 && code <= 0xDBFF &&
                        m_pos + 1 < m_text.size() && m_text[m_pos] == '\\' &&
                        m_text[m_pos + 1] == 'u') {
                        m_pos += 2;
                        unsigned int low = 0;
                        if (!hex4(low)) return false;
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            code = 0x10000 + ((code - 0xD800) << 10) +
                                   (low - 0xDC00);
                        }
                    }
                    appendUtf8(out, code);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    bool number(Json& out) {
        const std::size_t start = m_pos;
        if (m_pos < m_text.size() && m_text[m_pos] == '-') ++m_pos;
        bool digits = false;
        while (m_pos < m_text.size() &&
               std::isdigit(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
            digits = true;
        }
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            ++m_pos;
            while (m_pos < m_text.size() &&
                   std::isdigit(static_cast<unsigned char>(m_text[m_pos]))) {
                ++m_pos;
                digits = true;
            }
        }
        if (!digits) return false;
        out.type = Json::Type::Number;
        out.number =
            std::strtod(m_text.substr(start, m_pos - start).c_str(), nullptr);
        return true;
    }

    const std::string& m_text;
    std::size_t m_pos = 0;
};

struct Detection {
    int severity = 0; // 0 malicious, 1 suspicious
    int rank = 1000;
    std::string engine;
    std::string result;
};

// The three named results a report carries, worst first: a malicious result
// beats a suspicious one, then the better-known engine wins, then the name.
// Returns an empty string when no engine named what it found.
std::string topDetections(const Json* attributes) {
    if (!attributes) return {};
    const Json* results = attributes->member("last_analysis_results");
    if (!results || results->type != Json::Type::Object) return {};

    std::vector<Detection> found;
    for (const Json::Member& entry : results->members) {
        const Json* value = entry.value.get();
        if (!value || value->type != Json::Type::Object) continue;
        const Json* category = value->member("category");
        const Json* result = value->member("result");
        if (!category || category->type != Json::Type::String) continue;
        if (!result || result->type != Json::Type::String) continue;
        if (result->text.empty()) continue;

        Detection detection;
        if (category->text == "malicious") {
            detection.severity = 0;
        } else if (category->text == "suspicious") {
            detection.severity = 1;
        } else {
            continue;
        }
        detection.rank = engineRank(entry.key);
        detection.engine = oneLine(entry.key, 32);
        detection.result = oneLine(result->text, 60);
        found.push_back(std::move(detection));
    }
    if (found.empty()) return {};

    std::sort(found.begin(), found.end(),
              [](const Detection& a, const Detection& b) {
                  if (a.severity != b.severity) return a.severity < b.severity;
                  if (a.rank != b.rank) return a.rank < b.rank;
                  return a.engine < b.engine;
              });

    std::string line = "Top: ";
    const std::size_t shown = std::min<std::size_t>(3, found.size());
    for (std::size_t i = 0; i < shown; ++i) {
        if (i > 0) line += ", ";
        line += found[i].engine + ": " + found[i].result;
    }
    line += ".";
    return line;
}

int countOf(const Json* object, const char* key) {
    if (!object) return 0;
    const Json* field = object->member(key);
    if (!field) return 0;
    const double value = field->numberOr(0);
    if (value < 0) return 0;
    return static_cast<int>(value);
}

// VirusTotal's analysis id, when the answer carries one.
std::string analysisIdOf(const std::string& body) {
    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) return {};
    const Json* data = root.member("data");
    if (!data || data->type != Json::Type::Object) return {};
    const Json* id = data->member("id");
    return id && id->type == Json::Type::String ? id->text : std::string();
}

// True only for an HTTPS URL on VirusTotal's own host. This is where the
// user's file would be posted, so a URL pointing anywhere else is refused
// rather than followed: an answer that named another host would turn an upload
// into an exfiltration.
bool isVirusTotalUploadUrl(const std::string& url) {
    const std::string scheme = "https://";
    if (url.size() <= scheme.size()) return false;
    if (url.compare(0, scheme.size(), scheme) != 0) return false;
    const std::string rest = url.substr(scheme.size());
    // The host ends at the first '/', '?' or '#'. A userinfo part would move
    // the real host after an '@', so one is refused outright.
    const std::size_t end = rest.find_first_of("/?#");
    const std::string authority = rest.substr(0, end);
    if (authority.find('@') != std::string::npos) return false;
    if (authority.empty()) return false;
    // A port is allowed; the host is what has to match.
    std::string host = authority;
    const std::size_t colon = host.find(':');
    if (colon != std::string::npos) host = host.substr(0, colon);
    if (host != "www.virustotal.com" && host != "virustotal.com" &&
        host != "upload.virustotal.com") {
        return false;
    }
    return true;
}

// A quote, a CR or an LF inside a file name would break out of the part's
// header, so the name sent to the provider is reduced to safe characters. The
// local file is not touched.
std::string safeUploadName(const std::string& path) {
    std::string name = path;
    const std::size_t separator = name.find_last_of("/\\");
    if (separator != std::string::npos) name = name.substr(separator + 1);
    if (name.empty()) name = "upload.bin";
    for (char& ch : name) {
        if (ch == '\r' || ch == '\n' || ch == '"' || ch == '\\') ch = '_';
    }
    return name;
}

} // namespace

bool isSha256Hex(const std::string& text) {
    if (text.size() != 64) return false;
    for (unsigned char ch : text) {
        if (!std::isxdigit(ch)) return false;
    }
    return true;
}

std::string normalizeSha256(const std::string& text) {
    std::string out = text;
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string VirusTotalProvider::reportPageUrl(const std::string& sha256) {
    if (!isSha256Hex(sha256)) return {};
    return "https://www.virustotal.com/gui/file/" + normalizeSha256(sha256);
}

std::string VirusTotalProvider::analysisUrl(const std::string& analysisId) {
    // An id comes from remote data and is base64, so it can carry '+', '/' and
    // the '=' padding. They are percent-encoded so the id reaches the API as
    // one opaque path segment; a '/' would otherwise split it. Any other
    // character could change the path this app asks for, and is refused.
    if (analysisId.empty()) return {};
    std::string encoded;
    encoded.reserve(analysisId.size() + 8);
    for (unsigned char ch : analysisId) {
        if (std::isalnum(ch) || ch == '-' || ch == '_') {
            encoded.push_back(static_cast<char>(ch));
        } else if (ch == '+') {
            encoded += "%2B";
        } else if (ch == '/') {
            encoded += "%2F";
        } else if (ch == '=') {
            encoded += "%3D";
        } else {
            return {};
        }
    }
    return std::string(VIRUSTOTAL_ANALYSIS_API) + encoded;
}

AnalysisStatus
VirusTotalProvider::parseAnalysisStatus(const std::string& body) {
    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) {
        return AnalysisStatus::Unreadable;
    }
    const Json* data = root.member("data");
    const Json* attributes = data ? data->member("attributes") : nullptr;
    const Json* status = attributes ? attributes->member("status") : nullptr;
    if (!status || status->type != Json::Type::String) {
        return AnalysisStatus::Unreadable;
    }
    const std::string& text = status->text;
    if (text == "queued") return AnalysisStatus::Queued;
    if (text == "in-progress") return AnalysisStatus::InProgress;
    if (text == "completed") return AnalysisStatus::Completed;
    if (text == "failed") return AnalysisStatus::Failed;
    return AnalysisStatus::Unreadable;
}

bool VirusTotalProvider::parseUploadUrlAnswer(long httpStatus,
                                              const std::string& body,
                                              std::string& url,
                                              std::string& reason) {
    url.clear();
    reason.clear();
    if (httpStatus == 401 || httpStatus == 403) {
        reason = "VirusTotal rejected the API key.";
        return false;
    }
    if (httpStatus == 429) {
        reason = "VirusTotal's rate limit was reached. Try again later.";
        return false;
    }
    if (httpStatus != 200) {
        reason = "VirusTotal did not provide an upload URL (" +
                 std::to_string(httpStatus) + ").";
        return false;
    }

    // The answer is {"data": "<url>"}: a string, not an object, unlike the
    // rest of the API (vt-py reads it the same way).
    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) {
        reason = "VirusTotal's answer to the upload URL request was not "
                 "readable.";
        return false;
    }
    const Json* data = root.member("data");
    if (!data || data->type != Json::Type::String || data->text.empty()) {
        reason = "VirusTotal did not provide an upload URL.";
        return false;
    }
    if (!isVirusTotalUploadUrl(data->text)) {
        // Deliberately vague: the point is that the file was not sent, not
        // which host it was offered.
        reason = "VirusTotal's upload URL did not point at VirusTotal, so the "
                 "file was not sent.";
        return false;
    }
    url = data->text;
    return true;
}

UploadResult VirusTotalProvider::parseUploadAnswer(long httpStatus,
                                                   const std::string& body) {
    UploadResult result;
    if (httpStatus == 401 || httpStatus == 403) {
        result.message = "VirusTotal rejected the API key.";
        return result;
    }
    if (httpStatus == 413) {
        result.message = "VirusTotal refused the file as too large.";
        return result;
    }
    if (httpStatus == 429) {
        result.message =
            "VirusTotal's rate limit was reached. Try again later.";
        return result;
    }
    // VirusTotal answers 409 (AlreadyExistsError) when it already holds the
    // file. That is not a failure and there is nothing new to analyse: the
    // report is already there under the file's hash.
    if (httpStatus == 409) {
        result.ok = true;
        result.message =
            "VirusTotal already has this file; the duplicate was not stored. "
            "The shield looks up its report.";
        return result;
    }
    if (httpStatus < 200 || httpStatus >= 300) {
        result.message =
            "VirusTotal answered with HTTP " + std::to_string(httpStatus) + ".";
        return result;
    }

    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) {
        result.message = "VirusTotal sent an answer that could not be read.";
        return result;
    }
    result.ok = true;
    result.analysisId = analysisIdOf(body);
    result.message = "VirusTotal accepted the file for analysis.";
    if (result.analysisId.empty()) {
        result.message +=
            " The answer carried no analysis id; use the shield to look the "
            "file up by its SHA-256.";
    }
    return result;
}

AnalysisOutcome
VirusTotalProvider::waitForAnalysis(const std::string& analysisId,
                                    const std::string& apiKey,
                                    const std::atomic<bool>& cancel) {
    AnalysisOutcome outcome;
    const std::string url = analysisUrl(analysisId);
    if (url.empty()) {
        outcome.message = "There is no analysis to wait for.";
        return outcome;
    }
    if (apiKey.empty()) {
        outcome.message = "VirusTotal needs an API key (Security, API keys).";
        return outcome;
    }

    for (int attempt = 0; attempt < kAnalysisPollAttempts; ++attempt) {
        // Waited in short slices so a closed dialog does not hold the thread
        // for the whole interval.
        for (int slice = 0; slice < kAnalysisPollSeconds * 4; ++slice) {
            if (cancel.load()) {
                outcome.message = "Cancelled.";
                return outcome;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }

        const HttpClient::Response res = HttpClient::get(
            url, USER_AGENT, 15, [&cancel]() { return cancel.load(); }, nullptr,
            10, {{"x-apikey", apiKey}}, false);

        if (res.httpStatus == 401 || res.httpStatus == 403) {
            outcome.message = "VirusTotal rejected the API key.";
            return outcome;
        }
        if (res.httpStatus == 429) {
            outcome.message =
                "VirusTotal's rate limit was reached. Try again later.";
            return outcome;
        }
        // A network blip is not an answer: another sample may still work.
        if (!res.ok) continue;

        const AnalysisStatus status = parseAnalysisStatus(res.body);
        if (status == AnalysisStatus::Completed) {
            outcome.completed = true;
            return outcome;
        }
        if (status == AnalysisStatus::Failed) {
            outcome.message = "VirusTotal could not analyse the file.";
            return outcome;
        }
    }

    outcome.stillRunning = true;
    outcome.message =
        "VirusTotal accepted the file, but the analysis was not confirmed "
        "within the wait. Open the report or try the hash again later.";
    return outcome;
}

ProviderVerdict VirusTotalProvider::parseReport(const std::string& body) {
    ProviderVerdict verdict;
    verdict.provider = "VirusTotal";

    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) {
        verdict.summary = "VirusTotal sent an answer that could not be read.";
        return verdict;
    }

    const Json* data = root.member("data");
    const Json* attributes = data ? data->member("attributes") : nullptr;
    const Json* stats =
        attributes ? attributes->member("last_analysis_stats") : nullptr;
    if (!stats || stats->type != Json::Type::Object) {
        verdict.summary = "VirusTotal sent an answer with no analysis.";
        return verdict;
    }

    verdict.answered = true;
    verdict.known = true;
    verdict.malicious = countOf(stats, "malicious");
    verdict.suspicious = countOf(stats, "suspicious");
    verdict.total =
        verdict.malicious + verdict.suspicious + countOf(stats, "harmless") +
        countOf(stats, "undetected") + countOf(stats, "timeout") +
        countOf(stats, "type-unsupported") +
        countOf(stats, "confirmed-timeout") + countOf(stats, "failure");

    // VirusTotal publishes the file object as soon as an upload lands, with
    // every bucket at zero until the analysis runs. "0 of 0 engines" would read
    // as a clean result, so that state is named instead.
    if (verdict.total == 0) {
        verdict.summary =
            "VirusTotal has the file, but its report has no engine results.";
        return verdict;
    }

    verdict.summary = "VirusTotal: " + std::to_string(verdict.malicious) +
                      " of " + std::to_string(verdict.total) +
                      " engines flag this file";
    if (verdict.suspicious > 0) {
        verdict.summary +=
            ", " + std::to_string(verdict.suspicious) + " suspicious";
    }
    verdict.summary += ".";
    // The score says how many engines agreed; the names say what they called
    // it. Both are facts from the same answer, and neither is a verdict on the
    // file's intent.
    const std::string top = topDetections(attributes);
    if (!top.empty()) verdict.summary += " " + top;
    return verdict;
}

ProviderVerdict
VirusTotalProvider::query(const std::string& sha256, const std::string& apiKey,
                          const std::atomic<bool>& cancel) const {
    ProviderVerdict verdict;
    verdict.provider = "VirusTotal";

    if (!isSha256Hex(sha256)) {
        verdict.summary =
            "VirusTotal was not asked: the hash is not a SHA-256.";
        return verdict;
    }
    if (apiKey.empty()) {
        verdict.summary =
            "VirusTotal needs an API key (Preferences, Security).";
        return verdict;
    }

    const HttpClient::Response res = HttpClient::get(
        std::string(VIRUSTOTAL_FILE_API) + normalizeSha256(sha256), USER_AGENT,
        15, [&cancel]() { return cancel.load(); }, nullptr, 10,
        {{"x-apikey", apiKey}}, false);

    if (res.httpStatus == 404) {
        verdict.answered = true;
        verdict.summary = "No record in VirusTotal for this hash.";
        return verdict;
    }
    if (res.httpStatus == 401 || res.httpStatus == 403) {
        verdict.summary = "VirusTotal rejected the API key.";
        return verdict;
    }
    if (res.httpStatus == 429) {
        verdict.summary =
            "VirusTotal's rate limit was reached. Try again later.";
        return verdict;
    }
    if (!res.ok) {
        verdict.summary = "VirusTotal could not be reached: " + res.error;
        return verdict;
    }
    return parseReport(res.body);
}

ProviderVerdict MalwareBazaarProvider::parseReport(const std::string& body) {
    ProviderVerdict verdict;
    verdict.provider = "MalwareBazaar";

    Json root;
    JsonParser parser(body);
    if (!parser.parse(root) || root.type != Json::Type::Object) {
        verdict.summary =
            "MalwareBazaar sent an answer that could not be read.";
        return verdict;
    }

    const Json* status = root.member("query_status");
    const std::string state = status ? status->text : std::string();

    if (state == "hash_not_found" || state == "no_results" ||
        state == "file_not_found") {
        verdict.answered = true;
        verdict.summary = "No record in MalwareBazaar for this hash.";
        return verdict;
    }
    if (state != "ok") {
        verdict.summary = state.empty()
                              ? "MalwareBazaar sent an answer with no status."
                              : "MalwareBazaar answered: " + oneLine(state, 40);
        return verdict;
    }

    const Json* data = root.member("data");
    if (!data || data->type != Json::Type::Array || data->items.empty()) {
        verdict.answered = true;
        verdict.summary = "No record in MalwareBazaar for this hash.";
        return verdict;
    }

    verdict.answered = true;
    verdict.known = true;

    const Json* sample = &data->items.front();
    const Json* signature = sample->member("signature");
    std::string tag = signature ? oneLine(signature->text) : std::string();
    if (tag.empty()) tag = "no signature";

    verdict.summary =
        "MalwareBazaar: this file is in the malware database (" + tag + ").";
    return verdict;
}

ProviderVerdict
MalwareBazaarProvider::query(const std::string& sha256,
                             const std::string& apiKey,
                             const std::atomic<bool>& cancel) const {
    ProviderVerdict verdict;
    verdict.provider = "MalwareBazaar";

    if (!isSha256Hex(sha256)) {
        verdict.summary =
            "MalwareBazaar was not asked: the hash is not a SHA-256.";
        return verdict;
    }
    if (apiKey.empty()) {
        verdict.summary =
            "MalwareBazaar needs an Auth-Key (Preferences, Security).";
        return verdict;
    }

    const HttpClient::Response res = HttpClient::postForm(
        MALWAREBAZAAR_API, USER_AGENT,
        "query=get_info&hash=" + normalizeSha256(sha256), 15,
        [&cancel]() { return cancel.load(); }, 10,
        {{"Content-Type", "application/x-www-form-urlencoded"},
         {"Auth-Key", apiKey}},
        false);

    if (res.httpStatus == 401 || res.httpStatus == 403) {
        verdict.summary = "MalwareBazaar rejected the Auth-Key.";
        return verdict;
    }
    if (!res.ok) {
        verdict.summary = "MalwareBazaar could not be reached: " + res.error;
        return verdict;
    }
    return parseReport(res.body);
}

UploadResult VirusTotalProvider::uploadFile(const std::string& path,
                                            const std::string& apiKey,
                                            const std::atomic<bool>& cancel) {
    UploadResult result;

    // No key means no request. The key belongs to the user and a provider is
    // never asked anonymously.
    if (apiKey.empty()) {
        result.message = "VirusTotal needs an API key (Security, API keys).";
        return result;
    }
    if (path.empty()) {
        result.message = "There is no quarantined file to upload.";
        return result;
    }

    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        result.message = "The quarantined file is not available.";
        return result;
    }
    if (size == 0) {
        result.message = "The quarantined file is empty, so it was not sent.";
        return result;
    }
    if (size > static_cast<std::uintmax_t>(kLargestUploadBytes)) {
        result.message =
            "Files over 650 MB are not uploaded: VirusTotal recommends "
            "submitting the files inside such a bundle instead. Nothing was "
            "sent; the SHA-256 lookup still works.";
        return result;
    }
    // Files over the direct limit go through the upload URL VirusTotal hands
    // out for exactly this case. Everything below the limit keeps the direct
    // endpoint, which needs no extra round trip.
    const bool large = size > static_cast<std::uintmax_t>(kMaxUploadBytes);
    if (cancel.load()) {
        result.message = "Cancelled.";
        return result;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        result.message = "The quarantined file could not be opened.";
        return result;
    }
    std::string bytes((std::istreambuf_iterator<char>(input)),
                      std::istreambuf_iterator<char>());
    if (bytes.size() != static_cast<std::size_t>(size)) {
        result.message = "The quarantined file could not be read completely.";
        return result;
    }
    if (cancel.load()) {
        result.message = "Cancelled.";
        return result;
    }

    // A multipart body is built here rather than in HttpClient: the transport
    // only has to send the bytes it is given, and the provider's own format
    // stays next to the provider that understands it.
    std::random_device device;
    static const char digits[] = "0123456789abcdef";
    std::string boundary = "ftorrent";
    for (int i = 0; i < 24; ++i) boundary.push_back(digits[device() % 16]);

    std::string body;
    body.reserve(bytes.size() + 512);
    body += "--" + boundary + "\r\n";
    body += "Content-Disposition: form-data; name=\"file\"; filename=\"" +
            safeUploadName(path) + "\"\r\n";
    body += "Content-Type: application/octet-stream\r\n\r\n";
    body += bytes;
    body += "\r\n--" + boundary + "--\r\n";

    std::string endpoint = VIRUSTOTAL_FILES_API;
    if (large) {
        // The upload URL is asked for with the key and then used without it:
        // it is already scoped to this upload. A URL that is not an HTTPS
        // VirusTotal host is refused instead of receiving the user's file,
        // because this is the one place in the product where file contents
        // leave the machine.
        const HttpClient::Response asked = HttpClient::get(
            VIRUSTOTAL_UPLOAD_URL_API, USER_AGENT, 15,
            [&cancel]() { return cancel.load(); }, nullptr, 10,
            {{"x-apikey", apiKey}}, false);
        std::string uploadUrl;
        std::string reason;
        if (!parseUploadUrlAnswer(asked.httpStatus, asked.body, uploadUrl,
                                  reason)) {
            result.message = reason.empty() ? "VirusTotal did not provide an "
                                              "upload URL."
                                            : reason;
            return result;
        }
        endpoint = uploadUrl;
    }

    const HttpClient::Response res = HttpClient::postForm(
        endpoint, USER_AGENT, body, UPLOAD_TIMEOUT_SECONDS,
        [&cancel]() { return cancel.load(); }, 15,
        {{"x-apikey", apiKey},
         {"Content-Type", "multipart/form-data; boundary=" + boundary}},
        false);

    if (!res.ok && res.httpStatus == 0) {
        result.message = "VirusTotal could not be reached: " + res.error;
        return result;
    }
    return parseUploadAnswer(res.httpStatus, res.body);
}
