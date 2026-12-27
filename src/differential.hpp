#pragma once
// The reference game's three limited-slip settings, applied to the title's own
// differential: the title works out how much torque one axle's differential may
// move between its wheels, and for the player's car that limit is replaced by
// The reference's. Sources: docs/REFERENCE_BEHAVIOUR.md and docs/DIFFERENTIAL_RESEARCH.md.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport {
inline constexpr int diff_max=60;
// Initial torque in kgf·m, the two sensitivities in percent, as the reference game has them.
struct AxleSetup {
    // Off: the car keeps its own differential.
    bool custom{};
    int initial{10},accel{40},brake{20};
    bool operator==(const AxleSetup&) const noexcept=default;
};
struct DiffSetup {
    AxleSetup front,rear;
    bool operator==(const DiffSetup&) const noexcept=default;
};
inline bool any_custom(const DiffSetup& s) noexcept {return s.front.custom||s.rear.custom;}
inline bool valid_axle(const AxleSetup& a) noexcept {
    const auto ok=[](int v){return v>=0&&v<=diff_max;};
    return ok(a.initial)&&ok(a.accel)&&ok(a.brake);
}
// Reference turns its stored kgf·m into N·m with 9.8.
inline constexpr float ref_kgfm=9.8f;
// The most torque the differential may move from the faster wheel to the
// slower one. `drive` is what reaches the axle from the gearbox: positive while
// the engine drives, negative on engine braking. The larger of the two terms,
// not their sum.
inline float ref_lock_limit(const AxleSetup& a,float drive) noexcept {
    const float sensitivity=float(drive>0.f?a.accel:a.brake)*0.01f;
    return std::max(float(a.initial)*ref_kgfm,sensitivity*std::abs(drive));
}
// Both axles in one word, so the physics step reads them without a lock.
inline uint32_t pack_axle(const AxleSetup& a) noexcept {
    return uint32_t(a.custom)|(uint32_t(a.initial&127)<<1)|(uint32_t(a.accel&127)<<8)|(uint32_t(a.brake&127)<<15);
}
inline AxleSetup unpack_axle(uint32_t v) noexcept {
    return {(v&1u)!=0,int((v>>1)&127u),int((v>>8)&127u),int((v>>15)&127u)};
}
inline uint64_t pack_setup(const DiffSetup& s) noexcept {return uint64_t(pack_axle(s.front))|(uint64_t(pack_axle(s.rear))<<32);}
inline DiffSetup unpack_setup(uint64_t v) noexcept {return {unpack_axle(uint32_t(v)),unpack_axle(uint32_t(v>>32))};}

// Saved setups, one per car model:
// "<model> <front on> <initial> <accel> <brake> <rear on> <initial> <accel> <brake>".
using DiffBook=std::map<uint64_t,DiffSetup>;
inline constexpr size_t max_diff_books=256,max_diff_file=32768;
inline std::optional<DiffBook> read_diffs(std::string_view text) {
    if(text.size()>max_diff_file)return {};
    DiffBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-diff-v1")return {};header=true;continue;}
        if(line.empty())continue;
        uint64_t model{};
        const char* at=line.data();const char* stop=line.data()+line.size();
        const auto m=std::from_chars(at,stop,model,16);
        if(m.ec!=std::errc{}||!model)return {};
        at=m.ptr;int v[8]{};
        for(int& value:v){
            if(at>=stop||*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,value);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        if(at!=stop||v[0]<0||v[0]>1||v[4]<0||v[4]>1)return {};
        const DiffSetup s{{v[0]==1,v[1],v[2],v[3]},{v[4]==1,v[5],v[6],v[7]}};
        if(!valid_axle(s.front)||!valid_axle(s.rear)||book.size()>=max_diff_books||!book.emplace(model,s).second)return {};
    }
    if(!header)return {};
    return book;
}
inline std::string write_diffs(const DiffBook& book) {
    std::string out="motorsport-diff-v1\n";
    for(const auto& [model,s]:book){
        if(!model||!valid_axle(s.front)||!valid_axle(s.rear))continue;
        char text[32];const auto r=std::to_chars(text,text+sizeof(text),model,16);
        out.append(text,r.ptr);
        for(const auto* a:{&s.front,&s.rear})
            for(const int v:{int(a->custom),a->initial,a->accel,a->brake}){out+=' ';out+=std::to_string(v);}
        out+='\n';
    }
    return out;
}
}
