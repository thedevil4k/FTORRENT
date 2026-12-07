#include "ProtectedDownload.h"
#include "NoExecute.h"
#include "SettingsManager.h"

#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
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
    return NoExecute::seal(target, error);
}

std::string ProtectedDownload::defaultSavePath(std::string& error) {
    error.clear();

    auto& settings = SettingsManager::instance();
    const std::string folder = settings.getProtectedDownloadFolder();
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
        // empty one takes no time to seal; a populated one was sealed when it
        // was created and its files inherit the rule.
        needsSeal = true;
    }

    if (needsSeal && !NoExecute::seal(target, error)) {
        error = "Could not protect " + folder + ": " + error;
        // Do not leave an unsealed folder under the name the Security window
        // promised was protected.
        if (created) removeIfEmpty(target);
        return settings.getDefaultSavePath();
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
