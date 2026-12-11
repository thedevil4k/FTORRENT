#ifndef FTORRENT_TESTS_TORRENT_FIXTURE_H
#define FTORRENT_TESTS_TORRENT_FIXTURE_H

// A tiny real .torrent for the session tests. Shared so each test process
// builds the same fixture instead of carrying a copy that can drift.
#include <libtorrent/bencode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/entry.hpp>
#include <libtorrent/file_storage.hpp>
#include <libtorrent/version.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace testsupport {

// Writes a payload and a one-file .torrent for it under 'root', and returns
// the .torrent path. No network is involved.
inline std::filesystem::path
writeTestTorrent(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "payload", ec);
    {
        std::ofstream out(root / "payload" / "data.bin", std::ios::binary);
        out << "data";
    }

#if LIBTORRENT_VERSION_NUM >= 20100
    std::vector<lt::create_file_entry> files;
    files.emplace_back("data.bin", 4);
    lt::create_torrent creator(std::move(files));
#else
    lt::file_storage files;
    files.add_file("data.bin", 4);
    lt::create_torrent creator(files);
#endif
    lt::set_piece_hashes(creator, (root / "payload").string());
    const lt::entry metadata = creator.generate();
    std::vector<char> encoded;
    lt::bencode(std::back_inserter(encoded), metadata);

    const fs::path torrentPath = root / "test.torrent";
    std::ofstream out(torrentPath, std::ios::binary);
    out.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
    return torrentPath;
}

} // namespace testsupport

#endif // FTORRENT_TESTS_TORRENT_FIXTURE_H
