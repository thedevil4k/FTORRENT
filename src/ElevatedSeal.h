#ifndef ELEVATEDSEAL_H
#define ELEVATEDSEAL_H

#include <string>

/**
 * @brief Optional, elevated sealing of a protected download folder.
 *
 * The application itself stays unprivileged. On Windows a button in the
 * Security window can start one minimal helper with UAC elevation whose only
 * job is to deny execution on a new or empty folder and write the marker;
 * it never touches settings, the network or a torrent. On Linux the same
 * button asks a polkit-authorized helper for a noexec mount of the folder,
 * because mode bits alone cannot restrain root.
 *
 * Both helpers obey the four process caps: a second-generation environment
 * marker, a memory limit, a wall-clock timeout and a one-process limit.
 */
namespace ElevatedSeal {

// True when this process is the sealed-mode helper invocation. main() checks
// this before creating FLTK widgets or acquiring the single-instance lock.
bool isHelperInvocation(int argc, char** argv);

// Runs the helper and returns its process exit code.
int runHelper(int argc, char** argv);

// True when the current process is already elevated (admin on Windows, root on
// Linux). Used to say plainly that elevation cannot add protection there.
bool isElevated();

// Path of this process's executable, used to spawn the helper.
std::string executablePath();

// Starts the elevated helper for 'folder'. Returns false and fills 'error' when
// the helper could not be started or reported a failure.
bool startForFolder(const std::string& folder, std::string& error);

} // namespace ElevatedSeal

#endif // ELEVATEDSEAL_H
