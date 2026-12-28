#include "ProtectedDownload.h"
#include "NoExecute.h"
#include "SettingsManager.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

// A marker written when the folder is sealed and checked before it is trusted
// again. Without it, a populated folder that merely happens to be stored in
// settings (copied profile, folder recreated by hand) would be handed out as
// "protected" although nothing ever denied execution there.
const char* const kMarkerName = ".ftorrent-protected";

std::string trim(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

fs::path markerPath(const fs::path& folder) {
    return folder / kMarkerName;
}

// True only when the folder's own rule is intact. A marker left in a folder
// whose deny rule was removed is not evidence: POSIX mode bits do not inherit,
// so the marker alone could be 0600 while sibling executables are 0755. Every
// regular file inside must be refused execution by the OS.
bool folderIsProtected(const fs::path& folder, std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(markerPath(folder), ec)) {
        error = "the protection marker is missing";
        return false;
    }
    return NoExecute::seal(folder, error);
}

bool writeMarker(const fs::path& folder, std::string& error) {
    const fs::path marker = markerPath(folder);
    {
        std::ofstream out(marker, std::ios::binary | std::ios::trunc);
        if (!out) {
            error =
                "Could not write the protection marker in " + folder.string();
            return false;
        }
        out << "FTorrent protected download folder\n";
        out << "Files here are denied execute permission.\n";
    }
#ifndef _WIN32
    std::error_code ec;
    fs::permissions(marker, fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, ec);
#endif
    return true;
}

void discardMarker(const fs::path& folder) {
    std::error_code ignored;
    fs::remove(markerPath(folder), ignored);
}

std::string toUtf8(const fs::path& path) {
#ifdef _WIN32
    // libtorrent and FLTK speak UTF-8; path::string() on Windows is the
    // active code page, which would mangle a folder such as "Descargas José".
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
#else
    return path.string();
#endif
}

fs::path pathFromUtf8(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

// Removes a folder this call created when sealing it failed, so an unprotected
// folder is not left under the name the user was told was protected.
void removeIfEmpty(const fs::path& path) {
    std::error_code ec;
    if (fs::is_empty(path, ec) && !ec) {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
}

} // namespace

bool ProtectedDownload::create(const std::string& requested, std::string& path,
                               std::string& error) {
    path.clear();
    error.clear();

    const std::string cleaned = trim(requested);
    if (cleaned.empty()) {
        error = "Choose the folder that should receive the torrents.";
        return false;
    }

    fs::path target = pathFromUtf8(cleaned);
    if (!target.is_absolute()) {
        error = "The protected folder needs an absolute path.";
        return false;
    }

    std::error_code ec;
    if (fs::is_symlink(target, ec)) {
        error = "Choose a real folder, not a link to another one.";
        return false;
    }
    ec.clear();

    const bool existed = fs::exists(target, ec);
    if (ec) {
        error = "Could not inspect the folder: " + ec.message();
        return false;
    }

    if (existed) {
        if (!fs::is_directory(target, ec)) {
            error = "That path is a file. Choose a folder.";
            return false;
        }
        if (!fs::is_empty(target, ec)) {
            error = "That folder already contains files. Choose a new or empty "
                    "folder: denying execution there would stop those files "
                    "from running.";
            return false;
        }
    } else {
        if (!fs::create_directories(target, ec)) {
            error = "Could not create the folder: " + ec.message();
            return false;
        }
    }

    if (!NoExecute::seal(target, error)) {
        if (!existed) removeIfEmpty(target);
        return false;
    }
    // The marker is written inside the sealed folder and then the rule is
    // applied once more, so the file proving the promise is itself covered by
    // it. A failure leaves nothing that could later be mistaken for protection.
    if (!writeMarker(target, error) || !NoExecute::seal(target, error)) {
        discardMarker(target);
        if (!existed) removeIfEmpty(target);
        return false;
    }

    const fs::path resolved = fs::weakly_canonical(target, ec);
    path = toUtf8(ec ? target : resolved);
    return true;
}

bool ProtectedDownload::reseal(const std::string& path, std::string& error) {
    error.clear();

    const std::string cleaned = trim(path);
    if (cleaned.empty()) {
        error = "There is no protected folder to protect again.";
        return false;
    }

    const fs::path target = pathFromUtf8(cleaned);
    std::error_code ec;
    if (!fs::is_directory(target, ec)) {
        error = "The protected folder no longer exists. Create it again.";
        return false;
    }
    // Repair path: only a folder that already carries our marker may be
    // re-sealed. A populated folder without it can hold the user's own
    // programs, and stripping their execute permission needs an explicit
    // confirmation in the Security window, not a silent repair.
    ec.clear();
    if (!fs::is_regular_file(markerPath(target), ec)) {
        error = "This folder has no protection marker. Choose a new or empty "
                "folder instead, or confirm repairing it in the Security "
                "window.";
        return false;
    }
    if (!NoExecute::seal(target, error)) return false;
    return writeMarker(target, error) && NoExecute::seal(target, error);
}

std::string ProtectedDownload::defaultSavePath(std::string& error) {
    error.clear();

    auto& settings = SettingsManager::instance();
    // Not const: the last use is `return folder`, which can then move the
    // string out instead of copying it.
    std::string folder = settings.getProtectedDownloadFolder();
    if (!settings.getProtectedDownloadEnabled() || folder.empty()) {
        return settings.getDefaultSavePath();
    }

    const fs::path target = pathFromUtf8(folder);
    std::error_code ec;
    bool needsSeal = false;
    bool created = false;
    if (!fs::is_directory(target, ec)) {
        if (!fs::create_directories(target, ec)) {
            error = "Could not create the protected download folder " + folder +
                    ": " + ec.message();
            return settings.getDefaultSavePath();
        }
        needsSeal = true;
        created = true;
    } else if (fs::is_empty(target, ec) && !ec) {
        // A folder someone recreated by hand has no inherited rule yet. An
        // empty one takes no time to seal.
        needsSeal = true;
    } else if (!folderIsProtected(target, error)) {
        // Populated and not provably sealed. Sealing it here could strip the
        // execute permission from programs the user already has, so it is
        // refused and the explicit repair in the Security window is the way
        // out.
        error = "The protected folder " + folder +
                " is not sealed (" + error +
                "). Open the Security window and press Create and protect "
                "to repair it.";
        return settings.getDefaultSavePath();
    }

    if (needsSeal) {
        if (!NoExecute::seal(target, error)) {
            error = "Could not protect " + folder + ": " + error;
            if (created) removeIfEmpty(target);
            return settings.getDefaultSavePath();
        }
        if (!writeMarker(target, error) || !NoExecute::seal(target, error)) {
            error = "Could not protect " + folder + ": " + error;
            discardMarker(target);
            if (created) removeIfEmpty(target);
            return settings.getDefaultSavePath();
        }
    }
    return folder;
}

bool ProtectedDownload::samePath(const std::string& left,
                                 const std::string& right) {
    if (left.empty() || right.empty()) return false;
    std::error_code leftError;
    std::error_code rightError;
    const fs::path a =
        fs::weakly_canonical(pathFromUtf8(trim(left)), leftError);
    const fs::path b =
        fs::weakly_canonical(pathFromUtf8(trim(right)), rightError);
    if (leftError || rightError) return trim(left) == trim(right);
    return a == b;
}

bool ProtectedDownload::exists(const std::string& path) {
    const std::string cleaned = trim(path);
    if (cleaned.empty()) return false;
    std::error_code ec;
    return fs::is_directory(pathFromUtf8(cleaned), ec);
}
