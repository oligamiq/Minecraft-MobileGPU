#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace mcpg {
constexpr std::size_t MAX_RECORD=16384, HEADER_SIZE=16, MAX_PAYLOAD=MAX_RECORD-HEADER_SIZE, MAX_FRAME=8*1024*1024;
enum Type : uint8_t {
    HELLO=1, HELLO_ACK=2, KEY=3, REL_MOUSE=4, ABS_MOUSE=5, BUTTON=6, SCROLL=7, TEXT=8,
    RELEASE_ALL=9, PING=10, PONG=11, CAPTURE_MODE=12, VIDEO_CONFIG=32, VIDEO_CHUNK=33,
    AUTH_REQUEST=0x30, AUTH_CHALLENGE=0x31, AUTH_STATE=0x32, AUTH_RESULT=0x33, AUTH_CANCEL=0x34, AUTH_CODE=0x35
};
struct Record {Type type; uint32_t seq; std::vector<uint8_t> payload;};
inline void require(bool valid,const char* reason){if(!valid)throw std::invalid_argument(reason);}
inline uint16_t u16(const uint8_t* p){return uint16_t((uint16_t(p[0])<<8)|p[1]);}
inline uint32_t u32(const uint8_t* p){return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
inline uint64_t u64(const uint8_t* p){return (uint64_t(u32(p))<<32)|u32(p+4);}
inline void put32(std::vector<uint8_t>& result,uint32_t x){
    for(int shift=24;shift>=0;shift-=8)result.push_back(uint8_t(x>>shift));
}
inline bool known(Type t){return (t>=HELLO&&t<=CAPTURE_MODE)||t==VIDEO_CONFIG||t==VIDEO_CHUNK||(t>=AUTH_REQUEST&&t<=AUTH_CODE);}
inline void validateText(const std::vector<uint8_t>& p){
    for(std::size_t i=0;i<p.size();){
        uint32_t c=p[i++],minimum=0;int remaining=0;
        if(c<0x80){}
        else if(c>=0xc2&&c<=0xdf){c&=0x1f;remaining=1;minimum=0x80;}
        else if(c>=0xe0&&c<=0xef){c&=0x0f;remaining=2;minimum=0x800;}
        else if(c>=0xf0&&c<=0xf4){c&=7;remaining=3;minimum=0x10000;}
        else throw std::invalid_argument("UTF-8 lead");
        require(static_cast<std::size_t>(remaining)<=p.size()-i,"UTF-8 truncation");
        while(remaining--){uint8_t x=p[i++];require((x&0xc0)==0x80,"UTF-8 continuation");c=(c<<6)|(x&0x3f);}
        require(c>=minimum&&c<=0x10ffff&&!(c>=0xd800&&c<=0xdfff),"UTF-8 codepoint");
        require(c=='\t'||c=='\n'||(c>=32&&!(c>=127&&c<=159)),"text control");
    }
}
/** Public device authorization challenge only; never contains device_code or tokens. */
struct AuthChallenge {
    std::string userCode,verificationUri;
    uint32_t expiresInSeconds;
};
inline bool authVerificationUri(const std::string& s){
    return s=="https://www.microsoft.com/link"||s=="https://microsoft.com/devicelogin"||
           s=="https://www.microsoft.com/devicelogin";
}
inline void validateAuthChallenge(const AuthChallenge& c){
    require(!c.userCode.empty()&&c.userCode.size()<=32&&authVerificationUri(c.verificationUri)&&
            c.expiresInSeconds>=1&&c.expiresInSeconds<=3600,"auth challenge fields");
    for(char ch:c.userCode)require((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||
        (ch>='0'&&ch<='9')||ch=='-',"auth challenge code");
}
inline AuthChallenge decodeAuthChallenge(const std::vector<uint8_t>& p){
    require(p.size()>=10&&p.size()<=8+32+128,"auth challenge length");
    std::size_t off=0;
    auto text=[&](std::size_t max){
        require(p.size()-off>=2,"auth challenge text length");
        std::size_t n=u16(p.data()+off);off+=2;
        require(n>=1&&n<=max&&p.size()-off>=n,"auth challenge text length");
        std::string s;
        s.reserve(n);
        for(std::size_t i=0;i<n;++i){uint8_t x=p[off++];require(x<=127,"auth challenge ASCII");s.push_back(char(x));}
        return s;
    };
    auto code=text(32),uri=text(128);
    require(p.size()-off==4,"auth challenge trailing/expiry");
    AuthChallenge c{std::move(code),std::move(uri),u32(p.data()+off)};
    validateAuthChallenge(c);return c;
}
inline std::vector<uint8_t> encodeAuthChallenge(const AuthChallenge& c){
    validateAuthChallenge(c);
    std::vector<uint8_t> out;
    auto text=[&](const std::string& s){
        out.push_back(uint8_t(s.size()>>8));out.push_back(uint8_t(s.size()));
        out.insert(out.end(),s.begin(),s.end());
    };
    text(c.userCode);text(c.verificationUri);put32(out,c.expiresInSeconds);
    return out;
}
inline void validate(Type type,const std::vector<uint8_t>& p){
    auto n=p.size();const auto* b=p.data();
    require(n<=MAX_PAYLOAD&&known(type),"type/length");
    switch(type){
        case HELLO:case HELLO_ACK:case PING:case PONG:case REL_MOUSE:case SCROLL:
            require(n==8,"fixed length");break;
        case KEY:
            require(n==8,"key length");
            require(u16(b)>=32&&u16(b)<=348&&(u16(b+2)<=511||u16(b+2)==65535)&&b[4]<=2&&b[5]<=63&&u16(b+6)==0,"key fields");break;
        case ABS_MOUSE:
            require(n==8&&u32(b)<=65535&&u32(b+4)<=65535,"absolute coordinates");break;
        case BUTTON:
            require(n==4&&b[0]<=7&&b[1]<=1&&b[2]<=63&&b[3]==0,"button fields");break;
        case TEXT:
            require(n>=1&&n<=1024,"text length");validateText(p);break;
        case RELEASE_ALL:require(n==0,"release length");break;
        case AUTH_REQUEST:case AUTH_CANCEL:require(n==0,"auth empty payload");break;
        case AUTH_CHALLENGE:static_cast<void>(decodeAuthChallenge(p));break;
        case AUTH_STATE:require(n==1&&b[0]<=2,"auth state");break;
        case AUTH_RESULT:require(n==1&&b[0]<=4,"auth result");break;
        case AUTH_CODE:
            require(n>=1&&n<=2048,"auth code length");
            for(auto c:p)require(c>=0x21&&c<=0x7e&&c!='&'&&c!='#',"auth code character");
            break;
        case CAPTURE_MODE:require(n==1&&b[0]<=1,"capture mode");break;
        case VIDEO_CONFIG:
            require(n>=8&&(b[0]==1||b[0]==2)&&b[1]==0,"codec/config");
            require(u16(b+2)>=1&&u16(b+2)<=4096&&u16(b+4)>=1&&u16(b+4)<=4096&&u16(b+6)>=1&&u16(b+6)<=240,"video geometry");break;
        case VIDEO_CHUNK:{
            require(n>=25,"chunk length");
            uint32_t total=u32(b+4),offset=u32(b+8),flags=u32(b+20);
            uint64_t end=uint64_t(offset)+n-24;
            require(total>=1&&total<=MAX_FRAME&&offset<total&&end<=total&&(u64(b+12)>>63)==0&&flags<=3&&(((flags&2)!=0)==(end==total)),"chunk geometry");break;
        }
        default:throw std::invalid_argument("unknown type");
    }
}
inline std::vector<uint8_t> encode(Type type,uint32_t seq,const std::vector<uint8_t>& p){
    validate(type,p);
    std::vector<uint8_t> result{0x4d,0x43,0x50,0x47,1,uint8_t(type),0,0};
    result.reserve(16+p.size());put32(result,uint32_t(p.size()));put32(result,seq);
    result.insert(result.end(),p.begin(),p.end());return result;
}
inline Record decode(const uint8_t* b,std::size_t n){
    require(n>=16&&n<=MAX_RECORD&&b!=nullptr,"record size");
    require(u32(b)==0x4d435047&&b[4]==1,"magic/version");
    Type type=static_cast<Type>(b[5]);
    require(known(type)&&u16(b+6)==0,"type/flags");
    uint32_t length=u32(b+8);
    require(length<=MAX_PAYLOAD&&length==n-16,"payload length");
    Record r{type,u32(b+12),std::vector<uint8_t>(b+16,b+n)};validate(type,r.payload);return r;
}
inline Record decode(const std::vector<uint8_t>& b){return decode(b.data(),b.size());}
/** Independent directions, no wrap. Close on exception. */
class Sequence {
    uint64_t next_=0;
public:
    uint32_t next(){require(next_<=0xffffffffULL,"sequence exhausted");return uint32_t(next_++);}
    void accept(uint32_t seq){require(next_<=0xffffffffULL&&seq==next_,"sequence mismatch/exhausted");++next_;}
};
/** Local releases, not USB sends. Caller handles RELEASE_ALL via releaseAll(). */
class InputState {
    std::map<uint16_t,uint16_t> keys_;
    std::set<uint8_t> buttons_;
public:
    void accept(const Record& r){
        validate(r.type,r.payload);const auto* b=r.payload.data();
        if(r.type==KEY){auto key=u16(b);if(b[4]==0)keys_.erase(key);else keys_[key]=u16(b+2);}
        else if(r.type==BUTTON){if(b[1]==0)buttons_.erase(b[0]);else buttons_.insert(b[0]);}
    }
    std::vector<Record> releaseAll(){
        std::vector<Record> releases;
        for(const auto& k:keys_)releases.push_back({KEY,0,{uint8_t(k.first>>8),uint8_t(k.first),uint8_t(k.second>>8),uint8_t(k.second),0,0,0,0}});
        for(auto button:buttons_)releases.push_back({BUTTON,0,{button,0,0,0}});
        keys_.clear();buttons_.clear();return releases;
    }
};
struct VideoFrame {uint32_t frameId;uint64_t ptsUs;bool key;std::vector<uint8_t> data;};
/** One bounded frame, contiguous chunks with stable metadata. */
class VideoAssembler {
    std::optional<VideoFrame> frame_;
    uint32_t total_=0;
public:
    void reset(){frame_.reset();total_=0;}
    std::optional<VideoFrame> accept(const Record& r){
        try{
            require(r.type==VIDEO_CHUNK,"not video chunk");validate(r.type,r.payload);
            const auto* b=r.payload.data();uint32_t id=u32(b),total=u32(b+4),off=u32(b+8),flags=u32(b+20);
            uint64_t pts=u64(b+12);bool key=(flags&1)!=0;
            if(!frame_){require(off==0,"first chunk offset");total_=total;frame_=VideoFrame{id,pts,key,{}};frame_->data.reserve(total);}
            require(frame_->frameId==id&&frame_->ptsUs==pts&&frame_->key==key&&total_==total&&frame_->data.size()==off,"chunk continuity");
            frame_->data.insert(frame_->data.end(),r.payload.begin()+24,r.payload.end());
            if((flags&2)==0)return std::nullopt;
            auto done=std::move(frame_);reset();return done;
        }catch(const std::invalid_argument&){reset();throw;}
    }
};
} // namespace mcpg
