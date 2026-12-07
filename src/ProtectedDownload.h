#ifndef PROTECTEDDOWNLOAD_H
#define PROTECTEDDOWNLOAD_H

#include <string>

/**
 * @brief The preferred download folder whose files cannot run.
 *
 * The Security window creates it, stores it in settings and enables it. From
 * then on the Add Torrent dialog prefills it as the save path, so every torrent
 * lands there unless the user picks another folder for that one download.
 *
 * Creating it is deliberately conservative. Only a new or empty folder is
 * accepted: sealing a folder that already holds files would stop programs the
 * user put there from running, and deleting or moving them is not this module's
 * business. The folder itself stays traversable; the rule applies to the files
 * inside, through NoExecute.
 */
namespace ProtectedDownload {

// Creates 'requested' when it does not exist, accepts it when it is an empty
// directory, denies execution on everything inside, and verifies the result
// with the operating system. On success 'path' is the absolute path to store.
// A non-empty folder is refused.
bool create(const std::string& requested, std::string& path,
            std::string& error);

// Re-applies the rule to the folder already stored as the protected one. This
// is the one case where a folder that holds files is accepted: they are the
// files the rule was created for.
bool reseal(const std::string& path, std::string& error);

// The save path a new torrent should use: the protected folder when it is
// enabled, otherwise the path from Preferences. A missing protected folder is
// created and sealed before it is handed out; if that fails, 'error' is filled
// and the normal download path is returned, so a folder is never used without
// the rule this module promises.
std::string defaultSavePath(std::string& error);

// True when both names point at the same existing directory. Used by the
// Security window to decide between resealing the stored folder and creating a
// new one.
bool samePath(const std::string& left, const std::string& right);

// True when 'path' names an existing directory. Cheap; does not inspect the
// permissions of what is inside.
bool exists(const std::string& path);

} // namespace ProtectedDownload

#endif // PROTECTEDDOWNLOAD_H
