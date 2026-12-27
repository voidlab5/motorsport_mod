#include "tuning_trial.hpp"
#include "top_speed_backend.hpp"
#include "parked_validation.hpp"
#include <vise_natives.hpp>
#include <windows.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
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
// The code bytes build 1.0.2.1 is known by, at their places.
struct Anchor{uint32_t rva;std::array<uint8_t,16> bytes;};
constexpr std::array<uint8_t,16> pool_bytes{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1};
constexpr std::array anchors{
    Anchor{0x00d35050,{0x56,0x48,0x83,0xec,0x20,0xe8,0x76,0x22,0x70,0xff,0x48,0x85,0xc0,0x74,0x1e,0x48}},
    Anchor{0x04504480,{0x56,0x57,0x53,0x48,0x83,0xec,0x30,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x37}},
    Anchor{0x04a8be20,{0x56,0x57,0x48,0x83,0xec,0x38,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x37,0x48}},
    Anchor{0x0310fa10,{0x48,0x83,0xec,0x38,0xc5,0xf8,0x29,0x74,0x24,0x20,0x8b,0x89,0x9c,0x00,0x00,0x00}},
    Anchor{0x04db7a10,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x33,0x81,0xe1}},
    Anchor{0x03d52930,{0xc5,0xfa,0x10,0x81,0x60,0x04,0x00,0x00,0xc5,0xf8,0x2e,0xc1,0x75,0x03,0x7a,0x01}},
    Anchor{0x050572a0,pool_bytes},
    Anchor{0x05199c60,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58}},
    Anchor{0x05056860,pool_bytes},
    Anchor{0x04e24670,pool_bytes},
    Anchor{0x0515d910,pool_bytes},
    Anchor{0x024e58a0,{0x8b,0x81,0xd4,0x00,0x00,0x00,0xff,0xc8,0x39,0xc2,0x41,0x89,0xc1,0x44,0x0f,0x4c}},
    Anchor{0x03d6d9b0,{0x89,0x91,0x54,0x01,0x00,0x00,0xe9,0x95,0x79,0xb7,0x01,0xcc,0xcc,0xcc,0xcc,0xcc}}
};
// The title as a launcher leaves it in memory: a header and those bytes, in an
// image of `size` bytes with nothing else there. One at a time: two would be
// ambiguous.
struct MappedTitle {
    uint8_t* base{};
    explicit MappedTitle(uint32_t size) {
        base=static_cast<uint8_t*>(VirtualAlloc(nullptr,size,MEM_RESERVE,PAGE_NOACCESS));
        require(base!=nullptr,"reserve a stand-in image");
        IMAGE_DOS_HEADER dos{};dos.e_magic=IMAGE_DOS_SIGNATURE;dos.e_lfanew=0x80;
        IMAGE_NT_HEADERS64 nt{};nt.Signature=IMAGE_NT_SIGNATURE;nt.FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;
        nt.FileHeader.TimeDateStamp=0x6af783d4;nt.OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        nt.OptionalHeader.SizeOfImage=size;nt.OptionalHeader.ImageBase=reinterpret_cast<uint64_t>(base);
        write(0,&dos,sizeof(dos));write(0x80,&nt,sizeof(nt));
        for(const auto& a:anchors)write(a.rva,a.bytes.data(),a.bytes.size());
    }
    MappedTitle(const MappedTitle&)=delete;
    ~MappedTitle(){VirtualFree(base,0,MEM_RELEASE);}
    void write(uint32_t rva,const void* data,size_t size) {
        require(VirtualAlloc(base+rva,size,MEM_COMMIT,PAGE_EXECUTE_READWRITE)!=nullptr,"commit stand-in bytes");
        std::memcpy(base+rva,data,size);
    }
    [[nodiscard]] uintptr_t at() const {return reinterpret_cast<uintptr_t>(base);}
};
void title_recognition() {
    constexpr uint32_t title_size=184995840;
    // LarpMoreBetter's native larp.exe: its own sections after the title's, and
    // its 5-byte jump over the first 7 bytes of one of those functions.
    constexpr uint32_t native_size=190074880;
    constexpr std::array<uint8_t,7> jump{0xE9,0x10,0x20,0x30,0x00,0xCC,0xCC};
    MockHost fake;vise_host_api_v1 api{};api.size=sizeof(api);api.abi_major=1;api.abi_minor=1;api.ctx=&fake;
    api.query_capability=capability;api.resolve_native_name=resolve;api.invoke_native=invoke;
    const vise::Host h(&api);
    {
        MappedTitle title(title_size);TopSpeedBackend backend(h);
        require(TopSpeedBackend::locate_image()==title.at(),"the title as Larp maps it");
        require(backend.initialize_prepared(title.at()),"the manual gearbox takes it");
    }
    {
        MappedTitle title(native_size);title.write(0x04504480,jump.data(),jump.size());TopSpeedBackend backend(h);
        require(TopSpeedBackend::locate_image()==title.at(),"LarpMoreBetter's native image");
        require(backend.initialize_prepared(title.at()),"the manual gearbox takes the native image");
    }
    {
        MappedTitle title(title_size-0x1000);
        require(!TopSpeedBackend::locate_image(),"an image smaller than the title");
    }
    {
        MappedTitle title(native_size);const uint8_t other=0xCC;title.write(0x04504480,&other,1);
        require(!TopSpeedBackend::locate_image(),"that function changed by something else");
    }
    {
        MappedTitle title(native_size);title.write(0x04504480,jump.data(),jump.size());
        const uint8_t wrong=0x90;title.write(0x04504480+7,&wrong,1);
        require(!TopSpeedBackend::locate_image(),"the title's bytes after the jump are gone");
    }
    {
        MappedTitle title(native_size);title.write(0x04a8be20,jump.data(),jump.size());
        require(!TopSpeedBackend::locate_image(),"a jump where no launcher is known to put one");
        require(TopSpeedBackend::image_report().find("4a8be20")!=std::string::npos,"the report names what differs");
    }
}
}
int main(){
    title_recognition();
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
