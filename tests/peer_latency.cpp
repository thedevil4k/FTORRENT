// Peer latency aggregation.
//
// The status bar shows one number for the whole session. These checks pin how
// the peer samples become it: unusable samples are ignored, the middle one
// wins over an outlier, and "no sample" is -1 rather than a flattering zero.
#include "PeerLatency.h"
#include "test_support.h"

#include <vector>

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("no usable sample means no number");
    testsupport::ok(PeerLatency::representative({}) == -1,
                    "an empty sample list reports -1");
    testsupport::ok(PeerLatency::representative({0, -5, 0}) == -1,
                    "zero and negative RTTs are not measurements");

    testsupport::section("the median ignores the outliers");
    testsupport::ok(PeerLatency::representative({40}) == 40,
                    "a single sample is the answer");
    testsupport::ok(PeerLatency::representative({10, 20, 1000}) == 20,
                    "one fast and one slow peer do not move the middle");
    testsupport::ok(PeerLatency::representative({100, 5, 20, 0}) == 20,
                    "an unusable sample is dropped before the median");
    testsupport::ok(PeerLatency::representative({10, 20}) == 15,
                    "an even count averages the two middle values");
    testsupport::ok(PeerLatency::representative({-1, 30, 30}) == 30,
                    "negative values are ignored, not sorted in");

    return testsupport::report("peer_latency");
}
