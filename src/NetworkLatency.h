#ifndef NETWORKLATENCY_H
#define NETWORKLATENCY_H

/**
 * @brief A latency number that is available before any peer has answered.
 *
 * The peer sampler can only report a round-trip time once libtorrent has a
 * connected peer with an RTT. With no torrents, or a swarm that is still
 * connecting, that is no number at all. This module fills that gap with a TCP
 * connect to a fixed public anycast address: no HTTP request, no payload and no
 * DNS lookup, just the handshake and its time. It is the same kind of contact a
 * ping makes, and it is what lets the status bar always show a number while the
 * network is reachable. The peer median still wins whenever one is available.
 */
namespace NetworkLatency {

// Short enough that three failed endpoints still fit in one sampler turn and
// the worker can be joined promptly at shutdown.
constexpr int kProbeTimeoutMs = 800;

// Milliseconds for a TCP connect to 'host' (an IPv4 literal) and 'port'.
// Returns -1 on timeout or any error. 0 is a real, immediate answer.
int probeTcpMs(const char* host, int port, int timeoutMs);

// Tries a short list of fixed public anycast endpoints and returns the first
// successful TCP connect time, or -1 when none answers.
int fallbackMs();

} // namespace NetworkLatency

#endif // NETWORKLATENCY_H
