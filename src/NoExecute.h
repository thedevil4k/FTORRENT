#ifndef NOEXECUTE_H
#define NOEXECUTE_H

#include <filesystem>
#include <string>

/**
 * @brief The one implementation of "files in this folder cannot run".
 *
 * Two features need it: a quarantine folder, whose bytes are only read, and the
 * protected download folder, where torrents land. Both want the folder itself
 * to stay traversable (a directory needs execute permission to be entered) and
 * every regular file below it to be refused when the loader asks to run it.
 *
 * Windows: a deny-execute ACE for Everyone with inherit-only inheritance, so it
 * reaches files through every subdirectory and never locks the folder itself.
 * Linux/macOS: 0700 folders and 0600 files. The rule is then verified by asking
 * the operating system the same question an exec asks, never by trusting the
 * ACL or mode that was written.
 *
 * The caller chooses and owns the path; nothing here deletes a file.
 */
namespace NoExecute {

// Applies the rule to 'path' and everything under it. Returns false and fills
// 'error' when the permissions cannot be written or a file still runs.
bool seal(const std::filesystem::path& path, std::string& error);

// Asks the operating system whether this file could still be executed.
bool executionAllowed(const std::filesystem::path& path);

} // namespace NoExecute

#endif // NOEXECUTE_H
