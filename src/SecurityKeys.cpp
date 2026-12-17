#include "SecurityKeys.h"
#include "SecretStore.h"

#include <cctype>
#include <string>

const char* SecurityKeys::providerId(Provider provider) {
    switch (provider) {
        case Provider::MalwareBazaar:
            return "malwarebazaar";
        case Provider::VirusTotal:
        default:
            return "virustotal";
    }
}

std::string SecurityKeys::normalize(const std::string& key) {
    // Keys are issued as a single token. A copy from a web page or an email can
    // bring a line break in the middle or a trailing space, and neither is part
    // of any key, so every whitespace character is dropped instead of asking
    // the user to clean the paste.
    std::string cleaned;
    cleaned.reserve(key.size());
    for (const char c : key) {
        if (!std::isspace(static_cast<unsigned char>(c))) cleaned.push_back(c);
    }
    return cleaned;
}

std::string SecurityKeys::storagePath(Provider provider) {
    return SecretStore::path(providerId(provider));
}

std::string SecurityKeys::storageDescription() {
    return SecretStore::storageDescription();
}

bool SecurityKeys::save(Provider provider, const std::string& key,
                        std::string& error) {
    return SecretStore::save(providerId(provider), normalize(key), error);
}

bool SecurityKeys::load(Provider provider, std::string& key) {
    return SecretStore::load(providerId(provider), key);
}

bool SecurityKeys::remove(Provider provider) {
    return SecretStore::remove(providerId(provider));
}

bool SecurityKeys::exists(Provider provider) {
    return SecretStore::exists(providerId(provider));
}
