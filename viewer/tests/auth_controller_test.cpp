#include "auth_controller.hpp"
#include <cassert>
#include <iostream>
using namespace mcpg::viewer;
template<class F>bool rejects(F f){try{f();}catch(const std::invalid_argument&){return true;}return false;}
int main(){
    const std::string s="abc123",base=REDIRECT_PREFIX;
    assert(authorizeUrl(s).find("&state=abc123")!=std::string::npos&&randomState().size()==32);
    assert(parseRedirect(base+"code=M.C5%21ab*%24&state=abc123&lc=1041\n",s)==std::string("M.C5!ab*$"));
    assert(!parseRedirect(base+"code=x&state=other",s));
    assert(!parseRedirect(base+"code=x",s));
    assert(!parseRedirect(base+"code=x&code=y&state=abc123",s));
    assert(!parseRedirect(base+"error=access_denied&code=x&state=abc123",s));
    assert(!parseRedirect(base+"code=a%26b&state=abc123",s));
    assert(!parseRedirect(base+"code=a%2&state=abc123",s));
    assert(!parseRedirect("https://login.live.com.example/oauth20_desktop.srf?code=x&state=abc123",s));
    AuthController c;
    assert(!c.takeSubmission()&&rejects([&]{c.onResult(AuthResult::Success);}));
    c.onState(AuthState::AwaitingBrowser);
    assert(rejects([&]{c.onState(AuthState::Verifying);}));
    assert(c.takeSubmission()&&!c.takeSubmission());
    c.onState(AuthState::Verifying);c.onResult(AuthResult::Success);
    assert(c.view().result==AuthResult::Success&&rejects([&]{c.onResult(AuthResult::Denied);}));
    std::cout<<"PASS auth controller: redirect parsing, state check, single submission, ordering\n";
}
