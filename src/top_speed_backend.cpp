#include "top_speed_backend.hpp"
#include "tyre_step.hpp"
#include <vise_natives.hpp>
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace motorsport {
namespace {
// The title's own size. A launcher may add sections of its own after it.
constexpr uint32_t image_size=184995840, timestamp=0x6af783d4;
constexpr uintptr_t resolver_rva=0x00d35050, pool_multiplier_rva=0x0abbdfe4,
    pool_table_rva=0x0abbdff0, pool_descriptor_rva=0x0abbe000;
constexpr uintptr_t entity_id_offset=0x9c, modifier_offset=0x460;
constexpr uint32_t verified_multiplier=51, verified_stride=1504;
// `hooked`: how many leading bytes another loader/mod is known to replace with
// a jump of its own (e.g. LarpMoreBetter at 0x04504480, Villain-FPV at 0x05199c60).
struct Signature { uintptr_t rva; std::array<uint8_t,16> bytes; size_t hooked=0; };
bool same(const Signature& s,const std::array<uint8_t,16>& found) noexcept {
    if(found==s.bytes)return true;
    if(!s.hooked||s.hooked>=s.bytes.size())return false;
    const bool jump=found[0]==0xE9||(s.hooked>=6&&found[0]==0xFF&&found[1]==0x25);
    return jump&&std::equal(found.begin()+s.hooked,found.end(),s.bytes.begin()+s.hooked);
}
constexpr std::array signatures{
    Signature{resolver_rva,{0x56,0x48,0x83,0xec,0x20,0xe8,0x76,0x22,0x70,0xff,0x48,0x85,0xc0,0x74,0x1e,0x48}},
    Signature{0x04504480,{0x56,0x57,0x53,0x48,0x83,0xec,0x30,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x37},7},
    Signature{0x04a8be20,{0x56,0x57,0x48,0x83,0xec,0x38,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x37,0x48}},
    Signature{0x0310fa10,{0x48,0x83,0xec,0x38,0xc5,0xf8,0x29,0x74,0x24,0x20,0x8b,0x89,0x9c,0x00,0x00,0x00}},
    Signature{0x04db7a10,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x33,0x81,0xe1}},
    Signature{0x03d52930,{0xc5,0xfa,0x10,0x81,0x60,0x04,0x00,0x00,0xc5,0xf8,0x2e,0xc1,0x75,0x03,0x7a,0x01}}
};
// Independently observed in REA on the exact mapped 1.0.2.1 image.
constexpr std::array control_signatures{
    Signature{0x04ec2d10,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1}},
    Signature{0x04a94350,{0x56,0x57,0x48,0x83,0xec,0x38,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x39,0x48}},
    Signature{0x04a9c890,{0x53,0x48,0x83,0xec,0x30,0x48,0x8b,0x01,0x48,0x8b,0x49,0x08,0x48,0x89,0x44,0x24}},
    Signature{0x04a9c8cc,{0x8b,0x88,0xfc,0x00,0x00,0x00,0x0f,0xb6,0xd3,0xc1,0xe2,0x05,0x83,0xe1,0xdf,0x09}},
    Signature{0x04a9c8d8,{0x83,0xe1,0xdf,0x09,0xd1,0x89,0x88,0xfc,0x00,0x00,0x00,0x48,0x83,0xc4,0x30,0x5b}},
    Signature{0x010488a0,{0xc5,0xfc,0x10,0x02,0xc5,0xfc,0x11,0x41,0x40,0xc6,0x41,0x61,0x01,0xc5,0xf8,0x77}}
};
constexpr std::array traction_signatures{
    Signature{0x04a97bb0,{0x56,0x57,0x48,0x83,0xec,0x38,0x83,0x79,0x10,0x00,0x48,0x89,0xce,0x78,0x45,0x48}},
    Signature{0x04a97e30,{0x48,0x83,0xec,0x38,0x48,0x8b,0x01,0x48,0x8b,0x49,0x08,0x48,0x89,0x44,0x24,0x28}}
};
// Slot accessors and field consumers/writers observed by REA, read-only here.
constexpr std::array drivetrain_signatures{
    Signature{0x05056860,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1}},
    Signature{0x04e24670,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1}},
    Signature{0x0515d910,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1}},
    Signature{0x024e58a0,{0x8b,0x81,0xd4,0x00,0x00,0x00,0xff,0xc8,0x39,0xc2,0x41,0x89,0xc1,0x44,0x0f,0x4c}},
    Signature{0x03d6d9b0,{0x89,0x91,0x54,0x01,0x00,0x00,0xe9,0x95,0x79,0xb7,0x01,0xcc,0xcc,0xcc,0xcc,0xcc}}
};
// Engine component identity and the actual drivetrain-to-gearbox call
// were confirmed by REA; no physics hook is required to read telemetry.
constexpr std::array engine_signatures{
    Signature{0x050572a0,{0x89,0xc8,0x25,0x00,0x00,0x3e,0x00,0x3d,0x00,0x00,0x04,0x00,0x75,0x3a,0x81,0xe1}},
    // Accepts Villain-FPV's 8-byte E9+NOPs entry hook on gearbox update (+0x5199c60).
    Signature{0x05199c60,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58},8}
};
bool region(uintptr_t address,size_t size,bool executable=false,bool writable=false) noexcept {
    if (!address || !size || address>std::numeric_limits<uintptr_t>::max()-size) return false;
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(reinterpret_cast<const void*>(address),&m,sizeof(m)) || m.State!=MEM_COMMIT ||
        (m.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
    const auto b=reinterpret_cast<uintptr_t>(m.BaseAddress);
    if (address<b || address-b>m.RegionSize || size>m.RegionSize-(address-b)) return false;
    const auto p=m.Protect&0xffu;
    const bool read=p==PAGE_READONLY||p==PAGE_READWRITE||p==PAGE_WRITECOPY||
        p==PAGE_EXECUTE_READ||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY;
    const bool exec=p==PAGE_EXECUTE_READ||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY;
    const bool write=p==PAGE_READWRITE||p==PAGE_WRITECOPY||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY;
    return read&&(!executable||exec)&&(!writable||write);
}
template<class T> bool read(uintptr_t address,T& out) noexcept {
    SIZE_T got{};
    return region(address,sizeof(T)) && ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),
        &out,sizeof(T),&got) && got==sizeof(T);
}
template<size_t N> bool check_signatures(uintptr_t base,const std::array<Signature,N>& sigs) noexcept {
    for(const auto& s:sigs){
        std::array<uint8_t,16> bytes{};
        if(!region(base+s.rva,bytes.size(),true)||!read(base+s.rva,bytes)||!same(s,bytes))return false;
    }
    return true;
}
bool image_header(uintptr_t base) noexcept {
    IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{};
    if (!read(base,dos) || dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<0x40 || dos.e_lfanew>0x800 ||
        base>std::numeric_limits<uintptr_t>::max()-static_cast<uintptr_t>(dos.e_lfanew)) return false;
    return read(base+static_cast<uintptr_t>(dos.e_lfanew),nt)&&nt.Signature==IMAGE_NT_SIGNATURE&&
        nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&nt.FileHeader.TimeDateStamp==timestamp&&
        nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC&&nt.OptionalHeader.SizeOfImage>=image_size&&
        detail::image_base_matches(nt.OptionalHeader.ImageBase,base);
}
bool image_matches(uintptr_t base) noexcept {
    if (!base || base>std::numeric_limits<uintptr_t>::max()-image_size || !image_header(base)) return false;
    for (const auto& s:signatures) {
        std::array<uint8_t,16> actual{};
        if (!region(base+s.rva,actual.size(),true) || !read(base+s.rva,actual) || !same(s,actual)) return false;
    }
    return true;
}
// Passive image lookup: the manual backend runs this on a worker; no natives.
// Header + code signatures must uniquely identify the mapped title.
uintptr_t find_image() noexcept {
    SYSTEM_INFO si{}; GetSystemInfo(&si);
    uintptr_t cursor=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    const auto limit=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    uintptr_t found{};
    while(cursor<limit) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<const void*>(cursor),&m,sizeof(m))) break;
        const auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);
        if (m.State==MEM_COMMIT && m.RegionSize>=sizeof(IMAGE_DOS_HEADER) && image_matches(base)) {
            if (found && found!=base) return 0;
            found=base;
        }
        if (!m.RegionSize || base>std::numeric_limits<uintptr_t>::max()-m.RegionSize || base+m.RegionSize<=cursor) break;
        cursor=base+m.RegionSize;
    }
    return found;
}
template<size_t N> void report_signatures(uintptr_t base,const std::array<Signature,N>& sigs,std::string& out) {
    for(const auto& s:sigs){
        std::array<uint8_t,16> b{};
        const bool readable=region(base+s.rva,b.size(),true)&&read(base+s.rva,b);
        if(readable&&same(s,b))continue;
        char line[96];int n=std::snprintf(line,sizeof(line),"; %llx=",static_cast<unsigned long long>(s.rva));
        if(!readable)std::snprintf(line+n,sizeof(line)-n,"unreadable");
        else for(const auto byte:b)n+=std::snprintf(line+n,sizeof(line)-n,"%02x",byte);
        out+=line;
    }
}
std::string describe_images() {
    std::string out;
    SYSTEM_INFO si{}; GetSystemInfo(&si);
    uintptr_t cursor=reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    const auto limit=reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    while(cursor<limit) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<const void*>(cursor),&m,sizeof(m))) break;
        const auto base=reinterpret_cast<uintptr_t>(m.BaseAddress);
        IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{};
        if (m.State==MEM_COMMIT && m.RegionSize>=sizeof(dos) && read(base,dos) && dos.e_magic==IMAGE_DOS_SIGNATURE &&
            dos.e_lfanew>=0x40 && dos.e_lfanew<=0x800 && read(base+dos.e_lfanew,nt) &&
            nt.Signature==IMAGE_NT_SIGNATURE && nt.FileHeader.TimeDateStamp==timestamp) {
            char line[128];
            std::snprintf(line,sizeof(line),"%simage size=%u header base %s",out.empty()?"":" | ",
                nt.OptionalHeader.SizeOfImage,detail::image_base_matches(nt.OptionalHeader.ImageBase,base)?"ok":"differs");
            out+=line;
            report_signatures(base,signatures,out);
            report_signatures(base,engine_signatures,out);
            report_signatures(base,drivetrain_signatures,out);
        }
        if (!m.RegionSize || base>std::numeric_limits<uintptr_t>::max()-m.RegionSize || base+m.RegionSize<=cursor) break;
        cursor=base+m.RegionSize;
    }
    return out.empty()?"no loaded image has this build's time stamp":out;
}
// The observer below only touches proven mapped-image anchors and the
// exact native-resolved vehicle's ECS chain. Avoid repeated kernel-mediated
// reads in the game callback; volatile byte reads and a narrow SEH boundary
// retain fresh double-read checks, fail closed on inaccessible memory.
bool direct_bytes(uintptr_t address,void* out,size_t size) noexcept {
    if(!address||!size||address>std::numeric_limits<uintptr_t>::max()-size)return false;
    __try {auto* to=static_cast<uint8_t*>(out);const auto* from=reinterpret_cast<volatile const uint8_t*>(address);
        for(size_t i=0;i<size;++i)to[i]=from[i];return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
template<class T> bool direct_read(uintptr_t address,T& out) noexcept {return direct_bytes(address,&out,sizeof(T));}
template<size_t N> bool direct_signatures(uintptr_t base,const std::array<Signature,N>& sigs) noexcept {
    for(const auto& s:sigs){std::array<uint8_t,16> b{};if(!direct_read(base+s.rva,b)||!same(s,b))return false;}return true;
}
bool direct_image_matches(uintptr_t base) noexcept {
    if(!base||base>std::numeric_limits<uintptr_t>::max()-image_size)return false;
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    return direct_read(base,dos)&&dos.e_magic==IMAGE_DOS_SIGNATURE&&dos.e_lfanew>=0x40&&dos.e_lfanew<=0x800&&
        direct_read(base+static_cast<uintptr_t>(dos.e_lfanew),nt)&&nt.Signature==IMAGE_NT_SIGNATURE&&
        nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&nt.FileHeader.TimeDateStamp==timestamp&&
        nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC&&nt.OptionalHeader.SizeOfImage>=image_size&&
        detail::image_base_matches(nt.OptionalHeader.ImageBase,base)&&direct_signatures(base,signatures)&&
        direct_signatures(base,engine_signatures)&&direct_signatures(base,drivetrain_signatures);
}
// Keep the SEH boundary in a function with no nontrivial local objects. The
// ABI was observed with the same 16-byte handle in live REA on game threads.
uintptr_t guarded_resolve(uintptr_t fn,const vise::NativeHandle* handle) noexcept {
    using Resolver=uintptr_t (*)(const vise::NativeHandle*);
    __try { return reinterpret_cast<Resolver>(fn)(handle); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool native_map(vise::Host host) noexcept {
    uint64_t hash{}, exists_hash{};
    return host.has_capability("script_tick")&&host.has_natives()&&host.resolve_native_name("VEHICLE::MODIFY_VEHICLE_TOP_SPEED",&hash)==VISE_OK&&
        hash==vise::natives::VEHICLE::MODIFY_VEHICLE_TOP_SPEED&&
        host.resolve_native_name("ENTITY::DOES_ENTITY_EXIST",&exists_hash)==VISE_OK&&
        exists_hash==vise::natives::ENTITY::DOES_ENTITY_EXIST;
}
bool named_native(vise::Host host,const char* name,uint64_t expected) noexcept {
    uint64_t hash{};
    return host.has_capability("script_tick")&&host.has_natives()&&
           host.resolve_native_name(name,&hash)==VISE_OK&&hash==expected;
}
}
detail::NativeModifierResult detail::invoke_top_speed_native(vise::Host host,vise::NativeHandle handle,float value) noexcept {
    NativeModifierResult result{};
    if (!native_map(host)||!handle.valid()||!std::isfinite(value)||value< -99.0f||value>100.0f) return result;
    vise::NativeCall call;
    if (!call.push_handle(handle)||!call.push_f32(value)) return result;
    result.attempted=true;
    result.ok=host.invoke_native(vise::natives::VEHICLE::MODIFY_VEHICLE_TOP_SPEED,call)==VISE_OK;
    return result;
}
detail::NativeModifierResult detail::invoke_reduced_grip_native(vise::Host host,vise::NativeHandle h,bool reduced) noexcept {
    constexpr auto hash=vise::natives::VEHICLE::SET_VEHICLE_REDUCE_GRIP;
    if(!h.valid()||!named_native(host,"VEHICLE::SET_VEHICLE_REDUCE_GRIP",hash))return {};
    vise::NativeCall c;
    if(!c.push_handle(h)||!c.push_bool(reduced))return {};
    return {true,host.invoke_native(hash,c)==VISE_OK};
}
std::optional<float> detail::invoke_wheel_traction_native(vise::Host host,vise::NativeHandle h) noexcept {
    constexpr auto hash=vise::natives::VEHICLE::_GET_VEHICLE_WHEEL_TRACTION;
    if(!h.valid()||!named_native(host,"VEHICLE::_GET_VEHICLE_WHEEL_TRACTION",hash))return {};
    vise::NativeCall c;
    // The live VISE adapter reports its entire fixed-size return buffer.
    // Only the first cell belongs to this scalar native result.
    if(!c.push_handle(h)||host.invoke_native(hash,c)!=VISE_OK||
        c.ctx.return_count<1||c.ctx.return_count>VISE_NATIVE_MAX_RETURNS)return {};
    const auto value=c.return_f32();
    return std::isfinite(value)?std::optional<float>(value):std::nullopt;
}
bool TopSpeedBackend::initialize() noexcept {
    base_=0;
    if (!native_map(host_)) { initialization_reason_="native-name-map-mismatch"; return false; }
    base_=find_image();
    initialization_reason_=base_?"backend-ready":"mapped-image-fingerprint-mismatch-or-ambiguous";
    return base_!=0;
}
uintptr_t TopSpeedBackend::locate_image() noexcept {return find_image();}
std::string TopSpeedBackend::image_report() noexcept {
    try {return describe_images();}catch(...){return {};}
}
bool TopSpeedBackend::initialize_prepared(uintptr_t base) noexcept {
    base_=0;
    if(!native_map(host_)){initialization_reason_="native-name-map-mismatch";return false;}
    if(!direct_image_matches(base)){initialization_reason_="mapped-image-fingerprint-mismatch-or-ambiguous";return false;}
    base_=base;initialization_reason_="backend-ready";return true;
}
bool TopSpeedBackend::matches() const noexcept { return base_&&native_map(host_)&&image_matches(base_); }
bool TopSpeedBackend::exists(vise::NativeHandle h) const noexcept {
    vise::NativeCall c;
    return h.valid()&&c.push_handle(h)&&host_.invoke_native(vise::natives::ENTITY::DOES_ENTITY_EXIST,c)==VISE_OK&&
        c.ctx.return_count>=1&&c.ctx.return_count<=VISE_NATIVE_MAX_RETURNS&&c.return_bool();
}
std::optional<ModifierObservation> TopSpeedBackend::observe(vise::NativeHandle handle) noexcept {
    if (!matches()||!exists(handle)) return {};
    auto entity=guarded_resolve(base_+resolver_rva,&handle);
    if (!entity || entity>std::numeric_limits<uintptr_t>::max()-entity_id_offset-sizeof(uint32_t)) return {};
    ModifierIdentity i{}; i.handle=handle; i.entity=entity;
    if (!read(entity+entity_id_offset,i.entity_id) || (i.entity_id&0x3e0000u)!=0x40000u ||
        !read(base_+pool_multiplier_rva,i.multiplier) || i.multiplier!=verified_multiplier ||
        !read(base_+pool_table_rva,i.table) || !read(base_+pool_descriptor_rva,i.descriptor) ||
        !i.table || !i.descriptor || i.descriptor>std::numeric_limits<uintptr_t>::max()-0x20) return {};
    const uint64_t entry_offset=((uint64_t(i.entity_id&0x1ffffu)*i.multiplier)+1)*2;
    if (i.table>std::numeric_limits<uintptr_t>::max()-entry_offset-sizeof(uint16_t)) return {};
    const auto entry=i.table+static_cast<uintptr_t>(entry_offset);
    uint64_t stride{};
    if (!read(entry,i.index)||i.index==0xffffu||!read(i.descriptor+0x10,i.array)||!i.array||
        !read(i.descriptor+0x18,stride)||stride!=verified_stride) return {};
    i.stride=static_cast<uint32_t>(stride);
    const auto component_offset=uintptr_t(i.index)*i.stride;
    if (i.array>std::numeric_limits<uintptr_t>::max()-component_offset-modifier_offset-sizeof(uint32_t)) return {};
    i.component=i.array+component_offset; i.field=i.component+modifier_offset;
    uint32_t bits{},again_bits{},again_id{},again_multiplier{};
    uint16_t again_index{}; uintptr_t again_table{},again_descriptor{},again_array{}; uint64_t again_stride{};
    if (!region(i.field,sizeof(bits),false,true)||!read(i.field,bits)||
        !read(entity+entity_id_offset,again_id)||again_id!=i.entity_id||
        !read(entry,again_index)||again_index!=i.index||!read(base_+pool_multiplier_rva,again_multiplier)||again_multiplier!=i.multiplier||
        !read(base_+pool_table_rva,again_table)||again_table!=i.table||!read(base_+pool_descriptor_rva,again_descriptor)||again_descriptor!=i.descriptor||
        !read(i.descriptor+0x10,again_array)||again_array!=i.array||!read(i.descriptor+0x18,again_stride)||again_stride!=stride||
        !read(i.field,again_bits)||again_bits!=bits) return {};
    return ModifierObservation{i,bits};
}
ModifierWriteResult TopSpeedBackend::write(const ModifierIdentity& expected,uint32_t expected_bits,float value) noexcept {
    ModifierWriteResult result{};
    if (!std::isfinite(value)||value< -99.0f||value>100.0f) return result;
    const auto before=observe(expected.handle);
    if (!before||before->identity!=expected||before->bits!=expected_bits) return result;
    const auto invoked=detail::invoke_top_speed_native(host_,expected.handle,value);
    result.attempted=invoked.attempted;
    result.native_ok=invoked.ok;
    result.readback=observe(expected.handle);
    return result;
}
std::optional<ControlObservation> TopSpeedBackend::observe_control(vise::NativeHandle h) noexcept {
    const auto original=observe(h);
    if(!original||!check_signatures(base_,control_signatures))return {};
    auto i=original->identity;
    // Same typed pool, verified distinct C0C slot and stride.
    constexpr uintptr_t slot=12, stride=352, flags_offset=0xfc;
    const uint64_t off=(uint64_t(i.entity_id&0x1ffffu)*i.multiplier+slot)*2;
    if(i.table>std::numeric_limits<uintptr_t>::max()-off-sizeof(uint16_t)||
       i.descriptor>std::numeric_limits<uintptr_t>::max()-0xd0)return {};
    const auto entry=i.table+static_cast<uintptr_t>(off);
    uint64_t actual_stride{};
    if(!read(entry,i.index)||i.index==0xffffu||!read(i.descriptor+0xc0,i.array)||!i.array||
       !read(i.descriptor+0xc8,actual_stride)||actual_stride!=stride)return {};
    i.stride=static_cast<uint32_t>(stride);
    const auto offset=uintptr_t(i.index)*stride;
    if(i.array>std::numeric_limits<uintptr_t>::max()-offset-stride)return {};
    i.component=i.array+offset;i.field=i.component+flags_offset;
    ControlObservation out{},again{};
    uintptr_t table{},desc{},array{};uint64_t stride2{};uint32_t id{},mult{};uint16_t index{};
    if(!read(i.component+0xb8,out.power_block)||!read(i.component+0xd9,out.power_active)||
       !region(i.field,sizeof(uint32_t),false,true)||!read(i.field,out.flags)||
       !read(i.entity+entity_id_offset,id)||id!=i.entity_id||
       !read(base_+pool_multiplier_rva,mult)||mult!=i.multiplier||
       !read(base_+pool_table_rva,table)||table!=i.table||
       !read(base_+pool_descriptor_rva,desc)||desc!=i.descriptor||
       !read(entry,index)||index!=i.index||!read(desc+0xc0,array)||array!=i.array||
       !read(desc+0xc8,stride2)||stride2!=stride||
       !read(i.component+0xb8,again.power_block)||again.power_block!=out.power_block||
       !read(i.component+0xd9,again.power_active)||again.power_active!=out.power_active||
       !read(i.field,again.flags)||again.flags!=out.flags)return {};
    out.grip={i,std::bit_cast<uint32_t>((out.flags&0x20u)?1.f:0.f)};
    return out;
}
std::optional<float> TopSpeedBackend::observe_wheel_traction(vise::NativeHandle h) noexcept {
    if(!matches()||!check_signatures(base_,traction_signatures)||!exists(h))return {};
    return detail::invoke_wheel_traction_native(host_,h);
}
namespace {
// The car's component in a pool slot, of at least `least` bytes; 0 without one.
uintptr_t pool_component(const ModifierIdentity& id,uint64_t slot,uint64_t least) noexcept {
    constexpr auto max=std::numeric_limits<uintptr_t>::max();
    const auto offset=((uint64_t(id.entity_id&0x1ffffu)*id.multiplier)+slot)*2;
    uint16_t index{};uintptr_t array{};uint64_t stride{};
    if(id.table>max-offset-2||!direct_read(id.table+offset,index)||index==0xffff||
       !direct_read(id.descriptor+slot*16,array)||!array||!direct_read(id.descriptor+slot*16+8,stride)||
       stride<least||stride>0x4000||array>max-uintptr_t(index)*stride-stride)return 0;
    return array+uintptr_t(index)*stride;
}
// Component slot 50 holds the car's wheels.
struct WheelList { uintptr_t component{},wheels{};int32_t count{}; };
bool wheel_list(const ModifierIdentity& id,WheelList& out) noexcept {
    constexpr uint64_t stride=1024;constexpr uintptr_t slot=50*16;
    constexpr auto max=std::numeric_limits<uintptr_t>::max();
    const auto offset=((uint64_t(id.entity_id&0x1ffffu)*id.multiplier)+50)*2;
    uint16_t index{};uintptr_t components{};uint64_t found{};
    if(id.table>max-offset-2||!direct_read(id.table+offset,index)||index==0xffff||
       !direct_read(id.descriptor+slot,components)||!components||!direct_read(id.descriptor+slot+8,found)||found!=stride||
       components>max-uintptr_t(index)*stride-stride)return false;
    out.component=components+uintptr_t(index)*stride;
    return direct_read(out.component+0x94,out.count)&&out.count>=1&&out.count<=16&&direct_read(out.component+0x98,out.wheels)&&out.wheels;
}
// Each wheel has its radius and, in its drive object, its share of the drive.
// Read only, for the gearing graph.
float driven_radius(const ModifierIdentity& id) noexcept {
    WheelList list{};
    if(!wheel_list(id,list))return 0.f;
    float driven{},all{};int driven_count{},all_count{};
    for(int32_t i=0;i<list.count;++i){
        uintptr_t wheel{},settings{};float radius{},share{};
        if(!direct_read(list.wheels+uintptr_t(i)*8,wheel)||!wheel||!direct_read(wheel+0x1290,radius)||
           !std::isfinite(radius)||radius<=0.1f||radius>=1.5f)continue;
        all+=radius;++all_count;
        if(direct_read(wheel+0x1188,settings)&&settings&&direct_read(settings+8,share)&&share>0.f){driven+=radius;++driven_count;}
    }
    return driven_count?driven/driven_count:all_count?all/all_count:0.f;
}
}
bool TopSpeedBackend::pool_identity(vise::NativeHandle h,ModifierIdentity& id) const noexcept {
    if(!base_||!direct_image_matches(base_)||!exists(h))return false;
    id.handle=h;id.entity=guarded_resolve(base_+resolver_rva,&h);
    constexpr auto max=std::numeric_limits<uintptr_t>::max();
    return id.entity&&id.entity<=max-entity_id_offset-sizeof(uint32_t)&&
       direct_read(id.entity+entity_id_offset,id.entity_id)&&(id.entity_id&0x3e0000u)==0x40000u&&
       direct_read(base_+pool_multiplier_rva,id.multiplier)&&id.multiplier==verified_multiplier&&
       direct_read(base_+pool_table_rva,id.table)&&id.table&&
       direct_read(base_+pool_descriptor_rva,id.descriptor)&&id.descriptor&&id.descriptor<=max-0x330;
}
std::optional<WheelSet> TopSpeedBackend::observe_wheels(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};WheelList list{};uintptr_t first{};
    if(!pool_identity(h,id)||!wheel_list(id,list)||!direct_read(list.wheels,first)||!first)return {};
    return WheelSet{base_,list.component,first};
}
bool TopSpeedBackend::copy(uintptr_t address,void* out,size_t size) noexcept {
    return direct_bytes(address,out,size);
}
std::optional<uintptr_t> TopSpeedBackend::observe_entity(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};
    if(!pool_identity(h,id))return {};
    return id.entity;
}
std::optional<PartsComponent> TopSpeedBackend::observe_parts(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};
    if(!pool_identity(h,id))return {};
    // The mod component reaches to +0x3f0, the figures to the base set at +0x58.
    const auto parts=pool_component(id,30,0x3f0);
    if(!parts)return {};
    return PartsComponent{base_,parts,pool_component(id,23,0x60)};
}
std::optional<uintptr_t> TopSpeedBackend::observe_fuel(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};
    if(!pool_identity(h,id))return {};
    // The slot the title's petrol natives read (0x1450572a0).
    const auto component=pool_component(id,18,0xd0);
    if(!component)return {};
    return component;
}
std::optional<DrivenAxles> TopSpeedBackend::observe_driven(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};WheelList list{};
    if(!pool_identity(h,id)||!wheel_list(id,list))return {};
    DrivenAxles out{};
    for(int32_t i=0;i<list.count;++i){
        uintptr_t wheel{},settings{};float share{};int16_t wheel_id{};
        // The configured share, which stays put when an all-wheel-drive car
        // drops to one axle for a moment.
        if(!direct_read(list.wheels+uintptr_t(i)*8,wheel)||!wheel||!direct_read(wheel+0x11a0,wheel_id)||
           !direct_read(wheel+0x1188,settings)||!settings||!direct_read(settings+4,share))return {};
        if(share>0.f)(wheel_id==30||wheel_id==31?out.front:out.rear)=true;
    }
    return out;
}
std::optional<TyreSet> TopSpeedBackend::observe_tyres(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};WheelList list{};
    if(!pool_identity(h,id)||!wheel_list(id,list))return {};
    TyreSet out{};out.image=base_;
    std::array<float,2> corner{},along{};std::array<int,2> seen{};
    for(int32_t i=0;i<list.count&&i<max_tyres;++i){
        uintptr_t wheel{};int16_t wheel_id{};
        if(!direct_read(list.wheels+uintptr_t(i)*8,wheel)||!wheel||!direct_read(wheel+0x11a0,wheel_id))return {};
        const auto at=static_cast<size_t>(i);
        out.tyre[at]=wheel+tyre_in_wheel;
        out.front[at]=wheel_id==30||wheel_id==31;
        const size_t axle=out.front[at]?0:1;
        uintptr_t handling{};float brake{};
        if(direct_read(wheel+0x1170,handling)&&handling&&direct_read(handling+0xb4,brake)&&brake>0.f&&brake<20.f)out.brake_force=brake;
        TyreCar car{};
        if(tyre_car(out.tyre[at],car)){corner[axle]+=car.cornering;along[axle]+=car.longitudinal;++seen[axle];}
        out.count=i+1;
    }
    if(seen[0]){out.own_front=corner[0]/float(seen[0]);out.long_front=along[0]/float(seen[0]);}
    if(seen[1]){out.own_rear=corner[1]/float(seen[1]);out.long_rear=along[1]/float(seen[1]);}
    return out;
}
std::optional<BrakeSet> TopSpeedBackend::observe_brakes(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};WheelList list{};
    if(!pool_identity(h,id)||!wheel_list(id,list))return {};
    BrakeSet out{};out.image=base_;
    float front_reach{},rear_reach{};int fronts{},rears{};
    for(int32_t i=0;i<list.count&&i<max_brake_wheels;++i){
        uintptr_t wheel{},handling{};float position{},abs_strength{},force{};uint64_t options{};
        if(!direct_read(list.wheels+uintptr_t(i)*8,wheel)||!wheel||
           !direct_read(wheel+0x11b4,position)||!std::isfinite(position)||
           !direct_read(wheel+0x1198,options)||!direct_read(wheel+0x1170,handling)||!handling)return {};
        auto& w=out.wheel[static_cast<size_t>(i)];
        w.wheel=wheel;
        if(!direct_read(wheel+0x1188,w.drive))w.drive=0;
        // The title's brake bias goes by the same sign.
        w.front=position>=0.f;
        if(w.front){front_reach+=position;++fronts;}else{rear_reach-=position;++rears;}
        // The tyre sits in the wheel; its braking grip is the longitudinal figure.
        TyreCar tyre{};
        if(tyre_car(wheel+tyre_in_wheel,tyre))w.grip=tyre.longitudinal;
        w.abs=(options&0x100000u)!=0&&direct_read(handling+0xd8,abs_strength)&&abs_strength>0.f;
        if(direct_read(handling+0xb4,force)&&std::isfinite(force))out.own_force=force;
        out.count=i+1;
    }
    if(!fronts||!rears)return {};
    out.rear_share=rear_weight_share(front_reach/float(fronts),rear_reach/float(rears));
    return out;
}
std::optional<CentreWheels> TopSpeedBackend::observe_centre(vise::NativeHandle h) noexcept {
    ModifierIdentity id{};WheelList list{};
    if(!pool_identity(h,id)||!wheel_list(id,list))return {};
    CentreWheels out{};
    for(int32_t i=0;i<list.count&&i<max_centre_wheels;++i){
        uintptr_t wheel{},drive{};float position{};
        // A wheel without a drive object shares the title's blank one, which is
        // not the car's to write.
        if(!direct_read(list.wheels+uintptr_t(i)*8,wheel)||!wheel||!direct_read(wheel+0x1188,drive)||!drive||
           !direct_read(wheel+0x11b4,position)||!std::isfinite(position))return {};
        // The title's brake bias goes by the same sign.
        out.wheel[static_cast<size_t>(i)]={drive,position>=0.f};
        out.count=i+1;
    }
    return out;
}
std::optional<ManualTarget> TopSpeedBackend::observe_manual_target(vise::NativeHandle h) noexcept {
    // Do not invoke the top-speed observer for a gearbox identity: its C01
    // field, page queries and kernel copies are unnecessary on this path.
    ManualTarget t{};auto& id=t.identity;
    if(!pool_identity(h,id))return {};
    t.image=base_;
    constexpr auto max=std::numeric_limits<uintptr_t>::max();
    const auto offset=((uint64_t(id.entity_id&0x1ffffu)*id.multiplier)+16)*2;
    if(id.table>max-offset-2)return {};
    t.entry=id.table+offset;
    uint64_t stride{},again_stride{};uint16_t index{};uintptr_t array{},table{},desc{};uint32_t entity_id{},mult{};
    uint8_t gearless{};
    if(!direct_read(t.entry,t.index)||t.index==0xffff||!direct_read(id.descriptor+0x100,t.array)||!t.array||
       !direct_read(id.descriptor+0x108,stride)||stride!=264||t.array>max-uintptr_t(t.index)*264-264)return {};
    t.gearbox=t.array+uintptr_t(t.index)*264+0x10;
    id.array=t.array;id.index=t.index;id.stride=264;id.component=t.gearbox-0x10;id.field=t.gearbox+0xd8;
    if(((t.gearbox+0xd8)&7)||!direct_read(t.gearbox+0xf5,gearless)||gearless!=0||
       !direct_read(id.entity+entity_id_offset,entity_id)||entity_id!=id.entity_id||
       !direct_read(base_+pool_multiplier_rva,mult)||mult!=id.multiplier||
       !direct_read(base_+pool_table_rva,table)||table!=id.table||
       !direct_read(base_+pool_descriptor_rva,desc)||desc!=id.descriptor||
       !direct_read(t.entry,index)||index!=t.index||!direct_read(id.descriptor+0x100,array)||array!=t.array||
       !direct_read(id.descriptor+0x108,again_stride)||again_stride!=stride)return {};
    // Component slot 18 is the engine. Without it shifting still works and
    // the revs stay stock.
    constexpr uint64_t engine_stride=536;constexpr uintptr_t engine_slot=18*16;
    const auto engine_offset=((uint64_t(id.entity_id&0x1ffffu)*id.multiplier)+18)*2;
    uint16_t engine_index{};uintptr_t engines{};uint64_t found_stride{};
    if(id.table<=max-engine_offset-2&&direct_read(id.table+engine_offset,engine_index)&&engine_index!=0xffff&&
       direct_read(id.descriptor+engine_slot,engines)&&engines&&direct_read(id.descriptor+engine_slot+8,found_stride)&&
       found_stride==engine_stride&&engines<=max-uintptr_t(engine_index)*engine_stride-engine_stride)
        t.engine=engines+uintptr_t(engine_index)*engine_stride+0xf8;
    t.wheel_radius=driven_radius(id);
    return t;
}
DrivetrainObservation TopSpeedBackend::observe_drivetrain(const ControlObservation& control) noexcept {
    DrivetrainObservation out{};
    const auto& id=control.grip.identity;
    if(!matches()||!check_signatures(base_,drivetrain_signatures)||!exists(id.handle)||
       guarded_resolve(base_+resolver_rva,&id.handle)!=id.entity)return out;
    const auto identity_matches=[&]() noexcept {
        uint32_t entity_id{},mult{};uintptr_t table{},desc{};
        return id.multiplier==verified_multiplier&&read(id.entity+entity_id_offset,entity_id)&&entity_id==id.entity_id&&
            read(base_+pool_multiplier_rva,mult)&&mult==id.multiplier&&
            read(base_+pool_table_rva,table)&&table==id.table&&
            read(base_+pool_descriptor_rva,desc)&&desc==id.descriptor;
    };
    if(!identity_matches())return out;
    // Restrict each reader to the exact independently observed pool stride.
    // Compare fresh component addresses and snapshots around the read.
    const auto component=[&](uint32_t slot,uint64_t expected_stride) noexcept -> uintptr_t {
        const uint64_t entry_offset=((uint64_t(id.entity_id&0x1ffffu)*id.multiplier)+slot)*2;
        const uintptr_t desc_offset=uintptr_t(slot)*16;
        uint16_t index{};uintptr_t array{};uint64_t stride{};
        constexpr auto max=std::numeric_limits<uintptr_t>::max();
        if(id.table>max-entry_offset-sizeof(index)||id.descriptor>max-desc_offset-16||
           !read(id.table+entry_offset,index)||index==0xffffu||
           !read(id.descriptor+desc_offset,array)||!array||
           !read(id.descriptor+desc_offset+8,stride)||stride!=expected_stride)return 0;
        const uintptr_t offset=uintptr_t(index)*static_cast<uintptr_t>(stride);
        if(array>max-offset-stride)return 0;
        return array+offset;
    };
    const auto gear=component(16,264),wheel=component(50,1024),smooth=component(17,12512);
    const auto read_gear=[&](GearObservation& g) noexcept {
        return gear&&read(gear+0xe4,g.count)&&read(gear+0xe8,g.maximum)&&read(gear+0xec,g.minimum)&&
            read(gear+0xd4,g.state_a)&&read(gear+0xdc,g.state_b);
    };
    const auto read_wheel=[&](WheelObservation& w) noexcept {
        return wheel&&read(wheel+0x94,w.count)&&read(wheel+0x154,w.tyre_preset_raw);
    };
    GearObservation g{},g2{};WheelObservation w{},w2{};uint32_t smooth_flags{},smooth_again{};
    if(read_gear(g)&&g.count>0&&g.count<=64&&g.minimum>=0&&g.maximum>=g.minimum&&g.maximum<g.count&&
       gear==component(16,264)&&read_gear(g2)&&g==g2)out.gear=g;
    if(read_wheel(w)&&w.count>0&&w.count<=64&&wheel==component(50,1024)&&read_wheel(w2)&&w==w2)out.wheels=w;
    if(smooth&&read(smooth+0x14,smooth_flags)&&smooth==component(17,12512)&&
       read(smooth+0x14,smooth_again)&&smooth_flags==smooth_again)
        out.smooth_steering=(smooth_flags&0x10000000u)!=0;
    if(check_signatures(base_,engine_signatures)){
        const auto engine=component(18,536);
        const auto read_engine=[&](EngineObservation& v) noexcept {
            return engine&&read(engine+0x12c,v.current_rad_s)&&read(engine+0x16c,v.idle_rad_s)&&
                read(engine+0x168,v.redline_rad_s);
        };
        EngineObservation v{},v2{};
        if(read_engine(v)&&std::isfinite(v.current_rad_s)&&std::isfinite(v.idle_rad_s)&&
           std::isfinite(v.redline_rad_s)&&v.current_rad_s>=0.f&&v.idle_rad_s>=0.f&&
           v.redline_rad_s>v.idle_rad_s&&v.redline_rad_s<5000.f&&
           v.current_rad_s<5000.f&&engine==component(18,536)&&read_engine(v2)&&v==v2)
            out.engine=v;
        const auto read_transmission=[&](TransmissionObservation& t,uintptr_t& ratios) noexcept {
            if(!gear||!read(gear+0xe4,t.count)||t.count<2||t.count>16||
               !read(gear+0xf4,t.reverse)||!read(gear+0xf8,t.first)||
               !read(gear+0x60,t.drive_state)||!read(gear+0x68,t.clutch_current)||
               !read(gear+0x70,t.clutch_target)||!read(gear+0x80,t.shift_timer)||
               !read(gear+0x105,t.gearless)||t.gearless!=0||
               !read(gear+0x38,ratios)||!ratios||ratios%alignof(float)!=0||
               ratios>std::numeric_limits<uintptr_t>::max()-sizeof(float)*static_cast<size_t>(t.count))return false;
            if(t.reverse< -1||t.reverse>=t.count||t.first<0||t.first>=t.count||
               t.drive_state<0||t.drive_state>4||!std::isfinite(t.clutch_current)||
               !std::isfinite(t.clutch_target)||!std::isfinite(t.shift_timer))return false;
            for(int32_t i=0;i<t.count;++i){
                if(!read(ratios+sizeof(float)*static_cast<size_t>(i),t.ratios[static_cast<size_t>(i)])||
                   !std::isfinite(t.ratios[static_cast<size_t>(i)]))return false;
            }
            return true;
        };
        TransmissionObservation t{},t2{};uintptr_t ratios{},ratios2{};
        if(out.gear&&read_transmission(t,ratios)&&t.count==out.gear->count&&
           gear==component(16,264)&&read_transmission(t2,ratios2)&&ratios==ratios2&&t==t2)
            out.transmission=t;
    }
    if(!identity_matches())return {};
    return out;
}
ModifierWriteResult ReducedGripBackend::write(const ModifierIdentity& id,uint32_t expected_bits,float value) noexcept {
    if(value!=0.f&&value!=1.f)return {};
    const auto before=observe(id.handle);
    if(!before||before->identity!=id||before->bits!=expected_bits||
        before->value()==value)return {};
    const auto result=detail::invoke_reduced_grip_native(host_,id.handle,value==1.f);
    return {result.attempted,result.ok,observe(id.handle)};
}
}


