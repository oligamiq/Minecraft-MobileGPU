#pragma once
#include "auth_worker.hpp"
#include "session.hpp"

namespace mcpg::viewer {
/** Launcher-mode PC endpoint: HELLO, AUTH_REQUEST, then public auth records only. */
class AoaAuthLink final:public ViewerAuthLink {
    mobilegpu::pc::AoaTransport& transport_;
    mobilegpu::pc::UsbPath selected_;
    ViewerAuthCallbacks callbacks_;
    mcpg::Sequence incoming_,outgoing_;
    std::mutex writer_;
    std::optional<std::vector<uint8_t>> pendingPing_;

    void sendLocked(mcpg::Type type,const std::vector<uint8_t>& payload){
        transport_.writeRecord(mcpg::encode(type,outgoing_.next(),payload),500);
    }
    void send(mcpg::Type type,const std::vector<uint8_t>& payload){
        std::lock_guard<std::mutex> lock(writer_);sendLocked(type,payload);
    }
public:
    AoaAuthLink(mobilegpu::pc::AoaTransport& transport,mobilegpu::pc::UsbPath selected,ViewerAuthCallbacks callbacks):
        transport_(transport),selected_(std::move(selected)),callbacks_(std::move(callbacks)){}
    void start()override{
        transport_.connect(selected_);
        const auto nonce=mobilegpu::pc::sessionNonce();
        send(mcpg::HELLO,nonce);
        const auto ack=mcpg::decode(transport_.readRecord(30000));
        incoming_.accept(ack.seq);
        if(ack.type!=mcpg::HELLO_ACK||ack.payload!=nonce)throw mobilegpu::pc::UsbError("unexpected HELLO_ACK");
        send(mcpg::AUTH_REQUEST,{});
    }
    void readOne()override{
        const auto record=mcpg::decode(transport_.readRecord(5000));
        incoming_.accept(record.seq);
        switch(record.type){
            case mcpg::AUTH_STATE:callbacks_.state(record.payload[0]);break;
            case mcpg::AUTH_RESULT:callbacks_.result(record.payload[0]);break;
            case mcpg::PING:send(mcpg::PONG,record.payload);break;
            case mcpg::PONG:{
                {std::lock_guard<std::mutex> lock(writer_);
                 if(!pendingPing_||*pendingPing_!=record.payload)throw mobilegpu::pc::UsbError("unexpected PONG");
                 pendingPing_.reset();}
                callbacks_.pong();break;
            }
            default:throw mobilegpu::pc::UsbError("unexpected phone-to-PC record type");
        }
    }
    void ping(const std::vector<uint8_t>& timestamp)override{
        std::lock_guard<std::mutex> lock(writer_);
        pendingPing_=timestamp;sendLocked(mcpg::PING,timestamp);
    }
    void sendCode(const std::string& code)override{send(mcpg::AUTH_CODE,{code.begin(),code.end()});}
    void cancel()override{send(mcpg::AUTH_CANCEL,{});}
    void stop()noexcept override{transport_.close();}
};
} // namespace mcpg::viewer
