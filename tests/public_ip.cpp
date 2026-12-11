// Public IP answer parsing.
//
// The address is displayed in the status bar and comes from the network, so
// the parser keeps only something shaped like an address and a two-letter
// country, and reports nothing when the answer has neither. These are the
// real ipinfo.io and ipapi.co shapes.
#include "SystemUtils.h"
#include "test_support.h"

#include <string>

namespace {

void check(const char* body, const char* expectedIp,
           const char* expectedCountry, bool expectedResult, const char* what) {
    std::string ip;
    std::string country;
    const bool parsed = SystemUtils::parsePublicIpAnswer(body, ip, country);
    testsupport::ok(parsed == expectedResult && ip == expectedIp &&
                        country == expectedCountry,
                    "%s (got \"%s\", \"%s\")", what, ip.c_str(),
                    country.c_str());
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("the real provider answers");
    check(R"({"ip":"185.137.102.251","city":"Pedrera","country":"ES"})",
          "185.137.102.251", "ES", true, "ipinfo.io is read");
    check(R"({"ip":"185.137.102.251","country":"ES","country_code":"ES"})",
          "185.137.102.251", "ES", true, "ipapi.co is read");

    testsupport::section("what is kept and what is dropped");
    check(R"({"ip":"2001:db8::1","country":"es"})", "2001:db8::1", "ES", true,
          "an IPv6 address is kept and the country is uppercased");
    check(R"({"ip":"<script>","country":"ES"})", "", "ES", false,
          "an address with markup is not shown");
    check(R"({"ip":"1.2.3.4","country":"Spain"})", "1.2.3.4", "", true,
          "a country that is not a code is dropped");
    check("{}", "", "", false, "an empty answer carries nothing");
    check("not json", "", "", false, "garbage carries nothing");

    return testsupport::report("public_ip");
}
