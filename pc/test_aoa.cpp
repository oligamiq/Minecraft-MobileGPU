#include "aoa.hpp"
#include <algorithm>
#include <iostream>
#include <tuple>
using namespace mobilegpu::pc;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("check failed: " #x); } while(0)
template<class F> void rejects(F fn) { try { fn(); } catch (const UsbError&) { return; } throw std::runtime_error("expected UsbError"); }
const UsbPath selected{3,{2,4}}, unrelated{3,{2,5}};
const Device phone{selected,6,0x1234,0xabcd}, acc{selected,7,0x18d1,0x2d01};
const Device other{unrelated,8,0x18d1,0x2d00};
const Interface adb{0,0,0xff,0x42,1,{{0x81,2,512},{0x01,2,512}}};
const Interface accessory{1,0,0xff,0xff,0,{{0x82,2,512},{0x02,2,512}}};
struct FakeBackend;
struct Handle : UsbHandle {
    FakeBackend& b;
    Device d;
    Handle(FakeBackend& b, Device d): b(b),d(d){}
    int control(std::uint8_t type,std::uint8_t req,std::uint16_t value,std::uint16_t index,
                std::uint8_t* data,std::uint16_t len,unsigned timeout) override;
    std::vector<Interface> interfaces() override;
    void claim(int n,int a) override;
    int bulk(std::uint8_t ep,std::uint8_t* data,int len,unsigned timeout) override;
};
struct FakeBackend : UsbBackend {
    int phase=0, waits=0, openCount=0, controlCount=0, claimCount=0;
    bool noReenumeration=false, shortControl=false, shortWrite=false, transferError=false;
    int readLen=16, zeroPackets=0;
    std::vector<std::string> strings;
    std::vector<Interface> descriptors{adb,accessory};
    std::vector<Device> enumerate() override { return phase==0 ? std::vector<Device>{other,phone} :
        noReenumeration ? std::vector<Device>{other} : std::vector<Device>{other,acc}; }
    std::unique_ptr<UsbHandle> open(const Device& d) override {
        CHECK(d.path==selected); ++openCount; return std::make_unique<Handle>(*this,d);
    }
    void waitMs(unsigned ms) override { CHECK(ms>0 && ms<=100); ++waits; CHECK(waits<=100); }
};
int Handle::control(std::uint8_t type,std::uint8_t req,std::uint16_t value,std::uint16_t index,
                    std::uint8_t* data,std::uint16_t len,unsigned timeout) {
    CHECK(d.address==phone.address); CHECK(value==0 && timeout>0 && timeout<=2000); ++b.controlCount;
    if(req==51) { CHECK(type==0xc0 && index==0 && len==2); data[0]=2; data[1]=0; return b.shortControl?1:2; }
    if(req==52) { CHECK(type==0x40 && (index==0||index==1||index==3)); CHECK(len>0 && data[len-1]==0);
        b.strings.emplace_back(reinterpret_cast<char*>(data),len-1); return len; }
    CHECK(req==53 && type==0x40 && index==0 && len==0); b.phase=1; return 0;
}
std::vector<Interface> Handle::interfaces(){ CHECK(d.address==acc.address); return b.descriptors; }
void Handle::claim(int n,int a){ CHECK(n==1 && a==0); ++b.claimCount; }
int Handle::bulk(std::uint8_t ep,std::uint8_t* data,int len,unsigned timeout){
    CHECK(timeout>0); if(b.transferError) throw UsbError("disconnect");
    if(ep==0x82){ CHECK(len==16384); std::fill(data,data+b.readLen,0x42); return b.readLen; }
    CHECK(ep==0x02 && len<=16384); if(len==0) ++b.zeroPackets; return b.shortWrite?len-1:len;
}
void negotiation(){
    FakeBackend b; AoaTransport t(b); t.connect(selected);
    CHECK(t.connected() && b.openCount==2 && b.controlCount==5 && b.claimCount==1);
    CHECK((b.strings==std::vector<std::string>{"MobileGPU","Minecraft Remote","1"}));
}
void alreadyAccessory(){
    FakeBackend b; b.phase=1; AoaTransport t(b); t.connect(selected);
    CHECK(t.connected()&&b.openCount==1&&b.controlCount==0);
}
void selection(){
    FakeBackend b; AoaTransport t(b); rejects([&]{t.connect({3,{9}});});
    CHECK(!t.connected()&&b.openCount==0&&b.controlCount==0);
}
void reenumerationTimeout(){
    FakeBackend b; b.noReenumeration=true; AoaTransport t(b); rejects([&]{t.connect(selected);});
    CHECK(!t.connected()&&b.openCount==1&&b.waits>0);
}
void failedControl(){
    FakeBackend b; b.shortControl=true; AoaTransport t(b); rejects([&]{t.connect(selected);});
    CHECK(!t.connected()&&b.controlCount==1);
}
void endpointSelection(){
    auto pair=chooseBulkPair({adb,accessory});
    CHECK(pair.number==1&&pair.in==0x82&&pair.out==2);
    rejects([]{chooseBulkPair({adb});});
    rejects([]{chooseBulkPair({accessory,accessory});});
    rejects([]{chooseBulkPair({Interface{1,0,0xff,0xff,0,{{0x82,3,512},{0x02,2,512}}}});});
}
void recordIO(){
    FakeBackend b; AoaTransport t(b); t.connect(selected);
    CHECK(t.readRecord(100)==Bytes(16,0x42));
    t.writeRecord(Bytes(16384,0x42),100); CHECK(b.zeroPackets==0);
    t.writeRecord(Bytes(512,0x42),100); CHECK(b.zeroPackets==1);
    t.writeRecord(Bytes(513,0x42),100); CHECK(b.zeroPackets==1);
    rejects([&]{t.writeRecord(Bytes(16385,0x42),100);}); CHECK(!t.connected());
    t.connect(selected); b.shortWrite=true;
    rejects([&]{t.writeRecord(Bytes(16,0x42),100);}); CHECK(!t.connected());
    t.connect(selected); b.transferError=true;
    rejects([&]{t.readRecord(100);}); CHECK(!t.connected());
    b.transferError=false; t.connect(selected); b.readLen=15;
    rejects([&]{t.readRecord(100);}); CHECK(!t.connected());
    t.connect(selected); b.readLen=0;
    rejects([&]{t.readRecord(100);}); CHECK(!t.connected());
}
int main(){
    try { negotiation(); alreadyAccessory(); selection(); reenumerationTimeout();
        failedControl(); endpointSelection(); recordIO();
        std::cout<<"AOA host fake backend tests passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
}
