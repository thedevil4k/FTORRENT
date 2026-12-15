// The quarantine download of an archive, end to end.
//
// A loopback swarm (the seeder is this process, on 127.0.0.1) runs through
// TorrentFileHashTask the way the dialog calls it: the pieces of the archive
// are downloaded into a quarantine folder, the folder is sealed, the file's
// SHA-256 is computed, and the RAR/ZIP kept there is read in place so its
// runnable entries are extracted and hashed. This is the scenario the UI
// reports to the user when they ask for a file in quarantine; the pieces of
// it that could not be reached before -- download, hash, extract -- are
// pinned here against a real torrent, because no offline suite can reach the
// piece-fetch path.
#include "ArchiveProbeSession.h"
#include "FileHash.h"
#include "Quarantine.h"
#include "QuarantineArchive.h"
#include "TorrentFileHashTask.h"
#include "SecurityTypes.h"

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/bencode.hpp>
#include <libtorrent/bdecode.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/entry.hpp>
#include <libtorrent/posix_disk_io.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/settings_pack.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/version.hpp>

#include <FL/Fl.H>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace lt = libtorrent;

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

std::string sha256Of(const fs::path& path) {
    std::string digest;
    std::string error;
    if (!FileHash::sha256File(path.string(), digest, error))
        return std::string();
    return digest;
}

const QuarantineArchiveFile*
findByPath(const std::vector<QuarantineArchiveFile>& files,
           const std::string& path) {
    for (const QuarantineArchiveFile& file : files) {
        if (file.path == path) return &file;
    }
    return nullptr;
}

// A torrent of the fixture, seeded on the loopback interface. The seeder is
// the only peer the task can meet, so the test never reaches the internet.
class LocalSeeder {
public:
    LocalSeeder(const fs::path& fixture, int pieceLength) {
        try {
            build(fixture, pieceLength);
        } catch (const std::exception& e) {
            m_error = std::string("the seeder failed: ") + e.what();
        }
    }

    ~LocalSeeder() {
        // The torrent is removed and the removal is waited for, the same way
        // the application's probe does it: libtorrent keeps the torrent alive
        // until its own I/O tasks are done, and a session torn down while the
        // disk thread is still reading the seeder's file leaves that thread
        // running on freed memory.
        if (m_session) {
            ArchiveProbeSession::shutdown(*m_session, m_handle);
            m_session.reset();
        }
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    LocalSeeder(const LocalSeeder&) = delete;
    LocalSeeder& operator=(const LocalSeeder&) = delete;

    bool ok() const { return m_error.empty(); }
    const std::string& error() const { return m_error; }
    fs::path dir() const { return m_dir; }
    unsigned short port() const { return m_port; }
    const std::shared_ptr<lt::torrent_info>& info() const { return m_info; }

private:
    void build(const fs::path& fixture, int pieceLength) {
        std::error_code ec;
        m_dir = fs::temp_directory_path() / "ftorrent-file-hash-network";
        fs::remove_all(m_dir, ec);
        fs::create_directories(m_dir, ec);

        m_file = m_dir / fixture.filename();
        fs::copy_file(fixture, m_file, fs::copy_options::overwrite_existing,
                      ec);
        if (ec) {
            m_error = "could not copy the fixture: " + ec.message();
            return;
        }
        m_size = static_cast<std::int64_t>(fs::file_size(m_file));

#if LIBTORRENT_VERSION_NUM >= 20100
        std::vector<lt::create_file_entry> files;
        files.emplace_back(m_file.filename().string(), m_size);
        lt::create_torrent creator(files, pieceLength,
                                   lt::create_torrent::v1_only);
#else
        lt::file_storage storage;
        storage.add_file(m_file.filename().string(), m_size);
        lt::create_torrent creator(storage, pieceLength,
                                   lt::create_torrent::v1_only);
#endif

        lt::error_code hashError;
        lt::set_piece_hashes(creator, m_dir.string(), hashError);
        if (hashError) {
            m_error = "could not hash the fixture: " + hashError.message();
            return;
        }

        const lt::entry meta = creator.generate();
        std::vector<char> bytes;
        lt::bencode(std::back_inserter(bytes), meta);
#if LIBTORRENT_VERSION_NUM >= 20100
        lt::bdecode_node root;
        lt::error_code decodeError;
        lt::bdecode(bytes.data(), bytes.data() + bytes.size(), root,
                    decodeError);
        if (decodeError) {
            m_error = "could not parse the torrent: " + decodeError.message();
            return;
        }
        const lt::bdecode_node info = root.dict_find_dict("info");
        if (!info) {
            m_error = "the torrent has no info section";
            return;
        }
        lt::error_code infoError;
        m_info = std::make_shared<lt::torrent_info>(
            info, infoError, lt::load_torrent_limits{}, lt::from_info_section);
#else
        lt::error_code infoError;
        m_info = std::make_shared<lt::torrent_info>(
            lt::span<char const>(bytes.data(), bytes.size()), infoError,
            lt::from_span);
#endif
        if (infoError) {
            m_error = "could not read the torrent back: " + infoError.message();
            return;
        }

        lt::settings_pack settings;
        settings.set_str(lt::settings_pack::listen_interfaces, "127.0.0.1:0");
        settings.set_bool(lt::settings_pack::enable_dht, false);
        settings.set_bool(lt::settings_pack::enable_lsd, false);
        settings.set_bool(lt::settings_pack::enable_upnp, false);
        settings.set_bool(lt::settings_pack::enable_natpmp, false);
        settings.set_int(lt::settings_pack::alert_mask,
                         lt::alert_category::status |
                             lt::alert_category::error);
        lt::session_params sessionParams(settings);
        sessionParams.disk_io_constructor = lt::posix_disk_io_constructor;
        m_session = std::make_unique<lt::session>(sessionParams);

        lt::add_torrent_params atp;
        atp.ti = m_info;
        atp.save_path = m_dir.string();
        m_handle = m_session->add_torrent(atp);

        for (int i = 0; i < 200; ++i) {
            if (m_handle.status().is_seeding) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!m_handle.status().is_seeding) {
            m_error = "the seeder never started";
            return;
        }
        for (int i = 0; i < 200; ++i) {
            if (m_session->is_listening()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        m_port = m_session->listen_port();
        if (m_port == 0) {
            m_error = "the seeder got no port";
        }
    }

    fs::path m_dir;
    fs::path m_file;
    std::string m_error;
    std::int64_t m_size = 0;
    unsigned short m_port = 0;
    std::shared_ptr<lt::torrent_info> m_info;
    std::unique_ptr<lt::session> m_session;
    lt::torrent_handle m_handle;
};

} // namespace

int main() {
    // The task delivers its answer on the UI thread through Fl::awake().
    // Without the lock, FLTK on Linux drops that message while the main thread
    // is inside Fl::wait(), so the download finished and no answer ever
    // arrived. Every other suite that drives Fl::awake() calls this first.
    Fl::lock();

#ifdef FTORRENT_ARCHIVE_FIXTURES
    const fs::path fixtures(FTORRENT_ARCHIVE_FIXTURES);
#else
    const fs::path fixtures;
#endif

    const fs::path fixture = fixtures / "setup.zip";
    const std::string digest = sha256Of(fixture);
    ok(!digest.empty(), "the fixture's digest is available");
    if (digest.empty()) {
        std::cout << "\nquarantine download checks=" << checks
                  << " failures=" << failures << '\n';
        return 1;
    }

    section("the pieces are downloaded and hashed in quarantine");
    std::string quarantineError;
    std::string quarantineDir;
    ok(Quarantine::create(quarantineDir, quarantineError),
       "a quarantine folder can be created");
    if (quarantineDir.empty()) {
        std::cout << "  error: " << quarantineError << '\n';
        std::cout << "\nquarantine download checks=" << checks
                  << " failures=" << failures << '\n';
        return 1;
    }

    LocalSeeder seeder(fixture, 32768);
    ok(seeder.ok(), seeder.error().c_str());
    if (!seeder.ok()) {
        Quarantine::remove(quarantineDir);
        std::cout << "\nquarantine download checks=" << checks
                  << " failures=" << failures << '\n';
        return 1;
    }

    lt::add_torrent_params params;
    params.ti = seeder.info();
    params.save_path = seeder.dir().string();
    params.peers.push_back(
        lt::tcp::endpoint(lt::make_address("127.0.0.1"), seeder.port()));

    std::atomic<bool> delivered{false};
    TorrentFileHashTask::Result result;
    auto deliver = [&](TorrentFileHashTask::Result answer) {
        result = std::move(answer);
        delivered = true;
    };

    const auto task = TorrentFileHashTask::start(
        params, 0, "setup.zip", seeder.dir().string(), deliver, quarantineDir,
        nullptr, /*keepFile=*/true);
    ok(task != nullptr, "the download task started");

    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(90);
    while (!delivered.load() && std::chrono::steady_clock::now() < deadline) {
        Fl::wait(0.05);
    }
    ok(delivered.load(), "the task delivered a result");
    ok(result.ok, "the download succeeded");
    if (result.ok) {
        ok(result.sha256 == digest,
           "the file's SHA-256 matches the digest of the archive");
        ok(!result.diskPath.empty(), "the downloaded file is kept");
        ok(fs::is_regular_file(result.diskPath), "the kept file exists");
        ok(!Quarantine::executionAllowed(result.diskPath),
           "the kept file cannot be executed");

        section("the archive is read in place and its runnable entries "
                "are extracted and hashed");
        ok(result.archive.inspected, "the RAR/ZIP is recognised as an archive");
        const QuarantineArchiveFile* exe =
            findByPath(result.archive.files, "setup.exe");
        ok(exe != nullptr, "setup.exe is listed as an entry");
        if (exe) {
            ok(!exe->diskPath.empty(), "it was extracted to a path on disk");
            ok(!exe->sha256.empty(), "its SHA-256 was computed");
            if (!exe->diskPath.empty() && fs::is_regular_file(exe->diskPath)) {
                ok(sha256Of(exe->diskPath) == exe->sha256,
                   "the digest belongs to the extracted bytes");
                ok(!Quarantine::executionAllowed(exe->diskPath),
                   "the extracted entry cannot be executed");
            }
        }
    } else {
        std::cout << "    error: " << result.error << '\n';
    }

    if (task) task->cancel();
    Quarantine::remove(quarantineDir);

    std::cout << "\nquarantine download checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
