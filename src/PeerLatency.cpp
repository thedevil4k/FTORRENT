#include "PeerLatency.h"

#include <algorithm>
#include <cstddef>

int PeerLatency::representative(const std::vector<int>& samplesMs) {
    std::vector<int> positive;
    positive.reserve(samplesMs.size());
    for (const int sample : samplesMs) {
        if (sample > 0) positive.push_back(sample);
    }
    if (positive.empty()) return -1;

    std::sort(positive.begin(), positive.end());
    const std::size_t middle = positive.size() / 2;
    if (positive.size() % 2 != 0) return positive[middle];
    // Two middle values: their average, rounded down. A median is used rather
    // than a minimum because one fast peer should not make a laggy swarm look
    // healthy, and rather than an average because one stalled peer should not
    // dominate either.
    return (positive[middle - 1] + positive[middle]) / 2;
}
