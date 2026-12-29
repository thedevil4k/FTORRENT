#include "Favorites.h"

#include "SystemUtils.h"
#include "TorrentFileList.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

const char* const kHeader = "# FTorrent favorites v1";

std::string escapeField(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
                break;
        }
    }
    return out;
}

std::string unescapeField(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            out += text[i];
            continue;
        }
        const char next = text[++i];
        switch (next) {
            case 't':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case '\\':
                out += '\\';
                break;
            default:
                out += '\\';
                out += next;
                break;
        }
    }
    return out;
}

std::vector<std::string> splitFields(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

int parseInt(const std::string& text, int fallback) {
    if (text.empty()) return fallback;
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (!end || *end != '\0') return fallback;
    if (value < -1 || value > 2147483647L) return fallback;
    return static_cast<int>(value);
}

std::string trim(const std::string& text) {
    std::size_t first = 0;
    while (first < text.size() &&
           std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }
    std::size_t last = text.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }
    return text.substr(first, last - first);
}

} // namespace

Favorites::Favorites(std::string path)
    : m_path(path.empty() ? defaultPath() : std::move(path)) {}

std::string Favorites::defaultPath() {
    const fs::path dir = fs::path(SystemUtils::getConfigDir());
    return (dir / "favorites.txt").string();
}

std::string Favorites::identity(const std::string& magnet) {
    std::string hash = TorrentFileList::magnetHash(magnet);
    if (!hash.empty()) return hash;
    return trim(magnet);
}

bool Favorites::load(std::string* error) {
    m_entries.clear();
    std::error_code ec;
    if (!fs::exists(m_path, ec)) return true;

    std::ifstream in(m_path, std::ios::binary);
    if (!in) {
        if (error) *error = "Could not read favorites: " + m_path;
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> fields = splitFields(line);
        if (fields.size() < 6) continue;
        FavoriteEntry entry;
        entry.name = unescapeField(fields[0]);
        entry.magnet = unescapeField(fields[1]);
        if (entry.magnet.empty()) continue;
        const std::string sizeText = trim(fields[2]);
        char* end = nullptr;
        const long long size =
            sizeText.empty() ? 0 : std::strtoll(sizeText.c_str(), &end, 10);
        entry.size = (end && *end == '\0' && size > 0) ? size : 0;
        entry.seeders = parseInt(fields[3], -1);
        entry.leechers = parseInt(fields[4], -1);
        entry.source = unescapeField(fields[5]);
        // Duplicate rows in a hand-edited file collapse to the last one.
        const std::string key = identity(entry.magnet);
        auto existing = std::find_if(m_entries.begin(), m_entries.end(),
                                     [&key](const FavoriteEntry& e) {
                                         return identity(e.magnet) == key;
                                     });
        if (existing != m_entries.end()) {
            *existing = entry;
        } else {
            m_entries.push_back(std::move(entry));
        }
    }
    return true;
}

bool Favorites::save(std::string& error) const {
    const fs::path path(m_path);
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    const fs::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "Could not write favorites: " + temp.string();
            return false;
        }
        out << kHeader << "\n";
        for (const FavoriteEntry& entry : m_entries) {
            out << escapeField(entry.name) << '\t' << escapeField(entry.magnet)
                << '\t' << entry.size << '\t' << entry.seeders << '\t'
                << entry.leechers << '\t' << escapeField(entry.source) << "\n";
        }
        if (!out) {
            error = "Could not finish writing favorites: " + temp.string();
            return false;
        }
    }
    fs::remove(path, ec);
    ec.clear();
    fs::rename(temp, path, ec);
    if (ec) {
        error = "Could not replace favorites: " + ec.message();
        return false;
    }
    return true;
}

bool Favorites::add(const FavoriteEntry& entry, std::string* error) {
    if (entry.magnet.empty() || identity(entry.magnet).empty()) {
        if (error) *error = "A favorite needs a magnet link.";
        return false;
    }
    const std::string key = identity(entry.magnet);
    auto existing = std::find_if(
        m_entries.begin(), m_entries.end(),
        [&key](const FavoriteEntry& e) { return identity(e.magnet) == key; });
    if (existing != m_entries.end()) {
        if (!entry.name.empty()) existing->name = entry.name;
        if (entry.size > 0) existing->size = entry.size;
        if (entry.seeders >= 0) existing->seeders = entry.seeders;
        if (entry.leechers >= 0) existing->leechers = entry.leechers;
        if (!entry.source.empty()) existing->source = entry.source;
        existing->magnet = entry.magnet;
    } else {
        m_entries.push_back(entry);
    }
    std::string saveError;
    if (!save(saveError)) {
        if (error) *error = saveError;
        return false;
    }
    return true;
}

bool Favorites::remove(const std::string& magnet, std::string* error) {
    const std::string key = identity(magnet);
    const std::size_t before = m_entries.size();
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                   [&key](const FavoriteEntry& e) {
                                       return identity(e.magnet) == key;
                                   }),
                    m_entries.end());
    if (m_entries.size() == before) return true;
    std::string saveError;
    if (!save(saveError)) {
        if (error) *error = saveError;
        return false;
    }
    return true;
}

bool Favorites::toggle(const FavoriteEntry& entry, std::string* error) {
    if (contains(entry.magnet)) {
        (void)remove(entry.magnet, error);
        return false;
    }
    (void)add(entry, error);
    return true;
}

bool Favorites::contains(const std::string& magnet) const {
    if (magnet.empty()) return false;
    const std::string key = identity(magnet);
    if (key.empty()) return false;
    for (const FavoriteEntry& entry : m_entries) {
        if (identity(entry.magnet) == key) return true;
    }
    return false;
}
