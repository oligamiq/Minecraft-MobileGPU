#include "session.hpp"
#include <deque>
#include <condition_variable>
#include <chrono>
#include <thread>
#include <iostream>
#include <stdexcept>
using namespace mobilegpu::pc;
using namespace mcpg;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("check failed: " #x); } while(0)
template<class F> void rejects(F fn) {
    bool rejected=false; try { fn(); } catch(const UsbError&) { rejected=true; }
    catch(const std::invalid_argument&) { rejected=true; }
    CHECK(rejected);
}
const UsbPath path{3,{2,4}};
const Bytes nonce{0,1,2,3,4,5,6,7}, timestamp{7,6,5,4,3,2,1,0};
const Bytes config{1,0,0,64,0,32,0,60};
struct Peer : UsbBackend {
    enum Ack {normal,wrong,early,badseq,malformed,partial,timeout};
    Ack ack=normal;
    Sequence seen,sent;
    std::deque<Bytes> queue;
    std::vector<Record> records;
    bool shortWrite=false, failRead=false, blockRead=false,readerWaiting=false;
    std::mutex mutex;
    std::condition_variable cv;
    void push(Type t,const Bytes& p){queue.push_back(encode(t,sent.next(),p));}
    struct Handle:UsbHandle{
        Peer& p;
        explicit Handle(Peer& p):p(p){}
        int control(std::uint8_t,std::uint8_t,std::uint16_t,std::uint16_t,std::uint8_t*,std::uint16_t,unsigned)override{throw UsbError("unexpected control");}
        std::vector<Interface> interfaces()override{return {{1,0,0xff,0xff,0,{{0x81,2,512},{1,2,512}}}};}
        void claim(int n,int a)override{CHECK(n==1&&a==0);}
        int bulk(std::uint8_t ep,std::uint8_t* d,int n,unsigned timeout)override{
            std::unique_lock<std::mutex> lock(p.mutex);
            if(ep==0x81){
                if(p.blockRead&&p.queue.empty()) {
                    p.readerWaiting=true;p.cv.notify_all();
                    p.cv.wait_for(lock,std::chrono::milliseconds(timeout),[&]{return !p.queue.empty();});
                }
                if(p.failRead||p.queue.empty())throw UsbError("peer timeout");
                auto bytes=p.queue.front();p.queue.pop_front();CHECK(bytes.size()<=static_cast<size_t>(n));
                std::copy(bytes.begin(),bytes.end(),d);return int(bytes.size());
            }
            CHECK(ep==1);
            if(n==0)return 0;
            if(p.shortWrite)return n-1;
            auto record=decode(d,n);p.seen.accept(record.seq);p.records.push_back(record);
            if(record.type==HELLO){
                switch(p.ack){
                    case normal:p.push(HELLO_ACK,record.payload);break;
                    case wrong:p.push(HELLO_ACK,Bytes(8,0xff));break;
                    case early:p.push(CAPTURE_MODE,{1});break;
                    case badseq:p.queue.push_back(encode(HELLO_ACK,1,record.payload));break;
                    case malformed:p.push(HELLO_ACK,record.payload);p.queue.back()[0]=0;break;
                    case partial:p.push(HELLO_ACK,record.payload);p.queue.back().pop_back();break;
                    case Peer::timeout:break;
                }
            }
            if(record.type==PING){p.push(PONG,record.payload);p.cv.notify_all();}
            return n;
        }
    };
    std::vector<Device> enumerate()override{return {{path,6,0x18d1,0x2d00}};}
    std::unique_ptr<UsbHandle> open(const Device& d)override{CHECK(d.path==path);return std::make_unique<Handle>(*this);}
    void waitMs(unsigned)override{throw UsbError("unexpected wait");}
};
struct Fixture { Peer peer; AoaTransport transport{peer}; Fixture(){transport.connect(path);} };
Bytes chunk(std::uint32_t offset,Bytes data,bool end){
    Bytes p;put32(p,42);put32(p,3);put32(p,offset);put32(p,0);put32(p,12);put32(p,end?3:1);
    p.insert(p.end(),data.begin(),data.end());return p;
}
void successful(){
    Fixture f; int configs=0,frames=0,captures=0,pongs=0;
    Session s(f.transport,{
        [&](const Bytes& data){CHECK(data==config);++configs;},
        [&](const VideoFrame& frame){CHECK(frame.frameId==42&&frame.ptsUs==12&&frame.key&&frame.data==Bytes({1,2,3}));++frames;},
        [&](bool relative){CHECK(relative);++captures;},
        [&](const Bytes& data){CHECK(data==timestamp);++pongs;}
    });
    rejects([&]{s.sendInput(KEY,{0,65,0,1,1,0,0,0},100);});
    s.start(nonce,100);CHECK(s.active());
    CHECK(f.peer.records.size()==1&&f.peer.records[0].type==HELLO&&f.peer.records[0].payload==nonce);
    rejects([&]{s.sendInput(REL_MOUSE,Bytes(8,0),100);});
    f.peer.push(CAPTURE_MODE,{1});s.readOne(100);CHECK(captures==1);
    rejects([&]{s.sendInput(ABS_MOUSE,Bytes(8,0),100);}); CHECK(s.active());
    s.sendInput(KEY,{0,65,0,1,1,0,0,0},100);
    s.sendInput(REL_MOUSE,Bytes(8,0),100);
    s.releaseAll(100);
    f.peer.push(VIDEO_CONFIG,config);s.readOne(100);CHECK(configs==1);
    f.peer.push(VIDEO_CHUNK,chunk(0,{1,2},false));s.readOne(100);CHECK(frames==0);
    f.peer.push(VIDEO_CHUNK,chunk(2,{3},true));s.readOne(100);CHECK(frames==1);
    f.peer.push(PING,timestamp);s.readOne(100);CHECK(f.peer.records.back().type==PONG&&f.peer.records.back().payload==timestamp);
    s.ping(timestamp,100);s.readOne(100);CHECK(pongs==1);
    rejects([&]{s.sendInput(VIDEO_CONFIG,config,100);});CHECK(s.active());
    s.stop(100);CHECK(!s.active()&&!f.transport.connected()&&f.peer.records.back().type==RELEASE_ALL);
}
void badAcks(){
    for(auto ack:{Peer::wrong,Peer::early,Peer::badseq,Peer::malformed,Peer::partial,Peer::timeout}){
        Fixture f;f.peer.ack=ack;Session s(f.transport);rejects([&]{s.start(nonce,100);});
        CHECK(!s.active()&&!f.transport.connected());CHECK(f.peer.records.size()==1);
    }
}
void invalidAfterHandshake(){
    for(auto t:{HELLO_ACK,KEY,VIDEO_CHUNK,PONG}){
        Fixture f;Session s(f.transport);s.start(nonce,100);
        Bytes p=t==HELLO_ACK?nonce:t==KEY?Bytes{0,65,0,1,1,0,0,0}:t==VIDEO_CHUNK?chunk(0,{1,2,3},true):timestamp;
        f.peer.push(t,p);rejects([&]{s.readOne(100);});CHECK(!s.active()&&!f.transport.connected());
        CHECK(f.peer.records.back().type==RELEASE_ALL);
    }
    Fixture f;Session s(f.transport);s.start(nonce,100);f.peer.queue.push_back(encode(CAPTURE_MODE,0,{0}));
    rejects([&]{s.readOne(100);});CHECK(!f.transport.connected());
}
void ioFailure(){
    Fixture f;Session s(f.transport);s.start(nonce,100);f.peer.shortWrite=true;
    rejects([&]{s.sendInput(KEY,{0,65,0,1,1,0,0,0},100);});CHECK(!s.active()&&!f.transport.connected());
    Fixture g;Session other(g.transport);other.start(nonce,100);g.peer.failRead=true;
    rejects([&]{other.readOne(100);});CHECK(!other.active()&&!g.transport.connected());
}
void fullDuplex(){
    Fixture f;
    int pongs=0;
    Session s(f.transport,{{},{},{},[&](const Bytes& p){CHECK(p==timestamp);++pongs;}});
    s.start(nonce,100);
    f.peer.blockRead=true;
    std::exception_ptr failure;
    std::thread reader([&]{try{s.readOne(500);}catch(...){failure=std::current_exception();}});
    bool waiting;
    { std::unique_lock<std::mutex> lock(f.peer.mutex);
      waiting=f.peer.cv.wait_for(lock,std::chrono::milliseconds(100),[&]{return f.peer.readerWaiting;}); }
    std::exception_ptr sendFailure;
    try { if(waiting)s.ping(timestamp,100); } catch(...) { sendFailure=std::current_exception(); }
    reader.join();
    CHECK(waiting);
    if(failure) std::rethrow_exception(failure);
    if(sendFailure) std::rethrow_exception(sendFailure);
    CHECK(pongs==1&&s.active());
    s.stop(100);
}
void paths(){
    CHECK(parseUsbPath("3-2.4")==path);
    for(auto p:{"","3-","0-2","3-0","3-2.","03-2","3-256","3-2..4","3-2x","3-2.4.5.6.7.8.9.10"})rejects([&]{parseUsbPath(p);});
    CHECK(sessionNonce().size()==8);
}
int main(){try{successful();badAcks();invalidAfterHandshake();ioFailure();fullDuplex();paths();
    std::cout<<"PC session fake-peer tests passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
