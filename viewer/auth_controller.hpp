#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>

namespace mcpg::viewer {
enum class AuthState : uint8_t {WaitingForPhone=0,AwaitingBrowser=1,Verifying=2};
enum class AuthResult : uint8_t {Success=0,Denied=1,Expired=2,Cancelled=3,Unavailable=4};
struct AuthSnapshot {
    AuthState state;
    std::optional<AuthResult> result;
    bool disconnected=false;
};

constexpr const char* REDIRECT_PREFIX="https://login.live.com/oauth20_desktop.srf?";

inline std::string randomState(){
    std::random_device random;std::string s;
    for(int i=0;i<32;++i)s.push_back("0123456789abcdef"[random()&15]);
    return s;
}
/** Fixed Microsoft endpoint; only the anti-mixup state varies. */
inline std::string authorizeUrl(const std::string& state){
    return "https://login.live.com/oauth20_authorize.srf?client_id=00000000402b5328&response_type=code"
           "&scope=service%3A%3Auser.auth.xboxlive.com%3A%3AMBI_SSL"
           "&redirect_uri=https%3A%2F%2Flogin.live.com%2Foauth20_desktop.srf&state="+state;
}
/** Returns the decoded code only for the exact redirect page and matching state. */
inline std::optional<std::string> parseRedirect(std::string url,const std::string& state){
    while(!url.empty()&&(url.back()=='\n'||url.back()=='\r'||url.back()==' '))url.pop_back();
    const std::string prefix=REDIRECT_PREFIX;
    if(url.size()>8192||url.compare(0,prefix.size(),prefix)!=0)return {};
    auto hex=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    std::optional<std::string> code,seen;
    for(std::size_t at=prefix.size();at<url.size();){
        auto end=url.find('&',at);if(end==std::string::npos)end=url.size();
        const auto part=url.substr(at,end-at);at=end+1;
        const auto equals=part.find('=');if(equals==std::string::npos)continue;
        std::string value;
        for(std::size_t i=equals+1;i<part.size();++i){
            if(part[i]!='%'){value.push_back(part[i]);continue;}
            if(i+2>=part.size()||hex(part[i+1])<0||hex(part[i+2])<0)return {};
            value.push_back(char(hex(part[i+1])*16+hex(part[i+2])));i+=2;
        }
        const auto name=part.substr(0,equals);
        if(name=="error")return {};
        if(name=="code"){if(code)return {};code=value;}
        if(name=="state"){if(seen)return {};seen=value;}
    }
    if(!code||code->empty()||code->size()>2048||!seen||*seen!=state)return {};
    for(unsigned char c:*code)if(c<0x21||c>0x7e||c=='&'||c=='#')return {};
    return code;
}

/** Launcher session state; wire callbacks and UI may run on separate threads. */
class AuthController {
    mutable std::mutex mutex_;
    AuthState state_=AuthState::WaitingForPhone;
    std::optional<AuthResult> result_;
    bool submitted_=false,disconnected_=false;
public:
    void onState(AuthState next){
        std::lock_guard<std::mutex> lock(mutex_);
        const bool ok=!result_&&!disconnected_&&
            ((next==AuthState::AwaitingBrowser&&state_==AuthState::WaitingForPhone)||
             (next==AuthState::Verifying&&state_==AuthState::AwaitingBrowser&&submitted_));
        if(!ok)throw std::invalid_argument("authorization state out of order");
        state_=next;
    }
    void onResult(AuthResult result){
        std::lock_guard<std::mutex> lock(mutex_);
        if(result_||disconnected_||uint8_t(result)>4||
           (result==AuthResult::Success&&state_!=AuthState::Verifying))
            throw std::invalid_argument("authorization result out of order");
        result_=result;
    }
    /** True exactly once, only while the phone is waiting for the code. */
    bool takeSubmission(){
        std::lock_guard<std::mutex> lock(mutex_);
        if(result_||disconnected_||submitted_||state_!=AuthState::AwaitingBrowser)return false;
        return submitted_=true;
    }
    AuthSnapshot view()const{std::lock_guard<std::mutex> lock(mutex_);return {state_,result_,disconnected_};}
    void disconnect(){std::lock_guard<std::mutex> lock(mutex_);disconnected_=true;}
};
} // namespace mcpg::viewer
