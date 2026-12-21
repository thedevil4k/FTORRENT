#ifndef AUTHENTICODE_H
#define AUTHENTICODE_H

#include <string>

/**
 * @brief What an Authenticode signature says about a file, without running it.
 *
 * The shield already answers "what does the name claim?". This answers a
 * different question: "does the operating system trust who published this
 * file?", and it does so by reading the signature, never by executing the file
 * and never by trusting the file's own name.
 *
 * The check is deliberately offline. WinVerifyTrust is asked with
 * WTD_CACHE_ONLY_URL_RETRIEVAL and WTD_REVOCATION_CHECK_CACHE_ONLY, so a file
 * whose certificate chain cannot be built from the local store is reported as
 * such instead of turning a shield click into a network request to a CA. That
 * is the same rule the rest of the product follows: a provider is contacted
 * only because the user asked, and a signature check is not an exception.
 *
 * Only Windows has Authenticode. Everywhere else, and for a file that does not
 * exist, the answer is Unsupported or Missing and the UI says so rather than
 * showing a green tick it cannot justify.
 */
class Authenticode {
public:
    enum class State {
        Unsupported = 0, // Not a platform with Authenticode (Linux, macOS)
        Missing,         // The file is not there
        Unsigned,        // A readable file with no embedded signature
        Trusted,         // The signature chains to a trusted root, unmodified
        UntrustedChain,  // Signed, but no trusted root on this machine
        BadSignature,    // Signed, but the file no longer matches the hash
        Unknown          // The check could not be completed
    };

    struct Result {
        State state = State::Unknown;
        // The publisher named in the signing certificate, when there is one.
        // It is untrusted text from the file, so a surface that shows it must
        // say so; it is shown verbatim, never interpreted.
        std::string signer;
        // A sentence that names the state without ever claiming the file is
        // safe: "signed by X" is a statement about the signature, not a
        // verdict about the program.
        std::string summary;
    };

    // Reads the signature of 'path'. Never executes the file and never makes
    // a network request: a chain that would need one is reported as
    // UntrustedChain, which is the honest answer offline.
    static Result inspect(const std::string& path);

    // True when this build can answer anything but Unsupported.
    static bool isSupported();

    // The one-line wording for a result, shared by every surface so two
    // windows cannot describe the same signature differently.
    static std::string describe(const Result& result);
};

#endif // AUTHENTICODE_H
