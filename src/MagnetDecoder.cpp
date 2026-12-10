#include "MagnetDecoder.h"

#include <cctype>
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

std::string MagnetDecoder::rot13(const std::string& text) {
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

std::string MagnetDecoder::eliteTorrentValue(const std::string& value) {
    std::string current = value;
    for (int layer = 0; layer < MAX_BASE64_LAYERS; ++layer) {
        current = base64Decode(current);
        if (current.empty()) return {};

        const std::string rotated = rot13(current);
        const std::size_t at = rotated.find("magnet:?");
        if (at == std::string::npos) continue;

        std::size_t end = at;
        while (end < rotated.size() &&
               !std::isspace(static_cast<unsigned char>(rotated[end])) &&
               rotated[end] != '"' && rotated[end] != '\'' &&
               rotated[end] != '<' && rotated[end] != '>') {
            ++end;
        }
        return rotated.substr(at, end - at);
    }
    return {};
}

std::string MagnetDecoder::eliteTorrentPage(const std::string& html) {
    static const std::regex link(R"(acortame-esto\.com/s\.php\?i=([^&"']+))");
    for (std::sregex_iterator it(html.begin(), html.end(), link), end;
         it != end; ++it) {
        const std::string magnet = eliteTorrentValue((*it)[1].str());
        if (!magnet.empty()) return magnet;
    }
    return {};
}
