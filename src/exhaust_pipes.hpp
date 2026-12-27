#pragma once
// Which exhaust ends a car shows, read from the title the way its own exhaust
// smoke finds them (0x145230810). A fitted part with trait 0x32 names every
// bone any exhaust of the car could blow from; without one it is the car's own
// exhaust, exhaust_2 to exhaust_16. Only bones that exist and aren't hidden
// count: a side exhaust hides the ends at the back. Nothing is written.
#include "audio/pipes.hpp"
#include "parts_probe.hpp"

namespace motorsport::exhaust {
using parts::get;
// Per kind of entity: its components' index table and pools. Offset from the
// image base.
inline constexpr uintptr_t kinds_rva=0x0abbf3b0,kind_size=0x238;
inline constexpr uintptr_t fragment_place=0x61,parts_place=0x78; // of a component's number
inline constexpr uint32_t outlet_trait=0x32,engine_bone=0x1324c9da;
inline constexpr std::array<uint32_t,16> own_bones{ // exhaust, exhaust_2 ... exhaust_16
    0x80116e55,0xb5a13fd0,0xfee4d256,0x111776bb,0x63571b31,0x7594bfac,0xbf06529a,0xd0ccf627,
    0x1a618947,0x9afe161a,0xd6838d20,0xe841b09c,0xb228c46b,0xc5ebebf1,0x1f8b1f36,0x31134246};
inline constexpr uint32_t max_names=64,max_skeletons=64;

// The entity's component whose number sits at `place` in its kind's record.
template<class Read> uintptr_t component(Read&& read,uintptr_t image,uint32_t entity,uintptr_t place) {
    const uintptr_t kind=image+kinds_rva+uintptr_t((entity>>17)&31)*kind_size;
    uint32_t per{};uint8_t number{};uintptr_t table{},pools{},base{},size{};uint16_t index{};
    if(!get(read,kind+0x14,per)||!per||per>1024||!get(read,kind+place,number)||number==0xff||
       !get(read,kind+0x20,table)||!table||!get(read,table+2*(uintptr_t(per)*(entity&0x1ffff)+number),index)||index==0xffff||
       !get(read,kind+0x30,pools)||!get(read,pools+16*uintptr_t(number),base)||!base||
       !get(read,pools+16*uintptr_t(number)+8,size)||!size||size>0x100000)return 0;
    return base+index*size;
}

// A car's skeleton: its own bones and those of every fitted part, one after another.
struct Skeleton {
    uintptr_t at{},matrices{},shown_by{}; // shown_by: a byte per bone at +5 of six, 0 when a bit field says it
    uint32_t bones{};
    int32_t shown_bones{};
    struct Part { uintptr_t names{};uint32_t slots{};uint16_t bones{}; };
    std::vector<Part> parts;
};
template<class Read> bool read_skeleton(Read&& read,uintptr_t image,uint32_t entity,Skeleton& out) {
    out={};
    uintptr_t body=component(read,image,entity,fragment_place),fragment{},broken{},holder{};
    if(!body||!get(read,body+0x18,fragment)||!fragment)return false;
    if(get(read,fragment+0x170,broken)&&broken){
        if(get(read,broken+0x100,holder)&&holder)(void)get(read,holder+0x1a0,out.at);
        for(const uintptr_t other:{uintptr_t(0x468),uintptr_t(0x4a0)}){
            uintptr_t next{};
            if(!out.at&&get(read,broken+other,next)&&next&&get(read,next+0x100,holder)&&holder)(void)get(read,holder+0x1a0,out.at);
        }
        // Half an answer would show pipes that are hidden.
        uintptr_t last=broken,next{};
        if(!get(read,broken+0x1c4,out.shown_bones))return false;
        for(int i=0;;++i,last=next){
            if(i==16||!get(read,last+0x4a0,next))return false;
            if(!next)break;
        }
        if(out.shown_bones>0&&(!get(read,last+0x1c8,out.shown_by)||!out.shown_by))return false;
    }else (void)get(read,fragment+0x1a0,out.at);
    int32_t count{};uint32_t bits{};
    if(!out.at||!get(read,out.at,out.matrices)||!out.matrices||!get(read,out.at+0x14,count)||count<1||
       count>int32_t(max_skeletons)||!get(read,out.at+0x1d4,bits)||!get(read,out.at+0x1d8,out.bones)||
       bits!=out.bones||!out.bones||out.bones>8192)return false;
    for(int32_t i=0;i<count;++i){
        uintptr_t data{};uint32_t used{};Skeleton::Part part;
        if(!get(read,out.at+0x18+8*uintptr_t(i),data)||!data||!get(read,data+0x18,part.slots)||!get(read,data+0x1c,used)||
           !get(read,data+0x20,part.names)||!get(read,data+0x6c,part.bones))return false;
        // The number of slots is a power of two. A part without names has none.
        if(!used||!part.names||part.slots>65536||(part.slots&(part.slots-1)))part.slots=0;
        out.parts.push_back(part);
    }
    return true;
}
template<class Read> int find_bone(Read&& read,const Skeleton& s,uint32_t name) {
    int before=0;
    for(const auto& part:s.parts){
        for(uint32_t tries=0,i=part.slots?name&(part.slots-1):0;tries<part.slots;++tries,i=(i+1)&(part.slots-1)){
            std::array<uint32_t,2> slot{};
            if(!get(read,part.names+8*uintptr_t(i),slot)||slot[0]==0xffffffff)break;
            if(slot[0]==name)return slot[1]<part.bones?before+int(slot[1]):-1;
        }
        before+=part.bones;
    }
    return -1;
}
template<class Read> bool bone_hidden(Read&& read,const Skeleton& s,int bone) {
    if(s.shown_by&&bone<s.shown_bones){
        uint8_t flags{};
        return !get(read,s.shown_by+5+6*uintptr_t(bone),flags)||(flags&0xfb)!=0;
    }
    uint32_t word{};
    return !get(read,s.matrices+uintptr_t(s.bones)*0x64+0x30+4*uintptr_t(bone>>5),word)||(word>>(bone&31)&1)!=0;
}
// In the car's own frame.
template<class Read> bool bone_place(Read&& read,const Skeleton& s,int bone,audio::Outlet& out) {
    int16_t slot{};std::array<float,3> at{};
    const uintptr_t object=s.matrices+uintptr_t(s.bones)*0x30;
    if(bone<0||uint32_t(bone)>=s.bones||!get(read,object+uintptr_t(s.bones)*0x30+0x30+2*uintptr_t(bone),slot)||slot<0||
       !get(read,object+0x30+uintptr_t(slot)*0x30+0x10,at))return false;
    for(const float v:at)if(!std::isfinite(v)||std::abs(v)>20.f)return false;
    out={at[0],at[1],at[2]};
    return true;
}

// The bones the fitted parts say exhaust gas may leave by; empty without such a part.
template<class Read> std::vector<uint32_t> part_bones(Read&& read,uintptr_t image,uint32_t entity) {
    std::vector<uint32_t> names;
    parts::CarParts car;
    const uintptr_t fitted=component(read,image,entity,parts_place);
    if(!fitted||!parts::read_car(read,fitted,car))return names;
    for(const uintptr_t record:car.records){
        uint8_t start{},units{};uint32_t total{};uintptr_t ids{},entries{};
        if(!get(read,record+0x2c,total)||!get(read,record+0x70,start)||!get(read,record+0x71,units)||
           !get(read,record+0x50,ids)||!get(read,record+0x30,entries)||total<=start||total-start>parts::max_traits||!ids||!entries)continue;
        for(uint32_t i=0;i<total-start;++i){
            uint32_t id{},main{};int32_t count{};uintptr_t entry{},data{},list{};
            if(!get(read,ids+4*(uintptr_t(units)+i),id)||id!=outlet_trait||
               !get(read,entries+8*(uintptr_t(start)+i),entry)||!entry||!get(read,entry+0x10,data)||!data)continue;
            if(get(read,data+0x14,main)&&main)names.push_back(main);
            if(!get(read,data+0x1c,count)||count<1||count>int32_t(max_names)||!get(read,data+0x20,list)||!list)continue;
            for(int32_t n=0;n<count;++n){uint32_t name{};if(get(read,list+4*uintptr_t(n),name)&&name)names.push_back(name);}
        }
    }
    return names;
}

// False while the car can't be read yet. True with a count of 0 for a car that
// has no exhaust, or none the title shows.
template<class Read> bool read_outlets(Read&& read,uintptr_t image,uint32_t entity,audio::Outlets& out) {
    out={};
    Skeleton skeleton;
    if((entity&0x3e0000)!=0x40000||!read_skeleton(read,image,entity,skeleton))return false;
    auto names=part_bones(read,image,entity);
    if(names.empty())names.assign(own_bones.begin(),own_bones.end());
    out.engine_known=bone_place(read,skeleton,find_bone(read,skeleton,engine_bone),out.engine);
    std::vector<int> seen;
    for(const uint32_t name:names){
        const int bone=find_bone(read,skeleton,name);
        if(bone<0||std::find(seen.begin(),seen.end(),bone)!=seen.end()||bone_hidden(read,skeleton,bone))continue;
        seen.push_back(bone);
        if(out.count==audio::max_outlets)break;
        if(!bone_place(read,skeleton,bone,out.at[out.count]))return false;
        ++out.count;
    }
    return true;
}
}
