#include "AntivirusExclusion.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

std::string normalized(const std::string& path, bool caseInsensitive) {
    std::string text = path;
    std::replace(text.begin(), text.end(), '/', '\\');
    while (text.size() > 1 && (text.back() == '\\' || text.back() == '/')) {
        text.pop_back();
    }
    if (caseInsensitive) {
        for (char& ch : text) {
            ch =
                static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
    }
    return text;
}

#ifdef _WIN32
std::string toUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), size, nullptr, nullptr);
    return out;
}

// Reads the value NAMES of Defender's exclusion key: each excluded path is a
// value name, with little or no data. Returns false only when the key exists
// but cannot be read; a missing key means "no exclusions".
bool readDefenderExclusions(std::vector<std::string>& out, bool& readable) {
    readable = true;
    HKEY key = nullptr;
    const wchar_t* subkey =
        L"SOFTWARE\\Microsoft\\Windows Defender\\Exclusions\\Paths";
    const LSTATUS opened = RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0,
                                         KEY_READ | KEY_WOW64_64KEY, &key);
    if (opened == ERROR_FILE_NOT_FOUND) return true;
    if (opened != ERROR_SUCCESS) {
        readable = false;
        return false;
    }

    for (DWORD index = 0;; ++index) {
        wchar_t name[32768];
        DWORD nameLength = static_cast<DWORD>(std::size(name));
        DWORD type = 0;
        const LSTATUS status = RegEnumValueW(key, index, name, &nameLength,
                                             nullptr, &type, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status != ERROR_SUCCESS) {
            readable = false;
            break;
        }
        out.push_back(toUtf8(std::wstring(name, nameLength)));
    }
    RegCloseKey(key);
    return true;
}
#endif

} // namespace

bool AntivirusExclusion::matches(const std::string& path,
                                 const std::vector<std::string>& exclusions,
                                 bool caseInsensitive) {
    const std::string target = normalized(path, caseInsensitive);
    if (target.empty()) return false;
    for (const std::string& exclusion : exclusions) {
        const std::string candidate = normalized(exclusion, caseInsensitive);
        if (candidate.empty()) continue;
        if (target == candidate) return true;
        if (target.size() > candidate.size() &&
            target.compare(0, candidate.size(), candidate) == 0 &&
            target[candidate.size()] == '\\') {
            return true;
        }
    }
    return false;
}

AntivirusExclusion::ExclusionStatus
AntivirusExclusion::forPath(const std::string& path) {
    ExclusionStatus status;
#ifdef _WIN32
    status.product = "Windows Defender";
    std::vector<std::string> exclusions;
    bool readable = true;
    readDefenderExclusions(exclusions, readable);
    if (!readable) {
        status.reason =
            "Windows Defender's exclusions need administrator access.";
        return status;
    }
    status.available = true;
    status.excluded = matches(path, exclusions, true);
#else
    (void)path;
    status.reason = "exclusion status is not available on this platform.";
#endif
    return status;
}
