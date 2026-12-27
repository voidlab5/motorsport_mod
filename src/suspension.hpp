#pragma once
// The reference game's suspension tuning on the player's car, per axle: ride
// height, spring rate, the dampers on compression and extension, the anti-roll
// bar, camber, toe, and the most the wheels steer. The reference game gives every car its own
// figures in absolute units; the title's cars are not the reference's, so each setting
// here changes the car's own figure by as much as the reference's changes the reference's.
// Many of the title's cars have no anti-roll bar at all, which no reference car is
// without: on those a level gives the car the reference's bar at that level.
// The reference game sells three kits, each opening more of these; the two smaller ones also
// stand the car on the reference's own change from its standard suspension, read from the
// player's the reference game (tools/ref_parts.py, ref-suspension.txt).
// Sources: docs/SUSPENSION_RESEARCH.md.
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
inline constexpr int height_max=50,height_step=5;
inline constexpr int spring_min=50,spring_max=200,spring_step=5;
inline constexpr int damper_levels=10,roll_levels=7;
// Camber in steps of the title's own camber parts, 0 the car's own, ten each
// way. Negative leans the wheels' tops in, as on a real car; the parts' angle
// runs the other way, so a step is -0.03 of it.
inline constexpr int camber_max=10;
inline constexpr float camber_step_angle=-0.03f;
// Toe in hundredths of a degree on top of the car's own, the reference's -1.00 to +1.00;
// positive is toe-in.
inline constexpr int toe_max=100,toe_step=5;
// How much further or less far the front wheels turn than the car's own, in
// degrees.
inline constexpr int lock_max=10;
// The settings that leave the car's own figure. Anti-roll 0 is the car's own,
// bar or none; on a car with a bar, level 4 is the same as its own.
inline constexpr int damper_own=5,roll_own=0,roll_neutral=4;

// The figures of the reference's fully adjustable suspension (the same in all but a
// handful of the 1084 cars that have it): lowest and highest level. Dampers
// are a force at 0.3 m/s and at 0.7 m/s, front then rear.
struct Span {int low,high;};
inline constexpr std::array<std::array<Span,2>,2> ref_compression{{{{{34,44},{66,96}}},{{{30,42},{56,89}}}}};
inline constexpr std::array<std::array<Span,2>,2> ref_extension{{{{{54,72},{104,150}}},{{{50,63},{100,137}}}}};
inline constexpr std::array<Span,2> ref_roll{{{80,250},{60,200}}};
// The reference's figure at a level (0x53af08), in whole numbers as it takes them.
inline constexpr int ref_level(Span s,int level,int levels) noexcept {
    return levels>1?s.low+(s.high-s.low)*(level-1)/(levels-1):s.low;
}
// How much a damper level changes the car's own damping: the reference's change from
// the neutral level, the mean of its two speeds.
inline float damper_factor(bool front,bool compression,int level) noexcept {
    if(level<1||level>damper_levels)return 1.f;
    const auto& speeds=(compression?ref_compression:ref_extension)[front?0:1];
    float sum=0.f;
    for(const auto span:speeds)sum+=float(ref_level(span,level,damper_levels))/float(ref_level(span,damper_own,damper_levels));
    return sum*0.5f;
}
inline float roll_factor(bool front,int level) noexcept {
    if(level<1||level>roll_levels)return 1.f;
    const auto span=ref_roll[front?0:1];
    return float(ref_level(span,level,roll_levels))/float(ref_level(span,roll_neutral,roll_levels));
}
// Reference turns a bar's figure into newtons per metre by times 10 times 9.8
// (0x54df00).
inline constexpr float ref_bar_newton_per_m=98.f;
// What the title's anti-roll call is given. It moves `stiffness` times the
// difference of an axle's two strut forces from one strut to the other, so on
// a spring of `spring_n_per_m` a bar of K newtons per metre is K over that.
// A car with a bar of its own has it scaled; one without is given the reference's.
// That the reference game puts its figure on both wheels, as the title does, is assumed.
inline float tuned_roll(float own,float spring_n_per_m,bool front,int level) noexcept {
    if(level<1||level>roll_levels)return own;
    if(own>0.f)return own*roll_factor(front,level);
    if(!(spring_n_per_m>1000.f))return own;
    const float figure=float(ref_level(ref_roll[front?0:1],level,roll_levels));
    return figure*ref_bar_newton_per_m/spring_n_per_m;
}

struct AxleSuspension {
    // Millimetres above the car's own ride height, and the spring rate as a
    // share of the car's own in percent.
    int height{},spring{100};
    int compression{damper_own},extension{damper_own},roll{roll_own};
    // Not the physics step's: a part of the title's (native_pairs.hpp).
    int camber{};
    // Not the physics step's: written into the wheels (alignment.hpp).
    int toe{};
    // The damping in percent on top of the levels, which a kit sets; the
    // player's settings leave it at 100.
    int damp_compression{100},damp_extension{100};
    bool operator==(const AxleSuspension&) const noexcept=default;
};
inline constexpr int damp_min=25,damp_max=200;
inline bool valid_axle(const AxleSuspension& a) noexcept {
    return a.height>=-height_max&&a.height<=height_max&&a.spring>=spring_min&&a.spring<=spring_max&&
        a.compression>=1&&a.compression<=damper_levels&&a.extension>=1&&a.extension<=damper_levels&&
        a.roll>=0&&a.roll<=roll_levels&&a.camber>=-camber_max&&a.camber<=camber_max&&a.toe>=-toe_max&&a.toe<=toe_max&&
        a.damp_compression>=damp_min&&a.damp_compression<=damp_max&&a.damp_extension>=damp_min&&a.damp_extension<=damp_max;
}
struct SuspensionSetup {
    bool custom{};
    AxleSuspension front,rear;
    // Degrees more or less than the car's own steering at the front.
    int lock{};
    bool operator==(const SuspensionSetup&) const noexcept=default;
};
inline bool valid_suspension(const SuspensionSetup& s) noexcept {
    return valid_axle(s.front)&&valid_axle(s.rear)&&s.lock>=-lock_max&&s.lock<=lock_max;
}
// What the physics step reads of one axle in one word, so it needs no lock.
inline uint64_t pack_strut_axle(const AxleSuspension& a) noexcept {
    return uint64_t(uint8_t(a.height+128))|(uint64_t(uint8_t(a.spring))<<8)|(uint64_t(a.compression&15)<<16)|
        (uint64_t(a.extension&15)<<20)|(uint64_t(a.roll&15)<<24)|(uint64_t(uint8_t(a.damp_compression))<<32)|
        (uint64_t(uint8_t(a.damp_extension))<<40);
}
inline AxleSuspension unpack_strut_axle(uint64_t v) noexcept {
    return {int(v&255u)-128,int((v>>8)&255u),int((v>>16)&15u),int((v>>20)&15u),int((v>>24)&15u),0,0,
            int((v>>32)&255u),int((v>>40)&255u)};
}

// The settings of one axle, in the order the page lists them.
inline constexpr int suspension_fields=7;
// The first five are saved in a row; camber and toe, added later, after them.
inline constexpr int saved_fields=5;
inline constexpr int height_field=0,spring_field=1,compression_field=2,extension_field=3,roll_field=4,camber_field=5,toe_field=6;
inline int& field(AxleSuspension& a,int i) noexcept {
    switch(i){case 0:return a.height;case 1:return a.spring;case 2:return a.compression;case 3:return a.extension;case 4:return a.roll;case 5:return a.camber;default:return a.toe;}
}
inline int field(const AxleSuspension& a,int i) noexcept {return field(const_cast<AxleSuspension&>(a),i);}
struct FieldRange {int low,high,step,own;};
inline constexpr std::array<FieldRange,suspension_fields> field_ranges{{
    {-height_max,height_max,height_step,0},{spring_min,spring_max,spring_step,100},
    {1,damper_levels,1,damper_own},{1,damper_levels,1,damper_own},{0,roll_levels,1,roll_own},
    {-camber_max,camber_max,1,0},{-toe_max,toe_max,toe_step,0}}};

// The reference's three kits, in its shop's order.
enum class SuspensionKind : int { none, sports, height, full };
struct SuspensionKit {
    SuspensionKind kind{};
    // The kit's own suspension on the car: millimetres, and the spring rate and
    // damping in percent of the car's own, front then rear.
    int height{};
    std::array<int,2> spring{100,100},compression{100,100},extension{100,100};
    // How far the height-adjustable kit's settings go: millimetres and percent
    // from the kit's, its first and third damper level in percent of its
    // second, and its camber steps.
    int height_low{},height_high{},spring_low{100},spring_high{100};
    int damper_low{100},damper_high{100},camber{};
    bool operator==(const SuspensionKit&) const noexcept=default;
};
inline constexpr SuspensionKit full_kit() noexcept {SuspensionKit k{};k.kind=SuspensionKind::full;return k;}
// The height-adjustable kit's three damper levels are kept as 4, 5 and 6, so
// that 5 is the kit's own, as on the full kit it is the car's.
inline constexpr int kit_level_low=4,kit_level_high=6;
// Whether a kit opens a setting of the page: the sports kit none of them.
inline constexpr bool kit_opens(SuspensionKind kind,int i) noexcept {
    if(kind==SuspensionKind::full)return i>=0&&i<suspension_fields;
    if(kind==SuspensionKind::height)return i==height_field||i==spring_field||i==compression_field||i==extension_field||i==camber_field;
    return false;
}
inline FieldRange kit_range(const SuspensionKit& kit,int i) noexcept {
    if(!kit_opens(kit.kind,i))return {field_ranges[size_t(i)].own,field_ranges[size_t(i)].own,field_ranges[size_t(i)].step,field_ranges[size_t(i)].own};
    if(kit.kind==SuspensionKind::full)return field_ranges[size_t(i)];
    FieldRange r=field_ranges[size_t(i)];
    switch(i){
    case height_field:r.low=kit.height_low;r.high=kit.height_high;break;
    case spring_field:r.low=kit.spring_low;r.high=kit.spring_high;break;
    case compression_field: case extension_field:r.low=kit_level_low;r.high=kit_level_high;break;
    case camber_field:r.low=-kit.camber;r.high=kit.camber;break;
    default:break;
    }
    return r;
}
// What a sheet's settings are on a kit: what it does not open is the car's own,
// what is past its range the nearest it has.
inline SuspensionSetup on_kit(const SuspensionKit& kit,const SuspensionSetup& sheet) noexcept {
    if(!sheet.custom||kit.kind==SuspensionKind::none)return {};
    if(kit.kind==SuspensionKind::full)return sheet;
    SuspensionSetup out{};
    for(int axle=0;axle<2;++axle){
        const AxleSuspension& from=axle?sheet.rear:sheet.front;
        AxleSuspension& to=axle?out.rear:out.front;
        for(int i=0;i<suspension_fields;++i){
            const auto r=kit_range(kit,i);
            field(to,i)=std::clamp(field(from,i),r.low,r.high);
        }
    }
    out.custom=!(out.front==AxleSuspension{}&&out.rear==AxleSuspension{});
    return out;
}
// What a page's change makes of the sheet: a setting the kit does not open, or
// one left at the nearest the kit has, keeps what the sheet had, so it comes
// back with a larger kit.
inline SuspensionSetup merge_suspension(const SuspensionKit& kit,const SuspensionSetup& sheet,const SuspensionSetup& changed) noexcept {
    if(!changed.custom)return {};
    if(kit.kind==SuspensionKind::full)return changed;
    const SuspensionSetup shown=on_kit(kit,sheet);
    SuspensionSetup out=sheet;out.custom=true;
    for(int axle=0;axle<2;++axle){
        const AxleSuspension& now=axle?changed.rear:changed.front;
        const AxleSuspension& was=axle?shown.rear:shown.front;
        AxleSuspension& to=axle?out.rear:out.front;
        for(int i=0;i<suspension_fields;++i)
            if(kit_opens(kit.kind,i)&&field(now,i)!=field(was,i))field(to,i)=field(now,i);
    }
    return out;
}
// What the car is to drive with: the kit's suspension with the settings on it.
inline SuspensionSetup effective_suspension(const SuspensionKit& kit,const SuspensionSetup& sheet) noexcept {
    if(kit.kind==SuspensionKind::none)return {};
    const SuspensionSetup set=on_kit(kit,sheet);
    if(kit.kind==SuspensionKind::full)return set;
    SuspensionSetup out{};
    for(int axle=0;axle<2;++axle){
        const AxleSuspension& s=axle?set.rear:set.front;
        AxleSuspension& a=axle?out.rear:out.front;
        const size_t at=size_t(axle);
        a.height=std::clamp(kit.height+s.height,-height_max,height_max);
        a.spring=std::clamp((kit.spring[at]*s.spring+50)/100,spring_min,spring_max);
        const auto level=[&kit](int value){return value<damper_own?kit.damper_low:value>damper_own?kit.damper_high:100;};
        a.damp_compression=std::clamp((kit.compression[at]*level(s.compression)+50)/100,damp_min,damp_max);
        a.damp_extension=std::clamp((kit.extension[at]*level(s.extension)+50)/100,damp_min,damp_max);
        a.camber=s.camber;
    }
    out.custom=!(out.front==AxleSuspension{}&&out.rear==AxleSuspension{});
    return out;
}

// The two kits' figures: "<sports or height> <height mm> <spring front, rear>
// <compression front, rear> <extension front, rear> <height low, high>
// <spring low, high> <damper level 1, 3> <camber steps>", percent where not
// said, after the header; lines starting with # are remarks.
using SuspensionKitTable=std::map<std::string,SuspensionKit,std::less<>>;
inline constexpr size_t max_kit_file=4096;
inline std::optional<SuspensionKitTable> read_suspension_kits(std::string_view text) {
    if(text.size()>max_kit_file)return {};
    SuspensionKitTable table;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-ref-suspension-v1")return {};header=true;continue;}
        if(line.empty()||line.front()=='#')continue;
        const auto space=line.find(' ');
        if(space==std::string_view::npos||!space)return {};
        const std::string name(line.substr(0,space));
        const char* at=line.data()+space;const char* stop=line.data()+line.size();
        std::array<int,14> v{};size_t n=0;
        for(;at<stop&&n<v.size();++n){
            if(*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,v[n]);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        if(at!=stop||n!=v.size())return {};
        SuspensionKit kit{};
        kit.kind=name=="sports"?SuspensionKind::sports:name=="height"?SuspensionKind::height:SuspensionKind::none;
        kit.height=v[0];kit.spring={v[1],v[2]};kit.compression={v[3],v[4]};kit.extension={v[5],v[6]};
        kit.height_low=v[7];kit.height_high=v[8];kit.spring_low=v[9];kit.spring_high=v[10];
        kit.damper_low=v[11];kit.damper_high=v[12];kit.camber=v[13];
        const auto share=[](int p){return p>=50&&p<=250;};
        if(kit.kind==SuspensionKind::none||kit.height<-height_max||kit.height>height_max||
           !share(kit.spring[0])||!share(kit.spring[1])||!share(kit.compression[0])||!share(kit.compression[1])||
           !share(kit.extension[0])||!share(kit.extension[1])||kit.height_low<-height_max||kit.height_low>0||
           kit.height_high<0||kit.height_high>height_max||kit.spring_low<spring_min||kit.spring_low>100||
           kit.spring_high<100||kit.spring_high>spring_max||!share(kit.damper_low)||!share(kit.damper_high)||
           kit.camber<0||kit.camber>camber_max||!table.emplace(name,kit).second)return {};
    }
    if(!header)return {};
    return table;
}

// Saved setups, one per car model: "<model>" then the five front and the five
// rear figures, then "c <front> <rear>" where a camber is set, "t <front>
// <rear>" for a toe and "l <degrees>" for the steering. A model that is not
// listed keeps the title's suspension.
using SuspensionBook=std::map<uint64_t,SuspensionSetup>;
inline constexpr size_t max_suspension_books=256,max_suspension_file=32768;
inline std::optional<SuspensionBook> read_suspension(std::string_view text) {
    if(text.size()>max_suspension_file)return {};
    SuspensionBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-suspension-v1")return {};header=true;continue;}
        if(line.empty())continue;
        uint64_t model{};
        const char* at=line.data();const char* stop=line.data()+line.size();
        const auto m=std::from_chars(at,stop,model,16);
        if(m.ec!=std::errc{}||!model)return {};
        at=m.ptr;SuspensionSetup s{};s.custom=true;
        const auto number=[&at,stop](int& value){
            if(at>=stop||*at!=' ')return false;
            const auto r=std::from_chars(at+1,stop,value);
            at=r.ptr;return r.ec==std::errc{};
        };
        const auto marked=[&at,stop](char mark){
            if(stop-at<2||at[0]!=' '||at[1]!=mark)return false;
            at+=2;return true;
        };
        for(int i=0;i<saved_fields*2;++i)
            if(!number(field(i<saved_fields?s.front:s.rear,i%saved_fields)))return {};
        if(marked('c')&&(!number(s.front.camber)||!number(s.rear.camber)))return {};
        if(marked('t')&&(!number(s.front.toe)||!number(s.rear.toe)))return {};
        if(marked('l')&&!number(s.lock))return {};
        if(at!=stop||!valid_suspension(s)||book.size()>=max_suspension_books||!book.emplace(model,s).second)return {};
    }
    if(!header)return {};
    return book;
}
// Only the player's settings are written: the kit's damping is not a setting.
inline std::string write_suspension(const SuspensionBook& book) {
    std::string out="motorsport-suspension-v1\n";
    for(const auto& [model,s]:book){
        if(!model||!s.custom||!valid_suspension(s))continue;
        char text[32];const auto r=std::to_chars(text,text+sizeof(text),model,16);
        out.append(text,r.ptr);
        for(const auto* axle:{&s.front,&s.rear})
            for(int i=0;i<saved_fields;++i){out+=' ';out+=std::to_string(field(*axle,i));}
        if(s.front.camber||s.rear.camber)
            out+=" c "+std::to_string(s.front.camber)+' '+std::to_string(s.rear.camber);
        if(s.front.toe||s.rear.toe)out+=" t "+std::to_string(s.front.toe)+' '+std::to_string(s.rear.toe);
        if(s.lock)out+=" l "+std::to_string(s.lock);
        out+='\n';
    }
    return out;
}
}
