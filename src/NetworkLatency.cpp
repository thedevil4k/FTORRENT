#include "NetworkLatency.h"

#include <chrono>
#include <mutex>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

#ifdef _WIN32
using Socket = SOCKET;
Socket invalidSocket() {
    return INVALID_SOCKET;
}
void closeSocket(Socket s) {
    closesocket(s);
}
bool setNonBlocking(Socket s) {
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
}
int lastSocketError() {
    return WSAGetLastError();
}
bool connectPending(int error) {
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS;
}
int waitWritable(Socket s, int timeoutMs) {
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(s, &writable);
    timeval timeout{};
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    return select(0, nullptr, &writable, nullptr, &timeout);
}
bool socketFailed(Socket s) {
    int error = 0;
    int length = static_cast<int>(sizeof(error));
    return getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error),
                      &length) != 0 ||
           error != 0;
}
void ensureSockets() {
    static std::once_flag once;
    std::call_once(once, [] {
        WSADATA data{};
        (void)WSAStartup(MAKEWORD(2, 2), &data);
    });
}
#else
using Socket = int;
Socket invalidSocket() {
    return -1;
}
void closeSocket(Socket s) {
    ::close(s);
}
bool setNonBlocking(Socket s) {
    const int flags = ::fcntl(s, F_GETFL, 0);
    return flags != -1 && ::fcntl(s, F_SETFL, flags | O_NONBLOCK) != -1;
}
int lastSocketError() {
    return errno;
}
bool connectPending(int error) {
    return error == EINPROGRESS;
}
int waitWritable(Socket s, int timeoutMs) {
    fd_set writable;
    FD_ZERO(&writable);
    FD_SET(s, &writable);
    timeval timeout{};
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    return select(s + 1, nullptr, &writable, nullptr, &timeout);
}
bool socketFailed(Socket s) {
    int error = 0;
    socklen_t length = sizeof(error);
    return getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &length) != 0 ||
           error != 0;
}
void ensureSockets() {}
#endif

} // namespace

int NetworkLatency::probeTcpMs(const char* host, int port, int timeoutMs) {
    if (!host || !*host || port <= 0 || port > 65535 || timeoutMs < 0)
        return -1;
    ensureSockets();

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(port));
    if (inet_pton(AF_INET, host, &address.sin_addr) != 1) return -1;

    const Socket socketHandle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socketHandle == invalidSocket()) return -1;
    if (!setNonBlocking(socketHandle)) {
        closeSocket(socketHandle);
        return -1;
    }

    const auto started = std::chrono::steady_clock::now();
    const int connected =
        ::connect(socketHandle, reinterpret_cast<const sockaddr*>(&address),
                  static_cast<int>(sizeof(address)));
    if (connected != 0) {
        if (!connectPending(lastSocketError())) {
            closeSocket(socketHandle);
            return -1;
        }
        const int ready = waitWritable(socketHandle, timeoutMs);
        if (ready <= 0 || socketFailed(socketHandle)) {
            closeSocket(socketHandle);
            return -1;
        }
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    closeSocket(socketHandle);
    return static_cast<int>(elapsed < 0 ? 0 : elapsed);
}

int NetworkLatency::fallbackMs() {
    struct Target {
        const char* host;
        int port;
    };
    // Fixed IPv4 literals: no DNS lookup adds time or fails independently of
    // the connection. The order prefers a plain HTTPS anycast endpoint, then
    // two other well-known public resolvers.
    static const Target targets[] = {
        {"1.1.1.1", 443}, {"9.9.9.9", 443}, {"8.8.8.8", 53}};
    for (const Target& target : targets) {
        const int milliseconds =
            probeTcpMs(target.host, target.port, kProbeTimeoutMs);
        if (milliseconds >= 0) return milliseconds;
    }
    return -1;
}
