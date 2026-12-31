#include "auth_challenge.hpp"
#include <cassert>
#include <iostream>
#include <vector>
static std::vector<std::uint8_t> fixture(const std::string& code, const std::string& uri, std::uint32_t expiry=900) {
    std::vector<std::uint8_t> b;
    auto text=[&](const std::string& s){b.push_back(static_cast<std::uint8_t>(s.size()>>8)); b.push_back(static_cast<std::uint8_t>(s.size())); b.insert(b.end(),s.begin(),s.end());};
    text(code); text(uri);
    for(int shift=24;shift>=0;shift-=8) b.push_back(static_cast<std::uint8_t>(expiry>>shift));
    return b;
}
int main() {
    auto b=fixture("ABCD-EFGH","https://www.microsoft.com/link");
    auto p=mobilegpu::auth::decode_challenge(b);
    assert(p && p->user_code=="ABCD-EFGH" && p->verification_uri=="https://www.microsoft.com/link" && p->expires_in_seconds==900);
    for(std::size_t i=0;i<b.size();++i) assert(!mobilegpu::auth::decode_challenge({b.begin(),b.begin()+i}));
    b.push_back(0); assert(!mobilegpu::auth::decode_challenge(b));
    assert(!mobilegpu::auth::decode_challenge(fixture("A B","https://www.microsoft.com/link")));
    for(auto uri:{"https://www.microsoft.com.evil/link","https://www.microsoft.com/link?code=secret","https://evil@www.microsoft.com/link","https://www.microsoft.com:443/link","http://www.microsoft.com/link"})
        assert(!mobilegpu::auth::decode_challenge(fixture("A",uri)));
    assert(!mobilegpu::auth::decode_challenge(fixture("A","https://www.microsoft.com/link",0)));
    assert(!mobilegpu::auth::decode_challenge(fixture("A","https://www.microsoft.com/link",0xffffffffu)));
    assert(!mobilegpu::auth::decode_challenge(fixture("A","https://www.microsoft.com/link",3601)));
    assert(mobilegpu::auth::decode_challenge(fixture("123","https://microsoft.com/devicelogin")));
    std::cout<<"auth_challenge_test PASS\n";
}
