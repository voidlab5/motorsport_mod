// Offsets here are the ones in docs/DIFFERENTIAL_RESEARCH.md, written out
// again on purpose: the reader has to agree with the research, not with itself.
#include "diff_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
using namespace motorsport;
namespace {
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
struct Block {
    std::vector<uint8_t> bytes;
    explicit Block(size_t n):bytes(n){}
    uintptr_t at(size_t offset=0){return reinterpret_cast<uintptr_t>(bytes.data())+offset;}
    template<class T> void put(size_t offset,T value){std::memcpy(bytes.data()+offset,&value,sizeof(T));}
};
struct Car {
    Block vehicle{0x400},handling{0x210},state{0x1400},engine{0x40},gearbox{0x100};
    std::vector<std::unique_ptr<Block>> wheels,drives;
    Car(){
        vehicle.put<int>(100,2);vehicle.put<uintptr_t>(0x10,0x1234000);vehicle.put<uintptr_t>(0x38,handling.at());vehicle.put<uint8_t>(0x75,1);
        handling.put<uint32_t>(0x208,0x04000000u);handling.put<uint8_t>(0x80,1);handling.put<uint8_t>(0xb0,1);
        state.put<float>(0,800.f);state.put<float>(0x334,1.f);state.put<float>(0x338,2.f);state.put<int>(0x33c,2);
        state.put<int>(0x6c4,2);state.put<float>(0x10e0,0.4f);state.put<uint8_t>(0x110a,1);
        state.put<uintptr_t>(0x2a0,engine.at());state.put<uintptr_t>(0x2a8,gearbox.at());
        engine.put<float>(0x34,300.f);gearbox.put<float>(0x84,7.5f);gearbox.put<int>(0xc4,3);
        for(int i=0;i<2;++i){
            wheels.push_back(std::make_unique<Block>(0x1300));drives.push_back(std::make_unique<Block>(0x20));
            auto& w=*wheels.back();auto& d=*drives.back();
            vehicle.put<uintptr_t>(0x2e8+size_t(i)*8,w.at());
            w.put<uintptr_t>(0x1188,d.at());w.put<int16_t>(0x11a0,int16_t(30+i));w.put<int8_t>(0x11b2,int8_t(1-i));w.put<int8_t>(0x11b3,int8_t(-1));
            w.put<uint32_t>(0x1198,0x10u);w.put<float>(0x1290,0.32f);
            d.put<float>(0,1.1f);d.put<float>(4,0.25f);d.put<float>(8,0.5f);d.put<float>(0x14,20.f+i);
            state.put<int>(0x1320+size_t(i)*4,i);
            const size_t r=0x6d0+size_t(i)*0x70;
            state.put<uint8_t>(r,0);state.put<float>(r+4,1.2f);state.put<float>(r+8,0.5f);state.put<float>(r+0x14,21.f+i);
            state.put<int>(r+0x24,1);state.put<int>(r+0x28,i);state.put<float>(r+0x2c,400.f);state.put<float>(r+0x30,3.f);
            state.put<float>(r+0x34,4.f);state.put<float>(r+0x38,5.f);state.put<float>(r+0x3c,6.f);state.put<float>(r+0x40,7.f);
        }
    }
};
void reading(){
    Car car;auto s=std::make_unique<ProbeSample>();
    check(probe_read(car.vehicle.at(),car.state.at(),0.008f,*s),"a whole car reads");
    check(s->wheels==2&&s->records==2&&s->dt==0.008f&&s->handling_flags==0x04000000u&&s->byte75==1,"counts and flags");
    check(s->lock_front==1&&s->lock_rear==0&&s->lock_centre==1&&s->drive_select==2&&s->centre_split==0.4f&&s->centre_active==1,"differential layout");
    check(s->total_torque==800.f&&s->torque_334==1.f&&s->torque_338==2.f&&s->engine_speed==300.f&&s->gear_ratio==7.5f&&s->gear==3,"driveline");
    const auto& w=s->wheel[1];
    check(w.record==1&&w.wheel_id==31&&w.partner_side==0&&w.partner_twin==-1&&w.flags==0x10u&&w.radius==0.32f,"wheel");
    check(w.inertia==1.1f&&w.share_set==0.25f&&w.share==0.5f&&w.speed==21.f,"wheel drive object");
    const auto& r=s->record[1];
    check(r.inertia==1.2f&&r.share==0.5f&&r.speed==22.f&&r.group==1&&r.side==1,"record");
    check(r.drive==400.f&&r.extra==3.f&&r.reaction==4.f&&r.brake[0]==5.f&&r.brake[2]==7.f,"record torques");
}
void refusals(){
    Car car;auto s=std::make_unique<ProbeSample>();
    check(!probe_read(0,car.state.at(),0.01f,*s),"no vehicle");
    car.state.put<int>(0x6c4,probe_records+1);check(!probe_read(car.vehicle.at(),car.state.at(),0.01f,*s),"implausible record count");
    car.state.put<int>(0x6c4,2);car.vehicle.put<int>(100,0);check(!probe_read(car.vehicle.at(),car.state.at(),0.01f,*s),"no wheels");
    car.vehicle.put<int>(100,2);car.vehicle.put<uintptr_t>(0x2f0,0);check(!probe_read(car.vehicle.at(),car.state.at(),0.01f,*s),"missing wheel is refused, not a crash");
}
void matching(){
    Car car;
    const ProbeTarget player{0,0x1234000,car.wheels[0]->at(),car.gearbox.at()};
    const auto match=[&](const ProbeTarget& t){return probe_match(car.vehicle.at(),car.state.at(),t);};
    check(match(player)==(probe_match_wheel|probe_match_component|probe_match_gearbox),"all three ways agree");
    check(match({0,0,player.first_wheel,0})==probe_match_wheel&&match({0,player.component,0,0})==probe_match_component&&
          match({0,0,0,player.gearbox})==probe_match_gearbox,"each alone");
    check(match({0,player.component+8,player.first_wheel+8,player.gearbox+8})==0&&match({})==0,"other cars and no player");
    check(probe_match(0,car.state.at(),player)==0&&probe_match(car.vehicle.at(),0,player)==0,"nothing to look at");
    check(probe_match(uintptr_t(16),uintptr_t(16),player)==0,"unreadable step");
}
void sampling(){
    ProbeSampler s;
    check(s.due(1000,1,10,0.f),"first step of a car");
    check(!s.due(2999,1,10,0.f)&&s.due(3000,1,10,0.f),"parked every two seconds");
    check(!s.due(3099,1,10,5.f)&&s.due(3100,1,10,5.f),"moving every 100 ms");
    check(!s.due(3150,1,10,-5.f)&&s.due(3200,1,10,-5.f),"reversing counts as moving");
    check(s.due(3201,2,11,0.f),"another car at once");
    ProbeSampler one;uint64_t now=1000;unsigned kept=0;
    for(int i=0;i<700;++i)kept+=one.due(now+=100,1,10,5.f);
    check(kept==ProbeSampler::per_model&&!one.complete(),"a single model is capped");
    for(uint64_t model=11;model<20;++model)for(int i=0;i<600;++i)kept+=one.due(now+=100,model,model,5.f);
    check(kept==ProbeSampler::total&&one.complete()&&one.kept()==kept,"the whole run is capped");
}
void formatting(){
    Car car;auto s=std::make_unique<ProbeSample>();check(probe_read(car.vehicle.at(),car.state.at(),0.01f,*s),"read");
    s->id=7;s->model=0xabcu;s->path=1;s->match=4;
    std::ostringstream out;probe_format(out,*s);
    std::istringstream rows(out.str());std::istringstream header(probe_header());
    std::string line,name;std::vector<size_t> columns;
    const auto commas=[](const std::string& t){size_t n=0;for(char c:t)n+=c==',';return n;};
    std::vector<size_t> expected;while(std::getline(header,name))expected.push_back(commas(name));
    check(expected.size()==3,"three row kinds");
    int count[3]{};
    while(std::getline(rows,line)){
        const int kind=line[0]=='S'?0:line[0]=='W'?1:2;++count[kind];
        check(commas(line)==expected[size_t(kind)],"a row has its header's columns");
        check(line.compare(1,3,",7,")==0,"every row names its sample");
        if(kind==0)check(line.compare(0,8,"S,7,1,4,")==0,"the step row names its path and match");
    }
    check(count[0]==1&&count[1]==2&&count[2]==2,"one step, each wheel, each record");
    check(out.str().find(",abc,")!=std::string::npos,"model is written in hex");
}
// The per-wheel loop's shape: a pointer and three floats in registers, eight
// more arguments on the stack, the step length last.
using Loop=double(*)(uintptr_t,float,float,float,float,uint32_t,float,float,float,int,char,float);
unsigned loop_calls{},hook_calls{};uintptr_t hook_ctx{};uint32_t hook_site{};float hook_dt{};
volatile float scratch[64];
double loop_stock(uintptr_t ctx,float a,float b,float c,float d,uint32_t e,float f,float g,float h,int i,char j,float dt){
    ++loop_calls;
    check(ctx==111&&a==1&&b==2&&c==3&&d==4&&e==5&&f==6&&g==7&&h==8&&i==9&&j==10&&dt==0.25f,"all twelve arguments arrive");
    return 12.5;
}
// Deliberately busy, so that registers the stub failed to keep would show.
void hook(uintptr_t ctx,uintptr_t entry_stack,uint32_t site){
    float x[8];
    for(int i=0;i<64;++i)scratch[i]=float(i)*1.5f+float(site);
    for(int i=0;i<8;++i)x[i]=scratch[i]*scratch[i+8]+scratch[i+16]*scratch[i+24]-scratch[i+32];
    for(int i=0;i<8;++i)scratch[i]=x[7-i];
    ++hook_calls;hook_ctx=ctx;hook_site=site;hook_dt=probe_at<float>(entry_stack+probe_dt_at);
}
void relay(){
    const auto code=probe_relay(reinterpret_cast<uintptr_t>(&hook),1,reinterpret_cast<uintptr_t>(&loop_stock));
    auto* page=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);check(page!=nullptr,"stub allocation");
    std::memcpy(page,code.data(),code.size());DWORD old{};
    check(VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)!=0&&FlushInstructionCache(GetCurrentProcess(),page,code.size())!=0,"stub ready");
    const auto through=reinterpret_cast<Loop>(page);
    for(int n=0;n<1000;++n)check(through(111,1,2,3,4,5,6,7,8,9,10,0.25f)==12.5,"result comes straight back");
    check(loop_calls==1000&&hook_calls==1000&&hook_ctx==111&&hook_site==1&&hook_dt==0.25f,"the hook sees ctx, site and step length");
    VirtualFree(page,0,MEM_RELEASE);
}
void patching(){
    // The two shipped call sites: the offset starts four and two bytes into a word.
    const uintptr_t full=0x14026fb13,second=0x145190b39;
    check(call_patchable(full)&&call_patchable(second)&&!call_patchable(0x14026fa86),"an offset across two words is refused");
    check(call_word_at(full)==0x14026fb10&&call_shift(full)==32&&call_word_at(second)==0x145190b38&&call_shift(second)==16,"word and shift");
    const uint64_t word=0x1122334455667788ULL;
    check(call_offset(word,full)==0x11223344&&call_offset(word,second)==0x33445566,"offset read from the word");
    check(call_word(word,full,-8)==0xfffffff855667788ULL&&call_word(word,second,-8)==0x1122fffffff87788ULL,"only the offset changes");
    check(call_word(word,full,call_offset(word,full))==word,"round trip");
}
}
int main(){
    reading();refusals();matching();sampling();formatting();relay();patching();
    std::cout<<"Differential probe tests passed: documented layout, refusals, car matching, sampling caps, CSV shape, the register-saving stub and call patching.\n";
}
