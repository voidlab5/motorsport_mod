// The offsets come from the title's program (docs/NITROUS_RESEARCH.md): the
// script functions that set the tank use component+0xa4 and +0xa8, the active
// one reads +0xac, and the engine object is at component+0xf8. They are laid
// out here by hand, not taken from the code under test.
#include "nitrous_probe.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
// Blocks of made-up memory at made-up addresses; anything else cannot be read.
struct Memory {
    std::map<uintptr_t,std::vector<uint8_t>> blocks;
    std::vector<uint8_t>& block(uintptr_t at,size_t size){return blocks[at]=std::vector<uint8_t>(size);}
    bool operator()(uintptr_t at,void* out,size_t size) const {
        auto next=blocks.upper_bound(at);
        if(next==blocks.begin())return false;
        const auto& [base,bytes]=*--next;
        if(at-base>bytes.size()||size>bytes.size()-(at-base))return false;
        std::memcpy(out,bytes.data()+(at-base),size);
        return true;
    }
};
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}

constexpr uintptr_t tank_at=0x500000,engine=tank_at+0xf8,data_at=0x600000;
void build(Memory& m){
    auto& c=m.block(tank_at,536);
    put(c,0xa4,1.5f);put(c,0xa8,3.0f);put(c,0xac,uint8_t(1));
    // The engine object, inside the component.
    put(c,0xf8+0x10,data_at);put(c,0xf8+0x34,500.0f);put(c,0xf8+0x3c,640.0f);put(c,0xf8+0x44,-0.5f);
    put(c,0xf8+0xbc,0.25f);put(c,0xf8+0xc0,10.0f);put(c,0xf8+0xc4,0.125f);put(c,0xf8+0xc8,0.0625f);
    put(c,0xf8+0xcc,0.75f);
    auto& d=m.block(data_at,0x80);
    put(d,0x58,1.0f);put(d,0x5c,3.0f);put(d,0x60,30.0f);put(d,0x64,0.5f);
}
}
int main(){
    Memory m;build(m);
    nitrous::Sample s{};
    require(nitrous::read_sample(m,engine,s),"a car's nitrous is read");
    require(s.level==1.5f&&s.capacity==3.0f&&s.active==1,"the tank");
    require(s.revs==500.0f&&s.torque==640.0f&&s.boost==-0.5f,"the engine");
    require(s.power==0.25f&&s.added==10.0f&&s.reduce1==0.125f&&s.reduce2==0.0625f&&s.cap==0.75f,"the modifiers");
    require(s.figures[0]==1.0f&&s.figures[1]==3.0f&&s.figures[2]==30.0f&&s.figures[3]==0.5f,"the part's figures");
    // The raw window starts at component+0x90, so the level is 0x14 bytes in.
    float level{};std::memcpy(&level,s.raw.data()+0x14,sizeof(level));
    require(level==1.5f,"the raw window");

    const auto text=nitrous::row(1000,0x48ae,12.5f,s);
    require(text.rfind("1000,48ae,12.5,1.5,3,1,500,640,-0.5,0.25,10,0.125,0.0625,0.75,1,3,30,0.5,",0)==0,"the row");
    const auto head=nitrous::header();
    const auto commas=[](const std::string& line){size_t n=0;for(const char ch:line)n+=ch==',';return n;};
    require(commas(head)==commas(text),"a value for every column");

    require(!nitrous::read_sample(m,0,s),"no engine");
    require(!nitrous::read_sample(m,engine+0x100000,s),"nothing there");
    // An engine whose data cannot be read is not reported.
    put(m.blocks[tank_at],0xf8+0x10,uintptr_t(0x700000));
    require(!nitrous::read_sample(m,engine,s),"no engine data");
    std::cout<<"nitrous probe tests passed\n";
}
