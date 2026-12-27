#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <string>

namespace motorsport {
inline constexpr std::array<float,3> preset_deltas{-5.f,-10.f,-20.f};
inline constexpr size_t max_presets=256;
using Presets=std::map<uint64_t,float>;
inline bool valid_delta(float delta) noexcept {
    for(auto allowed:preset_deltas)if(delta==allowed)return true;
    return false;
}
// Bounded original data format: model hash and raw delta only.
inline std::optional<Presets> read_presets(std::istream& in) {
    std::string line;
    if(!std::getline(in,line)||line!="motorsport-presets-v1")return {};
    Presets result;
    while(std::getline(in,line)){
        const auto sep=line.find(' ');
        if(line.size()>32||sep==std::string::npos||sep==0||sep>16||result.size()>=max_presets)return {};
        uint64_t model{};float delta{};
        const auto m=std::from_chars(line.data(),line.data()+sep,model,16);
        const auto d=std::from_chars(line.data()+sep+1,line.data()+line.size(),delta);
        if(m.ec!=std::errc{}||m.ptr!=line.data()+sep||!model||
           d.ec!=std::errc{}||d.ptr!=line.data()+line.size()||!valid_delta(delta)||
           !result.emplace(model,delta).second)return {};
    }
    if(!in.eof()||in.bad())return {};
    return result;
}
inline bool write_presets(std::ostream& out,const Presets& data) {
    if(data.size()>max_presets)return false;
    for(const auto& [model,delta]:data)if(!model||!valid_delta(delta))return false;
    out<<"motorsport-presets-v1\n";
    for(const auto& [model,delta]:data)out<<std::hex<<model<<std::dec<<' '<<static_cast<int>(delta)<<'\n';
    return bool(out);
}
}
