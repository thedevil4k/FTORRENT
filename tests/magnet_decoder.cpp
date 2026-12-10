// MagnetDecoder checks.
//
// EliteTorrent hides its magnet behind an ad shortener: base64 several times,
// then ROT13. These checks build that chain themselves, so they do not depend
// on a live site or on one link that could change tomorrow, and they make sure
// a bad value produces nothing instead of a made-up magnet.
#include "MagnetDecoder.h"
#include "test_support.h"

#include <string>

namespace {

std::string base64Encode(const std::string& input) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int value = 0;
    int bits = -6;
    for (const unsigned char ch : input) {
        value = (value << 8) + ch;
        bits += 8;
        while (bits >= 0) {
            out.push_back(alphabet[(value >> bits) & 0x3F]);
            bits -= 6;
        }
    }
    if (bits > -6) {
        out.push_back(alphabet[((value << 8) >> (bits + 8)) & 0x3F]);
    }
    while (out.size() % 4 != 0) out.push_back('=');
    return out;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("ROT13 is its own inverse");
    const std::string magnet =
        "magnet:?xt=urn:btih:"
        "E22CDB1400B67F4D2C182D004068DEF091935E46&dn=CSI";
    testsupport::ok(MagnetDecoder::rot13("magnet:?") == "zntarg:?",
                    "the magnet prefix rotates");
    testsupport::ok(MagnetDecoder::rot13(MagnetDecoder::rot13(magnet)) ==
                        magnet,
                    "rotating twice returns the original");

    testsupport::section("base64 layers then ROT13");
    std::string hidden = MagnetDecoder::rot13(magnet);
    for (int layer = 0; layer < 3; ++layer) hidden = base64Encode(hidden);
    testsupport::ok(MagnetDecoder::eliteTorrentValue(hidden) == magnet,
                    "three base64 layers and a ROT13 decode to the magnet");
    testsupport::ok(
        MagnetDecoder::eliteTorrentValue("not base64 at all").empty(),
        "a value that never becomes a magnet returns nothing");

    testsupport::section("the detail page is searched for the right link");
    const std::string html =
        "<a href=\"https://acortame-esto.com/s.php?i=bm90aGluZw==&st=et\">"
        "Descargar el .torrent</a>"
        "<a href=\"https://acortame-esto.com/s.php?i=" +
        hidden + "&st=et\">Descargar por magnet link</a>";
    testsupport::ok(MagnetDecoder::eliteTorrentPage(html) == magnet,
                    "every shortener link is tried until one is a magnet");
    testsupport::ok(
        MagnetDecoder::eliteTorrentPage("<p>no links here</p>").empty(),
        "a page without links returns nothing");

    return testsupport::report("magnet_decoder");
}
