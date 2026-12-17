#include "SecretStore.h"
#include "SystemUtils.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

// Marks the blob this class writes, so a stray file is rejected before it is
// ever handed to the OS decryption call.
const char* const MAGIC = "FTKEY1\n";

void wipe(std::string& text) {
    if (!text.empty()) std::memset(&text[0], 0, text.size());
    text.clear();
}

bool validId(const std::string& id) {
    if (id.empty()) return false;
    for (const char c : id) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

std::filesystem::path secretPath(const std::string& id) {
    if (!validId(id)) return {};
    return std::filesystem::path(SystemUtils::getConfigDir()) / "security" /
           (id + ".key");
}

// Creates the directory that holds the secret files. On Linux it is 0700, so
// the file names inside it are not even visible to other users.
bool ensureDirectory(std::string& error) {
    std::error_code ec;
    const std::filesystem::path dir =
        std::filesystem::path(SystemUtils::getConfigDir()) / "security";
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        error = "Could not create " + dir.string() + ": " + ec.message();
        return false;
    }
#ifndef _WIN32
    if (::chmod(dir.string().c_str(), 0700) != 0 && errno != ENOENT) {
        error = "Could not restrict " + dir.string() + " to the current user";
        return false;
    }
#endif
    return true;
}

} // namespace

std::string SecretStore::path(const std::string& id) {
    const std::filesystem::path file = secretPath(id);
    return file.empty() ? std::string() : file.string();
}

std::string SecretStore::storageDescription() {
#ifdef _WIN32
    return "Keys and passwords are encrypted with Windows DPAPI and can only "
           "be read by your Windows user account on this machine.";
#else
    return "Keys and passwords are kept in files only your user can read "
           "(permissions 0600) under " +
           (std::filesystem::path(SystemUtils::getConfigDir()) / "security")
               .string() +
           ".";
#endif
}

#ifdef _WIN32

namespace {

// Plain layout, checked again after decryption: MAGIC, id, newline, value.
// Anything else means the file is not one of ours.
bool parsePlain(const std::string& plain, const std::string& id,
                std::string& value) {
    const std::size_t magicLen = std::strlen(MAGIC);
    if (plain.size() < magicLen || plain.compare(0, magicLen, MAGIC) != 0) {
        return false;
    }
    const std::size_t idStart = magicLen;
    if (plain.size() < idStart + id.size() + 1) return false;
    if (plain.compare(idStart, id.size(), id) != 0) return false;
    if (plain[idStart + id.size()] != '\n') return false;
    value = plain.substr(idStart + id.size() + 1);
    return !value.empty();
}

DATA_BLOB entropyBlob() {
    static const char* entropy = "FTorrent security key";
    DATA_BLOB blob;
    blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(entropy));
    blob.cbData = static_cast<DWORD>(std::strlen(entropy));
    return blob;
}

} // namespace

bool SecretStore::save(const std::string& id, const std::string& value,
                       std::string& error) {
    if (!validId(id)) {
        error = "Invalid secret name";
        return false;
    }
    if (value.empty()) return remove(id);

    if (!ensureDirectory(error)) return false;

    std::string plain = std::string(MAGIC) + id + "\n" + value;
    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plain.data()));
    in.cbData = static_cast<DWORD>(plain.size());
    DATA_BLOB out{};
    DATA_BLOB entropy = entropyBlob();

    const BOOL ok = CryptProtectData(&in, L"FTorrent secret", &entropy, nullptr,
                                     nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    wipe(plain);
    if (!ok) {
        error = "Windows could not protect the secret (error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }

    const std::filesystem::path target = secretPath(id);
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
        LocalFree(out.pbData);
        error = "Could not write " + target.string();
        return false;
    }
    file.write(reinterpret_cast<const char*>(out.pbData),
               static_cast<std::streamsize>(out.cbData));
    file.close();
    LocalFree(out.pbData);
    if (!file) {
        error = "Could not finish writing " + target.string();
        return false;
    }
    return true;
}

bool SecretStore::load(const std::string& id, std::string& value) {
    value.clear();
    if (!validId(id)) return false;
    const std::filesystem::path target = secretPath(id);
    std::ifstream file(target, std::ios::binary);
    if (!file) return false;

    std::vector<char> blob((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
    if (blob.empty()) return false;

    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE*>(blob.data());
    in.cbData = static_cast<DWORD>(blob.size());
    DATA_BLOB out{};
    DATA_BLOB entropy = entropyBlob();
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return false; // A different user, or a corrupted file.
    }

    std::string plain(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    const bool ok = parsePlain(plain, id, value);
    wipe(plain);
    return ok;
}

#else

bool SecretStore::save(const std::string& id, const std::string& value,
                       std::string& error) {
    if (!validId(id)) {
        error = "Invalid secret name";
        return false;
    }
    if (value.empty()) return remove(id);

    if (!ensureDirectory(error)) return false;

    const std::filesystem::path target = secretPath(id);
    const std::string plain = std::string(MAGIC) + id + "\n" + value;

    // 0600 at creation time, not after the fact: a chmod that follows the
    // write leaves a window in which the value is world-readable.
    const int fd = ::open(target.string().c_str(),
                          O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        error = "Could not create " + target.string();
        return false;
    }
    // Previous content may have been wider than this value; the open() above
    // truncated it, so the file is the new length already.
    std::size_t written = 0;
    while (written < plain.size()) {
        const ssize_t n =
            ::write(fd, plain.data() + written, plain.size() - written);
        if (n <= 0) break;
        written += static_cast<std::size_t>(n);
    }
    ::fsync(fd);
    ::close(fd);

    if (written != plain.size()) {
        ::unlink(target.string().c_str());
        error = "Could not write " + target.string();
        return false;
    }
    // The umask cannot widen 0600, but an inherited or replaced file could
    // carry wider bits; make the end state explicit either way.
    ::chmod(target.string().c_str(), 0600);
    return true;
}

bool SecretStore::load(const std::string& id, std::string& value) {
    value.clear();
    if (!validId(id)) return false;
    std::ifstream file(secretPath(id), std::ios::binary);
    if (!file) return false;

    std::string plain((std::istreambuf_iterator<char>(file)),
                      std::istreambuf_iterator<char>());

    const std::size_t magicLen = std::strlen(MAGIC);
    bool ok = false;
    if (plain.size() >= magicLen + id.size() + 1 &&
        plain.compare(0, magicLen, MAGIC) == 0 &&
        plain.compare(magicLen, id.size(), id) == 0 &&
        plain[magicLen + id.size()] == '\n') {
        value = plain.substr(magicLen + id.size() + 1);
        ok = !value.empty();
    }
    wipe(plain);
    return ok;
}

#endif

bool SecretStore::remove(const std::string& id) {
    const std::filesystem::path target = secretPath(id);
    if (target.empty()) return false;
    std::error_code ec;
    std::filesystem::remove(target, ec);
    return !ec;
}

bool SecretStore::exists(const std::string& id) {
    const std::filesystem::path target = secretPath(id);
    if (target.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(target, ec);
}
