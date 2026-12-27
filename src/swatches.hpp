#pragma once
// The title's paint swatches: a flat colour with a picture of its finish
// blended over it, by the rules of its SwatchPreset shader (docs/SHOP_CODE.md,
// Swatches). Our menu can only tint pictures, so tools/shop_swatches.py cuts
// each finish into layers by brightness: over a ground in the colour of the
// darkest, each layer leads to the colour of the next brightness.
#include "parts_probe.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace motorsport::swatches {
// How a finish's picture is blended over the colour, by the title's numbers.
// `mask` is ours, not one of the title's numbers: the picture is a shape in the
// colour, on a plain tile (the flames' and their like).
enum class Blend : uint32_t { none=0, overlay=1, hard=2, soft=3, film=5, second=6, mask=64 };
// The tile behind a shape; red in the lowest byte.
inline constexpr uint32_t mask_ground=0xff6e747a;
struct Finish {
    uint64_t picture{};
    Blend blend{};
    // How much of it shows, and for `film` how thick the film is.
    float strength{},film{};
    bool operator==(const Finish&) const noexcept=default;
};
// Colours have red in the lowest byte. `second` is what a Flip turns to.
struct Swatch {
    uint32_t tint{},second{},finish{};
    // A shape the colour is drawn as, where the title has one.
    uint64_t mask{};
};
struct Tables {
    // By the item's key.
    std::map<uint32_t,Swatch> colours;
    std::map<uint32_t,Finish> finishes;
};
using Rgb=std::array<float,3>;

inline Rgb linear(uint32_t colour) noexcept {
    Rgb out{};
    for(int i=0;i<3;++i){
        const float c=float(colour>>(8*i)&0xff)/255.f;
        out[size_t(i)]=c<=0.04045f?c/12.92f:std::pow((c+0.055f)/1.055f,2.4f);
    }
    return out;
}
// The colour of light off a clear film on the paint, which turns with the angle
// (Belcour and Barla 2017): `t` stands for how flat the light falls.
inline Rgb film_colour(const Rgb& base,float t,float thickness) noexcept {
    constexpr float pi=3.14159265f;
    const float t5=t*t*t*t*t,first=t5+0.016425f*(1.f-t5),through=1.f-first;
    const float inside=std::sqrt(std::max(0.f,1.f-0.5972f*(1.f-(1.f-t)*(1.f-t)))),path=thickness*inside,edge=std::pow(1.f-inside,5.f);
    const float most=std::min(1.f,16.5f*(base[0]+base[1]+base[2]));
    // How each of X, Y and Z answers a path, once and twice through the film.
    const auto wave=[path](float size,float turns,float fade,float times){
        return size*std::cos(turns*path*times+pi*times)*std::exp2(-fade*path*path*times*times);};
    const auto answer=[&wave](int i,float m){
        return i==0?18717828.f*(wave(9.0460e-8f,10.5620f,0.24646f,m)+wave(1.6441e-8f,14.0737f,0.25787f,m)):
               i==1?wave(2.00044f,11.2802f,0.52988f,m):wave(2.00224f,13.8758f,0.37655f,m);};
    Rgb xyz{};
    for(int i=0;i<3;++i){
        const float under=base[size_t(i)]+(most-base[size_t(i)])*edge,both=first*under;
        const float back=through*through*under/(1.f-both),each=std::sqrt(both),part=(back-through)*each;
        xyz[size_t(i)]=first+back+part*answer(i,1.f)+part*each*answer(i,2.f);
    }
    const auto [x,y,z]=xyz;
    return {std::clamp(2.37067f*x-0.90004f*y-0.47063f*z,0.f,1.f),std::clamp(-0.51388f*x+1.42530f*y+0.08858f*z,0.f,1.f),
            std::clamp(0.00530f*x-0.01470f*y+1.00940f*z,0.f,1.f)};
}
// What the title's shader makes of a colour where the finish's picture has the
// brightness `t`; red in the lowest byte, opaque.
inline uint32_t blended(uint32_t tint,uint32_t second,const Finish& finish,float t) noexcept {
    if(finish.blend==Blend::mask){
        uint32_t out=0xff000000u;
        const float share=std::clamp(t,0.f,1.f);
        for(int i=0;i<3;++i){
            const float under=float(mask_ground>>(8*i)&0xff),over=float(tint>>(8*i)&0xff);
            out|=uint32_t(under+(over-under)*share+0.5f)<<(8*i);
        }
        return out;
    }
    const Rgb base=linear(tint);
    Rgb film{};
    float rest=0.f;
    if(finish.blend==Blend::film){
        film=film_colour(base,t,finish.film);
        rest=std::max(0.f,1.f-std::max({base[0],base[1],base[2]}));
    }
    uint32_t out=0xff000000u;
    for(int i=0;i<3;++i){
        const float b=base[size_t(i)];
        float c=b;
        switch(finish.blend){
        case Blend::overlay:c=b<0.5f?2.f*b*t:1.f-2.f*(1.f-b)*(1.f-t);break;
        case Blend::hard:c=t<0.5f?2.f*b*t:1.f-2.f*(1.f-b)*(1.f-t);break;
        case Blend::soft:c=t<0.5f?2.f*b*t+b*b*(1.f-2.f*t):2.f*b*(1.f-t)+std::sqrt(b)*(2.f*t-1.f);break;
        case Blend::film:c=rest*b+(film[size_t(i)]-rest*b)*t;break;
        case Blend::second:c=float(second>>(8*i)&0xff)/255.f*t;break;
        default:break;
        }
        c=std::clamp(b+(c-b)*finish.strength,0.f,1.f);
        c=c<0.0031308f?c*12.92f:1.055f*std::pow(c,1.f/2.4f)-0.055f;
        out|=uint32_t(std::clamp(c,0.f,1.f)*255.f+0.5f)<<(8*i);
    }
    return out;
}

// Where a finish's layers are in the picture, and the brightnesses they lead
// between: one more than there are layers.
struct Layers {int first{};std::vector<float> cuts;};
using Pictures=std::map<uint64_t,Layers>;
inline constexpr const char *file="motorsport/motorsport_finishes.png",*name="motorsport_finishes";
// The picture: small square cells, then wide ones, a layer in the same place of
// both (tools/shop_swatches.py).
inline constexpr float sheet_w=2048.f,sheet_h=1024.f,small_size=64.f,wide_w=256.f,wide_h=76.f,wide_top=192.f;
inline constexpr int small_across=32,wide_across=8,most_layers=80;
inline constexpr size_t max_list=16384;
// finishes.txt: "<picture hex> <first layer> <brightness>..." a line. Refused
// whole when a line is wrong.
inline std::optional<Pictures> read_pictures(std::string_view text) {
    const auto line_of=[&text]{
        const auto end=text.find('\n');auto line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        return line;};
    if(text.size()>max_list||line_of()!="motorsport-finishes-v1")return {};
    Pictures out;
    while(!text.empty()){
        const auto line=line_of();
        if(line.empty())continue;
        const char *at=line.data(),*const end=at+line.size();
        uint64_t picture{};Layers layers{};
        const auto number=std::from_chars(at,end,picture,16);
        if(number.ec!=std::errc{}||!picture||number.ptr==end||*number.ptr!=' ')return {};
        const auto cell=std::from_chars(number.ptr+1,end,layers.first);
        if(cell.ec!=std::errc{}||layers.first<0)return {};
        for(at=cell.ptr;at!=end;){
            float cut{};
            if(*at!=' ')return {};
            const auto r=std::from_chars(at+1,end,cut);
            if(r.ec!=std::errc{}||!(cut>=0.f&&cut<=1.f)||(!layers.cuts.empty()&&cut<=layers.cuts.back()))return {};
            layers.cuts.push_back(cut);at=r.ptr;
        }
        if(layers.cuts.size()<2||layers.first+int(layers.cuts.size())-1>most_layers||!out.emplace(picture,std::move(layers)).second)return {};
    }
    return out;
}

// The title's two tables, by item key. Each is groups of 16 places: a byte for
// each that says whether it is free (its high bit), then the places.
inline constexpr uintptr_t tables_rva=0x08d479f8;
inline constexpr uint32_t max_groups=8192;
template<class Read> Tables read_tables(Read&& read,uintptr_t image) {
    Tables out;
    uintptr_t at{};
    if(!parts::get(read,image+tables_rva,at)||!at)return out;
    const auto each=[&](uintptr_t table,size_t size,auto&& with){
        uint32_t groups{};uintptr_t first{};
        if(!parts::get(read,table,groups)||groups>max_groups||!parts::get(read,table+8,first)||!first)return;
        std::vector<uint8_t> raw(16+16*size);
        for(uint32_t g=0;g<groups;++g){
            if(!read(first+uintptr_t(g)*raw.size(),static_cast<void*>(raw.data()),raw.size()))return;
            for(size_t i=0;i<16;++i)if(!(raw[i]&0x80))with(raw.data()+16+i*size);
        }
    };
    each(at,0x28,[&out,&read](const uint8_t* place){
        uint32_t key{},flags{};Swatch s{};
        std::memcpy(&key,place,4);std::memcpy(&s.tint,place+8,4);std::memcpy(&s.second,place+12,4);
        std::memcpy(&s.finish,place+0x20,4);std::memcpy(&flags,place+0x24,4);
        // Without a colour of its own it may have a preset: a shape and the
        // colour it is drawn in (+0x20, +0x38), or a cloth's dyes (+0x28).
        uintptr_t preset{};
        std::memcpy(&preset,place+0x18,8);
        std::array<uint8_t,0x3c> held{};
        if(!s.tint&&preset&&!(flags&7)&&read(preset,static_cast<void*>(held.data()),held.size())){
            const auto word=[&held](size_t i){uint32_t v{};std::memcpy(&v,held.data()+i,4);return v;};
            const auto solid=[](uint32_t c){return (c>>24)==0xff;};
            uint64_t shape{};std::memcpy(&shape,held.data()+0x20,8);
            if(shape&&solid(word(0x38))){s.tint=word(0x38);s.mask=shape;}
            else if(solid(word(0x28))){s.tint=word(0x28);s.second=solid(word(0x2c))?word(0x2c):s.tint;}
            s.finish=0;
        }
        // Some take the colour of the player's own car instead of one of theirs.
        if(key&&s.tint&&!(flags&7))out.colours.emplace(key,s);
    });
    each(at+16,0x20,[&out](const uint8_t* place){
        uint32_t key{};Finish f{};
        std::memcpy(&key,place,4);std::memcpy(&f.picture,place+8,8);std::memcpy(&f.blend,place+0x10,4);
        std::memcpy(&f.strength,place+0x14,4);std::memcpy(&f.film,place+0x18,4);
        if(key&&f.picture&&f.strength>=0.f&&f.strength<=1.f&&f.film>=0.f&&f.film<=3.f)out.finishes.emplace(key,f);
    });
    return out;
}
}
