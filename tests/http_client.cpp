// The Windows proxy rule: keep the user's manual proxy and PAC script, drop
// only automatic discovery. There is no equivalent on the other platform.
#include "HttpClient.h"

#include <iostream>

#ifdef _WIN32
#include <windows.h>
#include <wininet.h>

namespace {

int checks = 0;
int failures = 0;

void ok(bool condition, const char* what) {
    checks++;
    if (!condition) {
        failures++;
        std::cout << "    FAIL " << what << '\n';
    }
}

} // namespace
#endif

int main() {
#ifdef _WIN32
    const unsigned long direct = PROXY_TYPE_DIRECT;
    const unsigned long proxy = PROXY_TYPE_PROXY;
    const unsigned long pac = PROXY_TYPE_AUTO_PROXY_URL;
    const unsigned long detect = PROXY_TYPE_AUTO_DETECT;

    ok(HttpClient::proxyFlagsWithoutDetection(detect, false, false) == direct,
       "discovery alone becomes direct");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | detect, false, false) ==
           direct,
       "direct stays direct without discovery");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | proxy | detect, true,
                                              false) == (direct | proxy),
       "a manual proxy is kept and discovery is dropped");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | pac | detect, false,
                                              true) == (direct | pac),
       "a PAC script is kept and discovery is dropped");
    ok(HttpClient::proxyFlagsWithoutDetection(
           direct | proxy | pac | detect, true, true) ==
           (direct | proxy | pac),
       "proxy and PAC are kept together");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | proxy | detect, false,
                                              false) == direct,
       "a proxy bit without a server is dropped");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | pac | detect, false,
                                              false) == direct,
       "a PAC bit without a URL is dropped");
    ok(HttpClient::proxyFlagsWithoutDetection(direct | proxy, true, false) ==
           (direct | proxy),
       "a configuration without discovery is unchanged");

    std::cout << "  checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
#else
    std::cout << "  the Windows proxy rule has no equivalent here\n";
    std::cout << "  checks=0 failures=0\n";
    return 0;
#endif
}
