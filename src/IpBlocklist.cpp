#include "IpBlocklist.h"
#include "SettingsManager.h"

#include <libtorrent/address.hpp>
#include <libtorrent/settings_pack.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

namespace lt = libtorrent;
namespace fs = std::filesystem;

namespace {

const char* const BLOCKLIST_ENABLED_KEY = "IpBlocklistEnabled";
const char* const BLOCKLIST_PATH_KEY = "IpBlocklistPath";

// A blocklist is data the user chose to trust, not a download: the cap keeps a
// wrong path (a disc image, a log) from turning into an unbounded read.
const std::size_t MAX_BLOCKLIST_BYTES = 64 * 1024 * 1024;

// Parsing a file is linear, but every range costs memory in libtorrent's
// filter. This is far beyond the common public lists and still bounded.
const std::size_t MAX_BLOCKLIST_RULES = 1000000;

// Descriptions in eMule and PeerGuardian files are short; a huge line is not a
// rule and is skipped instead of being copied around.
const std::size_t MAX_LINE_BYTES = 4096;

std::string_view trimView(std::string_view text) {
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

std::string trimCopy(std::string_view text) {
    return std::string(trimView(text));
}

// Four decimal octets with values 0-255. Zero-padded octets are accepted
// because eMule ipfilter.dat files commonly write them as 005.001.002.000,
// and the OS parsers disagree on whether leading zeros are valid.
bool parseIpv4(std::string_view text, lt::address_v4& out) {
    lt::address_v4::bytes_type bytes{};
    std::size_t pos = 0;
    for (std::size_t octet = 0; octet < bytes.size(); ++octet) {
        if (pos >= text.size()) return false;
        int value = 0;
        int digits = 0;
        while (pos < text.size() && text[pos] != '.') {
            const char c = text[pos];
            if (c < '0' || c > '9') return false;
            value = value * 10 + (c - '0');
            if (++digits > 3 || value > 255) return false;
            ++pos;
        }
        if (digits == 0) return false;
        bytes[octet] = static_cast<unsigned char>(value);
        if (octet + 1 < bytes.size()) {
            if (pos >= text.size() || text[pos] != '.') return false;
            ++pos;
        }
    }
    if (pos != text.size()) return false;
    out = lt::address_v4(bytes);
    return true;
}

bool parseIpv6(std::string_view text, lt::address_v6& out) {
    if (text.find(':') == std::string_view::npos) return false;
    lt::error_code ec;
    const lt::address address = lt::make_address(std::string(text), ec);
    if (ec || !address.is_v6()) return false;
    out = address.to_v6();
    return true;
}

bool parseAddress(std::string_view text, lt::address& out) {
    const std::string_view trimmed = trimView(text);
    if (trimmed.empty()) return false;
    if (trimmed.find(':') != std::string_view::npos) {
        lt::address_v6 v6;
        if (!parseIpv6(trimmed, v6)) return false;
        out = v6;
        return true;
    }
    lt::address_v4 v4;
    if (!parseIpv4(trimmed, v4)) return false;
    out = v4;
    return true;
}

template <typename Bytes>
bool bytesLessOrEqual(const Bytes& a, const Bytes& b) {
    return !std::lexicographical_compare(b.begin(), b.end(), a.begin(),
                                         a.end());
}

bool addPrefix(lt::ip_filter& filter, const lt::address& address, int prefix) {
    if (address.is_v4()) {
        if (prefix < 0 || prefix > 32) return false;
        const auto bytes = address.to_v4().to_bytes();
        lt::address_v4::bytes_type first{};
        lt::address_v4::bytes_type last{};
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            const int bits =
                std::max(0, std::min(8, prefix - static_cast<int>(i) * 8));
            const unsigned int mask = bits == 0 ? 0u : (0xffu << (8 - bits));
            first[i] = static_cast<unsigned char>(
                bytes[i] & static_cast<unsigned char>(mask));
            last[i] = static_cast<unsigned char>(
                first[i] | static_cast<unsigned char>((~mask) & 0xffu));
        }
        filter.add_rule(lt::address_v4(first), lt::address_v4(last),
                        lt::ip_filter::blocked);
        return true;
    }

    if (prefix < 0 || prefix > 128) return false;
    const auto bytes = address.to_v6().to_bytes();
    lt::address_v6::bytes_type first{};
    lt::address_v6::bytes_type last{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const int bits =
            std::max(0, std::min(8, prefix - static_cast<int>(i) * 8));
        const unsigned int mask = bits == 0 ? 0u : (0xffu << (8 - bits));
        first[i] = static_cast<unsigned char>(bytes[i] &
                                              static_cast<unsigned char>(mask));
        last[i] = static_cast<unsigned char>(
            first[i] | static_cast<unsigned char>((~mask) & 0xffu));
    }
    filter.add_rule(lt::address_v6(first), lt::address_v6(last),
                    lt::ip_filter::blocked);
    return true;
}

bool addCidr(std::string_view text, lt::ip_filter& filter) {
    const std::string_view trimmed = trimView(text);
    if (trimmed.empty()) return false;
    const auto slash = trimmed.find('/');
    const std::string_view addressText = trimView(
        slash == std::string_view::npos ? trimmed : trimmed.substr(0, slash));
    lt::address address;
    if (!parseAddress(addressText, address)) return false;
    const int maxBits = address.is_v4() ? 32 : 128;
    if (slash == std::string_view::npos) {
        return addPrefix(filter, address, maxBits);
    }
    const std::string_view prefixText = trimView(trimmed.substr(slash + 1));
    if (prefixText.empty() || prefixText.size() > 3) return false;
    int value = 0;
    for (char c : prefixText) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    if (value > maxBits) return false;
    return addPrefix(filter, address, value);
}

bool addRange(std::string_view firstText, std::string_view lastText,
              lt::ip_filter& filter) {
    lt::address first;
    lt::address last;
    if (!parseAddress(firstText, first) || !parseAddress(lastText, last)) {
        return false;
    }
    if (first.is_v4() != last.is_v4()) return false;
    if (first.is_v4()) {
        const auto firstBytes = first.to_v4().to_bytes();
        const auto lastBytes = last.to_v4().to_bytes();
        if (!bytesLessOrEqual(firstBytes, lastBytes)) return false;
    } else {
        const auto firstBytes = first.to_v6().to_bytes();
        const auto lastBytes = last.to_v6().to_bytes();
        if (!bytesLessOrEqual(firstBytes, lastBytes)) return false;
    }
    filter.add_rule(first, last, lt::ip_filter::blocked);
    return true;
}

bool parseRangeText(std::string_view text, lt::ip_filter& filter) {
    const auto dash = text.find('-');
    if (dash == std::string_view::npos) return false;
    if (text.find('-', dash + 1) != std::string_view::npos) return false;
    return addRange(trimView(text.substr(0, dash)),
                    trimView(text.substr(dash + 1)), filter);
}

bool parseEntry(std::string_view text, lt::ip_filter& filter) {
    const std::string_view entry = trimView(text);
    if (entry.empty()) return false;
    if (entry.find('-') != std::string_view::npos) {
        return parseRangeText(entry, filter);
    }
    return addCidr(entry, filter);
}

bool parseLine(std::string_view line, lt::ip_filter& filter) {
    const std::string_view text = trimView(line);
    if (text.empty()) return false;
    if (parseEntry(text, filter)) return true;

    // eMule ipfilter.dat: "start - end , access , description". The access
    // level is part of the format but not a decision this app makes: every
    // range in the chosen file is blocked.
    const auto comma = text.find(',');
    if (comma != std::string_view::npos) {
        if (parseEntry(trimView(text.substr(0, comma)), filter)) return true;
    }

    // PeerGuardian .p2p: "description:start-end". The range follows the last
    // colon, so punctuation in the description does not confuse the split.
    const auto colon = text.rfind(':');
    if (colon != std::string_view::npos) {
        if (parseEntry(trimView(text.substr(colon + 1)), filter)) return true;
    }
    return false;
}

struct FilterCache {
    std::mutex mutex;
    std::string path;
    std::uintmax_t size = 0;
    fs::file_time_type mtime{};
    IpBlocklist::Stats stats;
    std::shared_ptr<const lt::ip_filter> filter;
};

FilterCache& filterCache() {
    static FilterCache cache;
    return cache;
}

// Parses on a cache miss, keyed by path, size and modification time. Worker
// threads create their own libtorrent sessions at the same time, so the cache
// is shared and guarded; the returned filter is immutable.
std::shared_ptr<const lt::ip_filter> filterForPath(const std::string& path,
                                                   IpBlocklist::Stats& stats,
                                                   std::string& error) {
    if (path.empty()) {
        error = "Choose an IP blocklist file first.";
        return nullptr;
    }
    std::error_code ec;
    const fs::path filePath(path);
    const std::uintmax_t size = fs::file_size(filePath, ec);
    if (ec) {
        error = "Cannot read the blocklist file: " + ec.message();
        return nullptr;
    }
    const fs::file_time_type mtime = fs::last_write_time(filePath, ec);
    if (ec) {
        error = "Cannot read the blocklist file: " + ec.message();
        return nullptr;
    }

    FilterCache& cache = filterCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.filter && cache.path == path && cache.size == size &&
        cache.mtime == mtime) {
        stats = cache.stats;
        return cache.filter;
    }

    lt::ip_filter parsed;
    IpBlocklist::Stats loaded;
    std::string parseError;
    if (!IpBlocklist::loadFile(path, parsed, loaded, parseError)) {
        error = parseError;
        return nullptr;
    }
    auto shared = std::make_shared<const lt::ip_filter>(std::move(parsed));
    cache.path = path;
    cache.size = size;
    cache.mtime = mtime;
    cache.stats = loaded;
    cache.filter = shared;
    stats = loaded;
    return shared;
}

void addBlockAll(lt::ip_filter& filter) {
    lt::address_v4::bytes_type v4First{};
    lt::address_v4::bytes_type v4Last{};
    v4Last.fill(0xff);
    filter.add_rule(lt::address_v4(v4First), lt::address_v4(v4Last),
                    lt::ip_filter::blocked);

    lt::address_v6::bytes_type v6First{};
    lt::address_v6::bytes_type v6Last{};
    v6Last.fill(0xff);
    filter.add_rule(lt::address_v6(v6First), lt::address_v6(v6Last),
                    lt::ip_filter::blocked);
}

} // namespace

IpBlocklist::Settings IpBlocklist::load() {
    auto& settings = SettingsManager::instance();
    Settings config;
    config.enabled = settings.getBool(BLOCKLIST_ENABLED_KEY, false);
    config.path = trimCopy(settings.getString(BLOCKLIST_PATH_KEY));
    return config;
}

bool IpBlocklist::validate(const Settings& input, Stats* stats,
                           std::string& error) {
    error.clear();
    if (stats) *stats = Stats{};
    Settings config = input;
    config.path = trimCopy(config.path);
    if (!config.enabled) return true;

    Stats loaded;
    if (!filterForPath(config.path, loaded, error)) return false;
    if (stats) *stats = loaded;
    return true;
}

bool IpBlocklist::save(const Settings& input, std::string& error) {
    error.clear();
    Settings config = input;
    config.path = trimCopy(config.path);
    if (!config.path.empty()) {
        std::error_code ec;
        const fs::path absolute = fs::absolute(config.path, ec);
        if (!ec) config.path = absolute.lexically_normal().string();
    }
    if (!validate(config, nullptr, error)) return false;

    auto& settings = SettingsManager::instance();
    settings.setBool(BLOCKLIST_ENABLED_KEY, config.enabled);
    settings.setString(BLOCKLIST_PATH_KEY, config.path);
    if (!settings.save()) {
        error = "Could not write settings.ini";
        return false;
    }
    return true;
}

bool IpBlocklist::loadFile(const std::string& path, lt::ip_filter& filter,
                           Stats& stats, std::string& error) {
    error.clear();
    stats = Stats{};
    filter = lt::ip_filter();
    if (path.empty()) {
        error = "Choose an IP blocklist file first.";
        return false;
    }

    std::error_code ec;
    const fs::path filePath(path);
    const std::uintmax_t size = fs::file_size(filePath, ec);
    if (ec) {
        error = "Cannot read the blocklist file: " + ec.message();
        return false;
    }
    if (size > MAX_BLOCKLIST_BYTES) {
        error = "The blocklist file is larger than " +
                std::to_string(MAX_BLOCKLIST_BYTES / (1024 * 1024)) + " MiB";
        return false;
    }

    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open()) {
        error = "Cannot open the blocklist file";
        return false;
    }

    lt::ip_filter parsed;
    Stats loaded;
    std::string line;
    bool firstLine = true;
    while (std::getline(file, line)) {
        if (firstLine) {
            firstLine = false;
            // Lists published for Windows often carry a UTF-8 BOM; it is a
            // marker, not part of the first range.
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }
        if (line.size() > MAX_LINE_BYTES) {
            ++loaded.skippedLines;
            continue;
        }
        std::string_view view(line);
        const auto hash = view.find('#');
        if (hash != std::string_view::npos) view = view.substr(0, hash);
        view = trimView(view);
        if (view.empty()) continue;
        if (view.size() >= 2 && view[0] == '/' && view[1] == '/') continue;

        if (!parseLine(view, parsed)) {
            ++loaded.skippedLines;
            continue;
        }
        ++loaded.ranges;
        if (loaded.ranges > MAX_BLOCKLIST_RULES) {
            error = "The blocklist has more than " +
                    std::to_string(MAX_BLOCKLIST_RULES) + " ranges";
            return false;
        }
    }
    if (file.bad()) {
        error = "Error reading the blocklist file";
        return false;
    }
    if (loaded.ranges == 0) {
        error = "The blocklist contains no usable IP ranges";
        return false;
    }
    filter = std::move(parsed);
    stats = loaded;
    return true;
}

bool IpBlocklist::applyTo(lt::session_params& params, std::string* error) {
    if (error) error->clear();
    Settings config = load();
    if (!config.enabled) return false;

    Stats stats;
    std::string reason;
    const std::shared_ptr<const lt::ip_filter> filter =
        filterForPath(config.path, stats, reason);

    // One policy for peers and trackers, stated here rather than inherited from
    // a library default: an address on the list is refused wherever it appears.
    params.settings.set_bool(lt::settings_pack::apply_ip_filter_to_trackers,
                             true);
    if (filter) {
        params.ip_filter = *filter;
        return true;
    }

    if (error) *error = reason;
    // Fail closed. An enabled blocklist that silently turned into "no filter"
    // when the file disappeared or changed would let every listed address
    // through without telling the user; blocking all traffic keeps the promise
    // until the file loads again.
    params.ip_filter = lt::ip_filter();
    addBlockAll(params.ip_filter);
    return true;
}
