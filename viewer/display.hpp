#pragma once
#include "input.hpp"
#include "video.hpp"
namespace mcpg::viewer {
inline void sdlcheck(bool ok,const char* operation){if(!ok)throw std::runtime_error(std::string(operation)+": "+SDL_GetError());}
class Display {
    SDL_Window* window_=nullptr;SDL_Renderer* renderer_=nullptr;SDL_Texture* texture_=nullptr;
    int videoWidth_=0,videoHeight_=0;
public:
    Display(const char* title,int width,int height){
        sdlcheck(SDL_CreateWindowAndRenderer(title,width,height,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY,&window_,&renderer_),"create viewer");
        if(!SDL_StartTextInput(window_)){
            SDL_DestroyRenderer(renderer_);SDL_DestroyWindow(window_);throw std::runtime_error("SDL text input");
        }
    }
    Display(const Display&)=delete;Display& operator=(const Display&)=delete;
    ~Display(){SDL_StopTextInput(window_);if(texture_)SDL_DestroyTexture(texture_);SDL_DestroyRenderer(renderer_);SDL_DestroyWindow(window_);}
    SDL_Window* window()const{return window_;}
    WindowGeometry geometry()const{
        int w=0,h=0;sdlcheck(SDL_GetWindowSize(window_,&w,&h),"window size");return {w,h,videoWidth_,videoHeight_};
    }
    void setCapture(bool relative){sdlcheck(SDL_SetWindowRelativeMouseMode(window_,relative),"relative mouse mode");}
    void present(const DecodedFrame& frame){
        require(frame.width>0&&frame.height>0&&frame.width<=4096&&frame.height<=4096&&frame.rgba.size()==std::size_t(frame.width)*frame.height*4,"invalid decoded frame");
        if(!texture_||videoWidth_!=frame.width||videoHeight_!=frame.height){
            if(texture_)SDL_DestroyTexture(texture_);
            texture_=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,frame.width,frame.height);
            sdlcheck(texture_!=nullptr,"create frame texture");videoWidth_=frame.width;videoHeight_=frame.height;
        }
        sdlcheck(SDL_UpdateTexture(texture_,nullptr,frame.rgba.data(),frame.width*4),"upload video texture");
        int w=0,h=0;sdlcheck(SDL_GetRenderOutputSize(renderer_,&w,&h),"render size");
        auto v=fit({w,h,videoWidth_,videoHeight_});SDL_FRect rect{v.x,v.y,v.w,v.h};
        sdlcheck(SDL_SetRenderDrawColor(renderer_,0,0,0,255),"clear color");sdlcheck(SDL_RenderClear(renderer_),"clear");
        sdlcheck(SDL_RenderTexture(renderer_,texture_,nullptr,&rect),"render video");sdlcheck(SDL_RenderPresent(renderer_),"present video");
    }
};
} // namespace mcpg::viewer
