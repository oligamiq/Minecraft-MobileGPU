#pragma once
#include "auth_controller.hpp"
#include <SDL3/SDL.h>
#include <string>
#include <stdexcept>

namespace mcpg::viewer {
inline void checkAuthSdl(bool ok,const char* operation){
    if(!ok)throw std::runtime_error(std::string(operation)+": "+SDL_GetError());
}
enum class AuthUiAction {None,Cancel,OpenBrowser,CopyUrl,Paste,Close};
class AuthWindow {
    SDL_Window* window_=nullptr;
    SDL_Renderer* renderer_=nullptr;
    static constexpr int LOGICAL_W=480,LOGICAL_H=220;
    void text(float x,float y,const std::string& message){
        checkAuthSdl(SDL_RenderDebugText(renderer_,x,y,message.c_str()),"draw authorization text");
    }
public:
    AuthWindow(){
        checkAuthSdl(SDL_CreateWindowAndRenderer("MobileGPU - Microsoft sign-in",960,440,SDL_WINDOW_HIGH_PIXEL_DENSITY,&window_,&renderer_),"create authorization window");
        if(!SDL_SetRenderLogicalPresentation(renderer_,LOGICAL_W,LOGICAL_H,SDL_LOGICAL_PRESENTATION_LETTERBOX)){
            SDL_DestroyRenderer(renderer_);SDL_DestroyWindow(window_);
            throw std::runtime_error("authorization window logical size");
        }
    }
    AuthWindow(const AuthWindow&)=delete;AuthWindow& operator=(const AuthWindow&)=delete;
    ~AuthWindow(){SDL_DestroyRenderer(renderer_);SDL_DestroyWindow(window_);}
    SDL_WindowID id()const{return SDL_GetWindowID(window_);}
    /** UI event classification only; no implicit browser operation. */
    AuthUiAction action(const SDL_Event& event,const AuthSnapshot& view)const{
        if(event.type==SDL_EVENT_QUIT)return AuthUiAction::Close;
        if(event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID==id())return AuthUiAction::Close;
        if(event.type!=SDL_EVENT_KEY_DOWN||event.key.windowID!=id()||event.key.repeat)return AuthUiAction::None;
        if(event.key.key==SDLK_ESCAPE)return view.result ? AuthUiAction::Close:AuthUiAction::Cancel;
        if(view.result||view.disconnected||view.state!=AuthState::AwaitingBrowser)return AuthUiAction::None;
        if(event.key.key==SDLK_O||event.key.key==SDLK_RETURN)return AuthUiAction::OpenBrowser;
        if(event.key.key==SDLK_C)return AuthUiAction::CopyUrl;
        if(event.key.key==SDLK_V)return AuthUiAction::Paste;
        return AuthUiAction::None;
    }
    void present(const AuthSnapshot& view,const std::string& localNotice={}){
        checkAuthSdl(SDL_SetRenderDrawColor(renderer_,15,23,37,255),"authorization background");
        checkAuthSdl(SDL_RenderClear(renderer_),"clear authorization window");
        checkAuthSdl(SDL_SetRenderDrawColor(renderer_,235,239,247,255),"authorization text color");
        text(16,20,"Microsoft sign-in on your PC");
        text(16,38,"Account verification and secrets stay on Android.");
        if(view.result){
            switch(*view.result){
                case AuthResult::Success:text(16,72,"Account verified. Return to Android to start the game.");break;
                case AuthResult::Denied:text(16,72,"Authorization denied.");break;
                case AuthResult::Expired:text(16,72,"Authorization expired.");break;
                case AuthResult::Cancelled:text(16,72,"Authorization cancelled.");break;
                case AuthResult::Unavailable:text(16,72,"Authorization unavailable. Check Android.");break;
            }
            text(16,110,"Close this window (Esc).");
        }else if(view.disconnected){
            text(16,72,"Connection closed. No authorization challenge retained.");
            text(16,110,"Close this window (Esc).");
        }else if(view.state==AuthState::AwaitingBrowser){
            text(16,68,"1. [ O ] Open Microsoft sign-in ([ C ] copy URL)");
            text(16,88,"2. Sign in. You will reach a blank page.");
            text(16,108,"3. Copy its whole address, then press [ V ] here.");
            text(16,128,"Do not share that address with anyone.");
            text(16,160,"[ Esc ] Cancel");
        }else if(view.state==AuthState::Verifying){
            text(16,72,"Android is verifying Minecraft account ownership.");
            text(16,110,"[ Esc ] Close");
        }else{
            text(16,72,"On the phone, choose Sign in with PC.");
            text(16,110,"[ Esc ] Cancel");
        }
        if(!localNotice.empty())text(16,195,localNotice);
        checkAuthSdl(SDL_RenderPresent(renderer_),"present authorization window");
    }
};
} // namespace mcpg::viewer
