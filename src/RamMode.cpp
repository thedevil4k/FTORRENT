#include "RamMode.h"

namespace lt = libtorrent;

lt::settings_pack RamMode::settingsFor(int mode) {
    lt::settings_pack pack;

    if (mode == 0) { // ECO: write through, keep almost nothing queued
        // 64 KB is libtorrent's minimum block size.
        pack.set_int(lt::settings_pack::max_queued_disk_bytes, 64 * 1024);
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::disable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::disable_os_cache);
        pack.set_int(lt::settings_pack::send_buffer_watermark, 16 * 1024);
        pack.set_int(lt::settings_pack::send_buffer_low_watermark, 8 * 1024);
    } else if (mode == 2) { // TURBO: RAM as a large disk buffer
        pack.set_int(lt::settings_pack::max_queued_disk_bytes,
                     2000 * 1024 * 1024);
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::send_buffer_watermark, 5 * 1024 * 1024);
        pack.set_int(lt::settings_pack::send_buffer_low_watermark,
                     1 * 1024 * 1024);
    } else { // NORMAL: the balanced default
        pack.set_int(lt::settings_pack::max_queued_disk_bytes,
                     256 * 1024 * 1024);
        pack.set_int(lt::settings_pack::disk_io_write_mode,
                     lt::settings_pack::enable_os_cache);
        pack.set_int(lt::settings_pack::disk_io_read_mode,
                     lt::settings_pack::enable_os_cache);
    }
    return pack;
}
