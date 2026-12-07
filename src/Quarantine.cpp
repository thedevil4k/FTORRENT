#include "Quarantine.h"
#include "NoExecute.h"

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

bool Quarantine::create(std::string& path, std::string& error) {
    path.clear();
    error.clear();

    std::random_device device;
    static const char digits[] = "0123456789abcdef";
    for (int attempt = 0; attempt < 8; ++attempt) {
        std::string name = "ftorrent-quarantine-";
        for (int i = 0; i < 16; ++i) {
            name.push_back(digits[device() % 16]);
        }

        std::error_code ec;
        const fs::path candidate = fs::temp_directory_path(ec) / name;
        if (ec) {
            error = "could not find the temporary folder: " + ec.message();
            return false;
        }
        if (!fs::create_directory(candidate, ec)) {
            if (ec) {
                error = "could not create the quarantine folder: " +
                        ec.message();
                return false;
            }
            continue; // the name already existed; try another one
        }
        path = candidate.string();
        break;
    }

    if (path.empty()) {
        error = "could not create a quarantine folder";
        return false;
    }

    std::string permissionError;
    if (!NoExecute::seal(fs::path(path), permissionError)) {
        remove(path);
        path.clear();
        error = permissionError;
        return false;
    }
    return true;
}

bool Quarantine::denyExecution(const std::string& path, std::string& error) {
    error.clear();
    std::error_code ec;
    if (path.empty() || !fs::is_directory(path, ec)) {
        error = "the quarantine folder is gone";
        return false;
    }
    return NoExecute::seal(fs::path(path), error);
}

void Quarantine::remove(const std::string& path) {
    if (path.empty()) return;
    std::error_code ec;
    fs::remove_all(path, ec);
}

bool Quarantine::exists(const std::string& path) {
    std::error_code ec;
    return !path.empty() && fs::is_directory(path, ec);
}

bool Quarantine::executionAllowed(const std::string& path) {
    return NoExecute::executionAllowed(fs::path(path));
}

bool Quarantine::isInsideTemp(const std::string& path) {
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::temp_directory_path(ec), ec);
    if (ec) return false;
    const fs::path target = fs::weakly_canonical(fs::path(path), ec);
    if (ec) return false;

    auto rootIt = root.begin();
    auto targetIt = target.begin();
    for (; rootIt != root.end(); ++rootIt, ++targetIt) {
        if (targetIt == target.end() || *rootIt != *targetIt) return false;
    }
    return true;
}
