#ifndef SECRETSTORE_H
#define SECRETSTORE_H

#include <string>

/**
 * @brief Storage for small secrets outside settings.ini.
 *
 * settings.ini is plain text and is copied around by backup tools, so
 * provider keys and proxy passwords never go there. Each secret gets a file of
 * its own, protected by the operating system:
 *
 *   Windows  DPAPI (CryptProtectData). The blob is bound to the Windows user
 *            account, so copying the file to another machine does not give the
 *            value to anyone.
 *   Linux    a file in a 0700 directory, created 0600 with open(), so the value
 *            is readable only by the user running FTorrent.
 *
 * Neither path encrypts against a process running as the same user -- nothing
 * at this privilege level can -- and the class does not pretend otherwise.
 */
class SecretStore {
public:
    // Stores value under a stable ASCII id, replacing any previous value. An
    // empty value removes the file. The id is part of the protected payload, so
    // one secret file cannot be swapped for another.
    static bool save(const std::string& id, const std::string& value,
                     std::string& error);

    // Reads the value into 'value'. Returns false when there is none or when
    // the stored blob cannot be decrypted by this user.
    static bool load(const std::string& id, std::string& value);

    static bool remove(const std::string& id);
    static bool exists(const std::string& id);

    // Full path of the file backing the secret. Empty when unavailable.
    static std::string path(const std::string& id);

    // Where and how secrets are kept, for the dialogs. Describes the
    // mechanism, never a stored value.
    static std::string storageDescription();
};

#endif // SECRETSTORE_H
