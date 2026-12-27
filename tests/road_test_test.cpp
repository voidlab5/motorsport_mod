#include "road_test.hpp"
#include <bit>
#include <cstdlib>
#include <iostream>
#include <string_view>
using namespace motorsport;
namespace N=vise::natives;
namespace {
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
struct Mock {
    unsigned drives{},clears{},quiet{},caps{},sweeps{};
    float cap{1.f};bool fail_cap{};
    unsigned road_off{},road_on{},road_sweeps{};
    uint64_t array[5+2*4]{0,0,4,0,0, 0x33,0x44, 0,0, 0x77,0x88, 0x55,0x66};
    bool mismatch{},fail_clear{},other_vehicle{};
};
const vise::NativeHandle ped{0x11,0x22},car{0x33,0x44},other{0x55,0x66};
vise_status_t VISE_CALL capability(void*,vise_str_view_t name,int32_t* out){
    const std::string_view key(name.data,name.len);*out=key=="natives"||key=="script_tick";return VISE_OK;
}
vise_status_t VISE_CALL resolve(void* ctx,vise_str_view_t name,uint64_t* out){
    const std::string_view key(name.data,name.len);
    if(key=="PLAYER::PLAYER_PED_ID")*out=N::PLAYER::PLAYER_PED_ID;
    else if(key=="PED::GET_VEHICLE_PED_IS_USING")*out=N::PED::GET_VEHICLE_PED_IS_USING;
    else if(key=="TASK::TASK_VEHICLE_DRIVE_WANDER")*out=N::TASK::TASK_VEHICLE_DRIVE_WANDER;
    else if(key=="TASK::CLEAR_PED_TASKS")*out=N::TASK::CLEAR_PED_TASKS;
    else if(key=="VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME")*out=N::VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME;
    else if(key=="VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME")*out=N::VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME;
    else if(key=="VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME")*out=N::VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME;
    else if(key=="VEHICLE::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP")*out=N::VEHICLE::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP;
    else if(key=="VEHICLE::_CLEAR_AMBIENT_VEHICLE_POPULATION")*out=N::VEHICLE::_CLEAR_AMBIENT_VEHICLE_POPULATION;
    else if(key=="POPULATION::DISABLE_AMBIENT_ROAD_POPULATION")*out=N::POPULATION::DISABLE_AMBIENT_ROAD_POPULATION;
    else if(key=="POPULATION::ENABLE_AMBIENT_ROAD_POPULATION")*out=N::POPULATION::ENABLE_AMBIENT_ROAD_POPULATION;
    else if(key=="POPULATION::_CLEAR_AMBIENT_ROAD_POPULATION")*out=N::POPULATION::_CLEAR_AMBIENT_ROAD_POPULATION;
    else if(key=="PED::GET_PED_NEARBY_VEHICLES")*out=N::PED::GET_PED_NEARBY_VEHICLES;
    else if(key=="ENTITY::DOES_ENTITY_EXIST")*out=N::ENTITY::DOES_ENTITY_EXIST;
    else if(key=="ENTITY::GET_ENTITY_SPEED")*out=N::ENTITY::GET_ENTITY_SPEED;
    else return VISE_ERR_NOT_FOUND;
    if(static_cast<Mock*>(ctx)->mismatch)++*out;
    return VISE_OK;
}
void give(vise_native_ctx_v1* c,vise::NativeHandle h){c->returns[0]=h.lo;c->returns[1]=h.hi;c->return_count=2;}
vise_status_t VISE_CALL invoke(void* ctx,uint64_t hash,vise_native_ctx_v1* c){
    auto& m=*static_cast<Mock*>(ctx);
    if(hash==N::PLAYER::PLAYER_PED_ID){give(c,ped);return VISE_OK;}
    if(hash==N::PED::GET_VEHICLE_PED_IS_USING){give(c,m.other_vehicle?other:car);return VISE_OK;}
    if(hash==N::VEHICLE::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP){
        check(c->arg_count==1,"cap cells");if(m.fail_cap)return VISE_ERR_UNAVAILABLE;
        m.cap=std::bit_cast<float>(static_cast<uint32_t>(c->args[0]));++m.caps;return VISE_OK;
    }
    if(hash==N::VEHICLE::_CLEAR_AMBIENT_VEHICLE_POPULATION){check(c->arg_count==0,"sweep cells");++m.sweeps;return VISE_OK;}
    if(hash==N::POPULATION::DISABLE_AMBIENT_ROAD_POPULATION){check(c->arg_count==2&&c->args[0]==1&&c->args[1]==1,"road off cells");++m.road_off;return VISE_OK;}
    if(hash==N::POPULATION::ENABLE_AMBIENT_ROAD_POPULATION){check(c->arg_count==0,"road on cells");++m.road_on;return VISE_OK;}
    if(hash==N::POPULATION::_CLEAR_AMBIENT_ROAD_POPULATION){check(c->arg_count==0,"road sweep cells");++m.road_sweeps;return VISE_OK;}
    if(hash==N::PED::GET_PED_NEARBY_VEHICLES){
        check(c->arg_count==3&&c->args[0]==ped.lo&&c->args[1]==ped.hi,"nearby cells");
        *reinterpret_cast<uint64_t*>(c->args[2])=reinterpret_cast<uint64_t>(m.array);return VISE_OK;
    }
    // The third slot names a car that no longer exists.
    if(hash==N::ENTITY::DOES_ENTITY_EXIST){c->returns[0]=c->args[0]!=0x77;c->return_count=1;return VISE_OK;}
    if(hash==N::ENTITY::GET_ENTITY_SPEED){c->returns[0]=std::bit_cast<uint32_t>(c->args[0]==car.lo?12.f:0.f);c->return_count=1;return VISE_OK;}
    if(hash==N::TASK::TASK_VEHICLE_DRIVE_WANDER){
        // 7 cells: ped(2), vehicle(2), speed, style flags, bool.
        check(c->arg_count==7&&c->args[0]==ped.lo&&c->args[1]==ped.hi&&c->args[2]==car.lo&&c->args[3]==car.hi,"drive handles");
        check(c->args[4]==std::bit_cast<uint32_t>(40.f)&&c->args[5]==0x104083u&&c->args[6]==0,"drive speed and flags");
        ++m.drives;return VISE_OK;
    }
    if(hash==N::TASK::CLEAR_PED_TASKS){
        // 3 cells in this title: ped(2), bool.
        check(c->arg_count==3&&c->args[0]==ped.lo&&c->args[1]==ped.hi&&c->args[2]==0,"clear tasks cells");
        ++m.clears;return m.fail_clear?VISE_ERR_UNAVAILABLE:VISE_OK;
    }
    if(hash==N::VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME||hash==N::VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME||
       hash==N::VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME){
        check(c->arg_count==1&&c->args[0]==std::bit_cast<uint32_t>(0.f),"zero density");++m.quiet;return VISE_OK;
    }
    check(false,"unexpected native");return VISE_ERR_UNAVAILABLE;
}
}
int main(){
    check(parse_test_command("up",false)==command_up&&parse_test_command("down",true)==command_down&&parse_test_command("disable",true)==command_disable,"shared words");
    check(parse_test_command("enable",false)==command_enable&&parse_test_command("enable",true)==command_none,"a road test is armed by the key only");
    for(const char* w:{"drive-fast","drive-slow","coast","clutch-in","clutch-half","clutch-out"})check(parse_test_command(w,false)==command_none&&parse_test_command(w,true)!=command_none,"driving is road only");
    check(parse_test_command("",true)==command_none&&parse_test_command("drive",true)==command_none,"unknown word");

    RoadSession s;
    check(!s.allowed(false,1000)&&s.allowed(true,1000),"marker gates the session");
    s.end();check(s.allowed(true,1100),"an unstarted session cannot be spent");
    s.start(2000);check(s.allowed(true,2000+RoadSession::duration_ms-1),"inside budget");
    check(!s.allowed(true,2000+RoadSession::duration_ms)&&s.ended(),"budget expires");
    check(!s.allowed(true,2000),"expired stays expired");
    check(!s.allowed(false,3000)&&s.allowed(true,3100),"removing the marker resets");
    s.start(3100);s.end();check(!s.allowed(true,3200),"a stop is final");

    Mock m;vise_host_api_v1 api{};api.size=sizeof(api);api.abi_major=1;api.abi_minor=1;api.ctx=&m;
    api.query_capability=capability;api.resolve_native_name=resolve;api.invoke_native=invoke;
    const vise::Host host(&api);
    AiDriver ai;
    ai.release(host);check(m.clears==0,"nothing to release");
    check(!ai.drive(host,car,-1.f)&&!ai.drive(host,car,100.f)&&!ai.drive(host,{},40.f)&&m.drives==0,"bad arguments refused");
    m.other_vehicle=true;check(!ai.drive(host,car,40.f)&&m.drives==0&&!ai.active(),"only the car the player sits in");m.other_vehicle=false;
    m.mismatch=true;check(!ai.drive(host,car,40.f)&&m.drives==0,"native map mismatch refused");m.mismatch=false;
    check(ai.drive(host,car,40.f)&&ai.active()&&m.drives==1,"drive issued");
    m.fail_clear=true;ai.release(host);check(ai.active()&&m.clears==1,"a failed clear is retried");
    m.fail_clear=false;ai.release(host);check(!ai.active()&&m.clears==2,"released");
    ai.release(host);check(m.clears==2,"released once");
    m.mismatch=true;check(!TrafficOff::available(host),"traffic map mismatch refused");m.mismatch=false;
    check(TrafficOff::available(host),"traffic functions resolved");
    TrafficOff road;
    road.release(host);check(m.caps==0,"nothing to restore before a test");
    m.fail_cap=true;check(!road.hold(host)&&!road.capped()&&m.quiet==0&&m.sweeps==0,"no cap, no sweep");m.fail_cap=false;
    check(road.hold(host)&&road.capped()&&m.cap==0.f&&m.sweeps==1&&m.quiet==3,"capped, swept, zeroed");
    check(road.hold(host)&&m.caps==1&&m.sweeps==1&&m.quiet==6,"cap and sweep once, multipliers every tick");
    m.fail_cap=true;road.release(host);check(road.capped(),"a failed restore is retried");m.fail_cap=false;
    road.release(host);check(!road.capped()&&m.cap==1.f,"stock cap restored");
    road.release(host);check(m.caps==2,"restored once");
    check(m.road_off==1&&m.road_sweeps==1&&m.road_on>=1,"road population switched off once and back on");
    auto seen=nearby_vehicles(host);check(seen.listed==4&&seen.existing==2&&seen.moving==1,"empty and stale slots do not count");
    m.array[2]=9999;check(nearby_vehicles(host).listed==-1,"implausible length refused");m.array[2]=4;
    check(managed_count(0)==-1&&managed_count(0x10000)==-1,"unreadable list");

    TrafficCheck look;TrafficOff other_road;const unsigned offs=m.road_off,ons=m.road_on;
    auto text=look.tick(host,other_road,1000);check(text.find("phase=before")!=std::string::npos&&text.find("before=2\n")!=std::string::npos&&text.find("before_moving=1\n")!=std::string::npos&&!other_road.capped(),"counts before touching traffic");
    check(look.tick(host,other_road,1100).empty(),"samples are spaced");
    m.array[2]=2;text=look.tick(host,other_road,1000+TrafficCheck::before_ms);
    check(other_road.capped()&&m.road_off==offs+1&&text.find("phase=off")!=std::string::npos&&text.find("off_last=1\n")!=std::string::npos&&text.find("series=1/1\n")!=std::string::npos,"road emptied, then counted");
    text=look.tick(host,other_road,1000+TrafficCheck::before_ms+TrafficCheck::off_ms);
    check(!other_road.capped()&&m.road_on==ons+1&&m.cap==1.f&&text.find("phase=done")!=std::string::npos&&text.find("before=2\n")!=std::string::npos,"traffic restored and reported");
    check(look.tick(host,other_road,100000).empty()&&m.road_off==offs+1,"runs once");
    std::cout<<"Road test tests passed: command words, session budget, AI drive, release ABI and traffic off.\n";
}
