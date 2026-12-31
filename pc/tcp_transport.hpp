#pragma once
#include "transport.hpp"
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

namespace mobilegpu::pc {

struct HostPort {
    std::string host = "192.168.49.1";
    std::uint16_t port = 40613;
};

HostPort parseHostPort(const std::string& spec, std::uint16_t defaultPort = 40613);

class TcpTransport final : public ITransport {
public:
    TcpTransport() = default;
    ~TcpTransport() override;
    TcpTransport(const TcpTransport&) = delete;
    TcpTransport& operator=(const TcpTransport&) = delete;

    void connect(const std::string& host, std::uint16_t port, unsigned timeoutMs = 10000);
    void close() noexcept override;
    bool connected() const noexcept override;
    Bytes readRecord(unsigned timeoutMs) override;
    void writeRecord(const Bytes& record, unsigned timeoutMs) override;

private:
#ifdef _WIN32
    using SocketHandle = std::uintptr_t;
    static constexpr SocketHandle kInvalidSocket = ~std::uintptr_t(0);
#else
    using SocketHandle = int;
    static constexpr SocketHandle kInvalidSocket = -1;
#endif
    mutable std::mutex state_;
    std::mutex read_, write_;
    SocketHandle sock_ = kInvalidSocket;

    SocketHandle currentSocket() const noexcept;
    void closeIfSame(SocketHandle s) noexcept;
};

} // namespace mobilegpu::pc
