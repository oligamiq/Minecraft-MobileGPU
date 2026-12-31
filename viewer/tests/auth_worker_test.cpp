#include "auth_worker.hpp"
#include <cassert>
#include <iostream>
using namespace mcpg::viewer;
using namespace std::chrono_literals;
struct Shared {std::mutex mutex;std::condition_variable cv;bool finish=false,closed=false,cancelled=false;unsigned pings=0;};
class Fake final:public ViewerAuthLink {
    ViewerAuthCallbacks cb_;std::shared_ptr<Shared> shared_;int step_=0;
public:
    Fake(ViewerAuthCallbacks cb,std::shared_ptr<Shared> shared):cb_(std::move(cb)),shared_(std::move(shared)){}
    void start()override{}
    void readOne()override{
        if(step_==0){++step_;cb_.state(1);return;}
        std::unique_lock<std::mutex> lock(shared_->mutex);shared_->cv.wait(lock,[&]{return shared_->closed||shared_->finish;});
        if(shared_->closed)throw std::runtime_error("closed");
        lock.unlock();cb_.state(2);cb_.result(0);
    }
    void ping(const std::vector<uint8_t>&)override{{std::lock_guard<std::mutex> lock(shared_->mutex);++shared_->pings;shared_->cv.notify_all();}cb_.pong();}
    void sendCode(const std::string& c)override{std::lock_guard<std::mutex> lock(shared_->mutex);assert(c=="fake-code");}
    void cancel()override{std::lock_guard<std::mutex> lock(shared_->mutex);shared_->cancelled=true;}
    void stop()noexcept override{std::lock_guard<std::mutex> lock(shared_->mutex);shared_->closed=true;shared_->cv.notify_all();}
};
template<class Predicate>void until(Predicate predicate){
    auto deadline=std::chrono::steady_clock::now()+3s;
    while(!predicate()&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(1ms);
    assert(predicate());
}
int main(){
    auto view=[](AuthWorker& w){return w.controller().view();};
    auto shared=std::make_shared<Shared>();
    AuthWorker worker([&](auto cb){return std::make_unique<Fake>(std::move(cb),shared);});worker.start();
    until([&]{return view(worker).state==AuthState::AwaitingBrowser;});
    assert(worker.submit("fake-code")&&!worker.submit("fake-code"));
    {std::unique_lock<std::mutex> lock(shared->mutex);assert(shared->cv.wait_for(lock,2s,[&]{return shared->pings>0;}));shared->finish=true;shared->cv.notify_all();}
    until([&]{return view(worker).result==AuthResult::Success;});
    worker.stop();assert(shared->closed&&worker.error().empty());
    auto cancel=std::make_shared<Shared>();
    AuthWorker second([&](auto cb){return std::make_unique<Fake>(std::move(cb),cancel);});second.start();
    until([&]{return view(second).state==AuthState::AwaitingBrowser;});
    second.cancel();assert(cancel->cancelled&&cancel->closed);
    std::cout<<"PASS threaded launcher mock sign-in, single code submission, heartbeat and cancellation\n";
}
