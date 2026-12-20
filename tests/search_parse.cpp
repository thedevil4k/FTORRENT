// SearchEngine::parse() checks.
//
// Two promises are pinned here, both of them regressions the user hit when
// expanding a search row:
//
//   1. A magnet is kept as the site published it. Rebuilding the link from the
//      info hash dropped every tr= entry, and the probe then had to find peers
//      through the DHT alone. Nyaa.si and BTDig publish magnets with working
//      trackers, so those rows went from "live swarm" to "no peers" purely in
//      the parser.
//
//   2. The .torrent button next to a magnet belongs to that row and to no
//      other. Rows are parsed from one flat page, so a careless search would
//      hand row N row N+1's file.
#include "SearchEngine.h"

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void ok(bool condition, const std::string& what) {
    checks++;
    if (!condition) {
        failures++;
        std::cout << "    FAIL " << what << '\n';
    }
}

void section(const char* title) {
    std::cout << "\n== " << title << " ==\n";
}

// The definition the app ships for 'name', so the test exercises the real
// selectors and not a copy that can drift from them.
SearchEngine::Definition builtin(const std::string& name) {
    for (const SearchEngine::Definition& def : SearchEngine::builtinEngines()) {
        if (def.name == name) return def;
    }
    return SearchEngine::Definition{};
}

// Two Nyaa-style rows. The download button sits before the magnet it belongs
// to, exactly as the site prints it, and the magnets carry their trackers.
const char* NYAA_BODY = R"HTML(
<table><tbody>
<tr class="default">
  <td><a href="/view/2180637" title="[NanakoRaws] One Piece - 994">[NanakoRaws] One Piece - 994</a></td>
  <td class="text-center">
    <a href="/download/2180637.torrent"><i class="fa fa-download"></i></a>
    <a href="magnet:?xt=urn:btih:13df974956a3ff5584247f850539c1a6dad6a7e4&amp;dn=%5BNanakoRaws%5D%20One%20Piece%20-%20994&amp;tr=http%3A%2F%2Fnyaa.tracker.wf%3A7777%2Fannounce&amp;tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce">m</a>
  </td>
  <td class="text-center">1.4 GiB</td>
  <td class="text-center">42</td>
</tr>
<tr class="default">
  <td><a href="/view/2180638" title="[SubsPlease] One Piece - 995">[SubsPlease] One Piece - 995</a></td>
  <td class="text-center">
    <a href="/download/2180638.torrent"><i class="fa fa-download"></i></a>
    <a href="magnet:?xt=urn:btih:aaaabbbbccccddddeeeeffff0000111122223333&amp;dn=%5BSubsPlease%5D%20One%20Piece%20-%20995&amp;tr=udp%3A%2F%2Fopen.stealth.si%3A80%2Fannounce">m</a>
  </td>
  <td class="text-center">700 MiB</td>
  <td class="text-center">7</td>
</tr>
<tr class="default">
  <td><a href="/view/2180639" title="Trackerless row">Trackerless row</a></td>
  <td class="text-center">
    <a href="magnet:?xt=urn:btih:1111222233334444555566667777888899990000&amp;dn=Trackerless%20row">m</a>
  </td>
  <td class="text-center">12 MiB</td>
  <td class="text-center">1</td>
</tr>
</tbody></table>
)HTML";

// Two BitSearch-style cards: the shared backend prints the .torrent button
// with a ?title= tail, which is deliberately not carried into the URL.
const char* SOLID_BODY = R"HTML(
<div class="card">
  <h3><a href="/torrent/abc123">[Bitsearch.to] Adobe Premiere Pro 2024</a></h3>
  <div class="hidden sm:flex">
    <a href="/download/torrent/46B55A78EB8C1673083EEB924E4EFA64DAE2F05C?title=Adobe%20Premiere%20Pro">Torrent</a>
    <a href="magnet:?xt&#x3D;urn:btih:46B55A78EB8C1673083EEB924E4EFA64DAE2F05C&amp;dn=Adobe&amp;tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce">m</a>
  </div>
  <span>1.5 GiB</span><span class="seeders"><span>12</span> <span>seeders</span></span>
</div>
<div class="card">
  <h3><a href="/torrent/def456">[Bitsearch.to] Adobe Premiere Pro CC 2018</a></h3>
  <div class="hidden sm:flex">
    <a href="/download/torrent/8A7A8C340B6E2D294AD8A359BEDDFE602B53F3DC?title=Adobe%20Premiere%20CC">Torrent</a>
    <a href="magnet:?xt&#x3D;urn:btih:8A7A8C340B6E2D294AD8A359BEDDFE602B53F3DC&amp;dn=Adobe%20CC&amp;tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce">m</a>
  </div>
  <span>2.0 GiB</span><span class="seeders"><span>3</span> <span>seeders</span></span>
</div>
)HTML";

// apibay answers with a bare info hash and no trackers at all. The parser
// must still build a usable magnet for it.
const char* APIBAY_BODY = R"JSON(
[{"id":"1","name":"Ubuntu 22.04 LTS","info_hash":"2C6B6858D61DA9543D4231A71DB4B1C9264B0685","leechers":"11","seeders":"34","num_files":"1","size":"3654957056","username":"x","added":"1","status":"vip","category":"303"}]
)JSON";

std::vector<SearchResult> parse(const SearchEngine::Definition& def,
                                const std::string& body) {
    SearchEngine engine(def);
    std::vector<SearchResult> rows;
    engine.parse(body, rows);
    return rows;
}

} // namespace

int main() {
    section("a published magnet keeps its trackers");
    {
        const std::vector<SearchResult> rows =
            parse(builtin("Nyaa.si"), NYAA_BODY);
        ok(rows.size() == 3, "three Nyaa rows parsed");

        if (rows.size() == 3) {
            const std::string published =
                "magnet:?xt=urn:btih:13df974956a3ff5584247f850539c1a6dad6a7e4"
                "&dn=%5BNanakoRaws%5D%20One%20Piece%20-%20994"
                "&tr=http%3A%2F%2Fnyaa.tracker.wf%3A7777%2Fannounce"
                "&tr=udp%3A%2F%2Ftracker.opentrackr.org%3A1337%2Fannounce";
            ok(rows[0].magnet == published,
               "row 1 keeps the link exactly as published, trackers included");
            ok(rows[0].magnet.find("tr=") != std::string::npos,
               "row 1 still carries tr= entries");
            ok(rows[1].magnet.find(
                   "tr=udp%3A%2F%2Fopen.stealth.si%3A80%2Fannounce") !=
                   std::string::npos,
               "row 2 keeps its own tracker");
            ok(rows[0].name == "[NanakoRaws] One Piece - 994",
               "the name still comes from the magnet's dn=");
        }
    }

    section("each row gets its own .torrent link");
    {
        const std::vector<SearchResult> rows =
            parse(builtin("Nyaa.si"), NYAA_BODY);
        if (rows.size() == 3) {
            ok(rows[0].torrentUrl == "https://nyaa.si/download/2180637.torrent",
               "row 1 points at its own .torrent");
            ok(rows[1].torrentUrl == "https://nyaa.si/download/2180638.torrent",
               "row 2 does not borrow row 1's .torrent");
            ok(rows[2].torrentUrl.empty(),
               "a row without a .torrent button gets none");
        }
    }

    section("the shared BitSearch markup");
    {
        const SearchEngine::Definition def = builtin("BitSearch");
        ok(!def.torrentSelector.empty(),
           "BitSearch declares a .torrent selector");

        const std::vector<SearchResult> rows = parse(def, SOLID_BODY);
        ok(rows.size() == 2, "two cards parsed");

        if (rows.size() == 2) {
            ok(rows[0].torrentUrl == "https://bitsearch.eu/download/torrent/"
                                     "46B55A78EB8C1673083EEB924E4EFA64DAE2F05C",
               "the ?title= tail is left out of the .torrent URL");
            ok(rows[1].torrentUrl == "https://bitsearch.eu/download/torrent/"
                                     "8A7A8C340B6E2D294AD8A359BEDDFE602B53F3DC",
               "the second card keeps its own hash");
            ok(rows[0].magnet.find("tr=udp%3A%2F%2Ftracker.opentrackr.org") !=
                   std::string::npos,
               "explicit magnets keep their trackers too");
            ok(rows[0].name == "[Bitsearch.to] Adobe Premiere Pro 2024",
               "the title selector still wins over the magnet's dn=");
        }
    }

    section("engines without a .torrent button");
    {
        ok(builtin("The Pirate Bay (API)").torrentSelector.empty(),
           "the apibay API declares none");
        ok(builtin("The Pirate Bay").torrentSelector.empty(),
           "the HTML Pirate Bay declares none");
        ok(builtin("BTDig").torrentSelector.empty(), "BTDig declares none");

        const std::vector<SearchResult> rows =
            parse(builtin("The Pirate Bay (API)"), APIBAY_BODY);
        ok(rows.size() == 1, "one apibay row parsed");
        if (rows.size() == 1) {
            ok(rows[0].magnet == "magnet:?xt=urn:btih:"
                                 "2C6B6858D61DA9543D4231A71DB4B1C9264B0685"
                                 "&dn=Ubuntu%2022.04%20LTS",
               "a bare info hash still becomes a magnet");
            ok(rows[0].torrentUrl.empty(), "and it carries no .torrent link");
        }
    }

    section("the .torrent selector survives the plugin file");
    {
        const SearchEngine::Definition original = builtin("Nyaa.si");
        const std::string ini = SearchEngine::serializeDefinition(original);
        ok(ini.find("torrent=") != std::string::npos,
           "serializeDefinition writes the torrent= key");

        const SearchEngine::Definition back =
            SearchEngine::parseDefinition(ini);
        ok(back.torrentSelector == original.torrentSelector,
           "parseDefinition reads it back unchanged");
    }

    section("a relative link is never guessed");
    {
        SearchEngine::Definition def;
        def.name = "Relative";
        def.type = "html";
        // No scheme, so there is no host to resolve against.
        def.urlTemplate = "search?q=%s";
        def.torrentSelector = "href=\"(/download/[0-9]+\\.torrent)\"";

        const std::vector<SearchResult> rows = parse(def, NYAA_BODY);
        ok(!rows.empty(), "the rows still parse");
        ok(rows[0].torrentUrl.empty(),
           "a root-relative link with no known host is dropped, not guessed");
    }

    section("LimeTorrents: a hash in the torrent link becomes a magnet");
    {
        // One sponsored row and one real row, with the site's own markup.
        const char* body = R"HTML(
<table>
<tr bgcolor="#FFFFFF"><td class="tdleft"><div class="tt-name"><a href="/leet2/?search=1&keyword=csi" rel="nofollow"><b>csi</b> Download</a></div></td><td class="tdseed">3852 KB/Sec</td><td class="tdnormal">7 hours ago</td><td class="tdright">1144</td></tr>
<tr bgcolor="#F4F4F4"><td class="tdleft"><div class="tt-name"><a href="http://itorrents.net/torrent/E22CDB1400B67F4D2C182D004068DEF091935E46.torrent?title=x" rel="nofollow" class="csprite_dl14"></a><a href="/Casey-Hill-torrent-8090474.html">Casey Hill: CSI Reilly Steel</a></div></td><td class="tdnormal">1 Year+ - in Other</td><td class="tdnormal">3.15 MB</td><td class="tdseed">12</td><td class="tdleech">3</td></tr>
</table>
)HTML";
        const std::vector<SearchResult> rows =
            parse(builtin("LimeTorrents"), body);
        ok(rows.size() == 1, "the sponsored row is not a result");
        if (rows.size() == 1) {
            ok(rows[0].name == "Casey Hill: CSI Reilly Steel",
               "the row title is read from the second link");
            ok(rows[0].magnet == "magnet:?xt=urn:btih:"
                                 "E22CDB1400B67F4D2C182D004068DEF091935E46"
                                 "&dn=Casey%20Hill%3A%20CSI%20Reilly%20Steel",
               "the info hash becomes a magnet named after the row");
            ok(rows[0].size > 0, "the size is read");
            ok(rows[0].seeders == 12 && rows[0].leechers == 3,
               "seeders and leechers are read");
            ok(rows[0].torrentUrl.empty(),
               "the http .torrent link is not kept as a fetch target");
        }
    }

    section("YTS: the JSON API's hash becomes a magnet");
    {
        const char* body =
            R"JSON({"status":"ok","data":{"movie_count":1,"movies":[{"id":1,"title":"CSI: Immortality","title_long":"CSI: Immortality (2015)","torrents":[{"url":"https://yts.pw/torrent/download/11B95AC6428E0B544EADCF71873F57D46F6D1061","hash":"11B95AC6428E0B544EADCF71873F57D46F6D1061","quality":"720p","seeds":4,"peers":0,"size":"795.75 MB","size_bytes":834404352}]}]}})JSON";
        const std::vector<SearchResult> rows =
            parse(builtin("YTS Movies"), body);
        ok(rows.size() == 1, "one movie row");
        if (rows.size() == 1) {
            ok(rows[0].name == "CSI: Immortality (2015)",
               "title_long is the row name");
            ok(rows[0].magnet == "magnet:?xt=urn:btih:"
                                 "11B95AC6428E0B544EADCF71873F57D46F6D1061"
                                 "&dn=CSI%3A%20Immortality%20%282015%29",
               "the first torrent's hash becomes a magnet");
            ok(rows[0].size == 834404352, "size_bytes is read as bytes");
            ok(rows[0].seeders == 4 && rows[0].leechers == 0,
               "seeds and peers are read");
        }
    }

    section("EliteTorrent: a detail row survives until its magnet is fetched");
    {
        const char* body = R"HTML(
<ul class="miniboxs">
<li>
<div class=imagen><a href="https://www.elitetorrent.com/series/csi-vegas-310/"><img src="poster.jpg"></a></div>
<div class=meta><a class=nombre href="https://www.elitetorrent.com/series/csi-vegas-310/" title="CSI: Vegas 3&#215;10">CSI: Vegas 3&#215;10</a></div>
<div class=voto1><span class=dig1>0.43GB</span></div>
</li>
</ul>
)HTML";
        const std::vector<SearchResult> rows =
            parse(builtin("EliteTorrent"), body);
        ok(rows.size() == 1, "the detail-only row is kept");
        if (rows.size() == 1) {
            ok(rows[0].magnet.empty(), "it has no magnet yet");
            ok(rows[0].detailId ==
                   "https://www.elitetorrent.com/series/csi-vegas-310/",
               "the detail URL is carried");
            ok(rows[0].size > 0, "the size is read");
        }
    }

    section("the detail fields survive the plugin file");
    {
        const SearchEngine::Definition original = builtin("EliteTorrent");
        const std::string ini = SearchEngine::serializeDefinition(original);
        ok(ini.find("detalle=") != std::string::npos &&
               ini.find("ficha=") != std::string::npos &&
               ini.find("decoder=") != std::string::npos,
           "detail id, detail URL and decoder are written");
        const SearchEngine::Definition back =
            SearchEngine::parseDefinition(ini);
        ok(back.detailIdSelector == original.detailIdSelector,
           "the detail id selector is read back");
        ok(back.detailUrlTemplate == original.detailUrlTemplate,
           "the detail URL template is read back");
        ok(back.magnetDecoder == "elitetorrent", "the decoder is read back");
    }

    section("a hostile listing cannot stall the parser");
    {
        // The row selector walks the page with a tempered loop, and the regex
        // engine behind it is the parser's only unbounded cost. A page of
        // cards that never carry a magnet is its worst case: no row is found,
        // so every card is examined and nothing stops the walk early. The body
        // is close to what a real listing returns, and HttpClient already
        // refuses any answer above 5 MiB, so the shipped selectors must stay
        // linear in the body. Measured at 0.3 s; 20 s is the outer limit a
        // search can wait for on a slow machine, and a quadratic pattern would
        // not finish inside it.
        std::string body;
        body.reserve(8000 * 103);
        for (size_t i = 0; i < 8000; ++i) {
            body += "<h3><a href=\"/torrent/";
            body += std::string(40, 'a');
            body += "\">title</a></h3><div class=\"hidden sm:flex\">";
        }

        const auto start = std::chrono::steady_clock::now();
        const std::vector<SearchResult> rows =
            parse(builtin("BitSearch"), body);
        const double seconds = std::chrono::duration<double>(
                                   std::chrono::steady_clock::now() - start)
                                   .count();

        std::cout << "    (" << static_cast<int>(seconds * 1000) << " ms)\n";
        ok(rows.empty(), "a page with no magnet yields no row");
        ok(seconds < 20.0,
           "828 KB of magnet-less cards parses in bounded time");
    }

    std::cout << "\nsearch_parse checks=" << checks << " failures=" << failures
              << "\n";
    return failures ? 1 : 0;
}
