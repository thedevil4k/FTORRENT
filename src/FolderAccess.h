#ifndef FOLDERACCESS_H
#define FOLDERACCESS_H

#include <string>

/**
 * @brief What the operating system lets this user do with a folder.
 *
 * The answer is obtained by asking the OS, not by reading mode bits: on
 * Windows a folder is written through FILE_ADD_FILE and traversed through
 * execute permission, which a POSIX-style "is it writable" check would get
 * wrong. The same probe is used for a file, so the Preferences window can
 * report what a path really allows.
 */
namespace FolderAccess {

struct Permissions {
    bool exists = false;
    bool isDirectory = false;
    bool readable = false;
    bool writable = false;
    bool executable = false;
};

// Inspects 'path' (UTF-8). A path that does not exist comes back with
// exists=false and every permission false; nothing is created or changed.
Permissions inspect(const std::string& path);

} // namespace FolderAccess

#endif // FOLDERACCESS_H
