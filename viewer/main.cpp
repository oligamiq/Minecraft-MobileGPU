#include "worker.hpp"
#include "auth_link.hpp"
#include "auth_window.hpp"
#include "wifi_connect.hpp"
#include <iostream>

namespace {
using namespace mcpg;
using namespace mcpg::viewer;
using namespace mobilegpu::pc;
class RealLink final:public ViewerLink {
    TcpTransport transport_;
    Session session_;
    HostPort selected_;
public:
    RealLink(HostPort selected,SessionCallbacks callbacks):
        session_(transport_,std::move(callbacks)),selected_(std::move(selected)){}
    void start()override{transport_.connect(selected_.host,selected_.port,10000);session_.start(sessionNonce(),5000);}
    void readOne()override{session_.readOne(5000);}
    void send(const InputEvent& event)override{session_.sendInput(event.type,event.payload,500);}
    void ping(const std::vector<uint8_t>& timestamp)override{session_.ping(timestamp,500);}
    void stop()noexcept override{session_.stop(250);}
};
struct SDLGuard {
    SDLGuard(){sdlcheck(SDL_Init(SDL_INIT_VIDEO),"SDL initialization");}
    ~SDLGuard(){SDL_Quit();}
};
int login(const HostPort& selected,const std::string& wifiSsid,const std::string& wifiPass){
    SDLGuard sdl;
    AuthWindow window;
    TcpTransport transport;
    std::unique_ptr<AuthWorker> worker;
    const bool deferWifi=!wifiSsid.empty();
    auto ensureStarted=[&]{
        if(worker)return;
        worker=std::make_unique<AuthWorker>([&](ViewerAuthCallbacks cb){return makeTcpAuthLink(transport,selected,std::move(cb));});
        worker->start();
    };
    if(!deferWifi)ensureStarted();
    bool quit=false;
    std::string notice;
    std::optional<std::string> pendingCode;
    const std::string state=randomState(),url=authorizeUrl(state);
    while(!quit){
        AuthSnapshot view;
        if(worker){
            view=worker->controller().view();
            if(pendingCode&&view.state==AuthState::AwaitingBrowser){
                if(worker->submit(*pendingCode)){
                    pendingCode.reset();
                    notice.clear();
                    SDL_SetClipboardText("");
                }
            }
        }else{
            view.state=AuthState::AwaitingBrowser;
        }
        SDL_Event event{};
        if(SDL_WaitEventTimeout(&event,100)){
            do{
                switch(window.action(event,view)){
                    case AuthUiAction::Close:quit=true;break;
                    case AuthUiAction::Cancel:if(worker)worker->cancel();else quit=true;break;
                    case AuthUiAction::OpenBrowser:
                        if(!SDL_OpenURL(url.c_str()))notice="Could not open the browser. Press C.";
                        break;
                    case AuthUiAction::CopyUrl:
                        notice=SDL_SetClipboardText(url.c_str())?"Sign-in URL copied.":"Copy failed.";
                        break;
                    case AuthUiAction::Paste:{
                        char* clip=SDL_GetClipboardText();
                        const auto code=parseRedirect(clip?clip:"",state);
                        SDL_free(clip);
                        if(!code){notice="Clipboard is not the address of this sign-in.";break;}
                        if(deferWifi&&!worker){
                            notice="Connecting to Wi-Fi Direct...";
                            window.present(view,notice);
                            try{
                                mobilegpu::pc::connectWifi(wifiSsid,wifiPass);
                                pendingCode=*code;
                                ensureStarted();
                                notice="Sending code to Android...";
                            }catch(const std::exception& e){
                                notice=e.what();
                            }
                        }else if(worker&&worker->submit(*code)){
                            notice.clear();SDL_SetClipboardText("");
                        }
                        break;
                    }
                    case AuthUiAction::None:break;
                }
            }while(!quit&&SDL_PollEvent(&event));
        }
        if(worker)view=worker->controller().view();
        window.present(view,notice);
    }
    if(!worker)return 1;
    const auto view=worker->controller().view();
    if(view.result)worker->stop();else worker->cancel();
    const auto error=worker->error();
    if(!error.empty())std::cerr<<"Authorization session: "<<error<<"\n";
    return view.result==AuthResult::Success?0:1;
}
void help(){
    std::cout<<"MobileGPU Android Java Minecraft PC viewer (Wi-Fi Direct)\n"
               "Usage: mobilegpu-viewer --connect [--host IP[:PORT]] [--wifi-p2p [NAME]] [--wifi-ssid SSID --wifi-pass PASS]\n"
               "       mobilegpu-viewer --login   [--host IP[:PORT]] [--wifi-p2p [NAME]] [--wifi-ssid SSID --wifi-pass PASS]\n"
               "       mobilegpu-viewer --help\n"
               "Default host is 192.168.49.1:40613 (Android Wi-Fi Direct Group Owner).\n"
               "--wifi-p2p uses Windows WinRT Wi-Fi Direct + route fix (preserves normal Wi-Fi).\n"
               "--wifi-ssid / --wifi-pass connects OS Wi-Fi (for --login, after pasting code).\n"
               "Close viewer to release input and disconnect.\n";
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
int run(const HostPort& selected){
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
    std::string mode;
    std::string hostSpec="192.168.49.1:40613";
    std::string ssid,pass,p2pName;
    bool useP2p=false;
    for(int i=1;i<argc;++i){
        std::string a=argv[i];
        if((a=="--connect"||a=="--login")&&mode.empty()){mode=a;}
        else if(a=="--host"&&i+1<argc){hostSpec=argv[++i];}
        else if(a=="--wifi-ssid"&&i+1<argc){ssid=argv[++i];}
        else if(a=="--wifi-pass"&&i+1<argc){pass=argv[++i];}
        else if(a=="--wifi-p2p"){
            useP2p=true;
            if(i+1<argc&&argv[i+1][0]!='-')p2pName=argv[++i];
        }
        else{std::cerr<<"Invalid arguments (see --help)\n";return 2;}
    }
    if(mode.empty()||(!ssid.empty()&&pass.empty())||(ssid.empty()&&!pass.empty())){
        std::cerr<<"Invalid arguments (see --help)\n";return 2;
    }
    HostPort path;
    try{path=mobilegpu::pc::parseHostPort(hostSpec);}
    catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 2;}
    try{
        if(useP2p)path.host=mobilegpu::pc::connectWifiDirectP2p(p2pName);
        if(mode=="--login")return login(path,ssid,pass);
        if(!useP2p&&!ssid.empty())mobilegpu::pc::connectWifi(ssid,pass);
        return run(path);
    }
    catch(const std::exception& e){std::cerr<<"Viewer: "<<e.what()<<"\n";return 1;}
}
