// One instance per configuration directory.
//
// The lock is what keeps two FTorrent processes from writing the same
// settings.ini and .fastresume files. The second acquire in this process is the
// same question a second process asks, without needing to spawn one.
#include "SingleInstance.h"
#include "test_support.h"

#include <string>

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("single_instance");

    std::string error;
    testsupport::section("the first instance wins");
    testsupport::ok(SingleInstance::acquire(error),
                    "the first instance gets the lock%s%s",
                    error.empty() ? "" : ": ", error.c_str());

    testsupport::section("the second is refused");
    error.clear();
    testsupport::ok(!SingleInstance::acquire(error),
                    "a second instance is refused");
    testsupport::ok(!error.empty(), "the refusal explains itself");

    testsupport::removeScratchConfig("single_instance");
    return testsupport::report("single_instance");
}
