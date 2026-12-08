#ifndef PEERLATENCY_H
#define PEERLATENCY_H

#include <vector>

/**
 * @brief How one latency number is derived from peer round-trip times.
 *
 * The status bar used to ping a public DNS server every second. That contacted
 * a third party nobody asked for, and it said nothing about the torrents
 * themselves. The samples now come from libtorrent's peer information, and
 * this module owns the two rules around them: how many are collected (so a
 * large swarm cannot turn one UI tick into a full scan) and how they become a
 * single representative number.
 */
namespace PeerLatency {

// One sample reads at most this many torrents...
constexpr int kMaxTorrentsPerSample = 8;
// ...and this many peers from each, so the cost stays bounded on a big swarm.
constexpr int kMaxPeersPerSample = 32;

// How often the status bar is refreshed. Sampling asks libtorrent for peer
// lists, which is far too expensive for the 10 Hz UI tick.
constexpr int kSampleIntervalMs = 5000;

// Median of the positive samples, in milliseconds. Zero and negative RTTs mean
// "not measured yet" in libtorrent, so they are ignored rather than reported as
// an instantaneous connection. Returns -1 when no sample is positive: the
// caller shows "--", never a made-up zero.
int representative(const std::vector<int>& samplesMs);

} // namespace PeerLatency

#endif // PEERLATENCY_H
