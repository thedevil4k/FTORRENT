// Favorites persistence checks: torrents marked by the user are kept by their
// full magnet (trackers included), never as .torrent files, and survive a
// restart. Also checks dedupe by info hash, toggling and field escaping.
#include "Favorites.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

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

const std::string kHash1 = "0123456789abcdef0123456789abcdef01234567";
const std::string kHash2 = "fedcba9876543210fedcba9876543210fedcba98";

FavoriteEntry makeEntry(const std::string& name, const std::string& hash) {
    FavoriteEntry entry;
    entry.name = name;
    entry.magnet = "magnet:?xt=urn:btih:" + hash +
                   "&dn=Release&tr=udp%3A%2F%2Ftracker.example%3A80";
    entry.size = 123456789;
    entry.seeders = 42;
    entry.leechers = 7;
    entry.source = "EliteTorrent";
    return entry;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path() / "ftorrent-test-favorites";
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const std::string file = (dir / "favorites.txt").string();

    section("a missing file is an empty list");
    {
        Favorites favorites(file);
        ok(favorites.load(), "loading a missing list succeeds");
        ok(favorites.empty(), "and starts empty");
        ok(!favorites.contains(makeEntry("x", kHash1).magnet),
           "nothing is a favorite yet");
    }

    section("marking keeps the full magnet across a restart");
    {
        Favorites favorites(file);
        const FavoriteEntry entry = makeEntry("Release One", kHash1);
        ok(favorites.toggle(entry), "toggle adds a new favorite");
        ok(favorites.contains(entry.magnet), "it is present right away");
        ok(favorites.size() == 1, "the list has one entry");

        Favorites reloaded(file);
        ok(reloaded.load(), "a fresh instance reads the file");
        ok(reloaded.size() == 1, "the favorite survived a restart");
        if (reloaded.size() == 1) {
            const FavoriteEntry& kept = reloaded.entries().front();
            ok(kept.magnet == entry.magnet,
               "the full magnet including trackers is unchanged");
            ok(kept.magnet.find("tr=udp") != std::string::npos,
               "the tracker stays in the stored magnet");
            ok(kept.name == "Release One", "the name is kept");
            ok(kept.size == entry.size, "the size is kept");
            ok(kept.seeders == 42 && kept.leechers == 7,
               "the swarm counts are kept");
            ok(kept.source == "EliteTorrent", "the source is kept");
        }
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
        ok(text.find("magnet:?xt=urn:btih:" + kHash1) != std::string::npos,
           "the file stores the magnet, not a .torrent path");
        ok(!fs::exists(dir / "favorites.torrent"),
           "no .torrent file is created for favorites");
    }

    section("the same torrent with another trackers list is one favorite");
    {
        Favorites favorites(file);
        ok(favorites.load(), "the list loads");
        FavoriteEntry same = makeEntry("Release One Updated", kHash1);
        same.magnet = "magnet:?xt=urn:btih:" + kHash1 +
                      "&tr=udp%3A%2F%2Fother.example%3A1337";
        same.seeders = 99;
        ok(favorites.add(same), "adding the same info hash updates it");
        ok(favorites.size() == 1, "no duplicate row is created");
        Favorites reloaded(file);
        reloaded.load();
        ok(reloaded.size() == 1, "the update survived a restart");
        if (reloaded.size() == 1) {
            ok(reloaded.entries().front().seeders == 99,
               "the fresher counts replace the old ones");
            ok(reloaded.entries().front().magnet.find("other.example") !=
                   std::string::npos,
               "the newer magnet is the one kept");
        }
    }

    section("toggling again removes it and saves");
    {
        Favorites favorites(file);
        favorites.load();
        const bool nowFavorite =
            favorites.toggle(makeEntry("Release One", kHash1));
        ok(!nowFavorite, "toggling a favorite turns it off");
        ok(favorites.empty(), "the list is empty in memory");
        Favorites reloaded(file);
        reloaded.load();
        ok(reloaded.empty(), "the removal survived a restart");
    }

    section("names with tabs, newlines and backslashes round-trip");
    {
        Favorites favorites(file);
        favorites.load();
        FavoriteEntry odd = makeEntry("A\tB\nC\\D", kHash2);
        odd.source = "Site\twith\ttabs";
        ok(favorites.add(odd), "an entry with odd characters is saved");
        Favorites reloaded(file);
        ok(reloaded.load(), "the file with escaped fields loads");
        ok(reloaded.size() == 1, "one entry came back");
        if (reloaded.size() == 1) {
            ok(reloaded.entries().front().name == "A\tB\nC\\D",
               "the name kept its tabs, newline and backslash");
            ok(reloaded.entries().front().source == "Site\twith\ttabs",
               "the source kept its tabs");
        }
    }

    section("malformed lines are skipped, not fatal");
    {
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << "# FTorrent favorites v1\n"
                << "garbage line without fields\n"
                << "name\t\t0\t-1\t-1\tsource\n"
                << "Good\tmagnet:?xt=urn:btih:" << kHash1
                << "\t10\t1\t2\tSite\n";
        }
        Favorites favorites(file);
        ok(favorites.load(), "a partly broken file still loads");
        ok(favorites.size() == 1, "only the valid entry is kept");
        if (favorites.size() == 1) {
            ok(favorites.entries().front().name == "Good",
               "the valid line is read");
        }
    }

    fs::remove_all(dir, ec);
    std::cout << "\nfavorites checks=" << checks << " failures=" << failures
              << '\n';
    return failures ? 1 : 0;
}
