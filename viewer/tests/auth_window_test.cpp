#include "auth_window.hpp"
#include <cassert>
#include <iostream>
using namespace mcpg::viewer;
int main(){
    assert(SDL_Init(SDL_INIT_VIDEO));
    {
        AuthWindow w;AuthSnapshot view{AuthState::WaitingForPhone,{},{},0,false,false};w.present(view);
        SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.windowID=w.id();e.key.key=SDLK_O;
        assert(w.action(e,view)==AuthUiAction::None);
        view.state=AuthState::AwaitingBrowser;view.challenge=mobilegpu::auth::PublicChallenge{"FAKE-123","https://www.microsoft.com/link",30};view.secondsRemaining=30;
        w.present(view);assert(w.action(e,view)==AuthUiAction::OpenBrowser);
        e.key.repeat=true;assert(w.action(e,view)==AuthUiAction::None);
        e.key.repeat=false;e.key.windowID=w.id()+1;assert(w.action(e,view)==AuthUiAction::None);
        e.key.windowID=w.id();e.key.key=SDLK_C;assert(w.action(e,view)==AuthUiAction::CopyCode);
        e.key.key=SDLK_ESCAPE;assert(w.action(e,view)==AuthUiAction::Cancel);
        view.challenge.reset();view.result=AuthResult::Success;w.present(view);assert(w.action(e,view)==AuthUiAction::Close);
    }
    SDL_Quit();
    std::cout<<"PASS native SDL sign-in window (dummy video; browser/clipboard not invoked)\n";
}
