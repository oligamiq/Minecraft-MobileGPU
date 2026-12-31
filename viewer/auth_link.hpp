#pragma once
#include "auth_worker.hpp"
#include "session.hpp"
#include "tcp_transport.hpp"

namespace mcpg::viewer {
/** Launcher-mode PC endpoint over any ITransport: HELLO, AUTH_REQUEST, then public auth records only. */
class AuthLink final : public ViewerAuthLink {
    mobilegpu::pc::ITransport& transport_;
    std::function<void()> connect_;
    ViewerAuthCallbacks callbacks_;
    mcpg::Sequence incoming_, outgoing_;
    std::mutex writer_;
    std::optional<std::vector<uint8_t>> pendingPing_;

    void sendLocked(mcpg::Type type, const std::vector<uint8_t>& payload) {
        transport_.writeRecord(mcpg::encode(type, outgoing_.next(), payload), 500);
    }
    void send(mcpg::Type type, const std::vector<uint8_t>& payload) {
        std::lock_guard<std::mutex> lock(writer_);
        sendLocked(type, payload);
    }

public:
    AuthLink(mobilegpu::pc::ITransport& transport, std::function<void()> connectFn, ViewerAuthCallbacks callbacks)
        : transport_(transport), connect_(std::move(connectFn)), callbacks_(std::move(callbacks)) {}

    void start() override {
        connect_();
        const auto nonce = mobilegpu::pc::sessionNonce();
        send(mcpg::HELLO, nonce);
        const auto ack = mcpg::decode(transport_.readRecord(30000));
        incoming_.accept(ack.seq);
        if (ack.type != mcpg::HELLO_ACK || ack.payload != nonce)
            throw mobilegpu::pc::TransportError("unexpected HELLO_ACK");
        send(mcpg::AUTH_REQUEST, {});
    }

    void readOne() override {
        const auto record = mcpg::decode(transport_.readRecord(5000));
        incoming_.accept(record.seq);
        switch (record.type) {
            case mcpg::AUTH_STATE: callbacks_.state(record.payload[0]); break;
            case mcpg::AUTH_RESULT: callbacks_.result(record.payload[0]); break;
            case mcpg::PING: send(mcpg::PONG, record.payload); break;
            case mcpg::PONG: {
                {
                    std::lock_guard<std::mutex> lock(writer_);
                    if (!pendingPing_ || *pendingPing_ != record.payload)
                        throw mobilegpu::pc::TransportError("unexpected PONG");
                    pendingPing_.reset();
                }
                callbacks_.pong();
                break;
            }
            default: throw mobilegpu::pc::TransportError("unexpected phone-to-PC record type");
        }
    }

    void ping(const std::vector<uint8_t>& timestamp) override {
        std::lock_guard<std::mutex> lock(writer_);
        pendingPing_ = timestamp;
        sendLocked(mcpg::PING, timestamp);
    }

    void sendCode(const std::string& code) override { send(mcpg::AUTH_CODE, {code.begin(), code.end()}); }
    void cancel() override { send(mcpg::AUTH_CANCEL, {}); }
    void stop() noexcept override { transport_.close(); }
};

inline std::unique_ptr<ViewerAuthLink> makeTcpAuthLink(
        mobilegpu::pc::TcpTransport& transport, mobilegpu::pc::HostPort selected, ViewerAuthCallbacks callbacks) {
    return std::make_unique<AuthLink>(
        transport, [&transport, selected = std::move(selected)]() {
            transport.connect(selected.host, selected.port, 10000);
        }, std::move(callbacks));
}

class AoaAuthLink final : public ViewerAuthLink {
    AuthLink inner_;
public:
    AoaAuthLink(mobilegpu::pc::AoaTransport& transport, mobilegpu::pc::UsbPath selected, ViewerAuthCallbacks callbacks)
        : inner_(transport, [&transport, selected = std::move(selected)]() { transport.connect(selected); },
                 std::move(callbacks)) {}
    void start() override { inner_.start(); }
    void readOne() override { inner_.readOne(); }
    void ping(const std::vector<uint8_t>& ts) override { inner_.ping(ts); }
    void sendCode(const std::string& code) override { inner_.sendCode(code); }
    void cancel() override { inner_.cancel(); }
    void stop() noexcept override { inner_.stop(); }
};
} // namespace mcpg::viewer
