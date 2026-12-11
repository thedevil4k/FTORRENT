// RAM mode policy.
//
// A mode is a memory/disk-buffer choice. These checks pin that it never carries
// a connection, active-slot or rate limit: those are the user's, and the old
// implementation silently overwrote them on every mode switch.
#include "RamMode.h"
#include "test_support.h"

namespace lt = libtorrent;

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    const lt::settings_pack eco = RamMode::settingsFor(0);
    const lt::settings_pack normal = RamMode::settingsFor(1);
    const lt::settings_pack turbo = RamMode::settingsFor(2);
    const lt::settings_pack fallback = RamMode::settingsFor(99);

    testsupport::section("a RAM mode never owns the user's limits");
    for (const lt::settings_pack* pack : {&eco, &normal, &turbo}) {
        testsupport::ok(!pack->has_val(lt::settings_pack::connections_limit),
                        "the connection limit is not touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::active_limit),
                        "the active-torrent limit is not touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::active_downloads),
                        "the active-download limit is not touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::unchoke_slots_limit),
                        "the upload slots are not touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::download_rate_limit),
                        "the download limit is not touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::upload_rate_limit),
                        "the upload limit is not touched");
    }

    testsupport::section("each mode still decides its buffering");
    testsupport::ok(eco.get_int(lt::settings_pack::max_queued_disk_bytes) ==
                        64 * 1024,
                    "ECO keeps the disk queue at the minimum block");
    testsupport::ok(eco.get_int(lt::settings_pack::disk_io_write_mode) ==
                        lt::settings_pack::disable_os_cache,
                    "ECO writes through the OS cache");
    testsupport::ok(normal.get_int(lt::settings_pack::max_queued_disk_bytes) ==
                        256 * 1024 * 1024,
                    "NORMAL uses 256 MiB");
    testsupport::ok(turbo.get_int(lt::settings_pack::max_queued_disk_bytes) ==
                        2000 * 1024 * 1024,
                    "TURBO uses 2 GiB");
    testsupport::ok(turbo.get_int(lt::settings_pack::send_buffer_watermark) ==
                        5 * 1024 * 1024,
                    "TURBO raises the send watermark");
    testsupport::ok(
        fallback.get_int(lt::settings_pack::max_queued_disk_bytes) ==
            normal.get_int(lt::settings_pack::max_queued_disk_bytes),
        "an unknown mode falls back to NORMAL");

    return testsupport::report("ram_mode");
}
