#include "session.hpp"
#include <algorithm>
#include <random>
namespace mobilegpu::pc {
namespace {
bool isInput(mcpg::Type t) {
    using namespace mcpg;
    return t==KEY || t==REL_MOUSE || t==ABS_MOUSE || t==BUTTON || t==SCROLL || t==TEXT || t==RELEASE_ALL;
}
}
Session::Session(AoaTransport& t,SessionCallbacks cb):transport_(t),callbacks_(std::move(cb)){}
Session::~Session(){stop(100);}
void Session::sendLocked(mcpg::Type type,const Bytes& payload,unsigned timeoutMs) {
    transport_.writeRecord(mcpg::encode(type,outgoing_.next(),payload),timeoutMs);
}
void Session::start(const Bytes& nonce,unsigned timeoutMs) {
    std::lock_guard<std::mutex> lock(writer_);
    if(used_ || !transport_.connected()) throw UsbError("session is already used or USB is disconnected");
    mcpg::validate(mcpg::HELLO,nonce);
    used_=true;
    try {
        sendLocked(mcpg::HELLO,nonce,timeoutMs);
        auto ack=mcpg::decode(transport_.readRecord(timeoutMs));
        incoming_.accept(ack.seq);
        if(ack.type!=mcpg::HELLO_ACK || ack.payload!=nonce) throw UsbError("unexpected HELLO_ACK");
        active_=true;
    } catch (...) { transport_.close(); throw; }
}
void Session::readOne(unsigned timeoutMs) {
    if(!active()) throw UsbError("session is inactive");
    try {
        auto record=mcpg::decode(transport_.readRecord(timeoutMs));
        if(!active()) throw UsbError("session stopped during read");
        incoming_.accept(record.seq);
        using namespace mcpg;
        switch(record.type) {
        case CAPTURE_MODE: {
            bool relative=record.payload[0]!=0;
            { std::lock_guard<std::mutex> lock(writer_); relative_=relative; }
            if(callbacks_.onCaptureMode) callbacks_.onCaptureMode(relative);
            break;
        }
        case VIDEO_CONFIG:
            if(assembling_) throw UsbError("new video config during frame");
            assembler_.reset(); configured_=true;
            if(callbacks_.onVideoConfig) callbacks_.onVideoConfig(record.payload);
            break;
        case VIDEO_CHUNK: {
            if(!configured_) throw UsbError("video chunk before config");
            auto frame=assembler_.accept(record);
            assembling_=!frame;
            if(frame && callbacks_.onVideoFrame) callbacks_.onVideoFrame(*frame);
            break;
        }
        case PING: {
            std::lock_guard<std::mutex> lock(writer_);
            if(!active()) throw UsbError("session stopped during ping");
            sendLocked(PONG,record.payload,timeoutMs);
            break;
        }
        case PONG: {
            { std::lock_guard<std::mutex> lock(writer_);
              if(!pendingPing_ || *pendingPing_!=record.payload) throw UsbError("unexpected PONG");
              pendingPing_.reset(); }
            if(callbacks_.onPong) callbacks_.onPong(record.payload);
            break;
        }
        default: throw UsbError("unexpected phone-to-PC record type");
        }
    } catch (...) { fail(timeoutMs); throw; }
}
void Session::sendInput(mcpg::Type type,const Bytes& payload,unsigned timeoutMs) {
    if(!isInput(type)) throw std::invalid_argument("not a PC input type");
    mcpg::validate(type,payload); // invalid local event never consumes sequence
    std::unique_lock<std::mutex> lock(writer_);
    if(!active()) throw UsbError("session inactive");
    if((type==mcpg::REL_MOUSE||type==mcpg::ABS_MOUSE) &&
        (!relative_ || *relative_!=(type==mcpg::REL_MOUSE)))
        throw std::invalid_argument("mouse event does not match game capture mode");
    try { sendLocked(type,payload,timeoutMs); }
    catch(...) { lock.unlock(); fail(timeoutMs); throw; }
}
void Session::ping(const Bytes& timestamp,unsigned timeoutMs) {
    mcpg::validate(mcpg::PING,timestamp);
    std::unique_lock<std::mutex> lock(writer_);
    if(!active()) throw UsbError("session inactive");
    if(pendingPing_) throw std::invalid_argument("ping already pending");
    try {
        pendingPing_=timestamp;
        sendLocked(mcpg::PING,timestamp,timeoutMs);
    } catch(...) { lock.unlock(); fail(timeoutMs); throw; }
}
void Session::releaseAll(unsigned timeoutMs) { sendInput(mcpg::RELEASE_ALL,{},timeoutMs); }
void Session::stop(unsigned timeoutMs) noexcept {
    // Serialize state transition with the writer; do not retry partial sends.
    std::lock_guard<std::mutex> lock(writer_);
    const bool wasActive=active_.exchange(false);
    if(wasActive && transport_.connected() && timeoutMs) {
        try { sendLocked(mcpg::RELEASE_ALL,{},timeoutMs); } catch(...) {}
    }
    transport_.close();
}
void Session::fail(unsigned timeoutMs) noexcept { stop(std::min(timeoutMs,250u)); }
Bytes sessionNonce() {
    std::random_device random;
    Bytes nonce(8);
    for(auto& b:nonce) b=static_cast<std::uint8_t>(random());
    return nonce; // session correlation only, not authentication
}
UsbPath parseUsbPath(const std::string& path) {
    std::size_t pos=0;
    auto number=[&] {
        if(pos>=path.size()||path[pos]<'1'||path[pos]>'9') throw std::invalid_argument("invalid USB path component");
        unsigned value=0;
        while(pos<path.size()&&path[pos]>='0'&&path[pos]<='9') {
            value=value*10+static_cast<unsigned>(path[pos++]-'0');
            if(value>255) throw std::invalid_argument("USB path component out of range");
        }
        return static_cast<std::uint8_t>(value);
    };
    UsbPath result{number(),{}};
    if(pos>=path.size()||path[pos++]!='-') throw std::invalid_argument("expected bus-port path");
    for(;;) {
        if(result.ports.size()==7) throw std::invalid_argument("USB port path too deep");
        result.ports.push_back(number());
        if(pos==path.size()) return result;
        if(path[pos++]!='.') throw std::invalid_argument("invalid USB port separator");
    }
}
}
