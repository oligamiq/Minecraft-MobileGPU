#include "worker.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <thread>
using namespace mcpg;
using namespace mcpg::viewer;
using mobilegpu::pc::SessionCallbacks;
using namespace std::chrono_literals;
struct FakeState {
    std::mutex mutex;std::condition_variable cv;
    bool stopped=false;unsigned pings=0;std::vector<InputEvent> sent;
};
class Fake : public ViewerLink {
    SessionCallbacks callbacks_;
    std::shared_ptr<FakeState> state_;
    std::vector<uint8_t> raw_;
    int step_=0;
public:
    Fake(SessionCallbacks cb,std::shared_ptr<FakeState> state,std::vector<uint8_t> raw):callbacks_(std::move(cb)),state_(std::move(state)),raw_(std::move(raw)){}
    void start()override{}
    void readOne()override{
        if(step_==0){++step_;callbacks_.onCaptureMode(false);callbacks_.onVideoConfig({1,0,0,64,0,48,0,30});return;}
        if(step_<=2){callbacks_.onVideoFrame({uint32_t(step_),uint64_t(step_*100),true,raw_});++step_;return;}
        std::unique_lock<std::mutex> lock(state_->mutex);state_->cv.wait(lock,[&]{return state_->stopped;});
        throw std::runtime_error("stopped");
    }
    void send(const InputEvent& input)override{std::lock_guard<std::mutex> lock(state_->mutex);state_->sent.push_back(input);state_->cv.notify_all();}
    void ping(const std::vector<uint8_t>& p)override{{std::lock_guard<std::mutex> lock(state_->mutex);++state_->pings;state_->cv.notify_all();}callbacks_.onPong(p);}
    void stop()noexcept override{std::lock_guard<std::mutex> lock(state_->mutex);state_->stopped=true;state_->cv.notify_all();}
};
int main(int argc,char**argv){
    assert(argc==2);std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),{});assert(!raw.empty());
    auto state=std::make_shared<FakeState>();
    ViewerWorker worker([&](SessionCallbacks cb){return std::make_unique<Fake>(std::move(cb),state,raw);});
    worker.start();
    std::optional<DecodedFrame> frame;
    auto deadline=std::chrono::steady_clock::now()+3s;
    while(std::chrono::steady_clock::now()<deadline){
        auto latest=worker.takeFrame();if(latest)frame=std::move(latest);
        if(frame&&frame->ptsUs==200&&worker.capture().has_value()&&worker.ready())break;
        std::this_thread::sleep_for(1ms);
    }
    assert(frame&&frame->ptsUs==200&&frame->width==64&&frame->height==48&&worker.capture()==false);
    assert(!worker.takeFrame());
    assert(SDL_Init(SDL_INIT_VIDEO));
    InputRouter router;WindowGeometry geometry{640,480,64,48};
    SDL_Event e{};e.type=SDL_EVENT_WINDOW_FOCUS_GAINED;router.handle(e,geometry);
    e.type=SDL_EVENT_KEY_DOWN;e.key.key=SDLK_F3;e.key.scancode=SDL_SCANCODE_F3;worker.enqueue(router.handle(e,geometry));
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_LEFT;e.button.x=300;e.button.y=200;worker.enqueue(router.handle(e,geometry));
    e.type=SDL_EVENT_WINDOW_FOCUS_LOST;worker.enqueue(router.handle(e,geometry));
    {std::unique_lock<std::mutex> lock(state->mutex);assert(state->cv.wait_for(lock,2s,[&]{return state->sent.size()==4;}));
     assert(state->sent[0].type==KEY&&state->sent[1].type==ABS_MOUSE&&state->sent[2].type==BUTTON&&state->sent[3].type==RELEASE_ALL);}
    {Display display("mock viewer",640,480);display.present(*frame);}
    {std::unique_lock<std::mutex> lock(state->mutex);assert(state->cv.wait_for(lock,2s,[&]{return state->pings>0;}));}
 SDL_Quit();worker.stop();assert(worker.error().empty());
 // Overload must terminate the session rather than silently lose key releases.
 auto overload=std::make_shared<FakeState>();
 ViewerWorker loaded([&](SessionCallbacks cb){return std::make_unique<Fake>(std::move(cb),overload,raw);});
 loaded.start();deadline=std::chrono::steady_clock::now()+3s;
 while(!loaded.ready()&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(1ms);
 assert(loaded.ready());loaded.enqueue(std::vector<InputEvent>(513,InputEvent{RELEASE_ALL,{}}));
 loaded.stop();assert(!loaded.error().empty()&&overload->stopped);
 // Cancellation during startup must join both threads without a deadlock.
 for(int i=0;i<20;++i){
   auto early=std::make_shared<FakeState>();
   ViewerWorker cancel([&](SessionCallbacks cb){return std::make_unique<Fake>(std::move(cb),early,raw);});
   cancel.start();cancel.stop();assert(early->stopped);
 }
    std::cout<<"PASS threaded mock peer, latest decoded frame, ordered real SDL input and focus release\n";
}
