// EliteTorrent module checks.
//
// EliteTorrent hides its magnet/.torrent behind an ad shortener: base64 several
// times, then ROT13. These checks build that chain themselves, so they do not
// depend on a live site or on one link that could change tomorrow, and they
// make sure a bad value produces nothing instead of a made-up magnet.
#include "EliteTorrent.h"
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
    testsupport::ok(EliteTorrent::rot13("magnet:?") == "zntarg:?",
                    "the magnet prefix rotates");
    testsupport::ok(EliteTorrent::rot13(EliteTorrent::rot13(magnet)) == magnet,
                    "rotating twice returns the original");

    testsupport::section("base64 layers then ROT13");
    std::string hidden = EliteTorrent::rot13(magnet);
    for (int layer = 0; layer < 3; ++layer) hidden = base64Encode(hidden);
    testsupport::ok(EliteTorrent::decodeMagnet(hidden) == magnet,
                    "three base64 layers and a ROT13 decode to the magnet");
    testsupport::ok(EliteTorrent::decodeMagnet("not base64 at all").empty(),
                    "a value that never becomes a magnet returns nothing");
    testsupport::ok(
        EliteTorrent::bypassShortener(
            "https://acortame-esto.com/s.php?i=" + hidden + "&st=et") == magnet,
        "the full ad-shortener link is bypassed in one call");
    testsupport::ok(EliteTorrent::bypassShortener(magnet) == magnet,
                    "a direct magnet is returned unchanged");

    testsupport::section("the detail page is searched for the right link");
    const std::string html =
        "<a href=\"https://acortame-esto.com/s.php?i=bm90aGluZw==&st=et\">"
        "Descargar el .torrent</a>"
        "<a href=\"https://acortame-esto.com/s.php?i=" +
        hidden + "&st=et\">Descargar por magnet link</a>";
    testsupport::ok(EliteTorrent::magnetFromPage(html) == magnet,
                    "every shortener link is tried until one is a magnet");
    testsupport::ok(
        EliteTorrent::magnetFromPage("<p>no links here</p>").empty(),
        "a page without links returns nothing");

    testsupport::section(
        "a detail page yields magnet, torrent and swarm counts");
    {
        const std::string torrentUrl =
            "https://www.elitetorrent.com/wp-content/uploads/2026/05/"
            "el-testamento-de-ann-lee-(torrent47).torrent";
        auto hide = [](const std::string& link) {
            std::string value = EliteTorrent::rot13(link);
            for (int layer = 0; layer < 4; ++layer) value = base64Encode(value);
            return value;
        };
        const std::string page =
            "<div class=infotorrent id=torrent-info><b>Semillas</b>: 540 | "
            "<b>Clientes</b>: 841<br></div>"
            "<a class=\"enlace_torrent degradado1\" "
            "href=\"https://acortame-esto.com/s.php?i=" +
            hide(torrentUrl) +
            "&st=et\">Descargar el .torrent</a>"
            "<a class=\"enlace_torrent degradado1\" "
            "href=\"https://acortame-esto.com/s.php?i=" +
            hide(magnet) + "&st=et\">Descargar por magnet link</a>";
        const EliteTorrent::Detail detail = EliteTorrent::parseDetail(page);
        testsupport::ok(EliteTorrent::decodeValue(hide(torrentUrl)) ==
                            torrentUrl,
                        "the same decoder returns a .torrent shortener value");
        testsupport::ok(detail.magnet == magnet,
                        "the magnet link is decoded from the other anchor");
        testsupport::ok(detail.torrentUrl == torrentUrl,
                        "the .torrent link is decoded too, not discarded");
        testsupport::ok(detail.seeders == 540 && detail.leechers == 841,
                        "Semillas and Clientes become the row counts");

        const std::string onlyTorrent =
            "<a class=enlace_torrent href=\"" + torrentUrl + "\">torrent</a>";
        const EliteTorrent::Detail single =
            EliteTorrent::parseDetail(onlyTorrent);
        testsupport::ok(single.magnet.empty() &&
                            single.torrentUrl == torrentUrl &&
                            single.seeders == -1 && single.leechers == -1,
                        "a torrent-only page without stats neither loses the "
                        "link nor invents counts");

        const std::string relative = "/wp-content/uploads/files/"
                                     "1611617414-tt5607714 720 vo.torrent";
        const std::string relativePage =
            "<a class=enlace_torrent href=\"https://acortame-esto.com/"
            "s.php?i=" +
            hide(relative) + "&st=et\">torrent</a>";
        const EliteTorrent::Detail relativeDetail =
            EliteTorrent::parseDetail(relativePage);
        testsupport::ok(EliteTorrent::decodeValue(hide(relative)) == relative,
                        "a relative .torrent shortener value is a path");
        testsupport::ok(
            relativeDetail.torrentUrl ==
                "https://www.elitetorrent.com/wp-content/uploads/files/"
                "1611617414-tt5607714%20720%20vo.torrent",
            "the site-relative path becomes an absolute encoded URL");
    }

    return testsupport::report("elite_torrent");
}
