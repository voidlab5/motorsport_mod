#pragma once
#include "wheel_snapshot.hpp"
#include <algorithm>
#include <limits>
#include <map>
#include <sstream>

void wheel_samples(){
    namespace C=motorsport::contact;
    // Simulated addresses only. The reader rejects every missing field.
    std::map<uintptr_t,std::vector<unsigned char>> memory;
    const auto put=[&](uintptr_t address,const auto& value){
        auto& bytes=memory[address];bytes.resize(sizeof(value));
        std::memcpy(bytes.data(),&value,sizeof(value));
    };
    constexpr uintptr_t image=0x140000000,component=0x20000,list=0x30000,
        left=0x40000,right=0x50000,mgr=0x60000,entries=0x70000,name=0x80000;
    const auto copy=[&](uintptr_t address,void* out,size_t size){
        const auto it=memory.find(address);
        if(it==memory.end()||it->second.size()!=size)return false;
        std::memcpy(out,it->second.data(),size);return true;
    };
    const C::Probe probe{copy};
    const auto read=[&]{return probe.read(image,component,left);};
    put(component+0x94,2);put(component+0x98,list);put(list,left);put(list+8,right);
    for(auto w:{left,right}){
        put(w+0x1198,uint32_t(w==left?10:8));put(w+0x11a0,int16_t(w==left?30:31));
        put(w+0xa0,uint32_t(w==left));put(w+0xa8,uint64_t(0));
        put(w+0x120,uint64_t(0x7000101));put(w+0x128,uint64_t(0x101));
        put(w+0xb60,-0.125f);put(w+0xb64,0.f);put(w+0xbbc,3250.f);
        put(w+0xbd8,std::numeric_limits<float>::quiet_NaN());
    }
    put(image+0xa9b33c0,mgr);put(mgr+0x10,uint64_t(255));put(mgr+0x18,2u);
    put(mgr+0x1c,32u);put(mgr+0x20,entries);put(entries+32+24,name);
    char text[64]="road_gravel";put(name,text);
    put(left+0xb40,std::array<float,2>{-321.f,400.f});
    put(right+0xb40,std::array<float,2>{0.f,std::numeric_limits<float>::infinity()});
    auto result=read();
    check(result&&result->count==2,"read one complete snapshot");
    const auto& a=result->wheels[0];
    check(a.material=="road_gravel"&&result->wheels[1].material.empty(),"airborne wheel never inherits a material");
    check(a.load==3250.f&&a.lateral==-0.125f&&a.longitudinal==0.f&&!a.temperature&&!a.peak,"missing and nonfinite are not zero");
    check(a.force0==-321.f&&a.force1==400.f&&!result->wheels[1].force0&&!result->wheels[1].force1,"validate both lanes together");
    check(a.material_index==1u&&!result->wheels[1].material_index,"masked index and missing contact");
    C::Feed<int> feed;
    check(feed.publish(1,123,100,*result)==1&&feed.current(1,123,150),"fresh sample");
    check(!feed.current(2,123,150)&&!feed.current(1,124,150)&&!feed.current(1,123,99)&&!feed.current(1,123,301),"wrong vehicle or stale");
    check(feed.publish(1,123,180,*result)==1&&feed.publish(2,123,181,*result)==2,"same model, new car");
    check(feed.publish(2,123,500,*result)==3,"reset on gap");
    feed.clear();check(!feed.current(2,123,501)&&feed.publish(2,123,502,*result)==4,"exit invalidates feed");
    std::ostringstream csv;C::rows(csv,*result,12,123,4.f,{});
    std::istringstream lines(csv.str());std::string line,header=C::header;
    for(int i=0;i<2;++i)check(bool(std::getline(lines,line))&&std::count(line.begin(),line.end(),',')==
        std::count(header.begin(),header.end(),','),"consistent CSV fields");
    check(line.ends_with(",,"),"unknown water state is blank");
    std::ostringstream wet,dry;
    C::rows(wet,*result,12,123,4.f,{1,0,0,1,0,true,0.25f});
    C::rows(dry,*result,12,123,4.f,{1,0,0,1,0,false,0.f});
    check(wet.str().ends_with(",1,0.25\n")&&dry.str().ends_with(",0,0\n"),"wet and dry vehicle channels");
    put(right+0xa0,uint32_t(1));put(right+0x120,uint64_t(0));put(right+0x128,uint64_t(0));
    constexpr uintptr_t second_name=0x90000;
    char other[64]="road_tarmac";put(second_name,other);put(entries+24,second_name);
    result=read();
    check(result&&result->wheels[0].material=="road_gravel"&&result->wheels[1].material=="road_tarmac","different left and right materials");
    put(left+0x128,uint64_t(0));result=read();
    check(result&&!result->wheels[0].material_index,"reject inconsistent material pair");
    put(left+0x128,uint64_t(0x101));
    put(mgr+0x18,1u);result=read();
    check(result&&result->wheels[0].material.empty(),"out-of-range material stays unknown");
    put(list+8,left);check(!read(),"duplicate wheel");
    put(list+8,right);put(component+0x94,17);check(!read(),"bad count");
    put(component+0x94,2);check(!probe.read(image,component,right),"stale identity");
    int reads=0;
    const C::Probe changing{[&](uintptr_t p,void* out,size_t size){
        if(p==list+8&&++reads==2)return false;
        return copy(p,out,size);
    }};
    check(!changing.read(image,component,left),"wheel removed during snapshot");
    check(!probe.scalar(UINTPTR_MAX,1),"invalid pointer");
}
