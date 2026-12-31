#pragma once

#include "../auth/pc/auth_challenge.hpp"
#include <chrono>
#include <functional>
#include <mutex>
#include <stdexcept>

namespace mcpg::viewer {
enum class AuthState : uint8_t {WaitingForPhone=0,AwaitingBrowser=1,VerifyingOwnership=2};
enum class AuthResult : uint8_t {Success=0,Denied=1,Expired=2,Cancelled=3,Unavailable=4};
struct AuthSnapshot {
    AuthState state;
    std::optional<AuthResult> result;
    std::optional<mobilegpu::auth::PublicChallenge> challenge;
    uint32_t secondsRemaining=0;
    bool disconnected=false;
    bool locallyExpired=false;
};
/**
 * Launcher-only public challenge state. No provider secrets, polling, account
 * credentials, network calls or browser opening from incoming messages.
 * Incoming callbacks and UI can run on separate threads.
 */
class AuthController {
public:
    using Clock=std::chrono::steady_clock;
    using Browser=std::function<bool(const std::string&)>;
private:
    mutable std::mutex mutex_;
    AuthState state_=AuthState::WaitingForPhone;
    std::optional<AuthResult> result_;
    std::optional<mobilegpu::auth::PublicChallenge> challenge_;
    Clock::time_point expires_{};
    bool seenChallenge_=false,disconnected_=false;

    void requireActive()const{
        if(disconnected_||result_)throw std::invalid_argument("terminal authorization session");
    }
    bool live(Clock::time_point now)const{
        return !disconnected_&&!result_&&state_==AuthState::AwaitingBrowser&&challenge_&&now<expires_;
    }
    void clearExpired(Clock::time_point now){
        if(challenge_&&now>=expires_)challenge_.reset();
    }
public:
    void onState(AuthState state){
        std::lock_guard<std::mutex> lock(mutex_);requireActive();
        switch(state){
            case AuthState::WaitingForPhone:
                if(seenChallenge_)throw std::invalid_argument("authorization state regression");
                break;
            case AuthState::AwaitingBrowser:
                if(!seenChallenge_||state_!=AuthState::AwaitingBrowser)throw std::invalid_argument("authorization challenge required");
                break;
            case AuthState::VerifyingOwnership:
                if(!seenChallenge_)throw std::invalid_argument("authorization challenge required");
                challenge_.reset();
                break;
            default:throw std::invalid_argument("unknown authorization state");
        }
        state_=state;
    }
    void onChallenge(const std::vector<uint8_t>& payload,Clock::time_point now){
        auto parsed=mobilegpu::auth::decode_challenge(payload);
        if(!parsed||parsed->expires_in_seconds>3600)throw std::invalid_argument("invalid public authorization challenge");
        std::lock_guard<std::mutex> lock(mutex_);requireActive();
        if(seenChallenge_||state_!=AuthState::WaitingForPhone)throw std::invalid_argument("duplicate authorization challenge");
        auto age=std::chrono::duration_cast<Clock::duration>(std::chrono::seconds(parsed->expires_in_seconds));
        if(now>Clock::time_point::max()-age)throw std::invalid_argument("authorization expiry overflow");
        expires_=now+age;challenge_=std::move(parsed);seenChallenge_=true;state_=AuthState::AwaitingBrowser;
    }
    void onResult(AuthResult result){
        std::lock_guard<std::mutex> lock(mutex_);requireActive();
        switch(result){
            case AuthResult::Success:
                if(!seenChallenge_||state_!=AuthState::VerifyingOwnership)throw std::invalid_argument("authorization success out of phase");
                break;
            case AuthResult::Denied:case AuthResult::Expired:case AuthResult::Cancelled:case AuthResult::Unavailable:break;
            default:throw std::invalid_argument("unknown authorization result");
        }
        result_=result;challenge_.reset();
    }
    AuthSnapshot view(Clock::time_point now){
        std::lock_guard<std::mutex> lock(mutex_);clearExpired(now);
        AuthSnapshot snapshot{state_,result_,{},0,disconnected_,seenChallenge_&&state_==AuthState::AwaitingBrowser&&now>=expires_};
        if(live(now)){
            snapshot.challenge=challenge_;
            snapshot.secondsRemaining=uint32_t(std::chrono::ceil<std::chrono::seconds>(expires_-now).count());
        }
        return snapshot;
    }
    /** Call ONLY from an explicit local UI action; never from a wire callback. */
    bool openBrowser(Clock::time_point now,const Browser& launch){
        std::lock_guard<std::mutex> lock(mutex_);clearExpired(now);
        if(!live(now)||!launch)return false;
        // Recheck allowlist immediately before passing an exact HTTPS URI.
        if(!mobilegpu::auth::allowlisted_uri(challenge_->verification_uri))return false;
        return launch(challenge_->verification_uri);
    }
    void disconnect(){
        std::lock_guard<std::mutex> lock(mutex_);disconnected_=true;challenge_.reset();
    }
};
} // namespace mcpg::viewer
