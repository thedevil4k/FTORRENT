// SearchResultsWidget checks.
//
// A search now fills the table from several engines at once, in whatever order
// their batches arrive. What this pins down is the part that would lose rows
// silently: appending batch after batch has to accumulate, never replace, and
// the sorted view has to keep following the sort column as rows land.
#include "SearchResultsWidget.h"
#include "Favorites.h"
#include "test_support.h"

#include <FL/Fl.H>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using testsupport::ok;
using testsupport::section;

SearchResult result(const std::string& name, int seeders) {
    SearchResult r;
    r.name = name;
    r.seeders = seeders;
    r.leechers = 1;
    r.size = 1024;
    r.source = "test";
    return r;
}

// A result carrying a magnet with the given v1 info hash, the way a listing
// gives one.
SearchResult hashed(const std::string& name, const std::string& hash,
                    int seeders) {
    SearchResult r = result(name, seeders);
    r.magnet = "magnet:?xt=urn:btih:" + hash;
    return r;
}

// The widget lays its columns out while it draws, so a headless process has to
// draw it once before the cells mean anything (same rule as the other suites).
void draw(SearchResultsWidget& table) {
    testsupport::forceLayout(&table);
}

} // namespace

int main() {
    section("a first set and then batches");
    {
        SearchResultsWidget table(0, 0, 800, 400);
        table.setResults({result("alpha", 10), result("beta", 5)});
        draw(table);
        ok(table.rowCount() == 2, "setResults paints the first rows");

        // Three engines answering one after another.
        table.appendResults({result("gamma", 20)});
        draw(table);
        ok(table.rowCount() == 3, "a batch is appended, not replacing");

        table.appendResults({result("delta", 1), result("epsilon", 30)});
        draw(table);
        ok(table.rowCount() == 5, "a second batch keeps the previous rows");

        table.appendResults({});
        draw(table);
        ok(table.rowCount() == 5, "an empty batch changes nothing");
    }

    section("sorting follows the rows as they land");
    {
        SearchResultsWidget table(0, 0, 800, 400);
        // The default sort is seeders, descending.
        table.setResults({result("quiet", 1)});
        table.appendResults({result("popular", 50), result("middle", 10)});
        draw(table);

        const SearchResult* top = table.getResultAt(0);
        ok(top != nullptr, "the table has a first row");
        ok(top && top->name == "popular",
           "the most seeded row comes first after appending");
        const SearchResult* bottom = table.getResultAt(2);
        ok(bottom && bottom->name == "quiet",
           "the least seeded row ends up last");
    }

    section("clearing between searches");
    {
        SearchResultsWidget table(0, 0, 800, 400);
        table.setResults({result("one", 1), result("two", 2)});
        table.clear();
        draw(table);
        ok(table.rowCount() == 0, "clear empties the table");

        table.appendResults({result("three", 3)});
        draw(table);
        ok(table.rowCount() == 1, "a new search starts from one row, not two");
    }

    section("selection mode checks rows and adds them together");
    {
        SearchResultsWidget table(0, 0, 800, 400);
        table.setResults(
            {result("alpha", 10), result("beta", 5), result("gamma", 20)});
        draw(table);

        int active = -1;
        int count = -1;
        table.setOnSelectionChanged([&](bool a, int c) {
            active = a ? 1 : 0;
            count = c;
        });
        std::vector<SearchResultsWidget::DownloadRequest> got;
        table.setOnMultiDownload(
            [&](const std::vector<SearchResultsWidget::DownloadRequest>&
                    requests) { got = requests; });

        table.enterSelectionMode();
        ok(table.isSelectionMode(), "selection mode turns on");
        ok(active == 1 && count == 0, "the window is told it started");

        // Default order is seeders descending: gamma, alpha, beta.
        table.toggleChecked(0);
        table.toggleChecked(1);
        ok(table.checkedCount() == 2, "two rows are checked");
        ok(table.isRowChecked(0) && table.isRowChecked(1) &&
               !table.isRowChecked(2),
           "the checked rows are the ones clicked");
        ok(active == 1 && count == 2, "the count is reported as it changes");

        // Sorting must move a check with its torrent, not leave it on the row.
        table.appendResults({result("mega", 100)});
        draw(table);
        ok(table.isRowChecked(1) && !table.isRowChecked(0),
           "a check follows its torrent when the order changes");

        table.addChecked();
        ok(got.size() == 2, "both checked torrents are handed over at once");
        ok(got.size() == 2 && got[0].result.name == "gamma" &&
               got[1].result.name == "alpha",
           "they arrive in the order the rows are shown");
        ok(!table.isSelectionMode(), "adding leaves selection mode");
    }

    section("the same torrent from two engines is one row");
    {
        const std::string h1 = "1111111111111111111111111111111111111111";
        const std::string h2 = "2222222222222222222222222222222222222222";

        SearchResultsWidget table(0, 0, 800, 400);
        SearchResult first = hashed("alpha", h1, 10);
        first.source = "Nyaa.si";
        SearchResult second = hashed("alpha again", h1, 50);
        second.source = "SolidTorrents";
        second.torrentUrl = "https://solidtorrents.eu/torrent/alpha.torrent";
        table.setResults({first});
        table.appendResults({second, hashed("other", h2, 20)});
        draw(table);

        ok(table.rowCount() == 2,
           "a second engine's copy of the same info hash adds no row");
        const SearchResult* kept = nullptr;
        for (int r = 0; r < table.rowCount(); ++r) {
            const SearchResult* row = table.getResultAt(r);
            if (row && row->name == "alpha") kept = row;
        }
        ok(kept != nullptr, "the row keeps the name it first arrived with");
        ok(kept && kept->seeders == 50,
           "the higher seeder count wins when the copies are merged");
        ok(kept && kept->source == "Nyaa.si + SolidTorrents",
           "Source names every engine that returned the torrent");
        ok(kept && kept->torrentUrl == second.torrentUrl,
           "the .torrent link a copy carries is kept when the first had none");

        // A different hash is a different torrent and stays its own row.
        bool otherListed = false;
        for (int r = 0; r < table.rowCount(); ++r) {
            const SearchResult* row = table.getResultAt(r);
            if (row && row->name == "other") otherListed = true;
        }
        ok(otherListed, "the other hash is still listed as its own row");
    }

    section("hex and base32 for the same hash are one torrent");
    {
        // The same 20 bytes written both ways.
        SearchResultsWidget table(0, 0, 800, 400);
        table.setResults(
            {hashed("one", "0123456789abcdef0123456789abcdef01234567", 5)});
        table.appendResults(
            {hashed("one in base32", "AERUKZ4JVPG66AJDIVTYTK6N54ASGRLH", 7)});
        draw(table);
        ok(table.rowCount() == 1,
           "a base32 hash names the same torrent as its hex form");
        ok(table.getResultAt(0)->seeders == 7,
           "the base32 copy was merged, not dropped before checking");
    }

    section("a result without a magnet cannot be matched and is not merged");
    {
        SearchResultsWidget table(0, 0, 800, 400);
        SearchResult a = result("no-magnet a", 3);
        a.detailId = "1";
        SearchResult b = result("no-magnet b", 4);
        b.detailId = "2";
        table.setResults({a, b});
        draw(table);
        ok(table.rowCount() == 2,
           "two rows with no info hash both stay: nothing says they are the "
           "same");
    }

    section("a duplicate inside one batch is folded too");
    {
        const std::string h = "3333333333333333333333333333333333333333";
        SearchResultsWidget table(0, 0, 800, 400);
        table.appendResults(
            {hashed("a", h, 1), hashed("b", h, 9), hashed("c", h, 4)});
        draw(table);
        ok(table.rowCount() == 1, "one batch with three copies gives one row");
        ok(table.getResultAt(0)->seeders == 9,
           "the best seeder count of the batch wins");
    }

    section("a check survives a duplicate arriving");
    {
        const std::string h = "4444444444444444444444444444444444444444";
        SearchResultsWidget table(0, 0, 800, 400);
        table.setResults({hashed("chosen", h, 10)});
        draw(table);
        table.enterSelectionMode();
        table.toggleChecked(0);
        ok(table.checkedCount() == 1, "the row is checked");
        table.appendResults({hashed("chosen from elsewhere", h, 30)});
        draw(table);
        ok(table.rowCount() == 1, "the duplicate did not add a row");
        ok(table.isRowChecked(0) && table.checkedCount() == 1,
           "the check is still on the same torrent after the merge");
    }

    section("the flag column marks a result as a favorite by magnet");
    {
        namespace fs = std::filesystem;
        const fs::path path =
            fs::temp_directory_path() / "ftorrent-search-favorites-test.txt";
        std::error_code ec;
        fs::remove(path, ec);
        Favorites favorites(path.string());
        ok(favorites.load(), "the favorites list starts empty");

        SearchResultsWidget table(0, 0, 800, 400);
        const std::string hash = "5555555555555555555555555555555555555555";
        SearchResult row = hashed("kept torrent", hash, 12);
        row.size = 2048;
        row.source = "EliteTorrent";
        table.setFavorites(&favorites);
        table.setResults({row});
        draw(table);
        int changes = 0;
        table.setOnFavoritesChanged([&changes]() { ++changes; });
        ok(!table.isRowFavorite(0), "a search row starts without a flag");
        table.toggleFavorite(0);
        ok(table.isRowFavorite(0), "clicking the flag marks the row");
        ok(changes == 1, "the window is told the favorites changed");
        ok(favorites.contains(row.magnet), "the store has the magnet");
        Favorites reloaded(path.string());
        reloaded.load();
        ok(reloaded.size() == 1, "the flag survived a reload");
        if (reloaded.size() == 1) {
            ok(reloaded.entries().front().magnet == row.magnet,
               "the favorite is the full magnet, trackers included");
            ok(reloaded.entries().front().name == "kept torrent",
               "the favorite keeps the display name");
        }
        table.toggleFavorite(0);
        ok(!table.isRowFavorite(0), "clicking again removes the flag");
        ok(favorites.empty(), "and removes the favorite from the store");
        fs::remove(path, ec);
    }

    std::printf("\nsearch_results checks=%d failures=%d\n", testsupport::checks,
                testsupport::failures);
    return testsupport::failures ? 1 : 0;
}
