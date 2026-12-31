#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace mobilegpu::pc {
using Bytes = std::vector<std::uint8_t>;

struct TransportError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class ITransport {
public:
    virtual ~ITransport() = default;
    virtual void close() noexcept = 0;
    virtual bool connected() const noexcept = 0;
    virtual Bytes readRecord(unsigned timeoutMs) = 0;
    virtual void writeRecord(const Bytes& record, unsigned timeoutMs) = 0;
};
} // namespace mobilegpu::pc
