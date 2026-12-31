#include "wire.hpp"
#include <cassert>
#include <iostream>
#include <iomanip>
#include <sstream>
using namespace mcpg;
template<class F> void reject(F f){try{f();assert(false);}catch(const std::invalid_argument&){}}
std::vector<uint8_t> chunk(uint8_t id,uint8_t total,uint8_t offset,uint8_t flags,std::vector<uint8_t> data){std::vector<uint8_t> p(24);p[3]=id;p[7]=total;p[11]=offset;p[19]=42;p[23]=flags;p.insert(p.end(),data.begin(),data.end());return p;}
std::string hex(const std::vector<uint8_t>& v){std::ostringstream h;for(auto b:v)h<<std::hex<<std::setw(2)<<std::setfill('0')<<int(b);return h.str();}
int main(){
 auto hello=encode(HELLO,0,{0,1,2,3,4,5,6,7});
 std::ostringstream h;for(auto b:hello)h<<std::hex<<std::setw(2)<<std::setfill('0')<<int(b);
 assert(h.str()=="4d4350470101000000000008000000000001020304050607");
 assert(decode(hello).seq==0);
 auto bad=hello;bad[4]=2;reject([&]{decode(bad);});bad=hello;bad.pop_back();reject([&]{decode(bad);});bad=hello;bad.push_back(0);reject([&]{decode(bad);});
 reject([]{encode(static_cast<Type>(0x35),0,{});});
 assert(decode(encode(static_cast<Type>(0x30),0,{})).type==static_cast<Type>(0x30));
 reject([]{encode(TEXT,0,{0xc0,0x80});});reject([]{encode(TEXT,0,{0});});
 reject([]{encode(KEY,0,{0,65,0,30,3,1,0,0});});
 reject([]{encode(ABS_MOUSE,0,{0,1,0,0,0,0,0,0});});
 std::vector<uint8_t> cfg(MAX_PAYLOAD);cfg[0]=1;cfg[2]=1;cfg[4]=1;cfg[7]=60;
 assert(encode(VIDEO_CONFIG,0,cfg).size()==16384);cfg.push_back(0);reject([&]{encode(VIDEO_CONFIG,0,cfg);});
 Sequence sq;sq.accept(0);reject([&]{sq.accept(0);});sq.accept(1);Sequence tx;assert(tx.next()==0&&tx.next()==1);
 InputState input;input.accept(decode(encode(KEY,0,{0,65,0,30,1,1,0,0})));input.accept(decode(encode(KEY,1,{0,65,0,30,2,1,0,0})));input.accept(decode(encode(BUTTON,2,{1,1,0,0})));
 auto r=input.releaseAll();assert(r.size()==2&&r[0].payload[4]==0&&r[0].payload[3]==30&&r[1].payload[1]==0);assert(input.releaseAll().empty());
 reject([]{encode(VIDEO_CHUNK,0,chunk(1,3,0,2,{1}));});reject([]{encode(VIDEO_CHUNK,0,chunk(1,3,0,0,{}));});
 VideoAssembler a;assert(!a.accept(decode(encode(VIDEO_CHUNK,0,chunk(1,3,0,1,{1})))));reject([&]{a.accept(decode(encode(VIDEO_CHUNK,1,chunk(1,3,2,3,{3}))));});a.reset();
 assert(!a.accept(decode(encode(VIDEO_CHUNK,0,chunk(1,3,0,1,{1})))));
 assert(a.accept(decode(encode(VIDEO_CHUNK,1,chunk(1,3,1,3,{2,3}))))->data==std::vector<uint8_t>({1,2,3}));
 std::vector<Type> types{HELLO,HELLO_ACK,KEY,REL_MOUSE,ABS_MOUSE,BUTTON,SCROLL,TEXT,RELEASE_ALL,PING,PONG,CAPTURE_MODE,VIDEO_CONFIG,VIDEO_CHUNK};
 std::vector<std::vector<uint8_t>> payloads{{0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0},{0,65,0,30,1,1,0,0},
   {255,255,255,255,0,0,1,0},{0,0,255,255,0,0,0,0},{7,1,63,0},{0,0,1,0,255,255,255,0},{0xf0,0x9f,0x99,0x82,10},{},
   {0,0,0,0,0,0,0,0},{0,0,0,0,0,0,0,0},{1},{2,0,1,0,1,0,0,60,7},chunk(7,2,0,3,{4,5})};
 std::cout<<h.str()<<"\n";
 for(std::size_t i=0;i<types.size();++i){auto wire=encode(types[i],uint32_t(0x80000000ULL+i),payloads[i]);auto record=decode(wire);
   assert(record.type==types[i]&&record.seq==0x80000000ULL+i&&record.payload==payloads[i]);std::cout<<hex(wire)<<"\n";}
 bad=hello;bad[7]=1;reject([&]{decode(bad);});bad=hello;bad[8]=0x80;reject([&]{decode(bad);});
 reject([]{encode(PING,0,{0,0,0,0,0,0,0});});reject([]{encode(BUTTON,0,{8,1,0,0});});
 reject([]{encode(KEY,0,{0,65,2,0,1,0,0,0});});reject([]{encode(TEXT,0,{0xed,0xa0,0x80});});reject([]{encode(TEXT,0,{0xc2,0x80});});
 reject([]{encode(CAPTURE_MODE,0,{2});});reject([]{encode(VIDEO_CONFIG,0,{1,0,0,0,1,0,0,60});});
 auto oversized=chunk(1,1,0,0,{1});oversized[5]=129;reject([&]{encode(VIDEO_CHUNK,0,oversized);});
 assert(decode(encode(PING,0xffffffffU,{0,0,0,0,0,0,0,0})).seq==0xffffffffU);
 const auto challenge=encodeAuthChallenge({"AB-12","https://www.microsoft.com/link",3600});
 const auto decodedAuth=decodeAuthChallenge(challenge);
 assert(decodedAuth.userCode=="AB-12"&&decodedAuth.expiresInSeconds==3600);
 const std::vector<Type> at{AUTH_REQUEST,AUTH_CHALLENGE,AUTH_STATE,AUTH_RESULT,AUTH_CANCEL};
 const std::vector<std::vector<uint8_t>> ap{{},challenge,{2},{0},{}};
 for(std::size_t i=0;i<at.size();++i)std::cout<<hex(encode(at[i],uint32_t(i),ap[i]))<<"\n";
 reject([]{encodeAuthChallenge({"bad code","https://www.microsoft.com/link",1});});
 reject([]{encodeAuthChallenge({"OK","https://www.microsoft.com/link?x=1",1});});
 reject([]{encodeAuthChallenge({"OK","https://www.microsoft.com/link",3601});});
 reject([]{encodeAuthChallenge({"OK","http://www.microsoft.com/link",1});});
 auto invalidAuth=challenge;invalidAuth.back()=0x11;reject([&]{encode(AUTH_CHALLENGE,0,invalidAuth);});
 invalidAuth=challenge;invalidAuth[2]=0xff;reject([&]{decodeAuthChallenge(invalidAuth);});
 invalidAuth=challenge;invalidAuth.push_back(0);reject([&]{decodeAuthChallenge(invalidAuth);});
 reject([]{encode(AUTH_REQUEST,0,{1});});reject([]{encode(AUTH_CANCEL,0,{1});});
 reject([]{encode(AUTH_STATE,0,{3});});reject([]{encode(AUTH_RESULT,0,{5});});
 for(unsigned t=0x35;t<=0x3f;++t)reject([&]{encode(static_cast<Type>(t),0,{});});
 std::cout<<"PASS cpp\n";
}
