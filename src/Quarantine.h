#ifndef QUARANTINE_H
#define QUARANTINE_H

#include <string>

/**
 * @brief A throwaway folder whose files cannot be executed.
 *
 * A downloaded file that nobody has inspected yet must not be able to run.
 * This module owns the filesystem side of that promise: it creates a folder
 * under the system temporary directory, and every file written inside it -
 * including the ones libtorrent creates after the folder exists - is denied
 * execute permission. Reading and hashing still work, which is the point: the
 * bytes can be checked without ever being runnable.
 *
 * Windows: a deny-execute ACE for Everyone, inheritable by files only, so the
 * folder itself stays traversable and can still be cleaned up.
 * Linux/macOS: the folder is 0700 and every file in it is 0600.
 *
 * Nothing here deletes a file it did not create, and nothing touches a path
 * that is not a quarantine folder.
 */
namespace Quarantine {

// Creates a fresh quarantine directory. On success 'path' is the folder and
// the caller owns it: remove() it when done. 'error' is human readable.
bool create(std::string& path, std::string& error);

// Applies the no-execute rule to an existing directory and its contents.
// Called again after a download completes, because a file created by another
// thread may have inherited the rule late.
bool denyExecution(const std::string& path, std::string& error);

// Asks the operating system whether this file could still be executed. It is
// the same question an exec asks: on Windows the file is opened with
// GENERIC_EXECUTE, on Linux with access(X_OK). Used by denyExecution() to
// verify its own work and by the tests that pin the promise.
bool executionAllowed(const std::string& path);

// Removes the directory and everything in it. Never throws and never reports
// failure: a quarantine that cannot be deleted is worse to leave behind than
// to talk about, and the caller has nowhere to show the error.
void remove(const std::string& path);

// True when the path is an existing directory.
bool exists(const std::string& path);

// True when 'path' is inside the system temporary directory. Only used to
// refuse to delete something that is not ours.
bool isInsideTemp(const std::string& path);

} // namespace Quarantine

#endif // QUARANTINE_H
