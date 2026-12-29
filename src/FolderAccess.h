#ifndef FOLDERACCESS_H
#define FOLDERACCESS_H

#include <string>

/**
 * @brief What the operating system lets this user do with a folder.
 *
 * The answer is obtained by asking the OS, not by reading mode bits: on
 * Windows a folder is written through FILE_ADD_FILE and traversed through
 * execute permission, which a POSIX-style "is it writable" check would get
 * wrong. For a directory, 'executable' means traverse (the directory can be
 * entered), not that files inside can run: that separate question is answered
 * by 'filesRunnable', probed on a file created inside the folder.
 */
namespace FolderAccess {

struct Permissions {
    bool exists = false;
    bool isDirectory = false;
    bool readable = false;
    bool writable = false;
    // Traverse for a directory, execute for a file.
    bool executable = false;
    // For a directory: whether a regular file created inside could run.
    bool filesRunnable = false;
};

// Inspects 'path' (UTF-8). A path that does not exist comes back with
// exists=false and every permission false; nothing is created or changed.
Permissions inspect(const std::string& path);

// One human-readable line for a folder: "Permissions: read, write, enter
// (folder) - files here cannot run", or the missing/empty-path wording.
std::string describePermissions(const Permissions& permissions,
                                const std::string& path);

} // namespace FolderAccess

#endif // FOLDERACCESS_H
