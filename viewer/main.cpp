#include "worker.hpp"
#include <iostream>

namespace {
using namespace mcpg;
using namespace mcpg::viewer;
using namespace mobilegpu::pc;
class RealLink final:public ViewerLink {
    std::unique_ptr<UsbBackend> backend_;
    AoaTransport transport_;
    Session session_;
    UsbPath selected_;
public:
    RealLink(UsbPath selected,SessionCallbacks callbacks):
        backend_(makeLibusbBackend()),transport_(*backend_),session_(transport_,std::move(callbacks)),selected_(std::move(selected)){}
    void start()override{transport_.connect(selected_);session_.start(sessionNonce(),5000);}
    void readOne()override{session_.readOne(5000);}
    void send(const InputEvent& event)override{session_.sendInput(event.type,event.payload,500);}
    void ping(const std::vector<uint8_t>& timestamp)override{session_.ping(timestamp,500);}
    void stop()noexcept override{session_.stop(250);}
};
struct SDLGuard {
    SDLGuard(){sdlcheck(SDL_Init(SDL_INIT_VIDEO),"SDL initialization");}
    ~SDLGuard(){SDL_Quit();}
};
void help(){
    std::cout<<"MobileGPU Android Java Minecraft PC viewer\n"
               "Usage: mobilegpu-viewer --connect BUS-PORT[.PORT...]\n"
               "       mobilegpu-viewer --help\n"
               "Use mobilegpu-pc --list to identify the physical USB path.\n"
               "Only the explicitly selected USB device is negotiated. Accept remote access\n"
               "locally on Android. Close viewer to release input and disconnect.\n";
}
bool relevant(const SDL_Event& e,SDL_WindowID id){
    switch(e.type){
        case SDL_EVENT_KEY_DOWN:case SDL_EVENT_KEY_UP:return e.key.windowID==id;
        case SDL_EVENT_MOUSE_MOTION:return e.motion.windowID==id;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:case SDL_EVENT_MOUSE_BUTTON_UP:return e.button.windowID==id;
        case SDL_EVENT_MOUSE_WHEEL:return e.wheel.windowID==id;
        case SDL_EVENT_TEXT_INPUT:return e.text.windowID==id;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:return e.window.windowID==id;
        default:return false;
    }
}
int run(const UsbPath& selected){
    SDLGuard sdl;
    Display display("MobileGPU - waiting for Android",1280,720);
    InputRouter input;
    if(SDL_GetWindowFlags(display.window())&SDL_WINDOW_INPUT_FOCUS){SDL_Event gained{};gained.type=SDL_EVENT_WINDOW_FOCUS_GAINED;input.handle(gained,display.geometry());}
    ViewerWorker worker([&](SessionCallbacks cb){return std::make_unique<RealLink>(selected,std::move(cb));});
    worker.start();
    bool appliedRelative=false,announced=false,quit=false;
    const auto id=SDL_GetWindowID(display.window());
    auto syncCapture=[&]{
        auto mode=worker.capture();
        input.setCapture(mode.value_or(false));
        bool wanted=worker.ready()&&mode.has_value()&&input.focused()&&*mode;
        if(wanted!=appliedRelative){display.setCapture(wanted);appliedRelative=wanted;}
    };
    while(!quit&&!worker.stopping()){
        syncCapture();
        if(worker.ready()&&!announced){
            sdlcheck(SDL_SetWindowTitle(display.window(),"MobileGPU - Android Java Minecraft"),"window title");announced=true;
        }
        SDL_Event event{};
        // An event-driven UI with bounded delay while waiting for decoded frames.
        if(SDL_WaitEventTimeout(&event,8)){
            do{
                if(event.type==SDL_EVENT_QUIT){quit=true;break;}
                if(!relevant(event,id))continue;
                if(event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){quit=true;break;}
                auto events=input.handle(event,display.geometry());
                syncCapture();
                if(worker.ready()&&worker.capture().has_value())worker.enqueue(std::move(events));
                else if(worker.ready()&&event.type==SDL_EVENT_WINDOW_FOCUS_LOST)worker.enqueue(std::move(events));
            }while(SDL_PollEvent(&event));
        }
        if(auto frame=worker.takeFrame())display.present(*frame);
    }
    if(appliedRelative)display.setCapture(false);
    worker.stop(); // Session::stop sends RELEASE_ALL before closing if possible.
    auto error=worker.error();
    if(!error.empty()){std::cerr<<"Viewer session: "<<error<<"\n";return 1;}
    return 0;
}
}
int main(int argc,char** argv){
    if(argc==1||(argc==2&&std::string(argv[1])=="--help")){help();return 0;}
    if(argc!=3||std::string(argv[1])!="--connect"){std::cerr<<"Invalid arguments (see --help)\n";return 2;}
    mobilegpu::pc::UsbPath path;
    try{path=mobilegpu::pc::parseUsbPath(argv[2]);}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}
    try{return run(path);}
    catch(const std::exception& e){std::cerr<<"Viewer: "<<e.what()<<"\n";return 1;}
}
