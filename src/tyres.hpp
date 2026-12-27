#pragma once
// The reference game's tyre grades on the player's car. The reference game gives each grade one
// grip number, its peak friction coefficient x 100; Comfort, Sports and Racing
// tyres in Hard, Medium and Soft share the same tyre curves and differ only in
// that number. Cornering gets the whole figure, braking and drive 95% of it. The
// two Super Soft grades have curves of their own in the reference game, which are not ported,
// and get the whole figure braking and driving too.
// Sources: docs/REFERENCE_BEHAVIOUR.md and docs/TYRE_RESEARCH.md.
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport {
// 0 leaves the car the tyres the title gives it.
// Numbered as the save files name them: the Super Softs came after the others.
inline constexpr int tyre_grades=11;
inline constexpr int sports_super_soft=10,racing_super_soft=11;
struct TyreGrade {const char* name;int level;};
inline constexpr std::array<TyreGrade,tyre_grades+1> tyre_grade_table{{
    {"car's own",0},
    {"Comfort Hard",100},{"Comfort Medium",110},{"Comfort Soft",120},
    {"Sports Hard",130},{"Sports Medium",140},{"Sports Soft",150},
    {"Racing Hard",160},{"Racing Medium",170},{"Racing Soft",180},
    {"Sports Super Soft",155},{"Racing Super Soft",185}}};
// From the hardest to the softest, as the pages step through them.
inline constexpr std::array<int,tyre_grades+1> tyre_order{0,1,2,3,4,5,6,sports_super_soft,7,8,9,racing_super_soft};
inline bool valid_grade(int g) noexcept {return g>=0&&g<=tyre_grades;}
// The longitudinal share of the grip number (the tyre rows' 95 against 100).
inline constexpr float ref_longitudinal=0.95f;
// Peak friction a grade gives cornering.
inline float grade_cornering(int g) noexcept {return float(tyre_grade_table[size_t(g)].level)*0.01f;}
// And braking and driving, as a share of that.
inline float grade_longitudinal_share(int g) noexcept {
    return g==sports_super_soft||g==racing_super_soft?1.f:ref_longitudinal;
}
// The reference game lets the two axles wear different tyres.
struct TyreSetup {
    int front{},rear{};
    bool operator==(const TyreSetup&) const noexcept=default;
};
inline bool any_grade(const TyreSetup& s) noexcept {return s.front||s.rear;}
inline bool valid_tyres(const TyreSetup& s) noexcept {return valid_grade(s.front)&&valid_grade(s.rear);}
// Both axles in one word, so the physics step reads them without a lock.
inline uint32_t pack_tyres(const TyreSetup& s) noexcept {return uint32_t(s.front&255)|(uint32_t(s.rear&255)<<8);}
inline TyreSetup unpack_tyres(uint32_t v) noexcept {return {int(v&255u),int((v>>8)&255u)};}

// The player's tyres as the script thread reads them. A tyre sits inside its
// wheel, so the wheels name them.
inline constexpr int max_tyres=16;
// Where a wheel keeps its tyre (the title's step setup, 0x145191270).
inline constexpr uintptr_t tyre_in_wheel=0xae0;
struct TyreSet {
    uintptr_t image{};
    int count{};
    std::array<uintptr_t,max_tyres> tyre{};
    std::array<bool,max_tyres> front{};
    // The title's own peak friction of each axle, cornering and then braking
    // and drive; 0 when it could not be read.
    float own_front{},own_rear{},long_front{},long_rear{};
    // The title's brake force figure for the car (handling+0xb4), for the
    // status file only. All four brakes together give four times it, in the
    // car's weights (docs/TYRE_RESEARCH.md). 0 when it could not be read.
    float brake_force{};
};

// Saved setups, one per car model: "<model> <front grade> <rear grade>".
using TyreBook=std::map<uint64_t,TyreSetup>;
inline constexpr size_t max_tyre_books=256,max_tyre_file=32768;
inline std::optional<TyreBook> read_tyres(std::string_view text) {
    if(text.size()>max_tyre_file)return {};
    TyreBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-tyres-v1")return {};header=true;continue;}
        if(line.empty())continue;
        uint64_t model{};
        const char* at=line.data();const char* stop=line.data()+line.size();
        const auto m=std::from_chars(at,stop,model,16);
        if(m.ec!=std::errc{}||!model)return {};
        at=m.ptr;int v[2]{};
        for(int& value:v){
            if(at>=stop||*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,value);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        const TyreSetup s{v[0],v[1]};
        if(at!=stop||!valid_tyres(s)||book.size()>=max_tyre_books||!book.emplace(model,s).second)return {};
    }
    if(!header)return {};
    return book;
}
inline std::string write_tyres(const TyreBook& book) {
    std::string out="motorsport-tyres-v1\n";
    for(const auto& [model,s]:book){
        if(!model||!valid_tyres(s))continue;
        char text[32];const auto r=std::to_chars(text,text+sizeof(text),model,16);
        out.append(text,r.ptr);
        for(const int v:{s.front,s.rear}){out+=' ';out+=std::to_string(v);}
        out+='\n';
    }
    return out;
}
}
