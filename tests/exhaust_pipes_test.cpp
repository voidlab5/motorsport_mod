// The places and flags are the muscle car's as read in the game on 2026-12-24,
// laid out here by hand after the title's own lookups (docs/ENGINE_AUDIO.md).
#include "exhaust_pipes.hpp"
#include "level_hold.hpp"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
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
    template<class T> void put(uintptr_t at,T value){
        auto& [base,bytes]=*--blocks.upper_bound(at);
        std::memcpy(bytes.data()+(at-base),&value,sizeof(value));
    }
};
constexpr uintptr_t image=0x10000000,table_at=0x200000,pools_at=0x210000,bodies_at=0x220000,mods_at=0x230000;
constexpr uintptr_t fragment_at=0x300000,broken_at=0x310000,holder_at=0x320000,skeleton_at=0x330000,matrices_at=0x340000,last_at=0x350000,flags_at=0x360000;
constexpr uintptr_t own_at=0x400000,own_names_at=0x410000,part_at=0x420000,part_names_at=0x430000;
constexpr uintptr_t list_at=0x500000,record_at=0x510000,ids_at=0x520000,entries_at=0x530000,entry_at=0x540000,data_at=0x550000,outlets_at=0x560000;
constexpr uint32_t car_at=0x26840002,exhaust_1=0x80116e55,exhaust_2=0xb5a13fd0,side_left=0xaec4534a,side_right=0x4e0d7eac;
constexpr uint32_t bones=12;
// As the title's hash tables: a power of two of slots, the next one when taken.
void name(Memory& m,uintptr_t names,uint32_t slots,uint32_t hash,uint32_t bone){
    uint32_t i=hash&(slots-1),there{};
    while(m(names+8*i,&there,4)&&there!=0xffffffff)i=(i+1)&(slots-1);
    m.put(names+8*i,hash);m.put(names+8*i+4,bone);
}
void place(Memory& m,uint32_t bone,float x,float y,float z){
    // Matrices are kept apart from the bones' numbers.
    const uint32_t slot=bones-1-bone;
    m.put(matrices_at+bones*0x60+0x30+2*bone,int16_t(slot));
    const uintptr_t at=matrices_at+bones*0x30+0x30+slot*0x30+0x10;
    m.put(at,x);m.put(at+4,y);m.put(at+8,z);
}
Memory muscle_car(){
    Memory m;
    const uintptr_t kind=image+exhaust::kinds_rva+2*exhaust::kind_size;
    m.block(kind,exhaust::kind_size);
    m.put(kind+0x14,uint32_t(4));m.put(kind+0x61,uint8_t(1));m.put(kind+0x78,uint8_t(3));m.put(kind+0x20,table_at);m.put(kind+0x30,pools_at);
    m.block(table_at,0x40);for(int i=0;i<0x20;++i)m.put(table_at+2*i,uint16_t(0xffff));
    m.put(table_at+2*(2*4+1),uint16_t(5));m.put(table_at+2*(2*4+3),uint16_t(1));
    m.block(pools_at,0x40);m.put(pools_at+0x10,bodies_at);m.put(pools_at+0x18,uintptr_t(0x40));m.put(pools_at+0x30,mods_at);m.put(pools_at+0x38,uintptr_t(0x400));
    m.block(bodies_at,0x200);m.put(bodies_at+5*0x40+0x18,fragment_at);
    m.block(fragment_at,0x200);m.put(fragment_at+0x170,broken_at);
    m.block(broken_at,0x500);m.put(broken_at+0x100,holder_at);m.put(broken_at+0x1c4,int32_t(bones));m.put(broken_at+0x4a0,last_at);
    m.block(holder_at,0x200);m.put(holder_at+0x1a0,skeleton_at);
    m.block(last_at,0x500);m.put(last_at+0x1c8,flags_at);
    m.block(flags_at,6*bones+6);
    m.block(skeleton_at,0x200);m.put(skeleton_at,matrices_at);m.put(skeleton_at+0x14,int32_t(2));m.put(skeleton_at+0x18,own_at);m.put(skeleton_at+0x20,part_at);
    m.put(skeleton_at+0x1d4,bones);m.put(skeleton_at+0x1d8,bones);
    m.block(matrices_at,bones*0x64+0x40);for(uint32_t b=0;b<bones;++b)place(m,b,0,0,0);
    m.block(own_at,0x80);m.put(own_at+0x18,uint32_t(8));m.put(own_at+0x1c,uint32_t(3));m.put(own_at+0x20,own_names_at);m.put(own_at+0x6c,uint16_t(9));
    m.block(own_names_at,64);for(int i=0;i<8;++i)m.put(own_names_at+8*i,uint64_t(0xffffffff));
    name(m,own_names_at,8,exhaust::engine_bone,2);name(m,own_names_at,8,exhaust_1,4);name(m,own_names_at,8,exhaust_2,7);
    m.block(part_at,0x80);m.put(part_at+0x18,uint32_t(4));m.put(part_at+0x1c,uint32_t(2));m.put(part_at+0x20,part_names_at);m.put(part_at+0x6c,uint16_t(3));
    m.block(part_names_at,32);for(int i=0;i<4;++i)m.put(part_names_at+8*i,uint64_t(0xffffffff));
    name(m,part_names_at,4,side_left,1);name(m,part_names_at,4,side_right,2);
    place(m,2,-.03f,1.55f,.2f);place(m,4,-.43f,-2.55f,-.2f);place(m,7,.44f,-2.55f,-.2f);
    place(m,10,-.86f,-.98f,-.27f);place(m,11,.83f,-.96f,-.29f);
    // The fitted exhaust: names all its car could have, and hides the factory's.
    m.put(flags_at+5+6*4,uint8_t(2));m.put(flags_at+5+6*7,uint8_t(2));m.put(flags_at+5+6*10,uint8_t(4)); // bit 2 means something else
    m.block(mods_at,0x800);const uintptr_t mod=mods_at+0x400;
    m.put(mod+0x304,uint32_t(1));m.put(mod+0x308,list_at);
    m.block(list_at,8);m.put(list_at,record_at);
    m.block(record_at,0x80);m.put(record_at+0x2c,uint32_t(3));m.put(record_at+0x70,uint8_t(1));m.put(record_at+0x71,uint8_t(1));m.put(record_at+0x50,ids_at);m.put(record_at+0x30,entries_at);
    m.block(ids_at,16);m.put(ids_at+4,uint32_t(0x62));m.put(ids_at+8,exhaust::outlet_trait);
    m.block(entries_at,24);m.put(entries_at+16,entry_at);
    m.block(entry_at,0x20);m.put(entry_at+0x10,data_at);
    m.block(data_at,0x40);m.put(data_at+0x1c,int32_t(6));m.put(data_at+0x20,outlets_at);
    m.block(outlets_at,24);const uint32_t names[]{exhaust_1,0xa3779b7d,exhaust_2,side_left,side_right,side_left};
    for(int i=0;i<6;++i)m.put(outlets_at+4*i,names[i]);
    return m;
}
audio::Outlets seen(const Memory& m,uint32_t entity=car_at){
    audio::Outlets o;require(exhaust::read_outlets(m,image,entity,o),"the car reads");return o;
}
void pipes(){
    const Memory whole=muscle_car();
    auto o=seen(whole);
    require(o.count==2&&o.at[0].right==-.86f&&o.at[0].forward==-.98f&&o.at[1].right==.83f&&o.at[1].up==-.29f,"the two side pipes, each once, not the hidden ones behind");
    require(o.engine_known&&o.engine.forward==1.55f,"and where the engine sits");
    // The factory exhaust: no part names outlets_at, so the car's own two count.
    Memory m=whole;m.put(ids_at+8,uint32_t(0x63));m.put(flags_at+5+6*4,uint8_t(0));m.put(flags_at+5+6*7,uint8_t(0));
    o=seen(m);
    require(o.count==2&&o.at[0].forward==-2.55f&&o.at[1].forward==-2.55f,"a car without an exhaust part has its own");
    m.put(mods_at+0x400+0x304,uint32_t(0));
    require(seen(m).count==2,"or one with no parts at all");
    // Hidden by the bit field when the body keeps no flags of its own.
    m.put(broken_at+0x1c4,int32_t(0));
    require(seen(m).count==2,"shown while its bit is clear");
    m.put(matrices_at+bones*0x64+0x30,uint32_t(1u<<7));
    require(seen(m).count==1,"hidden once it is set");
    m.put(matrices_at+bones*0x64+0x30,uint32_t(1u<<7|1u<<4));
    require(seen(m).count==0,"a car that shows no pipe has none");
    m=whole;name(m,own_names_at,8,0x12345678,3);m.put(own_names_at+8*(exhaust::engine_bone&7),uint32_t(0x99999999));
    require(seen(m).count==2&&!seen(m).engine_known,"without an engine bone the pipes still count");
    // Nothing half read.
    audio::Outlets out;
    require(!exhaust::read_outlets(whole,image,0x26860002,out)&&!exhaust::read_outlets(whole,image,car_at+1,out),"other kinds of entity and other cars give nothing");
    m=whole;m.put(matrices_at+bones*0x60+0x30+2*10,int16_t(-1));
    require(!exhaust::read_outlets(m,image,car_at,out),"a pipe not placed yet: ask again later");
    m=whole;m.put(matrices_at+bones*0x30+0x30+(bones-1-10)*0x30+0x10,std::numeric_limits<float>::quiet_NaN());
    require(!exhaust::read_outlets(m,image,car_at,out),"nor one at no place");
    for(const auto& [at,bytes]:whole.blocks){
        m=whole;m.blocks.erase(at);
        audio::Outlets some;(void)exhaust::read_outlets(m,image,car_at,some);
        require(some.count>=0&&some.count<=2,"any one block missing leaves a sound answer");
        for(size_t i=0;i+4<=bytes.size();i+=4){
            m=whole;m.put(at+i,uint32_t(0x7fffffff));
            (void)exhaust::read_outlets(m,image,car_at,some);
            require(some.count>=0&&some.count<=audio::max_outlets,"nor does any one bad number");
        }
    }
}
uint16_t to_half(float x){ // enough for levels in dB
    uint16_t best=0;float least=1e9f;
    for(int h=0;h<65536;++h){if(((h>>10)&31)==31)continue;const float d=std::abs(from_half(uint16_t(h))-x);if(d<least){least=d;best=uint16_t(h);}}
    return best;
}
// The title's four frames of a sound's level, with or without the last one
// carried into the next, and a level it gives every frame or only at the start.
void levels(){
    require(from_half(0x3c00)==1&&from_half(0xd640)==-100&&from_half(0x4a83)==13.0234375f&&from_half(0)==0,"half floats");
    require(from_half(to_half(silent_db))==silent_db&&silent_db!=-100.f,"silence that the title would not write itself");
    {   // Our own silence, met again without remembering what was there before it.
        LevelHold hold;
        require(hold.next(7,to_half(6),0)==silent_db&&hold.own()==6,"the level found first is the title's");
        hold.wrote(to_half(silent_db));
        hold.forget();
        require(hold.next(7,to_half(silent_db),0)==silent_db&&hold.own()==0,"our silence is never taken for the title's level");
        require(hold.next(7,to_half(silent_db),1)==0,"so the sound is heard again");
    }
    {   // A long pause: nothing is updated, then everything goes on.
        struct Entry { std::atomic<uintptr_t> engine{};std::atomic<uint64_t> seen{}; };
        std::array<Entry,2> table;
        bool fresh=false;
        Entry* car=entry_for(table,0x10,1000,fresh);
        require(car&&fresh,"a car gets an entry");
        require(entry_for(table,0x10,1000+60'000,fresh)==car&&!fresh,"and keeps it over a pause of a minute");
        car->seen=61'000;
        Entry* other=entry_for(table,0x20,61'000,fresh);
        require(other&&other!=car&&fresh,"another car gets another");
        other->seen=61'000;
        require(!entry_for(table,0x30,61'500,fresh)&&!fresh,"none is taken from a car still about");
        car->seen=70'000;
        require(entry_for(table,0x30,70'000,fresh)==other&&fresh&&other->engine==0x30,"only from one long gone, when no other is free");
    }
    for(const bool carried:{false,true})for(const bool every:{false,true}){
        std::array<uint16_t,4> frames;frames.fill(to_half(6));
        LevelHold hold;float gain=1,theirs=6;int n=0;
        const auto frame=[&](float towards){
            const int at=n++&3;
            if(carried)frames[at]=frames[(at+3)&3];
            if(every)frames[at]=to_half(theirs);
            gain=std::clamp(gain+(towards>0?.25f:-.25f),0.f,1.f);
            frames[at]=to_half(hold.next(77,frames[at],gain));
            hold.wrote(frames[at]);
            return from_half(frames[at]);
        };
        for(int i=0;i<4;++i)(void)frame(0);
        for(int i=0;i<40;++i)require(frame(0)==silent_db,"quiet stays quiet");
        require(hold.own()==6,"and the title's own level is not forgotten");
        if(every){theirs=3;for(int i=0;i<20;++i)require(frame(0)==silent_db,"also while the title moves it");require(hold.own()==3,"which is followed");}
        for(int i=0;i<4;++i)(void)frame(1);
        for(int i=0;i<8;++i)require(frame(1)==(every?3.f:6.f),"given back, it is the title's level again");
        for(const uint16_t f:frames)require(from_half(f)==(every?3.f:6.f),"in every frame");
        // Another sound in the same place starts from its own level.
        frames.fill(to_half(-4));
        require(std::abs(hold.next(78,to_half(-4),.5f)+10.02f)<.02f,"a new sound is a new start");
    }
}
}
int main(){
    pipes();levels();
    std::cout<<"exhaust pipe and level tests passed\n";
}
