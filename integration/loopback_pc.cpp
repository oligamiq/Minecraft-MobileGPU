#include "session.hpp"
#include "auth_link.hpp"
#include <thread>
#ifdef MCPG_INTEGRATION_DECODE
#include "video.hpp"
#endif
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>

using namespace mobilegpu::pc;
using namespace mcpg;
#define CHECK(c) do {if(!(c))throw std::runtime_error("check failed: " #c);}while(0)
namespace {
const UsbPath selected{42,{3,2}};
const Device accessory{selected,5,0x18d1,0x2d01}, unrelated{{42,{3,1}},6,0x1234,0x5678};
using Clock=std::chrono::steady_clock;
class Fd {
    int fd_;
public:
    explicit Fd(int fd):fd_(fd){if(fd_<0)throw UsbError(std::strerror(errno));}
    ~Fd(){::close(fd_);}
    Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;
    int get()const{return fd_;}
};
void exact(int fd,uint8_t* data,size_t size,unsigned timeout,bool reading) {
    const auto deadline=Clock::now()+std::chrono::milliseconds(timeout);
    while(size) {
        auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
        if(remaining<=0)throw UsbError("fixture IO timeout");
        pollfd p{fd,static_cast<short>(reading?POLLIN:POLLOUT),0};
        int ready=::poll(&p,1,static_cast<int>(remaining));
        if(ready<0&&errno==EINTR)continue;
        if(ready<=0)throw UsbError("fixture poll timeout/error");
        ssize_t n=reading ? ::read(fd,data,size) : ::write(fd,data,size);
        if(n<0&&(errno==EINTR||errno==EAGAIN))continue;
        if(n<=0)throw UsbError(reading?"fixture EOF/short read":"fixture write failed");
        data+=n;size-=static_cast<size_t>(n);
    }
}
class PipeHandle final : public UsbHandle {
    Fd out_,in_;
    int& fullReads_;
public:
    PipeHandle(const char* out,const char* in,int& fullReads):out_(::open(out,O_WRONLY)),in_(::open(in,O_RDONLY)),fullReads_(fullReads){}
    int control(uint8_t,uint8_t,uint16_t,uint16_t,uint8_t*,uint16_t,unsigned)override{
        throw UsbError("no physical or fake AOA negotiation in fixture");
    }
    std::vector<Interface> interfaces()override {
        return {{0,0,0xff,0x42,1,{{0x81,2,512},{1,2,512}}},
                {1,0,0xff,0xff,0,{{0x82,2,512},{2,2,512}}}};
    }
    void claim(int number,int alternate)override{CHECK(number==1&&alternate==0);}
    int bulk(uint8_t ep,uint8_t* data,int size,unsigned timeout)override {
        if(ep==0x82) {
            uint8_t length[2]{};
            exact(in_.get(),length,2,timeout,true);
            int n=(int(length[0])<<8)|length[1];
            if(n<static_cast<int>(HEADER_SIZE)||n>size)throw UsbError("fixture envelope length");
            exact(in_.get(),data,static_cast<size_t>(n),timeout,true);
            if(n==static_cast<int>(MAX_RECORD))++fullReads_;
            return n;
        }
        CHECK(ep==2&&size>=0&&size<=static_cast<int>(MAX_RECORD));
        if(size==0)return 0; // USB ZLP is only simulated, no extra wire record.
        uint8_t length[2]{uint8_t(size>>8),uint8_t(size)};
        exact(out_.get(),length,2,timeout,false);
        exact(out_.get(),data,static_cast<size_t>(size),timeout,false);return size;
    }
};
class PipeBackend final : public UsbBackend {
    const char *out_,*in_;
public:
    int fullReads=0;
    PipeBackend(const char* out,const char* in):out_(out),in_(in){}
    std::vector<Device> enumerate()override{return {unrelated,accessory};}
    std::unique_ptr<UsbHandle> open(const Device& d)override{
        CHECK(d.path==selected&&d.address==accessory.address);
        return std::make_unique<PipeHandle>(out_,in_,fullReads);
    }
    void waitMs(unsigned)override{throw UsbError("unexpected re-enumeration");}
};
Bytes load(const char* file){std::ifstream f(file,std::ios::binary);return Bytes((std::istreambuf_iterator<char>(f)),{});}
Bytes pair(uint32_t a,uint32_t b){Bytes result;put32(result,a);put32(result,b);return result;}
constexpr unsigned timeout=3000;
const Bytes nonce{0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88},stamp{0,1,2,3,4,5,6,7};
}
void login(const std::string& mode,PipeBackend& backend){
    using namespace mcpg::viewer;
    AoaTransport transport(backend);
    AuthWorker worker([&](ViewerAuthCallbacks cb){return std::make_unique<AoaAuthLink>(transport,selected,std::move(cb));});
    worker.start();
    auto view=[&]{return worker.controller().view(AuthController::Clock::now());};
    auto until=[&](auto done){
        const auto deadline=Clock::now()+std::chrono::seconds(8);
        while(!done()){
            CHECK(worker.error().empty()&&Clock::now()<deadline);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    if(mode=="login-success"){
        until([&]{return view().challenge.has_value();});
        CHECK(view().challenge->user_code=="FAKE-123");
        int opened=0;
        CHECK(worker.controller().openBrowser(AuthController::Clock::now(),[&](const std::string&){++opened;return true;})&&opened==1);
        until([&]{return view().result.has_value();});
        CHECK(view().result==AuthResult::Success);worker.stop();
    }else if(mode=="login-gated"){
        until([&]{return view().result.has_value();});
        CHECK(view().result==AuthResult::Unavailable&&!view().challenge);worker.stop();
    }else{
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        CHECK(worker.error().empty()&&!view().challenge&&!view().result);
        worker.cancel();
    }
    CHECK(worker.error().empty());
    std::cout<<"PASS C++ AoaAuthLink "<<mode<<"\n";
}
int main(int argc,char**argv){
    if(argc!=5){std::cerr<<"mode host-to-phone phone-to-host h264\n";return 2;}
    std::signal(SIGPIPE,SIG_IGN);
    try{
        const std::string mode=argv[1];
        if(mode.rfind("login-",0)==0){
            CHECK(mode=="login-success"||mode=="login-gated"||mode=="login-cancel");
            PipeBackend pipes(argv[2],argv[3]);login(mode,pipes);return 0;
        }
        CHECK(mode=="good"||mode=="malformed"||mode=="disconnect");
        const auto fixture=load(argv[4]);CHECK(fixture.size()>2);
        PipeBackend backend(argv[2],argv[3]);
        AoaTransport transport(backend);
        transport.connect(selected);
        std::vector<bool> capture;
        int configs=0,frames=0,pongs=0;
#ifdef MCPG_INTEGRATION_DECODE
        mcpg::viewer::Decoder decoder;
#endif
        Session session(transport,{
            [&](const Bytes& c){CHECK(c==Bytes({1,0,2,128,1,224,0,30}));++configs;
#ifdef MCPG_INTEGRATION_DECODE
                decoder.configure({VIDEO_CONFIG,0,c});
#endif
            },
            [&](const VideoFrame& f){CHECK(f.frameId==42&&f.ptsUs==1234567&&f.key&&f.data==fixture);++frames;
                std::cout<<"PC confirmed exact assembled H264 bytes="<<f.data.size()<<" frame="<<f.frameId<<" pts="<<f.ptsUs<<"\n";
#ifdef MCPG_INTEGRATION_DECODE
                const auto decoded=decoder.decodeFrame(f);CHECK(decoded.size()==1);
                CHECK(decoded[0].width==640&&decoded[0].height==480&&decoded[0].ptsUs==1234567);
                CHECK(decoded[0].rgba.size()==640u*480u*4);
                uint64_t checksum=0;for(auto b:decoded[0].rgba)checksum+=b;
                CHECK(checksum>1000000);
                std::cout<<"PC real FFmpeg Decoder 640x480 RGBA checksum="<<checksum<<"\n";
#endif
            },
            [&](bool relative){capture.push_back(relative);},
            [&](const Bytes& p){CHECK(p==stamp);++pongs;}
        });
        session.start(nonce,timeout);
        CHECK(session.active());session.readOne(timeout);CHECK(capture==std::vector<bool>({false}));
        std::cout<<"PC HELLO_ACK nonce verified, capture=absolute\n";
        if(mode=="good"){
            session.readOne(timeout);CHECK(configs==1&&frames==0);
            session.readOne(timeout);CHECK(frames==0);
            for(unsigned i=0;frames==0&&i<16;++i)session.readOne(timeout);
            CHECK(frames==1&&backend.fullReads>=1);
            std::cout<<"PC received "<<backend.fullReads<<" full-size 16KiB wire record(s)\n";
            session.sendInput(KEY,{1,36,0,60,1,1,0,0},timeout); // GLFW F3
            session.sendInput(ABS_MOUSE,pair(0,65535),timeout);
            session.sendInput(BUTTON,{1,1,1,0},timeout);
            session.releaseAll(timeout);
            const std::string transition="capture-test";
            session.sendInput(TEXT,Bytes(transition.begin(),transition.end()),timeout);
            session.readOne(timeout);CHECK(capture==std::vector<bool>({false,true}));
            session.sendInput(REL_MOUSE,pair(uint32_t(-384),512),timeout);
            session.sendInput(SCROLL,pair(uint32_t(-128),256),timeout);
            session.ping(stamp,timeout);session.readOne(timeout);CHECK(pongs==1);
            session.stop(timeout);
        } else {
            session.sendInput(KEY,{0,65,0,4,1,0,0,0},timeout);
            session.sendInput(BUTTON,{0,1,0,0},timeout);
            session.ping(stamp,timeout);session.readOne(timeout);CHECK(pongs==1);
            if(mode=="malformed"){
                // Deliberately corrupt a fixture transfer after the valid records;
                // bypass Session only to simulate transport corruption.
                auto bad=encode(PING,4,stamp);bad[0]^=0xff;
                transport.writeRecord(bad,timeout);
                bool closed=false;try{session.readOne(timeout);}catch(const UsbError&){closed=true;}
                CHECK(closed&&!session.active()&&!transport.connected());
            }else{
                // Abrupt cable-loss simulation: no RELEASE_ALL from the PC.
                transport.close();
                session.stop(timeout);
            }
        }
        CHECK(!session.active()&&!transport.connected());
        std::cout<<"PASS C++ Session "<<mode<<" (nonce, capture, ordered writes, heartbeat, closed)\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
