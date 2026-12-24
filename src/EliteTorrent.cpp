#include "EliteTorrent.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <regex>
#include <string>

namespace {

// A hostile or broken value must not keep this decoding forever. The real
// chain used by EliteTorrent is five layers; eight leaves room for a change
// without trusting an unbounded loop.
const int MAX_BASE64_LAYERS = 8;

// Standard base64, ignoring padding and whitespace. Invalid characters are
// skipped; the result is checked by the caller, which only accepts a magnet.
std::string base64Decode(const std::string& in) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(in.size() * 3 / 4);
    int value = 0;
    int bits = -8;
    for (const unsigned char ch : in) {
        if (ch == '=') break;
        const char* found = std::strchr(alphabet, static_cast<char>(ch));
        if (!found || ch == '\0') continue;
        value = (value << 6) + static_cast<int>(found - alphabet);
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<char>((value >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

} // namespace

std::string EliteTorrent::rot13(const std::string& text) {
    std::string out = text;
    for (char& ch : out) {
        if (ch >= 'a' && ch <= 'z') {
            ch = static_cast<char>('a' + (ch - 'a' + 13) % 26);
        } else if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>('A' + (ch - 'A' + 13) % 26);
        }
    }
    return out;
}

std::string EliteTorrent::decodeValue(const std::string& value) {
    std::string current = value;
    for (int layer = 0; layer < MAX_BASE64_LAYERS; ++layer) {
        current = base64Decode(current);
        if (current.empty()) return {};

        const std::string rotated = rot13(current);
        std::size_t at = rotated.find("magnet:?");
        const std::size_t httpAt = rotated.find("http://");
        const std::size_t httpsAt = rotated.find("https://");
        if (at == std::string::npos) at = httpAt;
        if (at == std::string::npos ||
            (httpsAt != std::string::npos && httpsAt < at)) {
            at = httpsAt;
        }
        if (at == std::string::npos) {
            // Some detail pages carry the .torrent as a site-relative path
            // instead of an absolute URL; it is still the download link.
            if (rotated.rfind("/wp-content/", 0) == 0 ||
                rotated.rfind("//", 0) == 0) {
                at = 0;
            }
        }
        if (at == std::string::npos) continue;

        std::size_t end = at;
        while (end < rotated.size() && rotated[end] != '"' &&
               rotated[end] != '\'' && rotated[end] != '<' &&
               rotated[end] != '>') {
            ++end;
        }
        // A .torrent file name may contain spaces, so only trailing whitespace
        // is noise here, never the space between words of the path.
        while (end > at &&
               std::isspace(static_cast<unsigned char>(rotated[end - 1]))) {
            --end;
        }
        return rotated.substr(at, end - at);
    }
    return {};
}

std::string EliteTorrent::decodeMagnet(const std::string& value) {
    const std::string link = decodeValue(value);
    return link.rfind("magnet:?", 0) == 0 ? link : std::string();
}

std::string EliteTorrent::bypassShortener(const std::string& hrefOrValue) {
    const std::size_t query = hrefOrValue.find("i=");
    if (query == std::string::npos && (hrefOrValue.rfind("magnet:?", 0) == 0 ||
                                       hrefOrValue.rfind("http://", 0) == 0 ||
                                       hrefOrValue.rfind("https://", 0) == 0 ||
                                       hrefOrValue.rfind('/', 0) == 0)) {
        return hrefOrValue;
    }
    if (query == std::string::npos) return decodeValue(hrefOrValue);
    const std::size_t start = query + 2;
    const std::size_t end = hrefOrValue.find_first_of("&#\"'", start);
    return decodeValue(hrefOrValue.substr(start, end - start));
}

namespace {

// A count from the detail page ("540", "1.251") as an int; -1 when absent or
// malformed. Only the digits are kept, so the site's thousands separators do
// not turn 1.251 into 1.
int pageCount(const std::string& html, const char* label) {
    const std::string pattern =
        std::string(label) +
        R"(\s*</b>\s*:\s*(?:<[^>]+>\s*)*([0-9][0-9.,' ]*))";
    try {
        const std::regex re(pattern, std::regex::icase);
        std::smatch match;
        if (!std::regex_search(html, match, re)) return -1;
        std::string digits;
        for (char c : match[1].str()) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
        }
        if (digits.empty()) return -1;
        const long value = std::strtol(digits.c_str(), nullptr, 10);
        return value > 0
                   ? static_cast<int>(value > 2147483647L ? 2147483647L : value)
                   : 0;
    } catch (const std::regex_error&) {
        return -1;
    }
}

// Turns a decoded .torrent address into one HttpClient can request: resolve
// the site-relative form and encode spaces (some file names contain them).
std::string downloadUrl(std::string link) {
    if (link.rfind("//", 0) == 0) {
        link = "https:" + link;
    } else if (link.rfind('/', 0) == 0) {
        link = "https://www.elitetorrent.com" + link;
    }
    std::string out;
    out.reserve(link.size());
    for (char c : link) {
        if (c == ' ') {
            out += "%20";
        } else {
            out += c;
        }
    }
    return out;
}

} // namespace

std::string EliteTorrent::magnetFromPage(const std::string& html) {
    return parseDetail(html).magnet;
}

EliteTorrent::Detail EliteTorrent::parseDetail(const std::string& html) {
    Detail detail;
    static const std::regex shortener(
        R"(acortame-esto\.com/s\.php\?i=([^&"']+))");
    for (std::sregex_iterator it(html.begin(), html.end(), shortener), end;
         it != end; ++it) {
        const std::string link = decodeValue((*it)[1].str());
        if (link.rfind("magnet:?", 0) == 0) {
            if (detail.magnet.empty()) detail.magnet = link;
        } else if (link.rfind("http://", 0) == 0 ||
                   link.rfind("https://", 0) == 0 || link.rfind('/', 0) == 0) {
            if (detail.torrentUrl.empty()) {
                detail.torrentUrl = downloadUrl(link);
            }
        }
    }

    // A page may also print its download links directly. Only anchors that
    // carry the download class are considered, so a poster or an ad URL is
    // never mistaken for the torrent.
    static const std::regex torrentAnchor(
        R"(<a\b[^>]*class="?enlace_torrent[^>]*>)");
    static const std::regex hrefRe("href=\"([^\"]+)\"");
    for (std::sregex_iterator it(html.begin(), html.end(), torrentAnchor), end;
         it != end; ++it) {
        const std::string tag = it->str();
        std::smatch href;
        if (!std::regex_search(tag, href, hrefRe)) continue;
        const std::string link = href[1].str();
        if (link.rfind("magnet:?", 0) == 0) {
            if (detail.magnet.empty()) detail.magnet = link;
        } else if (link.rfind("http://", 0) == 0 ||
                   link.rfind("https://", 0) == 0 || link.rfind('/', 0) == 0) {
            if (link.find("acortame-esto.com") == std::string::npos &&
                detail.torrentUrl.empty()) {
                detail.torrentUrl = downloadUrl(link);
            }
        }
    }

    detail.seeders = pageCount(html, "Semillas");
    detail.leechers = pageCount(html, "Clientes");
    return detail;
}
