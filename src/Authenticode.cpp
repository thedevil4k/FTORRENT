#include "Authenticode.h"

#include <filesystem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <vector>
#endif

namespace {

#ifdef _WIN32

// The signer's subject name, read from the certificate WinVerifyTrust used.
// Best effort: a signature can be trusted without a readable subject, and the
// state is what matters, not the name.
std::string signerFromState(HANDLE stateData) {
    // The handle is not the provider data: WTHelperProvDataFromStateData is
    // the conversion. Casting it directly gave a provider with no signer,
    // which is why the first version could verify a signature but never name
    // who signed it.
    CRYPT_PROVIDER_DATA* data = WTHelperProvDataFromStateData(stateData);
    if (!data) return {};
    CRYPT_PROVIDER_SGNR* signer =
        WTHelperGetProvSignerFromChain(data, 0, FALSE, 0);
    if (!signer) return {};
    CRYPT_PROVIDER_CERT* cert = WTHelperGetProvCertFromChain(signer, 0);
    if (!cert || !cert->pCert) return {};

    // The returned size includes the terminating NUL. It is the *return*
    // value, not an out parameter: reading 'size' without assigning it left
    // the name empty on every call.
    const DWORD size = CertGetNameStringA(
        cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, nullptr, 0);
    if (size <= 1) return {};
    std::vector<char> buffer(size, '\0');
    if (!CertGetNameStringA(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0,
                            nullptr, buffer.data(), size)) {
        return {};
    }
    // A name that came back empty is not a name.
    if (buffer[0] == '\0') return {};
    return std::string(buffer.data());
}

#endif

} // namespace

bool Authenticode::isSupported() {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

Authenticode::Result Authenticode::inspect(const std::string& path) {
    Result result;

    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        result.state = State::Missing;
        result.summary = "The file is not on disk, so it has no signature to "
                         "read.";
        return result;
    }

#ifndef _WIN32
    // Linux and macOS have no Authenticode. Saying so is the answer; a green
    // tick here would be a claim this build cannot support.
    result.state = State::Unsupported;
    result.summary = "Authenticode signatures are a Windows format; this "
                     "platform cannot read one.";
    return result;
#else
    // The wide path WinVerifyTrust needs. A path that does not convert is not
    // a file this check can describe.
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (needed <= 1) {
        result.state = State::Unknown;
        result.summary = "The file path could not be read.";
        return result;
    }
    std::wstring widePath(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, widePath.data(), needed);
    widePath.resize(static_cast<std::size_t>(needed - 1));

    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = widePath.c_str();

    WINTRUST_DATA data{};
    data.cbStruct = sizeof(data);
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &fileInfo;
    // Offline on purpose: the cache and the local store only. A chain that
    // would need a network round trip is reported as untrusted rather than
    // turning a shield click into a request to a certificate authority.
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    // Offline on purpose: the cache and the local store only. Revocation is
    // not consulted at all (WTD_REVOKE_NONE above) because the newer
    // cache-only revocation flag is not in every SDK this builds against, and
    // a check that silently needs the network is worse than one that says it
    // did not ask.
    data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_SAFER_FLAG;

    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(nullptr, &policy, &data);

    switch (status) {
        case ERROR_SUCCESS:
            result.state = State::Trusted;
            result.signer = signerFromState(data.hWVTStateData);
            break;
        case TRUST_E_NOSIGNATURE:
        case TRUST_E_SUBJECT_FORM_UNKNOWN:
        case TRUST_E_PROVIDER_UNKNOWN:
            result.state = State::Unsigned;
            break;
        case TRUST_E_EXPLICIT_DISTRUST:
            // Signed, and this machine was told not to trust that publisher.
            result.state = State::UntrustedChain;
            break;
        case TRUST_E_SUBJECT_NOT_TRUSTED:
            result.state = State::UntrustedChain;
            break;
        case CERT_E_UNTRUSTEDROOT:
        case CERT_E_CHAINING:
        case CERT_E_REVOKED:
        case CERT_E_REVOCATION_FAILURE:
        case CERT_E_EXPIRED:
            result.state = State::UntrustedChain;
            break;
        case TRUST_E_BAD_DIGEST:
        case TRUST_E_CERT_SIGNATURE:
            result.state = State::BadSignature;
            break;
        default:
            result.state = State::Unknown;
            break;
    }

    // The state data is a handle the caller owns; leaving it open leaks a
    // certificate chain per call.
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &data);

    result.summary = describe(result);
    return result;
#endif
}

std::string Authenticode::describe(const Result& result) {
    switch (result.state) {
        case State::Unsupported:
            return "Authenticode signatures are a Windows format; this "
                   "platform cannot read one.";
        case State::Missing:
            return "The file is not on disk, so it has no signature to read.";
        case State::Unsigned:
            return "No Authenticode signature. That is common and is not "
                   "evidence of anything by itself.";
        case State::Trusted:
            if (!result.signer.empty()) {
                return "Signed by " + result.signer +
                       ", and the signature matches the file.";
            }
            return "Signed, and the signature matches the file.";
        case State::UntrustedChain:
            return "Signed, but the certificate chain is not trusted on this "
                   "machine (or could not be checked offline).";
        case State::BadSignature:
            return "The signature does not match the file: it was modified "
                   "after signing.";
        case State::Unknown:
            return "The signature could not be checked.";
    }
    return "The signature could not be checked.";
}
