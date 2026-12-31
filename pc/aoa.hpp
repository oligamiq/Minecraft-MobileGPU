#pragma once
#include "transport.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace mobilegpu::pc {
struct UsbPath {
    std::uint8_t bus = 0;
    Bytes ports;
    bool operator==(const UsbPath& o) const { return bus == o.bus && ports == o.ports; }
    std::string str() const;
};
struct Device {
    UsbPath path;
    std::uint8_t address = 0;
    std::uint16_t vid = 0, pid = 0;
};
struct Endpoint { std::uint8_t address, attributes; std::uint16_t maxPacket; };
struct Interface {
    int number, alternate;
    std::uint8_t cls, subclass, protocol;
    std::vector<Endpoint> endpoints;
};
struct BulkPair { int number, alternate; std::uint8_t in, out; std::uint16_t outMaxPacket; };
class UsbError : public TransportError { public: using TransportError::TransportError; };
class UsbHandle {
public:
    virtual ~UsbHandle() = default;
    virtual int control(std::uint8_t type, std::uint8_t request, std::uint16_t value,
                        std::uint16_t index, std::uint8_t* data, std::uint16_t length,
                        unsigned timeoutMs) = 0;
    virtual std::vector<Interface> interfaces() = 0;
    virtual void claim(int number, int alternate) = 0;
    virtual int bulk(std::uint8_t endpoint, std::uint8_t* data, int length,
                     unsigned timeoutMs) = 0; // throws on ANY transfer error, even with partial data
};
class UsbBackend {
public:
    virtual ~UsbBackend() = default;
    virtual std::vector<Device> enumerate() = 0;
    virtual std::unique_ptr<UsbHandle> open(const Device& device) = 0;
    virtual void waitMs(unsigned ms) = 0;
    virtual void prepareAccessory() {}
};
bool isAccessory(const Device& d);
BulkPair chooseBulkPair(const std::vector<Interface>& interfaces);
class AoaTransport final : public ITransport {
public:
    // Backend outlives transport and its handles. connect() requires no active I/O.
    // One reader and one writer may run concurrently; close is safe during I/O.
    // In-flight transfers retain the handle until their finite timeout/completion.
    explicit AoaTransport(UsbBackend& backend) : backend_(backend) {}
    AoaTransport(const AoaTransport&) = delete;
    AoaTransport& operator=(const AoaTransport&) = delete;
    void connect(const UsbPath& selected);
    void close() noexcept override;
    bool connected() const noexcept override;
    Bytes readRecord(unsigned timeoutMs) override;
    void writeRecord(const Bytes& record, unsigned timeoutMs) override;
private:
    UsbBackend& backend_;
    std::shared_ptr<UsbHandle> handle_;
    mutable std::mutex state_;
    std::mutex read_,write_;
    void closeIfSame(const std::shared_ptr<UsbHandle>& h) noexcept;
    BulkPair bulk_{};
};
std::unique_ptr<UsbBackend> makeLibusbBackend();
} // namespace
