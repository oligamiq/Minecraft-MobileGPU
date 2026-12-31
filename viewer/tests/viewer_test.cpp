#include "input.hpp"
#include "video.hpp"
#include "display.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace mcpg;
using namespace mcpg::viewer;
int main(int argc,char**argv){
 assert(argc==3);
 assert(SDL_Init(SDL_INIT_VIDEO));
 InputRouter r;
 WindowGeometry g{800,600,640,360};
 SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.key=SDLK_W;e.key.scancode=SDL_SCANCODE_W;e.key.mod=SDL_KMOD_LSHIFT;
 assert(r.handle(e,g).empty());
 e.type=SDL_EVENT_WINDOW_FOCUS_GAINED;assert(r.handle(e,g).empty());
 e.type=SDL_EVENT_KEY_DOWN;e.key.key=SDLK_W;e.key.scancode=SDL_SCANCODE_W;e.key.mod=SDL_KMOD_LSHIFT;e.key.repeat=false;
 auto events=r.handle(e,g);assert(events.size()==1&&events[0].type==KEY&&events[0].payload==std::vector<uint8_t>({0,87,0,26,1,1,0,0}));
 e.key.repeat=true;assert(r.handle(e,g)[0].payload[4]==2);
 e.key.key=SDLK_F3;e.key.scancode=SDL_SCANCODE_F3;e.key.repeat=false;assert(u16(r.handle(e,g)[0].payload.data())==292);
 e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_RIGHT;e.button.x=400;e.button.y=300;
 events=r.handle(e,g);assert(events.size()==2&&events[0].type==ABS_MOUSE&&events[1].type==BUTTON&&events[1].payload[0]==1&&events[1].payload[2]==1);
 assert(u32(events[0].payload.data())==32768&&u32(events[0].payload.data()+4)==32768);
 r.setCapture({CAPTURE_MODE,0,{1}});e.type=SDL_EVENT_MOUSE_MOTION;e.motion.xrel=-1.5f;e.motion.yrel=2.0f;
 events=r.handle(e,g);assert(events.size()==1&&events[0].type==REL_MOUSE&&u32(events[0].payload.data())==uint32_t(-384)&&u32(events[0].payload.data()+4)==512);
 e.type=SDL_EVENT_MOUSE_WHEEL;e.wheel.x=0.5f;e.wheel.y=-2;e.wheel.direction=SDL_MOUSEWHEEL_FLIPPED;
 events=r.handle(e,g);assert(events[0].type==SCROLL&&u32(events[0].payload.data())==uint32_t(-128)&&u32(events[0].payload.data()+4)==512);
 e.type=SDL_EVENT_TEXT_INPUT;e.text.text="abc";events=r.handle(e,g);assert(events[0].type==TEXT&&events[0].payload==std::vector<uint8_t>({'a','b','c'}));
 e.type=SDL_EVENT_WINDOW_FOCUS_LOST;events=r.handle(e,g);assert(events.size()==1&&events[0].type==RELEASE_ALL);
 e.type=SDL_EVENT_KEY_DOWN;e.key.key=SDLK_A;e.key.scancode=SDL_SCANCODE_A;assert(r.handle(e,g).empty());
 for(int codec=1;codec<=2;++codec){
 std::ifstream file(argv[codec],std::ios::binary);std::vector<uint8_t> raw((std::istreambuf_iterator<char>(file)),{});assert(!raw.empty()&&raw.size()<MAX_PAYLOAD-24);
 Decoder decoder;decoder.configure({VIDEO_CONFIG,0,{uint8_t(codec),0,0,64,0,48,0,30}});
 auto chunk=[&](std::size_t offset,std::size_t end,bool last){
  std::vector<uint8_t> p;put32(p,1);put32(p,uint32_t(raw.size()));put32(p,uint32_t(offset));put32(p,0);put32(p,123);put32(p,last?3:1);p.insert(p.end(),raw.begin()+offset,raw.begin()+end);return p;
 };
 auto mid=raw.size()/2;assert(decoder.accept({VIDEO_CHUNK,1,chunk(0,mid,false)}).empty());
 auto frames=decoder.accept({VIDEO_CHUNK,2,chunk(mid,raw.size(),true)});assert(frames.size()==1);auto& frame=frames[0];
 assert(frame.width==64&&frame.height==48&&frame.ptsUs==123&&frame.rgba.size()==64*48*4);
 uint64_t checksum=0;for(auto b:frame.rgba)checksum+=b;
 for(size_t i=0;i<frame.rgba.size();i+=4){assert(frame.rgba[i]>240&&frame.rgba[i+1]<12&&frame.rgba[i+2]<12&&frame.rgba[i+3]==255);}
 {Display screen("MCPG test",640,360);screen.present(frame);assert(screen.geometry().videoWidth==64);screen.setCapture(false);}
 std::cout<<"PASS "<<(codec==1?"H264":"HEVC")<<" 64x48 decoded RGBA checksum="<<checksum<<" and SDL dummy presentation\n";
 }
 SDL_Quit();std::cout<<"PASS input\n";
}
