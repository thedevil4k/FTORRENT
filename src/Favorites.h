#ifndef FAVORITES_H
#define FAVORITES_H

#include <cstdint>
#include <string>
#include <vector>

/**
 * @brief Torrents the user marked as useful, kept by magnet link.
 *
 * A favorite stores the full magnet (trackers included), the display name,
 * size and last known swarm counts. It never stores a .torrent file: a
 * favorite is a magnet first, so it can be opened again without depending on
 * a file that may be gone. The list lives in a small line-based file under
 * the configuration directory and survives restarts.
 */
struct FavoriteEntry {
    std::string name;
    std::string magnet;
    std::int64_t size = 0;
    int seeders = -1;
    int leechers = -1;
    std::string source;
};

class Favorites {
public:
    explicit Favorites(std::string path = std::string());

    // Reads the file. A missing file is an empty list, not an error.
    bool load(std::string* error = nullptr);

    // Writes the whole list; returns false and fills error on I/O failure.
    bool save(std::string& error) const;

    // Adds or refreshes the entry keyed by its magnet's info hash (or by the
    // full magnet when it carries no parsable hash). Saves immediately.
    bool add(const FavoriteEntry& entry, std::string* error = nullptr);

    // Removes the favorite matching this magnet/info hash. Saves immediately.
    bool remove(const std::string& magnet, std::string* error = nullptr);

    // Flips membership and saves; returns the new favorite state.
    bool toggle(const FavoriteEntry& entry, std::string* error = nullptr);

    bool contains(const std::string& magnet) const;
    const std::vector<FavoriteEntry>& entries() const { return m_entries; }
    std::size_t size() const { return m_entries.size(); }
    bool empty() const { return m_entries.empty(); }

    const std::string& path() const { return m_path; }
    static std::string defaultPath();
    // Info hash when the magnet has one, otherwise the whole magnet text.
    static std::string identity(const std::string& magnet);

private:
    std::string m_path;
    std::vector<FavoriteEntry> m_entries;
};

#endif // FAVORITES_H
