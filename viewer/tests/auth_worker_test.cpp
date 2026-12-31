#include "auth_worker.hpp"
#include <cassert>
#include <iostream>
using namespace mcpg::viewer;
using namespace std::chrono_literals;
struct Shared {std::mutex mutex;std::condition_variable cv;bool finish=false,closed=false,cancelled=false;unsigned pings=0;};
std::vector<uint8_t> fakeChallenge(){
    std::vector<uint8_t> p;
    for(std::string text:{"FAKE-123","https://www.microsoft.com/link"}){p.push_back(0);p.push_back(uint8_t(text.size()));p.insert(p.end(),text.begin(),text.end());}
    p.insert(p.end(),{0,0,0,30});return p;
}
class Fake final:public ViewerAuthLink {
    ViewerAuthCallbacks cb_;std::shared_ptr<Shared> shared_;int step_=0;
public:
    Fake(ViewerAuthCallbacks cb,std::shared_ptr<Shared> shared):cb_(std::move(cb)),shared_(std::move(shared)){}
    void start()override{}
    void readOne()override{
        if(step_==0){++step_;cb_.state(0);return;}
        if(step_==1){++step_;cb_.challenge(fakeChallenge());cb_.state(1);return;}
        std::unique_lock<std::mutex> lock(shared_->mutex);shared_->cv.wait(lock,[&]{return shared_->closed||shared_->finish;});
        if(shared_->closed)throw std::runtime_error("closed");
        lock.unlock();cb_.state(2);cb_.result(0);
    }
    void ping(const std::vector<uint8_t>&)override{{std::lock_guard<std::mutex> lock(shared_->mutex);++shared_->pings;shared_->cv.notify_all();}cb_.pong();}
    void cancel()override{std::lock_guard<std::mutex> lock(shared_->mutex);shared_->cancelled=true;}
    void stop()noexcept override{std::lock_guard<std::mutex> lock(shared_->mutex);shared_->closed=true;shared_->cv.notify_all();}
};
template<class Predicate>void until(Predicate predicate){
    auto deadline=AuthController::Clock::now()+3s;
    while(!predicate()&&AuthController::Clock::now()<deadline)std::this_thread::sleep_for(1ms);
    assert(predicate());
}
int main(){
    auto shared=std::make_shared<Shared>();
    AuthWorker worker([&](auto cb){return std::make_unique<Fake>(std::move(cb),shared);});worker.start();
    unsigned opened=0;
    until([&]{return worker.controller().view(AuthController::Clock::now()).challenge.has_value();});
    assert(opened==0);
    assert(worker.controller().openBrowser(AuthController::Clock::now(),[&](const std::string& url){assert(url=="https://www.microsoft.com/link");++opened;return true;}));
    {std::unique_lock<std::mutex> lock(shared->mutex);assert(shared->cv.wait_for(lock,2s,[&]{return shared->pings>0;}));shared->finish=true;shared->cv.notify_all();}
    until([&]{return worker.controller().view(AuthController::Clock::now()).result==AuthResult::Success;});
    worker.stop();assert(shared->closed&&worker.error().empty()&&opened==1&&!worker.controller().view(AuthController::Clock::now()).challenge);
    auto cancel=std::make_shared<Shared>();
    AuthWorker second([&](auto cb){return std::make_unique<Fake>(std::move(cb),cancel);});second.start();
    until([&]{return second.controller().view(AuthController::Clock::now()).challenge.has_value();});
    second.cancel();assert(cancel->cancelled&&cancel->closed&&!second.controller().view(AuthController::Clock::now()).challenge);
    std::cout<<"PASS threaded launcher mock authorization, heartbeat, explicit browser and cancellation\n";
}
