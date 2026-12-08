#ifndef SINGLEINSTANCE_H
#define SINGLEINSTANCE_H

#include <string>

/**
 * @brief One FTorrent per configuration directory.
 *
 * Two instances share settings.ini and the .fastresume files, so the last one
 * to write wins and a torrent can be restored from state the other instance
 * has already changed. The lock is per configuration directory, which keeps
 * the tests (each with its own scratch directory) independent while a real
 * profile gets exactly one process.
 *
 * The lock is held until the process exits; there is nothing to release.
 */
namespace SingleInstance {

// Returns true when this process now holds the lock. Returns false when
// another instance has it, with 'error' filled for the user.
bool acquire(std::string& error);

} // namespace SingleInstance

#endif // SINGLEINSTANCE_H
