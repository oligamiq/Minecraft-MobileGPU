#ifndef MOBILEGPU_AUTH_CHALLENGE_HPP
#define MOBILEGPU_AUTH_CHALLENGE_HPP
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace mobilegpu::auth {
// Proposed payload only. Browser launch/UI must still require a user action.
// Never open arbitrary input or pass URI/code through a command shell.
struct PublicChallenge {
    std::string user_code;
    std::string verification_uri;
    std::uint32_t expires_in_seconds;
};

inline bool allowlisted_uri(const std::string& uri) {
    return uri=="https://www.microsoft.com/link"
        || uri=="https://microsoft.com/devicelogin"
        || uri=="https://www.microsoft.com/devicelogin";
}

inline std::optional<PublicChallenge> decode_challenge(const std::vector<std::uint8_t>& bytes) {
    if(bytes.size()<10 || bytes.size()>8+32+128) return std::nullopt;
    std::size_t offset=0;
    auto text=[&](std::size_t max)->std::optional<std::string> {
        if(bytes.size()-offset<2) return std::nullopt;
        std::size_t n=(static_cast<std::size_t>(bytes[offset])<<8)|bytes[offset+1];
        offset+=2;
        if(n==0 || n>max || bytes.size()-offset<n) return std::nullopt;
        std::string result;
        result.reserve(n);
        for(std::size_t i=0;i<n;++i) {
            auto c=bytes[offset++];
            if(c>127) return std::nullopt;
            result.push_back(static_cast<char>(c));
        }
        return result;
    };
    auto code=text(32);
    if(!code) return std::nullopt;
    for(char c:*code)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'))
            return std::nullopt;
    auto uri=text(128);
    if(!uri || !allowlisted_uri(*uri) || bytes.size()-offset!=4) return std::nullopt;
    std::uint32_t expiry=0;
    for(int i=0;i<4;++i) expiry=(expiry<<8)|bytes[offset++];
    if(expiry==0 || expiry>static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) return std::nullopt;
    return PublicChallenge{*code,*uri,expiry};
}
}
#endif
