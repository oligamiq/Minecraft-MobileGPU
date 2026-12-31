#include "aoa.hpp"
#include "wire.hpp"
#include <algorithm>
#include <cstring>
#include <sstream>

namespace mobilegpu::pc {
namespace {
constexpr unsigned controlTimeoutMs = 1000;
constexpr unsigned reenumerationAttempts = 50;
constexpr unsigned pollMs = 100;
constexpr std::uint16_t accessoryVendor = 0x18d1;
Device select(const std::vector<Device>& devices, const UsbPath& path) {
    const Device* found = nullptr;
    for (const auto& d : devices) {
        if (!(d.path == path)) continue;
        if (found) throw UsbError("ambiguous USB physical path");
        found = &d;
    }
    if (!found) throw UsbError("selected USB physical path not found");
    return *found;
}
void sendString(UsbHandle& h, std::uint16_t index, const char* str) {
    Bytes bytes(str, str + std::strlen(str) + 1);
    if (h.control(0x40, 52, 0, index, bytes.data(),
                  static_cast<std::uint16_t>(bytes.size()), controlTimeoutMs)
            != static_cast<int>(bytes.size()))
        throw UsbError("short AOA identity transfer");
}
void negotiate(UsbHandle& h) {
    std::uint8_t protocol[2]{};
    if (h.control(0xc0, 51, 0, 0, protocol, 2, controlTimeoutMs) != 2 ||
        (protocol[0] == 0 && protocol[1] == 0))
        throw UsbError("AOA get protocol failed");
    sendString(h, 0, "MobileGPU");
    sendString(h, 1, "Minecraft Remote");
    sendString(h, 3, "1");
    if (h.control(0x40, 53, 0, 0, nullptr, 0, controlTimeoutMs) != 0)
        throw UsbError("AOA start failed");
}
} // namespace

std::string UsbPath::str() const {
    std::ostringstream s;
    s << static_cast<unsigned>(bus) << '-';
    for (std::size_t i = 0; i < ports.size(); ++i) {
        if (i) s << '.';
        s << static_cast<unsigned>(ports[i]);
    }
    return s.str();
}
bool isAccessory(const Device& d) {
    return d.vid == accessoryVendor &&
        (d.pid == 0x2d00 || d.pid == 0x2d01 || d.pid == 0x2d04 || d.pid == 0x2d05);
}
BulkPair chooseBulkPair(const std::vector<Interface>& interfaces) {
    BulkPair found{};
    bool have = false;
    for (const auto& i : interfaces) {
        if (i.cls != 0xff || i.subclass != 0xff || i.protocol != 0) continue;
        std::uint8_t in = 0, out = 0;
        std::uint16_t outMaxPacket = 0;
        bool invalid = false;
        for (const auto& e : i.endpoints) {
            if ((e.attributes & 3) != 2) continue; // bulk endpoints only
            if ((e.address & 0x0f) == 0 || (e.address & 0x70) || e.maxPacket == 0 || e.maxPacket > 1024) { invalid = true; break; }
            auto& ep = (e.address & 0x80) ? in : out;
            if (ep) { invalid = true; break; } // ambiguous direction
            ep = e.address;
            if (!(e.address & 0x80)) outMaxPacket = e.maxPacket;
        }
        if (invalid || !in || !out) continue;
        if (have) throw UsbError("multiple accessory bulk interfaces");
        found = {i.number, i.alternate, in, out, outMaxPacket};
        have = true;
    }
    if (!have) throw UsbError("accessory bulk interface not found");
    return found;
}
void AoaTransport::connect(const UsbPath& selected) {
    std::scoped_lock io(read_,write_);
    close();
    if (!selected.bus || selected.ports.empty() ||
        std::find(selected.ports.begin(), selected.ports.end(), 0) != selected.ports.end())
        throw UsbError("a non-root physical USB path is required");
    auto d = select(backend_.enumerate(), selected);
    auto h = backend_.open(d);
    if (!h) throw UsbError("backend returned no USB handle");
    if (!isAccessory(d)) {
        negotiate(*h);
        h.reset();
        // Do not probe any device during re-enumeration; match the SAME physical path.
        for (unsigned i = 0; i < reenumerationAttempts; ++i) {
            backend_.waitMs(pollMs);
            backend_.prepareAccessory();
            const auto candidates = backend_.enumerate();
            const Device* match = nullptr;
            for (const auto& candidate : candidates) {
                if (!(candidate.path == selected)) continue;
                if (match) throw UsbError("ambiguous USB physical path after AOA switch");
                match = &candidate;
            }
            if (match && isAccessory(*match)) {
                h = backend_.open(*match);
                break;
            }
        }
        if (!h) throw UsbError("AOA accessory did not re-enumerate on selected port");
    }
    auto pair = chooseBulkPair(h->interfaces());
    h->claim(pair.number, pair.alternate);
    { std::lock_guard<std::mutex> lock(state_);
      bulk_ = pair; handle_ = std::move(h); }
}
void AoaTransport::close() noexcept {
    std::lock_guard<std::mutex> lock(state_);
    handle_.reset();
}
bool AoaTransport::connected() const noexcept {
    std::lock_guard<std::mutex> lock(state_);
    return !!handle_;
}
void AoaTransport::closeIfSame(const std::shared_ptr<UsbHandle>& h) noexcept {
    std::lock_guard<std::mutex> lock(state_);
    if (handle_ == h) handle_.reset();
}
Bytes AoaTransport::readRecord(unsigned timeoutMs) {
    std::lock_guard<std::mutex> reader(read_);
    std::shared_ptr<UsbHandle> h; BulkPair pair{};
    { std::lock_guard<std::mutex> lock(state_); h=handle_; pair=bulk_; }
    if (!h) throw UsbError("USB transport disconnected");
    try {
        if (!timeoutMs) throw UsbError("finite USB timeout required");
        Bytes buffer(mcpg::MAX_RECORD);
        const int n = h->bulk(pair.in, buffer.data(), static_cast<int>(buffer.size()), timeoutMs);
        if (n < static_cast<int>((mcpg::MAX_RECORD - mcpg::MAX_PAYLOAD)) || n > static_cast<int>(buffer.size()))
            throw UsbError("invalid USB read length");
        buffer.resize(static_cast<std::size_t>(n));
        return buffer; // Caller validates exact framing using shared mcpg::decode().
    } catch (...) { closeIfSame(h); throw; }
}
void AoaTransport::writeRecord(const Bytes& record, unsigned timeoutMs) {
    std::lock_guard<std::mutex> writer(write_);
    std::shared_ptr<UsbHandle> h; BulkPair pair{};
    { std::lock_guard<std::mutex> lock(state_); h=handle_; pair=bulk_; }
    if (!h) throw UsbError("USB transport disconnected");
    try {
        if (!timeoutMs || record.size() < (mcpg::MAX_RECORD - mcpg::MAX_PAYLOAD) || record.size() > mcpg::MAX_RECORD)
            throw UsbError("invalid USB record size or timeout");
        auto data = record; // libusb bulk API takes mutable pointer, even on OUT.
        const int n = h->bulk(pair.out, data.data(), static_cast<int>(data.size()), timeoutMs);
        if (n != static_cast<int>(data.size())) throw UsbError("short USB write");
        // USB receivers finish a request on a short packet or when the requested
        // length is reached. A packet-aligned record below MAX_RECORD requires
        // a ZLP to delimit it; this is a USB terminator, never a protocol record.
        if (data.size() < mcpg::MAX_RECORD && data.size() % pair.outMaxPacket == 0) {
            if (h->bulk(pair.out, data.data(), 0, timeoutMs) != 0)
                throw UsbError("invalid zero-length USB termination");
        }
    } catch (...) { closeIfSame(h); throw; }
}
}
