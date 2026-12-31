#pragma once
#include "wire.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <string_view>

namespace mcpg::viewer {
struct InputEvent {Type type;std::vector<uint8_t> payload;};
struct WindowGeometry {int width,height,videoWidth,videoHeight;};
struct Viewport {float x,y,w,h;};
inline Viewport fit(WindowGeometry g){
    if(g.width<=0||g.height<=0)return {0,0,0,0};
    if(g.videoWidth<=0||g.videoHeight<=0)return {0,0,float(g.width),float(g.height)};
    float scale=std::min(float(g.width)/g.videoWidth,float(g.height)/g.videoHeight);
    float w=g.videoWidth*scale,h=g.videoHeight*scale;
    return {(g.width-w)/2,(g.height-h)/2,w,h};
}
inline uint8_t modifiers(SDL_Keymod m){
    return ((m&SDL_KMOD_SHIFT)?1:0)|((m&SDL_KMOD_CTRL)?2:0)|((m&SDL_KMOD_ALT)?4:0)|
           ((m&SDL_KMOD_GUI)?8:0)|((m&SDL_KMOD_CAPS)?16:0)|((m&SDL_KMOD_NUM)?32:0);
}
inline uint16_t glfwKey(SDL_Keycode k,SDL_Scancode scan){
    if(k>=SDLK_A&&k<=SDLK_Z)return uint16_t('A'+k-SDLK_A);
    if(k>='A'&&k<='Z')return uint16_t(k);
    if(k>='0'&&k<='9')return uint16_t(k);
    if(k>=SDLK_F1&&k<=SDLK_F12)return uint16_t(290+k-SDLK_F1);
    if(k>=SDLK_F13&&k<=SDLK_F24)return uint16_t(302+k-SDLK_F13);
    if(k>=SDLK_KP_1&&k<=SDLK_KP_9)return uint16_t(321+k-SDLK_KP_1);
    switch(k){
        case SDLK_SPACE:return 32;case SDLK_APOSTROPHE:return 39;case SDLK_COMMA:return 44;
        case SDLK_MINUS:return 45;case SDLK_PERIOD:return 46;case SDLK_SLASH:return 47;
        case SDLK_SEMICOLON:return 59;case SDLK_EQUALS:return 61;case SDLK_LEFTBRACKET:return 91;
        case SDLK_BACKSLASH:return 92;case SDLK_RIGHTBRACKET:return 93;case SDLK_GRAVE:return 96;
        case SDLK_ESCAPE:return 256;case SDLK_RETURN:case SDLK_RETURN2:return 257;case SDLK_TAB:return 258;
        case SDLK_BACKSPACE:return 259;case SDLK_INSERT:return 260;case SDLK_DELETE:return 261;
        case SDLK_RIGHT:return 262;case SDLK_LEFT:return 263;case SDLK_DOWN:return 264;case SDLK_UP:return 265;
        case SDLK_PAGEUP:return 266;case SDLK_PAGEDOWN:return 267;case SDLK_HOME:return 268;case SDLK_END:return 269;
        case SDLK_CAPSLOCK:return 280;case SDLK_SCROLLLOCK:return 281;case SDLK_NUMLOCKCLEAR:return 282;
        case SDLK_PRINTSCREEN:return 283;case SDLK_PAUSE:return 284;
        case SDLK_KP_0:return 320;case SDLK_KP_PERIOD:return 330;case SDLK_KP_DIVIDE:return 331;
        case SDLK_KP_MULTIPLY:return 332;case SDLK_KP_MINUS:return 333;case SDLK_KP_PLUS:return 334;
        case SDLK_KP_ENTER:return 335;case SDLK_KP_EQUALS:return 336;
        case SDLK_LSHIFT:return 340;case SDLK_LCTRL:return 341;case SDLK_LALT:return 342;case SDLK_LGUI:return 343;
        case SDLK_RSHIFT:return 344;case SDLK_RCTRL:return 345;case SDLK_RALT:return 346;case SDLK_RGUI:return 347;
        case SDLK_MENU:case SDLK_APPLICATION:return 348;
        default:break;
    }
    // Non-US/shifted printable symbols use the physical US GLFW fallback.
    if(scan>=SDL_SCANCODE_A&&scan<=SDL_SCANCODE_Z)return uint16_t('A'+scan-SDL_SCANCODE_A);
    if(scan>=SDL_SCANCODE_1&&scan<=SDL_SCANCODE_9)return uint16_t('1'+scan-SDL_SCANCODE_1);
    switch(scan){
        case SDL_SCANCODE_0:return 48;case SDL_SCANCODE_MINUS:return 45;case SDL_SCANCODE_EQUALS:return 61;
        case SDL_SCANCODE_LEFTBRACKET:return 91;case SDL_SCANCODE_RIGHTBRACKET:return 93;
        case SDL_SCANCODE_BACKSLASH:return 92;case SDL_SCANCODE_NONUSHASH:return 161;case SDL_SCANCODE_NONUSBACKSLASH:return 162;
        case SDL_SCANCODE_SEMICOLON:return 59;case SDL_SCANCODE_APOSTROPHE:return 39;case SDL_SCANCODE_GRAVE:return 96;
        case SDL_SCANCODE_COMMA:return 44;case SDL_SCANCODE_PERIOD:return 46;case SDL_SCANCODE_SLASH:return 47;
        default:return 0; // v1 has no unknown GLFW logical key.
    }
}
inline uint32_t fixed(float value){
    if(!std::isfinite(value))return 0;
    double rounded=std::round(double(value)*256.0);
    return uint32_t(int32_t(std::clamp(rounded,double(std::numeric_limits<int32_t>::min()),double(std::numeric_limits<int32_t>::max()))));
}
inline uint32_t normalized(float value,float origin,float size){
    if(!std::isfinite(value)||size<=0)return 0;
    return uint32_t(std::round(std::clamp(double(value-origin)/size,0.0,1.0)*65535.0));
}
inline InputEvent pair(Type type,uint32_t a,uint32_t b){
    std::vector<uint8_t> p;put32(p,a);put32(p,b);return {type,std::move(p)};
}
inline InputEvent absolute(float x,float y,WindowGeometry g){
    auto v=fit(g);return pair(ABS_MOUSE,normalized(x,v.x,v.w),normalized(y,v.y,v.h));
}
class InputRouter {
    bool focused_=false,relative_=false;
    uint8_t mods_=0;
    std::map<uint16_t,uint16_t> held_;
public:
    bool relative()const{return relative_;}
    bool focused()const{return focused_;}
    void setCapture(bool relative){relative_=relative;}
    void setCapture(const Record& r){require(r.type==CAPTURE_MODE,"capture mode type");validate(r.type,r.payload);setCapture(r.payload[0]==1);}
    std::vector<InputEvent> focusLost(){focused_=false;mods_=0;held_.clear();return {{RELEASE_ALL,{}}};}
    std::vector<InputEvent> handle(const SDL_Event& e,WindowGeometry g){
        if(e.type==SDL_EVENT_WINDOW_FOCUS_GAINED){focused_=true;mods_=modifiers(SDL_GetModState());return {};}
        if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST||e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)return focusLost();
        if(!focused_)return {};
        switch(e.type){
            case SDL_EVENT_KEY_DOWN:case SDL_EVENT_KEY_UP:{
                mods_=modifiers(e.key.mod);
                uint16_t scan=e.key.scancode>0&&e.key.scancode<=511?uint16_t(e.key.scancode):65535;
                auto found=held_.find(scan);
                uint16_t k=found!=held_.end()?found->second:glfwKey(e.key.key,e.key.scancode);
                if(!k)return {};
                uint8_t action=e.type==SDL_EVENT_KEY_UP?0:e.key.repeat?2:1;
                if(scan!=65535){if(action==0)held_.erase(scan);else held_[scan]=k;}
                return {{KEY,{uint8_t(k>>8),uint8_t(k),uint8_t(scan>>8),uint8_t(scan),action,mods_,0,0}}};
            }
            case SDL_EVENT_MOUSE_MOTION:
                if(relative_)return {pair(REL_MOUSE,fixed(e.motion.xrel),fixed(e.motion.yrel))};
                else return {absolute(e.motion.x,e.motion.y,g)};
            case SDL_EVENT_MOUSE_BUTTON_DOWN:case SDL_EVENT_MOUSE_BUTTON_UP:{
                uint8_t b=e.button.button;
                if(b==SDL_BUTTON_LEFT)b=0;else if(b==SDL_BUTTON_RIGHT)b=1;else if(b==SDL_BUTTON_MIDDLE)b=2;
                else if(b>=4&&b<=8)--b;else return {};
                InputEvent button{BUTTON,{b,uint8_t(e.type==SDL_EVENT_MOUSE_BUTTON_DOWN),mods_,0}};
                if(relative_)return {button};
                return {absolute(e.button.x,e.button.y,g),button};
            }
            case SDL_EVENT_MOUSE_WHEEL:{
                float sign=e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1.f:1.f;
                return {pair(SCROLL,fixed(sign*e.wheel.x),fixed(sign*e.wheel.y))};
            }
            case SDL_EVENT_TEXT_INPUT:{
                if(!e.text.text)return {};
                std::string_view s(e.text.text);if(s.empty()||s.size()>1024)return {};
                std::vector<uint8_t> p(s.begin(),s.end());validate(TEXT,p);return {{TEXT,std::move(p)}};
            }
            default:return {};
        }
    }
};
} // namespace mcpg::viewer
