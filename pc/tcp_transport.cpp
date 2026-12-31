#include "tcp_transport.hpp"
#include "wire.hpp"
#include <algorithm>
#include <cstring>
#include <limits>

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
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mobilegpu::pc {
namespace {

#ifdef _WIN32
struct WsaInit {
    WsaInit() {
        WSADATA wsa{};
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
            throw TransportError("WSAStartup failed");
    }
};
void ensureWsa() { static WsaInit init; }
void closeSock(std::uintptr_t s) noexcept { ::closesocket(static_cast<SOCKET>(s)); }
void shutdownSock(std::uintptr_t s) noexcept { ::shutdown(static_cast<SOCKET>(s), SD_BOTH); }
int lastSockErr() noexcept { return WSAGetLastError(); }
bool isWouldBlock(int err) noexcept { return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS; }
#else
void ensureWsa() {}
void closeSock(int s) noexcept { ::close(s); }
void shutdownSock(int s) noexcept { ::shutdown(s, SHUT_RDWR); }
int lastSockErr() noexcept { return errno; }
bool isWouldBlock(int err) noexcept { return err == EWOULDBLOCK || err == EAGAIN || err == EINPROGRESS; }
#endif

template <class Sock>
void waitReady(Sock s, bool write, unsigned timeoutMs) {
    const int waitMs = timeoutMs > static_cast<unsigned>(std::numeric_limits<int>::max())
        ? std::numeric_limits<int>::max()
        : static_cast<int>(timeoutMs);
#ifdef _WIN32
    WSAPOLLFD pfd{};
    pfd.fd = static_cast<SOCKET>(s);
    pfd.events = write ? POLLOUT : POLLIN;
    const int r = WSAPoll(&pfd, 1, waitMs);
#else
    pollfd pfd{};
    pfd.fd = s;
    pfd.events = write ? POLLOUT : POLLIN;
    int r;
    do {
        r = ::poll(&pfd, 1, waitMs);
    } while (r < 0 && errno == EINTR);
#endif
    if (r == 0) throw TransportError("TCP transfer timed out");
    if (r < 0) throw TransportError("TCP poll failed");
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        if (!write && (pfd.revents & POLLIN)) return;
        throw TransportError("TCP connection closed");
    }
}

template <class Sock>
void setNonBlocking(Sock s, bool nb) {
#ifdef _WIN32
    u_long mode = nb ? 1 : 0;
    if (::ioctlsocket(static_cast<SOCKET>(s), FIONBIO, &mode) != 0)
        throw TransportError("failed to configure socket mode");
#else
    const int flags = ::fcntl(s, F_GETFL, 0);
    if (flags < 0 || ::fcntl(s, F_SETFL, nb ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) < 0)
        throw TransportError("failed to configure socket mode");
#endif
}

template <class Sock>
void readExact(Sock s, std::uint8_t* dst, std::size_t len, unsigned timeoutMs) {
    std::size_t off = 0;
    while (off < len) {
        waitReady(s, false, timeoutMs);
#ifdef _WIN32
        const int n = ::recv(static_cast<SOCKET>(s), reinterpret_cast<char*>(dst + off),
                             static_cast<int>(len - off), 0);
#else
        const ssize_t n = ::recv(s, dst + off, len - off, 0);
#endif
        if (n == 0) throw TransportError("TCP peer disconnected");
        if (n < 0) {
            const int err = lastSockErr();
            if (isWouldBlock(err)) continue;
            throw TransportError("TCP read failed");
        }
        off += static_cast<std::size_t>(n);
    }
}

template <class Sock>
void writeExact(Sock s, const std::uint8_t* src, std::size_t len, unsigned timeoutMs) {
    std::size_t off = 0;
    while (off < len) {
        waitReady(s, true, timeoutMs);
#ifdef _WIN32
        const int n = ::send(static_cast<SOCKET>(s), reinterpret_cast<const char*>(src + off),
                             static_cast<int>(len - off), 0);
#else
        const ssize_t n = ::send(s, src + off, len - off, MSG_NOSIGNAL);
#endif
        if (n <= 0) {
            const int err = lastSockErr();
            if (n < 0 && isWouldBlock(err)) continue;
            throw TransportError("TCP write failed");
        }
        off += static_cast<std::size_t>(n);
    }
}

} // namespace

HostPort parseHostPort(const std::string& spec, std::uint16_t defaultPort) {
    if (spec.empty()) throw TransportError("empty host address");
    HostPort out;
    out.port = defaultPort;
    const auto colon = spec.rfind(':');
    const auto rbracket = spec.rfind(']');
    if (colon != std::string::npos && (rbracket == std::string::npos || colon > rbracket)) {
        out.host = spec.substr(0, colon);
        const auto portStr = spec.substr(colon + 1);
        if (out.host.empty() || portStr.empty()) throw TransportError("invalid host:port");
        unsigned long val = 0;
        for (char c : portStr) {
            if (c < '0' || c > '9') throw TransportError("invalid port");
            val = val * 10 + static_cast<unsigned long>(c - '0');
            if (val > 65535) throw TransportError("port out of range");
        }
        if (val == 0) throw TransportError("port must be non-zero");
        out.port = static_cast<std::uint16_t>(val);
    } else {
        out.host = spec;
    }
    if (out.host.size() >= 2 && out.host.front() == '[' && out.host.back() == ']')
        out.host = out.host.substr(1, out.host.size() - 2);
    if (out.host.empty()) throw TransportError("empty host address");
    return out;
}

TcpTransport::~TcpTransport() { close(); }

TcpTransport::SocketHandle TcpTransport::currentSocket() const noexcept {
    std::lock_guard<std::mutex> lock(state_);
    return sock_;
}

void TcpTransport::closeIfSame(SocketHandle s) noexcept {
    std::lock_guard<std::mutex> lock(state_);
    if (sock_ == s && sock_ != kInvalidSocket) {
        shutdownSock(sock_);
        closeSock(sock_);
        sock_ = kInvalidSocket;
    }
}

void TcpTransport::close() noexcept {
    std::lock_guard<std::mutex> lock(state_);
    if (sock_ != kInvalidSocket) {
        shutdownSock(sock_);
        closeSock(sock_);
        sock_ = kInvalidSocket;
    }
}

bool TcpTransport::connected() const noexcept {
    return currentSocket() != kInvalidSocket;
}

void TcpTransport::connect(const std::string& host, std::uint16_t port, unsigned timeoutMs) {
    ensureWsa();
    std::scoped_lock io(read_, write_);
    close();

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* res = nullptr;
    const std::string portStr = std::to_string(port);
    if (::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res)
        throw TransportError("cannot resolve host: " + host);

    SocketHandle s = kInvalidSocket;
    for (addrinfo* p = res; p; p = p->ai_next) {
        auto fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
#ifdef _WIN32
        if (fd == INVALID_SOCKET) continue;
        s = static_cast<SocketHandle>(fd);
#else
        if (fd < 0) continue;
        s = fd;
#endif
        try {
            setNonBlocking(s, true);
            int rc = ::connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen));
            if (rc != 0) {
                const int err = lastSockErr();
                if (!isWouldBlock(err)) throw TransportError("TCP connect failed");
                waitReady(s, true, timeoutMs);
                int soErr = 0;
                socklen_t len = sizeof(soErr);
                if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &len) != 0 || soErr != 0)
                    throw TransportError("TCP connect failed");
            }
            int nodelay = 1;
            ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
            break;
        } catch (...) {
            closeSock(s);
            s = kInvalidSocket;
        }
    }
    ::freeaddrinfo(res);
    if (s == kInvalidSocket) throw TransportError("TCP connect failed to " + host + ":" + portStr);

    std::lock_guard<std::mutex> lock(state_);
    sock_ = s;
}

Bytes TcpTransport::readRecord(unsigned timeoutMs) {
    std::lock_guard<std::mutex> lock(read_);
    const SocketHandle s = currentSocket();
    if (s == kInvalidSocket) throw TransportError("TCP transport disconnected");
    try {
        Bytes record(mcpg::HEADER_SIZE);
        readExact(s, record.data(), mcpg::HEADER_SIZE, timeoutMs);
        if (record[0] != 'M' || record[1] != 'C' || record[2] != 'P' || record[3] != 'G' ||
            record[4] != 1 || record[6] != 0 || record[7] != 0)
            throw TransportError("invalid MCPG header over TCP");
        const std::uint32_t payloadLen =
            (static_cast<std::uint32_t>(record[8]) << 24) |
            (static_cast<std::uint32_t>(record[9]) << 16) |
            (static_cast<std::uint32_t>(record[10]) << 8) |
            static_cast<std::uint32_t>(record[11]);
        if (payloadLen > mcpg::MAX_PAYLOAD)
            throw TransportError("MCPG payload length exceeds limit");
        record.resize(mcpg::HEADER_SIZE + payloadLen);
        if (payloadLen > 0)
            readExact(s, record.data() + mcpg::HEADER_SIZE, payloadLen, timeoutMs);
        return record;
    } catch (...) {
        closeIfSame(s);
        throw;
    }
}

void TcpTransport::writeRecord(const Bytes& record, unsigned timeoutMs) {
    if (record.size() < mcpg::HEADER_SIZE || record.size() > mcpg::MAX_RECORD)
        throw TransportError("invalid MCPG record size");
    std::lock_guard<std::mutex> lock(write_);
    const SocketHandle s = currentSocket();
    if (s == kInvalidSocket) throw TransportError("TCP transport disconnected");
    try {
        writeExact(s, record.data(), record.size(), timeoutMs);
    } catch (...) {
        closeIfSame(s);
        throw;
    }
}

} // namespace mobilegpu::pc
