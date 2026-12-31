#pragma once
#include "display.hpp"
#include "session.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace mcpg::viewer {
// Exactly one reader and one writer. stop may race an active read/write,
// must release the remote session and wake/bound an in-flight read.
class ViewerLink {
public:
    virtual ~ViewerLink()=default;
    virtual void start()=0;
    virtual void readOne()=0;
    virtual void send(const InputEvent& input)=0;
    virtual void ping(const std::vector<uint8_t>& timestamp)=0;
    virtual void stop()noexcept=0;
};
class ViewerWorker {
    using Clock=std::chrono::steady_clock;
    static constexpr std::size_t MAX_INPUT_QUEUE=512;
    Decoder decoder_; // reader only
    std::unique_ptr<ViewerLink> link_;
    std::thread reader_,writer_;
    std::once_flag close_;
    std::atomic<bool> ready_{false},stopping_{false},pingPending_{false},linkStarted_{false};
    std::atomic<int> capture_{-1};
    mutable std::mutex queueMutex_,frameMutex_,errorMutex_;
    std::condition_variable queueCv_;
    std::deque<InputEvent> queue_;
    std::optional<DecodedFrame> latest_;
    std::string error_;
    bool started_=false;

    void closeLink()noexcept{std::call_once(close_,[this]{link_->stop();});}
    void requestStop()noexcept{stopping_=true;ready_=false;queueCv_.notify_all();}
    void fail(const std::string& message){
        if(!stopping_.exchange(true)){
            std::lock_guard<std::mutex> lock(errorMutex_);error_=message;
        }
        ready_=false;queueCv_.notify_all();
    }
    mobilegpu::pc::SessionCallbacks callbacks(){
        mobilegpu::pc::SessionCallbacks cb;
        cb.onVideoConfig=[this](const auto& payload){
            decoder_.configure({VIDEO_CONFIG,0,payload});
            std::lock_guard<std::mutex> lock(frameMutex_);latest_.reset();
        };
        cb.onVideoFrame=[this](const VideoFrame& frame){
            auto decoded=decoder_.decodeFrame(frame);
            if(decoded.empty())return;
            std::lock_guard<std::mutex> lock(frameMutex_);latest_=std::move(decoded.back());
        };
        cb.onCaptureMode=[this](bool relative){capture_=relative?1:0;};
        cb.onPong=[this](const auto&){pingPending_=false;};
        return cb;
    }
    void readLoop(){
        try{
            link_->start();
            linkStarted_=true;
            if(!stopping_){ready_=true;queueCv_.notify_all();}
            while(!stopping_)link_->readOne();
        }catch(const std::exception& e){fail(e.what());}catch(...){fail("unknown viewer reader error");}
        requestStop();closeLink();
    }
    void writeLoop(){
        try{
            {
                std::unique_lock<std::mutex> lock(queueMutex_);
                queueCv_.wait(lock,[this]{return ready_||stopping_;});
                if(stopping_)return; // reader handles close after any pending start.
            }
            auto nextPing=Clock::now()+std::chrono::seconds(1);
            auto pingSince=Clock::now();
            while(!stopping_){
                std::optional<InputEvent> event;
                {
                    std::unique_lock<std::mutex> lock(queueMutex_);
                    queueCv_.wait_until(lock,nextPing,[this]{return stopping_||!queue_.empty();});
                    if(stopping_)break;
                    if(!queue_.empty()){event=std::move(queue_.front());queue_.pop_front();}
                }
                if(event){
                    // Session checks current mode under its send mutex. On a mode
                    // switch a queued valid mouse event may be stale; do not send it.
                    validate(event->type,event->payload);
                    try{link_->send(*event);}
                    catch(const std::invalid_argument&){
                        if(event->type!=REL_MOUSE&&event->type!=ABS_MOUSE)throw;
                    }
                }
                auto now=Clock::now();
                if(now>=nextPing){
                    nextPing=now+std::chrono::seconds(1);
                    if(pingPending_&&now-pingSince>=std::chrono::seconds(5))throw std::runtime_error("MCPG PONG timeout");
                    if(!pingPending_.exchange(true)){
                        pingSince=now;uint64_t us=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count());
                        std::vector<uint8_t> timestamp;put32(timestamp,uint32_t(us>>32));put32(timestamp,uint32_t(us));
                        link_->ping(timestamp);
                    }
                }
            }
        }catch(const std::exception& e){fail(e.what());}catch(...){fail("unknown viewer writer error");}
        requestStop();closeLink();
    }
public:
    using Factory=std::function<std::unique_ptr<ViewerLink>(mobilegpu::pc::SessionCallbacks)>;
    explicit ViewerWorker(Factory factory):link_(factory(callbacks())){
        if(!link_)throw std::invalid_argument("missing viewer link");
    }
    ViewerWorker(const ViewerWorker&)=delete;ViewerWorker& operator=(const ViewerWorker&)=delete;
    ~ViewerWorker(){stop();}
    void start(){
        if(started_||stopping_)throw std::logic_error("viewer session is single-use");
        started_=true;reader_=std::thread([this]{readLoop();});
        try{writer_=std::thread([this]{writeLoop();});}catch(...){stop();throw;}
    }
    bool ready()const{return ready_&&!stopping_;}
    bool stopping()const{return stopping_;}
    std::optional<bool> capture()const{int v=capture_;if(v<0)return {};return v!=0;}
    std::string error()const{std::lock_guard<std::mutex> lock(errorMutex_);return error_;}
    std::optional<DecodedFrame> takeFrame(){
        std::lock_guard<std::mutex> lock(frameMutex_);auto result=std::move(latest_);latest_.reset();return result;
    }
    void enqueue(std::vector<InputEvent> events){
        if(!ready()||events.empty())return;
        bool overflow=false;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if(stopping_)return;
            if(events.size()>MAX_INPUT_QUEUE-queue_.size())overflow=true;
            else for(auto& event:events)queue_.push_back(std::move(event));
        }
        if(overflow){fail("input queue full; session closed to avoid dropping ordered input");return;}
        queueCv_.notify_one();
    }
    void stop()noexcept{
        requestStop();
        // A real link retains finite-timeout handles. Writer closes while read
        // waits; if stop happens before start finishes, reader closes after start.
        // When already stopped before either thread was started, no I/O exists.
        if(writer_.joinable())writer_.join();
        if(linkStarted_)closeLink();
        if(reader_.joinable())reader_.join();
        if(started_)closeLink();
    }
};
} // namespace mcpg::viewer
