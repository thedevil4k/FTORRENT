// Peer latency aggregation.
//
// The status bar shows one number for the whole session. These checks pin how
// the peer samples become it: unusable samples are ignored, the middle one
// wins over an outlier, and "no sample" is -1 rather than a flattering zero.
#include "PeerLatency.h"
#include "NetworkLatency.h"
#include "test_support.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstring>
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

    testsupport::section("a TCP fallback measures without a peer RTT");
    {
#ifdef _WIN32
        WSADATA winsock{};
        (void)WSAStartup(MAKEWORD(2, 2), &winsock);
        using SocketHandle = SOCKET;
        using SocketLength = int;
        const SocketHandle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        const SocketHandle invalid = INVALID_SOCKET;
#else
        using SocketHandle = int;
        using SocketLength = socklen_t;
        const SocketHandle listener = socket(AF_INET, SOCK_STREAM, 0);
        const SocketHandle invalid = -1;
#endif
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        SocketLength length = static_cast<SocketLength>(sizeof(address));
        bool listening =
            listener != invalid &&
            bind(listener, reinterpret_cast<sockaddr*>(&address),
                 sizeof(address)) == 0 &&
            getsockname(listener, reinterpret_cast<sockaddr*>(&address),
                        &length) == 0 &&
            listen(listener, 1) == 0;
        testsupport::ok(listening, "a loopback listener starts for the probe");
        if (listening) {
            const int port = ntohs(address.sin_port);
            const int measured =
                NetworkLatency::probeTcpMs("127.0.0.1", port, 1000);
            testsupport::ok(measured >= 0,
                            "a connect to the listener yields milliseconds");
#ifdef _WIN32
            closesocket(listener);
#else
            close(listener);
#endif
            testsupport::ok(
                NetworkLatency::probeTcpMs("127.0.0.1", port, 200) < 0,
                "a closed port reports no latency instead of inventing zero");
        }
    }

    return testsupport::report("peer_latency");
}
