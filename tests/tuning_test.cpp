#include "tuning_trial.hpp"
#include "top_speed_backend.hpp"
#include "parked_validation.hpp"
#include <vise_natives.hpp>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

using namespace motorsport;
using namespace std::chrono_literals;
namespace {
void require(bool b,const char* why){if(!b){std::cerr<<why<<'\n';std::exit(1);}}
constexpr vise::NativeHandle handle{12,34};
const ModifierIdentity identity{handle,0x1000,0x2000,0x3000,0x4000,0x5000,0x5460,0x440021,51,1504,11};
ModifierObservation observation(float value=0.0f){return {identity,std::bit_cast<uint32_t>(value)};}
struct Fake final:ModifierBackend {
    std::optional<ModifierObservation> current=observation();
    std::vector<float> writes;
    bool refuse{},unknown_set{},fail_restore{},bad_result{};
    auto observe(vise::NativeHandle h) noexcept -> std::optional<ModifierObservation> override {
        return current&&current->identity.handle==h?current:std::nullopt;
    }
    ModifierWriteResult write(const ModifierIdentity& expected,uint32_t bits,float value) noexcept override {
        if(!current||current->identity!=expected||current->bits!=bits||refuse)return {};
        writes.push_back(value);
        if(fail_restore&&value==0.0f)return {true,false,current};
        current->bits=std::bit_cast<uint32_t>(value);
        if(unknown_set&&value!=0.0f)return {true,false,std::nullopt};
        return {true,true,bad_result?std::nullopt:current};
    }
};
struct MockHost {
    unsigned calls{};
    bool mismatch{},failure{},script_unavailable{},grip_value{};
    uint32_t traction_count=1;
    float traction_value=0.75f;
};
vise_status_t VISE_CALL capability(void* ctx,vise_str_view_t name,int32_t* out){
    const std::string_view key(name.data,name.len);
    *out=key=="natives"||(key=="script_tick"&&!static_cast<MockHost*>(ctx)->script_unavailable);
    return VISE_OK;
}
vise_status_t VISE_CALL resolve(void* ctx,vise_str_view_t name,uint64_t* out){
    const std::string_view key(name.data,name.len);
    if(key=="VEHICLE::MODIFY_VEHICLE_TOP_SPEED") *out=vise::natives::VEHICLE::MODIFY_VEHICLE_TOP_SPEED;
    else if(key=="ENTITY::DOES_ENTITY_EXIST")*out=vise::natives::ENTITY::DOES_ENTITY_EXIST;
    else if(key=="VEHICLE::SET_VEHICLE_REDUCE_GRIP")*out=vise::natives::VEHICLE::SET_VEHICLE_REDUCE_GRIP;
    else if(key=="VEHICLE::_GET_VEHICLE_WHEEL_TRACTION")*out=vise::natives::VEHICLE::_GET_VEHICLE_WHEEL_TRACTION;
    else return VISE_ERR_NOT_FOUND;
    if(static_cast<MockHost*>(ctx)->mismatch)++*out;
    return VISE_OK;
}
vise_status_t VISE_CALL invoke(void* ctx,uint64_t hash,vise_native_ctx_v1* call){
    auto& h=*static_cast<MockHost*>(ctx);++h.calls;
    if(hash==vise::natives::VEHICLE::SET_VEHICLE_REDUCE_GRIP){
        require(call->arg_count==3&&call->args[0]==handle.lo&&call->args[1]==handle.hi,"grip 2-cell handle ABI");
        require(call->args[2]<=1,"grip bool ABI");
        h.grip_value=call->args[2]!=0;return h.failure?VISE_ERR_UNAVAILABLE:VISE_OK;
    }
    if(hash==vise::natives::VEHICLE::_GET_VEHICLE_WHEEL_TRACTION){
        require(call->arg_count==2&&call->args[0]==handle.lo&&call->args[1]==handle.hi,"traction getter ABI");
        call->returns[0]=std::bit_cast<uint32_t>(h.traction_value);call->return_count=h.traction_count;
        return h.failure?VISE_ERR_UNAVAILABLE:VISE_OK;
    }
    require(hash==0x8B353295CA526C73ULL,"setter hash");
    require(call->arg_count==3&&call->args[0]==handle.lo&&call->args[1]==handle.hi,"2-cell handle ABI");
    require(call->args[2]==std::bit_cast<uint32_t>(-5.0f),"float ABI");
    return h.failure?VISE_ERR_UNAVAILABLE:VISE_OK;
}
}
int main(){
    const auto at=TuningTrial::Time{};
    require(std::abs(EngineObservation::rpm(68.0678406f)-650.0)<0.001,"engine radians/sec to RPM conversion");
    {
        constexpr uintptr_t mapped=0x7ffc838b0000ULL;
        require(detail::image_base_matches(mapped,mapped),"relocated image header accepted");
        require(detail::image_base_matches(0x140000000ULL,mapped),"preferred image header accepted");
        require(!detail::image_base_matches(mapped+0x10000,mapped),"unrelated image base rejected");
        require(!detail::image_base_matches(0x140000000ULL,0),"null mapping rejected");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,-5,1s),"start");
        require(t.state()==TrialState::active&&f.current->value()==-5&&t.set_verified(),"readback active");
        t.tick(at+999ms,f,false);require(t.state()==TrialState::active,"before deadline");
        t.tick(at+1s,f,false);require(t.state()==TrialState::restored&&t.restore_verified()&&f.current->bits==0,"deadline restore");
        require(f.writes==std::vector<float>{-5,0},"one set one restore");
        require(!t.start(at+2s,f,*f.current,-5,1s),"no automatic rearm");
        require(!t.rearm_session(),"file trial stays one-shot");
    }
    {
        Fake f;TuningTrial t;require(t.start_session(at,f,*f.current,-5),"start guarded session");
        require(t.remaining_seconds(at)==600&&t.live_value()==-5,"watchdog and live readback");
        for(int i=1;i<600;++i)t.tick(at+std::chrono::seconds(i),f,false);
        require(t.state()==TrialState::active&&f.writes.size()==1&&t.remaining_seconds(at+599s)==1,"session persists, no repeated setter");
        t.tick(at+600s,f,false);
        require(t.restore_verified()&&t.live_value()==0&&f.writes==std::vector<float>{-5,0},"watchdog exact restore");
        require(t.rearm_session()&&t.state()==TrialState::idle&&!t.set_verified(),"explicit safe rearm only");
        f.current=observation(7.f);
        require(t.start_session(at+601s,f,*f.current,2),"new session uses new baseline");
        t.tick(at+602s,f,true);
        require(t.restore_verified()&&f.current->value()==7.f,"explicit restore of new baseline");
    }
    {
        Fake f;TuningTrial t;require(t.start_session(at,f,*f.current,-5),"session start gap test");
        require(!t.rearm_session(),"active session cannot rearm");
        t.tick(at+3s,f,false);require(t.restore_verified(),"callback gap restores on next valid tick");
    }
    {
        Fake f;TuningTrial t;require(t.start_session(at,f,*f.current,-5),"session start switch test");
        auto prior=f.current;f.current->identity.handle={56,78};
        t.tick(at+1s,f,true);
        require(t.state()==TrialState::restore_pending&&!t.live_value()&&f.writes.size()==1&&!t.rearm_session(),"new car never touched, unresolved session locked");
        f.current=prior;t.tick(at+2s,f,true);require(t.restore_verified(),"old identity returned, restored only old car");
    }
    {
        Fake f;TuningTrial t;require(t.start_session(at,f,*f.current,-5),"session start conflict test");
        f.current=observation(1);t.tick(at+1s,f,false);
        require(t.state()==TrialState::conflict&&!t.rearm_session()&&f.writes.size()==1,"conflict remains locked");
    }
    {
        Fake f;TuningTrial t;f.current->identity.entity_id++;
        require(!t.start(at,f,observation(),-5,1s)&&f.writes.empty(),"wrong identity refuses before set");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,-5,1s),"start missing identity test");
        auto prior=f.current;f.current.reset();t.tick(at+1s,f,true);
        require(t.state()==TrialState::restore_pending&&f.writes.size()==1,"missing entity means no stale write");
        f.current=prior;f.current->identity.entity_id++;t.tick(at+2s,f,true);
        require(t.state()==TrialState::restore_pending&&f.writes.size()==1,"reused index not accepted");
        f.current=prior;t.tick(at+3s,f,true);require(t.restore_verified()&&f.writes.size()==2,"restore on original identity return");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,5,1s),"start cancellation test");
        t.tick(at+20ms,f,true);require(t.restore_verified()&&f.writes==std::vector<float>{5,0},"early cancel/exit restore");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,-5,1s),"start conflict test");
        f.current=observation(3.f);t.tick(at+20ms,f,true);
        require(t.state()==TrialState::conflict&&f.writes.size()==1&&!t.restore_verified(),"foreign modifier not overwritten");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,-5,1s),"start natural restore");
        f.current=observation();t.tick(at+20ms,f,false);require(t.restore_verified()&&f.writes.size()==1,"baseline already restored");
    }
    {
        Fake f;TuningTrial t;f.unknown_set=true;require(!t.start(at,f,*f.current,-5,1s),"uncertain native response not verified");
        require(t.restore_verified()&&f.writes==std::vector<float>{-5,0},"uncertain set restored");
    }
    {
        Fake f;TuningTrial t;f.refuse=true;require(!t.start(at,f,*f.current,-5,1s)&&t.state()==TrialState::refused&&f.writes.empty(),"no invocation no restore write");
    }
    {
        Fake f;TuningTrial t;require(t.start(at,f,*f.current,-5,1s),"start retry test");f.fail_restore=true;
        t.tick(at+1s,f,false);require(t.state()==TrialState::restore_pending&&!t.restore_verified(),"failed restore stays pending");
        f.fail_restore=false;t.tick(at+2s,f,false);require(t.restore_verified()&&f.current->bits==0,"retry succeeds");
    }
    {
        Fake f;TuningTrial t;f.current=observation(12.5f);require(t.start(at,f,*f.current,0.5f,1s),"nonzero baseline");
        t.tick(at+1s,f,false);require(t.restore_verified()&&f.current->bits==std::bit_cast<uint32_t>(12.5f),"exact nonzero baseline restored");
    }
    {
        Fake f;TuningTrial t;require(t.start(at+1s,f,*f.current,-5,1s),"clock test start");t.tick(at,f,false);require(t.restore_verified(),"clock reversal cancels");
    }
    {
        Fake f;TuningTrial t;require(!t.start(at,f,*f.current,-21,1s)&&f.writes.empty(),"delta clamp guard");
        TuningTrial t2;require(!t2.start(at,f,*f.current,-5,61000ms)&&f.writes.empty(),"duration bound");
        TuningTrial t3;require(!t3.start(at,f,*f.current,std::numeric_limits<float>::quiet_NaN(),1s)&&f.writes.empty(),"NaN guard");
    }
    {
        MockHost fake;vise_host_api_v1 api{};api.size=sizeof(api);api.abi_major=1;api.abi_minor=1;api.ctx=&fake;
        api.query_capability=capability;api.resolve_native_name=resolve;api.invoke_native=invoke;
        const vise::Host h(&api);
        auto r=detail::invoke_top_speed_native(h,handle,-5);require(r.attempted&&r.ok&&fake.calls==1,"native hash+ABI");
        fake.failure=true;r=detail::invoke_top_speed_native(h,handle,-5);require(r.attempted&&!r.ok&&fake.calls==2,"native failure propagation");
        fake.mismatch=true;r=detail::invoke_top_speed_native(h,handle,-5);require(!r.attempted&&fake.calls==2,"native map mismatch refused");
        fake.mismatch=false;r=detail::invoke_top_speed_native(h,handle,-100);require(!r.attempted&&fake.calls==2,"float range refused");
        fake.script_unavailable=true;r=detail::invoke_top_speed_native(h,handle,-5);require(!r.attempted&&fake.calls==2,"no live script context refuses native write");
    }
    {
        MockHost fake;vise_host_api_v1 api{};api.size=sizeof(api);api.abi_major=1;api.abi_minor=1;api.ctx=&fake;
        api.query_capability=capability;api.resolve_native_name=resolve;api.invoke_native=invoke;
        const vise::Host h(&api);
        auto r=detail::invoke_reduced_grip_native(h,handle,true);require(r.attempted&&r.ok&&fake.grip_value,"enable grip bool");
        r=detail::invoke_reduced_grip_native(h,handle,false);require(r.attempted&&r.ok&&!fake.grip_value,"restore grip bool");
        require(detail::invoke_wheel_traction_native(h,handle)==0.75f,"traction unpacked f32 return");
        fake.traction_count=VISE_NATIVE_MAX_RETURNS;
        require(detail::invoke_wheel_traction_native(h,handle)==0.75f,"live VISE full return buffer accepted");
        fake.traction_value=0.0f;
        require(detail::invoke_wheel_traction_native(h,handle)==0.0f,"zero is a valid observation");
        fake.traction_count=0;
        require(!detail::invoke_wheel_traction_native(h,handle),"empty return rejected");
        fake.traction_count=VISE_NATIVE_MAX_RETURNS+1;
        require(!detail::invoke_wheel_traction_native(h,handle),"oversized return rejected");
        fake.traction_count=VISE_NATIVE_MAX_RETURNS;
        fake.traction_value=std::numeric_limits<float>::quiet_NaN();
        require(!detail::invoke_wheel_traction_native(h,handle),"nonfinite traction rejected");
        fake.traction_value=0.75f;fake.failure=true;
        require(!detail::invoke_wheel_traction_native(h,handle),"failed native rejected");
        fake.failure=false;
        const auto calls=fake.calls;
        fake.script_unavailable=true;
        require(!detail::invoke_reduced_grip_native(h,handle,true).attempted&&!detail::invoke_wheel_traction_native(h,handle)&&fake.calls==calls,"control natives require live script context");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;
        ParkedValidation run;require(run.start(at,speed,grip,*speed.current,*grip.current),"automated run start");
        require(speed.writes==std::vector<float>{-5}&&grip.writes.empty(),"speed first, no simultaneous writes");
        run.tick(at+1s,speed,grip,false);run.tick(at+2s,speed,grip,false);run.tick(at+3s,speed,grip,false);
        require(speed.writes==std::vector<float>{-5,0}&&grip.writes==std::vector<float>{1},"speed restored before grip");
        run.tick(at+4s,speed,grip,false);run.tick(at+5s,speed,grip,false);run.tick(at+6s,speed,grip,false);
        require(run.phase()==ValidationPhase::passed&&grip.writes==std::vector<float>{1,0},"both exact restores");
        require(!run.start(at+7s,speed,grip,*speed.current,*grip.current),"no automatic repeat");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;
        ParkedValidation run;require(run.start(at,speed,grip,*speed.current,*grip.current),"start cancellation test");
        run.tick(at+1s,speed,grip,true);
        require(run.phase()==ValidationPhase::cancelled&&speed.current->value()==0&&grip.writes.empty(),"moving/exit or request cancellation restores, no second test");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;speed.fail_restore=true;
        ParkedValidation run;require(run.start(at,speed,grip,*speed.current,*grip.current),"start failed restore test");
        run.tick(at+1s,speed,grip,false);run.tick(at+2s,speed,grip,false);run.tick(at+3s,speed,grip,false);
        require(run.pending()&&grip.writes.empty()&&!run.top().restore_verified(),"restore pending blocks next stage");
        speed.fail_restore=false;run.tick(at+4s,speed,grip,true);
        require(run.phase()==ValidationPhase::cancelled&&grip.writes.empty(),"later restore without advancing after cancel");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;grip.current->bits=std::bit_cast<uint32_t>(1.f);
        ParkedValidation run;require(!run.start(at,speed,grip,*speed.current,*grip.current)&&speed.writes.empty(),"existing grip override not overwritten");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;
        ParkedValidation run;require(run.start(at,speed,grip,*speed.current,*grip.current),"start conflict");
        speed.current->bits=std::bit_cast<uint32_t>(4.f);run.tick(at+1s,speed,grip,false);
        require(run.phase()==ValidationPhase::conflict&&run.locked()&&grip.writes.empty(),"conflict locks subsequent writes");
    }
    {
        Fake speed,grip;grip.current->identity.field+=0x1000;
        ParkedValidation run;require(run.start(at,speed,grip,*speed.current,*grip.current),"start cross-parameter check");
        run.tick(at+1s,speed,grip,false);run.tick(at+2s,speed,grip,false);run.tick(at+3s,speed,grip,false);
        speed.current->bits=std::bit_cast<uint32_t>(2.f);
        run.tick(at+4s,speed,grip,false);run.tick(at+5s,speed,grip,false);run.tick(at+6s,speed,grip,false);
        require(run.phase()==ValidationPhase::conflict&&run.locked()&&grip.current->value()==0&&speed.writes.size()==2,
                "cross-parameter drift is not overwritten and pass refused");
    }
    std::cout<<"Tuning tests passed: bounded one-shot, identity gates, deadline/abort, conflicting/uncertain writes, retry, exact restoration, VISE hash and ABI.\n";
}
