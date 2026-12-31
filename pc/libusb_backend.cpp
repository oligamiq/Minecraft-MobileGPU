#include "aoa.hpp"
#include <libusb.h>
#include <chrono>
#include <thread>
#ifdef MCPG_HAVE_WINUSB_SWAP
#include "mcpg_winusb.h"
#endif

namespace mobilegpu::pc {
namespace {
void checked(int result, const char* operation) {
    if (result < 0) throw UsbError(std::string(operation) + ": " + libusb_error_name(result));
}
struct DeviceList {
    libusb_device** list = nullptr;
    explicit DeviceList(libusb_context* c) {
        const auto n = libusb_get_device_list(c, &list);
        if (n < 0) checked(static_cast<int>(n), "enumerate USB");
    }
    ~DeviceList() { if (list) libusb_free_device_list(list, 1); }
};
bool describe(libusb_device* dev, Device& result) {
    libusb_device_descriptor desc{};
    if (libusb_get_device_descriptor(dev, &desc) < 0) return false;
    std::uint8_t ports[7]{};
    int n = libusb_get_port_numbers(dev, ports, sizeof ports);
    if (n <= 0) return false; // root hubs and topology unavailable are never eligible
    result = {{libusb_get_bus_number(dev), Bytes(ports, ports+n)},
              libusb_get_device_address(dev), desc.idVendor, desc.idProduct};
    return result.path.bus != 0;
}
class RealHandle final : public UsbHandle {
    libusb_device_handle* h_;
    int claimed_ = -1;
#ifdef MCPG_HAVE_WINUSB_SWAP
    mcpg_winusb_swap* swap_ = nullptr;
#endif
public:
#ifdef MCPG_HAVE_WINUSB_SWAP
    RealHandle(libusb_device_handle* h, mcpg_winusb_swap* swap): h_(h), swap_(swap) {}
#else
    explicit RealHandle(libusb_device_handle* h): h_(h) {}
#endif
    ~RealHandle() override {
        if (claimed_ >= 0) libusb_release_interface(h_, claimed_);
        libusb_close(h_);
#ifdef MCPG_HAVE_WINUSB_SWAP
        if (swap_) mcpg_winusb_release(swap_);
#endif
    }
    int control(std::uint8_t type, std::uint8_t req, std::uint16_t value,
                std::uint16_t index, std::uint8_t* data, std::uint16_t len,
                unsigned timeout) override {
        const int n = libusb_control_transfer(h_, type, req, value, index, data, len, timeout);
        checked(n, "AOA control transfer");
        return n;
    }
    std::vector<Interface> interfaces() override {
        libusb_config_descriptor* raw = nullptr;
        checked(libusb_get_active_config_descriptor(libusb_get_device(h_), &raw), "active USB configuration");
        std::unique_ptr<libusb_config_descriptor, decltype(&libusb_free_config_descriptor)>
            config(raw, libusb_free_config_descriptor);
        std::vector<Interface> all;
        for (unsigned i=0; i<config->bNumInterfaces; ++i) {
            const auto& list = config->interface[i];
            for (int j=0; j<list.num_altsetting; ++j) {
                const auto& d = list.altsetting[j];
                Interface entry{d.bInterfaceNumber,d.bAlternateSetting,d.bInterfaceClass,
                                d.bInterfaceSubClass,d.bInterfaceProtocol,{}};
                for (unsigned k=0; k<d.bNumEndpoints; ++k) {
                    const auto& ep = d.endpoint[k];
                    entry.endpoints.push_back({ep.bEndpointAddress,ep.bmAttributes,static_cast<std::uint16_t>(ep.wMaxPacketSize & 0x7ff)});
                }
                all.push_back(std::move(entry));
            }
        }
        return all;
    }
    void claim(int number, int alternate) override {
        // Never auto-detach or replace a driver on an interface.
        checked(libusb_claim_interface(h_, number), "claim accessory interface");
        claimed_ = number;
        if (alternate != 0)
            checked(libusb_set_interface_alt_setting(h_, number, alternate), "set accessory alternate");
    }
    int bulk(std::uint8_t ep, std::uint8_t* data, int len, unsigned timeout) override {
        int transferred = 0;
        const int result = libusb_bulk_transfer(h_, ep, data, len, &transferred, timeout);
        checked(result, "accessory bulk transfer"); // discard partial transfer on errors
        return transferred;
    }
};
class RealBackend final : public UsbBackend {
    libusb_context* context_ = nullptr;
#ifdef MCPG_HAVE_WINUSB_SWAP
    mcpg_winusb_swap* pendingAccessorySwap_ = nullptr;
    libusb_device* findMatch(DeviceList& devices, const Device& candidate, bool checkAddress) {
        libusb_device* match = nullptr;
        for (auto it = devices.list; *it; ++it) {
            Device d{};
            if (!describe(*it, d) || !(d.path == candidate.path) ||
                d.vid != candidate.vid || d.pid != candidate.pid) continue;
            if (checkAddress && d.address != candidate.address) continue;
            if (match) throw UsbError("ambiguous selected USB device");
            match = *it;
        }
        return match;
    }
#endif
public:
    RealBackend() { checked(libusb_init(&context_), "initialize libusb"); }
    ~RealBackend() override {
#ifdef MCPG_HAVE_WINUSB_SWAP
        if (pendingAccessorySwap_) mcpg_winusb_release(pendingAccessorySwap_);
#endif
        libusb_exit(context_);
    }
#ifdef MCPG_HAVE_WINUSB_SWAP
    void prepareAccessory() override {
        if (pendingAccessorySwap_) return;
        char err[512]{};
        pendingAccessorySwap_ = mcpg_winusb_prepare_accessory(err, sizeof(err));
        if (!pendingAccessorySwap_ && err[0] != '\0') throw UsbError(err);
    }
#endif
    std::vector<Device> enumerate() override {
        DeviceList devices(context_);
        std::vector<Device> result;
        for (auto it=devices.list; *it; ++it) {
            Device d{};
            if (describe(*it,d)) result.push_back(std::move(d));
        }
        return result;
    }
    std::unique_ptr<UsbHandle> open(const Device& candidate) override {
        DeviceList devices(context_);
        libusb_device* match = nullptr;
        for (auto it=devices.list; *it; ++it) {
            Device d{};
            if (!describe(*it,d) || !(d.path==candidate.path) ||
                d.address!=candidate.address || d.vid!=candidate.vid || d.pid!=candidate.pid) continue;
            if (match) throw UsbError("ambiguous selected USB device");
            match = *it;
        }
        if (!match) throw UsbError("selected device changed before open");
        libusb_device_handle* handle = nullptr;
#ifdef MCPG_HAVE_WINUSB_SWAP
        mcpg_winusb_swap* swap = nullptr;
        if (isAccessory(candidate) && pendingAccessorySwap_) {
            swap = pendingAccessorySwap_;
            pendingAccessorySwap_ = nullptr;
        }
        int rc = libusb_open(match, &handle);
        if (rc == LIBUSB_ERROR_ACCESS || rc == LIBUSB_ERROR_NOT_SUPPORTED) {
            if (!swap) {
                char err[512]{};
                swap = mcpg_winusb_acquire(candidate.vid, candidate.pid, candidate.address, err, sizeof(err));
                if (!swap) throw UsbError(err[0] ? err : "winusb-swap failed");
            }
            DeviceList refreshed(context_);
            libusb_device* rematched = findMatch(refreshed, candidate, false);
            if (!rematched) {
                mcpg_winusb_release(swap);
                throw UsbError("selected device did not reappear after WinUSB swap");
            }
            rc = libusb_open(rematched, &handle);
            if (rc < 0) {
                mcpg_winusb_release(swap);
                checked(rc, "open selected USB device");
            }
        } else if (rc < 0) {
            if (swap) mcpg_winusb_release(swap);
            checked(rc, "open selected USB device");
        }
        std::unique_ptr<libusb_device_handle, decltype(&libusb_close)> guard(handle, libusb_close);
        auto result = std::make_unique<RealHandle>(handle, swap);
        guard.release();
        return result;
#else
        checked(libusb_open(match,&handle),"open selected USB device");
        std::unique_ptr<libusb_device_handle, decltype(&libusb_close)> guard(handle,libusb_close);
        auto result = std::make_unique<RealHandle>(handle);
        guard.release();
        return result;
#endif
    }
    void waitMs(unsigned ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};
}
std::unique_ptr<UsbBackend> makeLibusbBackend() { return std::make_unique<RealBackend>(); }
}
