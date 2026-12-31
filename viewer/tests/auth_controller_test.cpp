#include "auth_controller.hpp"
#include <cassert>
#include <iostream>
using namespace mcpg::viewer;
using namespace std::chrono_literals;
std::vector<uint8_t> challenge(std::string code="FAKE-123",std::string uri="https://www.microsoft.com/link",uint32_t expiry=3){
    std::vector<uint8_t> p;
    for(auto text:{code,uri}){p.push_back(uint8_t(text.size()>>8));p.push_back(uint8_t(text.size()));p.insert(p.end(),text.begin(),text.end());}
    for(int shift=24;shift>=0;shift-=8)p.push_back(uint8_t(expiry>>shift));
    return p;
}
template<class F>void reject(F f){try{f();assert(false);}catch(const std::invalid_argument&){}}
int main(){
    auto now=AuthController::Clock::time_point{};unsigned opens=0;
    auto launch=[&](const std::string& uri){++opens;assert(uri=="https://www.microsoft.com/link");return true;};
    AuthController auth;
    assert(!auth.openBrowser(now,launch));
    auth.onState(AuthState::WaitingForPhone);
    reject([&]{auth.onState(AuthState::VerifyingOwnership);});
    reject([&]{auth.onChallenge(challenge("FAKE-123","https://evil.invalid/login"),now);});
    reject([&]{auth.onChallenge(challenge("fake\n123"),now);});
    reject([&]{auth.onChallenge(challenge("FAKE-123","https://www.microsoft.com/link",3601),now);});
    auth.onChallenge(challenge(),now);assert(opens==0);
    auto view=auth.view(now);assert(view.challenge&&view.challenge->user_code=="FAKE-123"&&view.secondsRemaining==3);
    assert(auth.openBrowser(now,launch)&&opens==1);
    reject([&]{auth.onChallenge(challenge(),now);});
    assert(auth.view(now+3s).challenge==std::nullopt);
    assert(!auth.openBrowser(now+3s,launch)&&opens==1);
    auth.onState(AuthState::VerifyingOwnership);assert(!auth.view(now+3s).challenge);
    auth.onResult(AuthResult::Success);assert(auth.view(now+3s).result==AuthResult::Success);
    assert(!auth.openBrowser(now,launch)&&opens==1);
    reject([&]{auth.onState(AuthState::WaitingForPhone);});
    reject([&]{auth.onResult(AuthResult::Success);});
    AuthController cancelled;cancelled.onChallenge(challenge(),now);cancelled.disconnect();
    assert(!cancelled.view(now).challenge&&!cancelled.openBrowser(now,launch));
    AuthController failed;failed.onResult(AuthResult::Unavailable);assert(failed.view(now).result==AuthResult::Unavailable);
    std::cout<<"PASS auth controller: explicit opening, exact URI, malicious payload, expiry, terminal/disconnect\n";
}
