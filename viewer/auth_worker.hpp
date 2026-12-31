#pragma once
#include "auth_controller.hpp"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <vector>
#include <memory>
#include <thread>

namespace mcpg::viewer {
struct ViewerAuthCallbacks {
    std::function<void(uint8_t)> state,result;
    std::function<void()> pong;
};
class ViewerAuthLink {
public:
    virtual ~ViewerAuthLink()=default;
    virtual void start()=0; // HELLO + explicit authorization request
    virtual void readOne()=0;
    virtual void ping(const std::vector<uint8_t>&)=0;
    virtual void sendCode(const std::string&)=0;
    virtual void cancel()=0; // explicit cancellation, serialized writes
    virtual void stop()noexcept=0;
};
/** Launcher session only. No game input/video or URL opening in callbacks. */
class AuthWorker {
    using Clock=std::chrono::steady_clock;
    AuthController controller_;
    std::unique_ptr<ViewerAuthLink> link_;
    std::thread reader_,heartbeat_;
    std::once_flag close_;
    std::atomic<bool> stopping_{false},startedLink_{false},ready_{false},pending_{false},terminal_{false};
    std::condition_variable cv_;
    mutable std::mutex waitMutex_,errorMutex_;
    std::string error_;
    bool started_=false;

    void requestStop()noexcept{stopping_=true;ready_=false;cv_.notify_all();}
    void closeLink()noexcept{std::call_once(close_,[this]{link_->stop();controller_.disconnect();});}
    void fail(const std::string& reason){
        if(!stopping_.exchange(true)){
            std::lock_guard<std::mutex> lock(errorMutex_);error_=reason;
        }
        ready_=false;cv_.notify_all();
    }
    ViewerAuthCallbacks callbacks(){
        return {
            [this](uint8_t s){controller_.onState(static_cast<AuthState>(s));},
            [this](uint8_t r){controller_.onResult(static_cast<AuthResult>(r));terminal_=true;},
            [this]{pending_=false;}
        };
    }
    void readLoop(){
        try{
            if(!stopping_){
                link_->start();startedLink_=true;
                if(!stopping_){ready_=true;cv_.notify_all();}
                while(!stopping_&&!terminal_)link_->readOne();
            }
        }catch(const std::exception& e){if(!terminal_)fail(e.what());}
        catch(...){fail("Unknown authorization connection error");}
        requestStop();closeLink();
    }
    void heartbeatLoop(){
        try{
            std::unique_lock<std::mutex> lock(waitMutex_);
            cv_.wait(lock,[this]{return ready_||stopping_;});
            if(stopping_)return;
            auto since=Clock::now();
            while(!stopping_){
                if(cv_.wait_for(lock,std::chrono::seconds(1),[this]{return stopping_.load();}))break;
                lock.unlock();
                auto now=Clock::now();
                if(pending_&&now-since>=std::chrono::seconds(5))throw std::runtime_error("Authorization connection timed out");
                if(!pending_.exchange(true)){
                    since=now;uint64_t micros=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count());
                    std::vector<uint8_t> timestamp;for(int shift=56;shift>=0;shift-=8)timestamp.push_back(uint8_t(micros>>shift));
                    link_->ping(timestamp);
                }
                lock.lock();
            }
        }catch(const std::exception& e){if(!terminal_)fail(e.what());}
        catch(...){fail("Unknown authorization heartbeat error");}
        requestStop();closeLink();
    }
public:
    using Factory=std::function<std::unique_ptr<ViewerAuthLink>(ViewerAuthCallbacks)>;
    explicit AuthWorker(Factory factory):link_(factory(callbacks())){
        if(!link_)throw std::invalid_argument("missing authorization link");
    }
    AuthWorker(const AuthWorker&)=delete;AuthWorker& operator=(const AuthWorker&)=delete;
    ~AuthWorker(){stop();}
    void start(){
        if(started_||stopping_)throw std::logic_error("authorization worker is single-use");
        started_=true;reader_=std::thread([this]{readLoop();});
        try{heartbeat_=std::thread([this]{heartbeatLoop();});}catch(...){stop();throw;}
    }
    AuthController& controller(){return controller_;}
    /** Explicit user paste; ignored unless the phone is waiting for it. */
    bool submit(const std::string& code){
        if(!ready_||stopping_||!controller_.takeSubmission())return false;
        try{link_->sendCode(code);}catch(const std::exception& e){fail(e.what());return false;}
        return true;
    }
    std::string error()const{std::lock_guard<std::mutex> lock(errorMutex_);return error_;}
    /** Explicit user cancellation. Android also cancels on loss of session. */
    void cancel(){
        if(ready_&&!terminal_&&!stopping_){
            try{link_->cancel();}catch(const std::exception& e){if(!terminal_)fail(e.what());}
        }
        stop();
    }
    void stop()noexcept{
        requestStop();
        if(heartbeat_.joinable())heartbeat_.join();
        if(startedLink_)closeLink();
        if(reader_.joinable())reader_.join();
        if(started_)closeLink();
    }
};
} // namespace mcpg::viewer
