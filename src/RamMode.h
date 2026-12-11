#ifndef RAMMODE_H
#define RAMMODE_H

#include <libtorrent/settings_pack.hpp>

/**
 * @brief The settings a "RAM usage mode" owns.
 *
 * ECO/NORMAL/TURBO only decide how much disk buffering and OS cache the
 * session uses. Connection limits, active slots and transfer rates belong to
 * the user's Preferences and are deliberately absent here: a mode switch must
 * never silently undo a limit the user chose.
 */
namespace RamMode {

// 0 = ECO, 2 = TURBO, anything else = NORMAL.
lt::settings_pack settingsFor(int mode);

} // namespace RamMode

#endif // RAMMODE_H
