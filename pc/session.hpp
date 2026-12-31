#pragma once
#include "aoa.hpp"
#include "wire.hpp"
#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
namespace mobilegpu::pc {
struct SessionCallbacks {
    std::function<void(const Bytes&)> onVideoConfig;
    std::function<void(const mcpg::VideoFrame&)> onVideoFrame;
    std::function<void(bool relative)> onCaptureMode;
    std::function<void(const Bytes&)> onPong;
};
class Session final {
public:
    // One Session per connected AoaTransport; transport outlives Session.
    explicit Session(AoaTransport& transport, SessionCallbacks callbacks={});
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    // Start and stop only from the owning thread (stop can race readOne).
    void start(const Bytes& nonce,unsigned timeoutMs);
    // At most one caller reads; can run concurrently with sends.
    void readOne(unsigned timeoutMs);
    void sendInput(mcpg::Type type,const Bytes& payload,unsigned timeoutMs);
    void ping(const Bytes& timestamp,unsigned timeoutMs);
    void releaseAll(unsigned timeoutMs);
    void stop(unsigned timeoutMs) noexcept;
    bool active() const noexcept { return active_.load(); }
private:
    AoaTransport& transport_;
    SessionCallbacks callbacks_;
    std::atomic<bool> active_{false};
    bool used_=false;
    mcpg::Sequence incoming_,outgoing_;
    mcpg::VideoAssembler assembler_;
    bool configured_=false,assembling_=false;
    std::optional<bool> relative_;
    std::optional<Bytes> pendingPing_;
    std::mutex writer_;
    void sendLocked(mcpg::Type type,const Bytes& payload,unsigned timeoutMs);
    void fail(unsigned timeoutMs) noexcept;
};
Bytes sessionNonce();
UsbPath parseUsbPath(const std::string& path);
}
