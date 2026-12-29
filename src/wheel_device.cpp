#define DIRECTINPUT_VERSION 0x0800
#include "wheel_device.hpp"
#include "wheel_leds.hpp"
#include "wheel_lut.hpp"
#include "trueforce.hpp"
#include <windows.h>
#include "wheel_keys.hpp"
#include <dinput.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <fstream>
#include <sstream>
#include <vector>

namespace motorsport::wheel {
namespace {
// A timer to the millisecond or better, with a way out of the wait.
class Beat {
public:
    Beat():timer_(CreateWaitableTimerExW(nullptr,nullptr,0x00000002 /* high resolution */,TIMER_ALL_ACCESS)) {}
    ~Beat(){if(timer_)CloseHandle(timer_);}
    // False once `stop` is signalled.
    bool wait(HANDLE stop,int64_t microseconds) noexcept {
        LARGE_INTEGER due{};due.QuadPart=-10*std::max<int64_t>(microseconds,1);
        if(timer_&&SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE)){
            const HANDLE both[2]{stop,timer_};
            return WaitForMultipleObjects(2,both,FALSE,100)!=WAIT_OBJECT_0;
        }
        return WaitForSingleObject(stop,1)!=WAIT_OBJECT_0;
    }
private:
    HANDLE timer_;
};
uint64_t microseconds() noexcept {
    LARGE_INTEGER t{},f{};QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return f.QuadPart?uint64_t(t.QuadPart)/uint64_t(f.QuadPart)*1000000ULL+uint64_t(t.QuadPart)%uint64_t(f.QuadPart)*1000000ULL/uint64_t(f.QuadPart):0;
}
std::string read_text(const std::filesystem::path& path) noexcept {
    try {
        std::ifstream in(path);std::ostringstream text;text<<in.rdbuf();
        return text.str();
    }catch(...){return {};}
}
struct Found { GUID id{}; uint16_t vid{},pid{}; bool driving{}; };
BOOL CALLBACK collect(const DIDEVICEINSTANCEW* d,void* into) {
    const DWORD id=d->guidProduct.Data1;
    static_cast<std::vector<Found>*>(into)->push_back({d->guidInstance,uint16_t(id&0xffff),uint16_t(id>>16),
        (d->dwDevType&0xff)==DI8DEVTYPE_DRIVING});
    return DIENUM_CONTINUE;
}
// The wheel's haptic interface, opened for writing, or INVALID_HANDLE_VALUE.
HANDLE open_stream(uint16_t vid,uint16_t pid) noexcept {
    GUID hid;HidD_GetHidGuid(&hid);
    const HDEVINFO set=SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(set==INVALID_HANDLE_VALUE)return INVALID_HANDLE_VALUE;
    HANDLE found=INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA at{};at.cbSize=sizeof(at);
    for(DWORD i=0;found==INVALID_HANDLE_VALUE&&SetupDiEnumDeviceInterfaces(set,nullptr,&hid,i,&at);++i){
        DWORD need=0;
        SetupDiGetDeviceInterfaceDetailW(set,&at,nullptr,0,&need,nullptr);
        if(need<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||need>4096)continue;
        alignas(8) char raw[4096]{};
        auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(raw);
        detail->cbSize=sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if(!SetupDiGetDeviceInterfaceDetailW(set,&at,detail,need,nullptr,nullptr))continue;
        const HANDLE look=CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(look==INVALID_HANDLE_VALUE)continue;
        HIDD_ATTRIBUTES a{};a.Size=sizeof(a);
        PHIDP_PREPARSED_DATA data=nullptr;HIDP_CAPS caps{};
        bool ours=false;
        if(HidD_GetAttributes(look,&a)&&a.VendorID==vid&&a.ProductID==pid&&HidD_GetPreparsedData(look,&data)){
            ours=HidP_GetCaps(data,&caps)==HIDP_STATUS_SUCCESS&&caps.UsagePage==0xfffd&&caps.Usage==0xfd01&&
                caps.OutputReportByteLength==sizeof(tf::Packet);
            HidD_FreePreparsedData(data);
        }
        CloseHandle(look);
        if(ours)found=CreateFileW(detail->DevicePath,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}
bool send(HANDLE h,const tf::Packet& p) noexcept {
    DWORD wrote=0;
    return WriteFile(h,p.data(),DWORD(p.size()),&wrote,nullptr)&&wrote==p.size();
}
// Logitech G25/G27/G29/G923 PS RPM shift-light HID output interface (usage 0001:0004).
HANDLE open_leds(uint16_t vid,uint16_t pid,size_t& out_len) noexcept {
    out_len=0;
    if(!supports_logitech_leds(vid,pid))return INVALID_HANDLE_VALUE;
    GUID hid;HidD_GetHidGuid(&hid);
    const HDEVINFO set=SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(set==INVALID_HANDLE_VALUE)return INVALID_HANDLE_VALUE;
    HANDLE found=INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA at{};at.cbSize=sizeof(at);
    for(DWORD i=0;found==INVALID_HANDLE_VALUE&&SetupDiEnumDeviceInterfaces(set,nullptr,&hid,i,&at);++i){
        DWORD need=0;
        SetupDiGetDeviceInterfaceDetailW(set,&at,nullptr,0,&need,nullptr);
        if(need<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||need>4096)continue;
        alignas(8) char raw[4096]{};
        auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(raw);
        detail->cbSize=sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if(!SetupDiGetDeviceInterfaceDetailW(set,&at,detail,need,nullptr,nullptr))continue;
        const HANDLE look=CreateFileW(detail->DevicePath,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(look==INVALID_HANDLE_VALUE)continue;
        HIDD_ATTRIBUTES a{};a.Size=sizeof(a);
        PHIDP_PREPARSED_DATA data=nullptr;HIDP_CAPS caps{};
        bool ours=false;size_t len=0;
        if(HidD_GetAttributes(look,&a)&&a.VendorID==vid&&a.ProductID==pid&&HidD_GetPreparsedData(look,&data)){
            if(HidP_GetCaps(data,&caps)==HIDP_STATUS_SUCCESS&&caps.UsagePage==0x0001&&caps.Usage==0x0004&&
               caps.OutputReportByteLength>=8&&caps.OutputReportByteLength<=64){
                ours=true;len=caps.OutputReportByteLength;
            }
            HidD_FreePreparsedData(data);
        }
        CloseHandle(look);
        if(ours){
            found=CreateFileW(detail->DevicePath,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
            if(found!=INVALID_HANDLE_VALUE)out_len=len;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}
}

// The DirectInput side, all on the input thread.
struct Device::Input {
    IDirectInput8W* api{};
    IDirectInputDevice8W* device{};
    IDirectInputDevice8W* aux_device{};
    IDirectInputEffect* effect{};
    HANDLE leds{INVALID_HANDLE_VALUE};
    size_t leds_len{};
    uint8_t leds_last{0xffu};
    HWND window{};
    Profile profile{};
    FfbLut lut{};
    int bad_lines{};
    bool exclusive{};
    LONG played{};

    Input() {
        HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&collect),&self);
        if(FAILED(DirectInput8Create(self,DIRECTINPUT_VERSION,IID_IDirectInput8W,reinterpret_cast<void**>(&api),nullptr)))api=nullptr;
        // A window of our own: DirectInput wants one to give the wheel to.
        window=CreateWindowExW(0,L"STATIC",L"larp-motorsport wheel",WS_POPUP,0,0,0,0,nullptr,nullptr,nullptr,nullptr);
    }
    ~Input(){close();if(api)api->Release();if(window)DestroyWindow(window);}
    void set_leds(uint8_t mask) noexcept {
        mask&=0x1fu;
        if(leds==INVALID_HANDLE_VALUE||leds_len<8||leds_len>64||mask==leds_last)return;
        uint8_t pkt[64]{};
        const size_t n=build_logitech_led_report(pkt,leds_len,mask);
        if(!n)return;
        DWORD wrote=0;
        if(WriteFile(leds,pkt,DWORD(n),&wrote,nullptr)&&wrote==DWORD(n))leds_last=mask;
    }
    void close() noexcept {
        set_leds(0);
        if(leds!=INVALID_HANDLE_VALUE){CloseHandle(leds);leds=INVALID_HANDLE_VALUE;}
        leds_len=0;leds_last=0xffu;
        if(effect){effect->Stop();effect->Release();effect=nullptr;}
        if(aux_device){aux_device->Unacquire();aux_device->Release();aux_device=nullptr;}
        if(device){device->Unacquire();device->Release();device=nullptr;}
        lut.clear();
        played=0;
    }
    bool open(const std::filesystem::path& dir,bool forces) noexcept {
        if(!api||!window)return false;
        std::vector<Found> found;
        if(FAILED(api->EnumDevices(DI8DEVCLASS_GAMECTRL,collect,&found,DIEDFL_ATTACHEDONLY)))return false;
        const std::string config=read_text(dir/"wheel.txt");
        uint16_t vid=0,pid=0;
        const bool named=config_device(config,vid,pid);
        const Found* chosen=nullptr;
        for(const auto& f:found){
            if(named?(f.vid==vid&&f.pid==pid):f.driving){chosen=&f;break;}
        }
        if(!chosen)return false;
        profile=profile_for(chosen->vid,chosen->pid);
        try {bad_lines=apply_config(config,profile);}catch(...){bad_lines=1;}
        lut.clear();
        {
            const std::filesystem::path lut_path=profile.lut_file.empty()?(dir/"wheel.lut"):(dir/profile.lut_file);
            const std::string lut_text=read_text(lut_path);
            if(!lut_text.empty())(void)lut.parse(lut_text);
        }
        if(FAILED(api->CreateDevice(chosen->id,&device,nullptr))){device=nullptr;return false;}
        exclusive=forces;
        if(FAILED(device->SetDataFormat(&c_dfDIJoystick2))||
           FAILED(device->SetCooperativeLevel(window,(forces?DISCL_EXCLUSIVE:DISCL_NONEXCLUSIVE)|DISCL_BACKGROUND))){close();return false;}
        // Optional independent secondary USB device (shifter / handbrake / pedals).
        if(profile.aux_vid){
            for(const auto& f:found){
                if(f.vid==profile.aux_vid&&f.pid==profile.aux_pid&&std::memcmp(&f.id,&chosen->id,sizeof(GUID))!=0){
                    if(SUCCEEDED(api->CreateDevice(f.id,&aux_device,nullptr))){
                        if(FAILED(aux_device->SetDataFormat(&c_dfDIJoystick2))||
                           FAILED(aux_device->SetCooperativeLevel(window,DISCL_NONEXCLUSIVE|DISCL_BACKGROUND))||
                           FAILED(aux_device->Acquire())){
                            aux_device->Release();aux_device=nullptr;
                        }
                    }
                    break;
                }
            }
        }
        DIDEVCAPS caps{};caps.dwSize=sizeof(caps);
        if(forces&&SUCCEEDED(device->GetCapabilities(&caps))&&(caps.dwFlags&DIDC_FORCEFEEDBACK)){
            DIPROPDWORD centre{};
            centre.diph={sizeof(centre),sizeof(DIPROPHEADER),0,DIPH_DEVICE};
            centre.dwData=DIPROPAUTOCENTER_OFF;
            device->SetProperty(DIPROP_AUTOCENTER,&centre.diph);
        }
        if(FAILED(device->Acquire())){close();return false;}
        if(forces&&(caps.dwFlags&DIDC_FORCEFEEDBACK)){
            DWORD axis=DIJOFS_X;LONG direction=0;
            DICONSTANTFORCE force{0};
            DIEFFECT e{};
            e.dwSize=sizeof(e);e.dwFlags=DIEFF_CARTESIAN|DIEFF_OBJECTOFFSETS;
            e.dwDuration=INFINITE;e.dwGain=DI_FFNOMINALMAX;e.dwTriggerButton=DIEB_NOTRIGGER;
            e.cAxes=1;e.rgdwAxes=&axis;e.rglDirection=&direction;
            e.cbTypeSpecificParams=sizeof(force);e.lpvTypeSpecificParams=&force;
            if(FAILED(device->CreateEffect(GUID_ConstantForce,&e,&effect,nullptr)))effect=nullptr;
            else effect->Start(1,0);
        }
        if(profile.shift_leds&&supports_logitech_leds(profile.vid,profile.pid)){
            leds=open_leds(profile.vid,profile.pid,leds_len);
            leds_last=0xffu;
            set_leds(0);
        }
        return true;
    }
    bool poll(Raw& raw) noexcept {
        if(!device)return false;
        DIJOYSTATE2 s{};
        device->Poll();
        if(FAILED(device->GetDeviceState(sizeof(s),&s))){
            if(FAILED(device->Acquire()))return false;
            if(effect)effect->Start(1,0);
            device->Poll();
            if(FAILED(device->GetDeviceState(sizeof(s),&s)))return false;
        }
        const LONG axes[8]{s.lX,s.lY,s.lZ,s.lRx,s.lRy,s.lRz,s.rglSlider[0],s.rglSlider[1]};
        for(int i=0;i<8;++i)raw.axis[size_t(i)]=axes[i];
        for(int b=0;b<128;++b)raw.buttons[size_t(b)]=(s.rgbButtons[b]&0x80)!=0;
        const DWORD pov=s.rgdwPOV[0];
        raw.pov=((pov&0xffffu)==0xffffu||pov>=36000)?-1:int32_t(pov);
        return true;
    }
    bool poll_aux(Raw& raw) noexcept {
        if(!aux_device)return false;
        DIJOYSTATE2 s{};
        aux_device->Poll();
        if(FAILED(aux_device->GetDeviceState(sizeof(s),&s))){
            if(FAILED(aux_device->Acquire()))return false;
            aux_device->Poll();
            if(FAILED(aux_device->GetDeviceState(sizeof(s),&s)))return false;
        }
        const LONG axes[8]{s.lX,s.lY,s.lZ,s.lRx,s.lRy,s.lRz,s.rglSlider[0],s.rglSlider[1]};
        for(int i=0;i<8;++i)raw.axis[size_t(i)]=axes[i];
        for(int b=0;b<128;++b)raw.buttons[size_t(b)]=(s.rgbButtons[b]&0x80)!=0;
        raw.pov=-1;
        return true;
    }
    // Positive to the right. DirectInput's own positive pushes a Logitech wheel
    // left as far as known; wheel.txt's ffb_sign turns it round.
    void force(float torque) noexcept {
        if(!effect)return;
        const LONG magnitude=LONG(std::clamp(-torque*float(profile.ffb_sign),-1.f,1.f)*float(DI_FFNOMINALMAX));
        if(magnitude==played)return;
        DICONSTANTFORCE f{magnitude};
        DIEFFECT e{};
        e.dwSize=sizeof(e);e.cbTypeSpecificParams=sizeof(f);e.lpvTypeSpecificParams=&f;
        if(SUCCEEDED(effect->SetParameters(&e,DIEP_TYPESPECIFICPARAMS|DIEP_START)))played=magnitude;
    }
};

Device::Device(std::filesystem::path dir,const WheelPhysics* physics):dir_(std::move(dir)),physics_(physics),wake_(CreateEventW(nullptr,TRUE,FALSE,nullptr)) {
    input_=std::thread([this]{run();});
    haptic_=std::thread([this]{stream();});
}
Device::~Device() {
    stop_=true;
    if(wake_)SetEvent(static_cast<HANDLE>(wake_));
    // The stream first: it ends with its stop packets while the wheel is open.
    if(haptic_.joinable())haptic_.join();
    if(input_.joinable())input_.join();
    if(wake_)CloseHandle(static_cast<HANDLE>(wake_));
}
void Device::want(bool forces,bool trueforce) noexcept {want_forces_=forces;want_stream_=trueforce;}
void Device::bridge_keys(bool allow,bool driving_live) noexcept {
    allow_keys_.store(allow,std::memory_order_relaxed);
    driving_keys_.store(driving_live,std::memory_order_relaxed);
}
bool Device::key_down(int vk) const noexcept {
    if(vk<=0||vk>=256)return false;
    return (held_keys_bits_[size_t(vk>>6)].load(std::memory_order_relaxed)&(uint64_t{1}<<(vk&63)))!=0;
}
void Device::command(const Command& c) noexcept {
    const std::lock_guard lock(mutex_);
    command_=c;command_at_=GetTickCount64();
}
State Device::state() const noexcept {
    const std::lock_guard lock(mutex_);
    return state_;
}
void Device::run() noexcept {
    Input in;
    Beat beat;
    Decoder decoder;
    TyreFfbEngine ffb_engine;
    ForceGuard guard;
    KeyBridge key_bridge;
    uint64_t next_open=0,last_us=microseconds(),failed_since=0;
    float last_position=0.f,speed=0.f;
    const auto sync_held_bits=[this](const KeyBridge& kb){
        for(size_t w=0;w<4;++w){
            uint64_t mask=0;
            for(size_t b=0;b<64;++b)if(kb.is_down(int(w*64+b)))mask|=(uint64_t{1}<<b);
            held_keys_bits_[w].store(mask,std::memory_order_relaxed);
        }
    };
    const auto publish=[this](const State& s){const std::lock_guard lock(mutex_);state_=s;};
    while(!stop_&&beat.wait(static_cast<HANDLE>(wake_),2000)){
        MSG message;
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))DispatchMessageW(&message);
        const uint64_t now=GetTickCount64(),us=microseconds();
        const float seconds=std::clamp(float(us-last_us)*1e-6f,0.0005f,0.05f);
        last_us=us;
        const bool forces=want_forces_.load();
        if(in.device&&in.exclusive!=forces){in.close();next_open=0;}
        State s;
        if(!in.device){
            key_bridge.release_all();sync_held_bits(key_bridge);
            stream_wheel_=0;torque_=0.f;
            if(now<next_open)continue;
            next_open=now+2000;
            if(!in.open(dir_,forces)){s.note=in.api?"no-wheel":"no-directinput";publish(s);continue;}
            decoder.forget();ffb_engine.reset();guard.rest();speed=0.f;failed_since=0;
        }
        Raw raw;
        if(!in.poll(raw)){
            in.set_leds(0);
            key_bridge.release_all();sync_held_bits(key_bridge);
            if(!failed_since)failed_since=now;
            else if(now-failed_since>1000){in.close();next_open=now+2000;}
            s.note="wheel-not-answering";publish(s);torque_=0.f;continue;
        }
        failed_since=0;
        Raw aux_raw{};
        const bool aux_ok=in.poll_aux(aux_raw);
        s.connected=true;s.aux_connected=aux_ok;s.lut_points=in.lut.size();
        s.note="connected";s.profile=in.profile;s.bad_lines=in.bad_lines;s.raw=raw;
        s.reading=decoder.read(raw,in.profile,aux_ok?&aux_raw:nullptr);
        // The wheel's own speed, smoothed over about 20 ms.
        const float position=s.reading.steer;
        speed+=((position-last_position)/seconds-speed)*std::min(seconds/0.02f,1.f);
        last_position=position;
        Command command;uint64_t fed=0;
        {const std::lock_guard lock(mutex_);command=command_;fed=command_at_;}
        const bool fresh_tick=now>=fed&&now-fed<=250;
        const bool fresh_cmd=command.active&&now>=fed&&now-fed<=ForceGuard::stale_ms;
        // Regular-game button navigation runs right here at 500 Hz so it keeps
        // working even when GTA VI pauses its script thread (ESC Pause Menu!).
        DWORD fg_pid=0;GetWindowThreadProcessId(GetForegroundWindow(),&fg_pid);
        const bool fg=(fg_pid==GetCurrentProcessId());
        if(fg&&allow_keys_.load(std::memory_order_relaxed)){
            const bool driving_now=fresh_tick&&driving_keys_.load(std::memory_order_relaxed);
            key_bridge.sync(plan_game_keys(s.reading,in.profile,driving_now));
        }else{
            key_bridge.release_all();
        }
        sync_held_bits(key_bridge);
        s.keys_held=key_bridge.held_count();
        const bool show_leds=in.profile.shift_leds&&fresh_tick&&command.buzz.engine_on&&command.buzz.redline>100.f;
        const uint8_t led_mask=show_leds?rpm_led_mask(command.buzz.rpm,command.buzz.redline,true,now):0u;
        in.set_leds(led_mask);
        s.leds_ok=in.leds!=INVALID_HANDLE_VALUE;
        s.leds_mask=led_mask;
        TyreAxleState axle{};
        uint64_t phys_age=UINT64_MAX;
        const bool phys_fresh=physics_&&physics_->read_axle(now,ForceGuard::stale_ms,axle,phys_age);
        s.physics_fresh=phys_fresh;
        s.surface=phys_fresh?axle.surface:Surface::unknown;
        float torque=0.f;
        if(fresh_cmd){
            FfbFrame frame{};
            frame.motion=command.motion;
            frame.axle=axle;
            frame.engine_on=command.engine_on;
            frame.stalled=command.stalled;
            frame.physics_fresh=phys_fresh;
            frame.speed_mps=command.speed_mps;
            FfbSettings cfg{};
            cfg.model=in.profile.ffb_model;
            cfg.wobble_damper=float(in.profile.wobble_damper)*0.01f;
            cfg.road_detail=float(in.profile.road_detail)*0.01f;
            cfg.wheel_range_deg=float(std::max(in.profile.range,90));
            cfg.lock_deg=float(std::max(command.is_bike?in.profile.bike_turn:in.profile.turn,90));
            // Always evaluate breakdown for live diagnostics; motor receives torque
            // only when enable-wheel-ffb is active and ForceGuard permits it.
            s.ffb_diag=ffb_engine.step(frame,cfg,position,speed,seconds);
            if(in.lut.active())s.ffb_diag.total=in.lut.apply_signed(s.ffb_diag.total);
            if(forces)torque=guard.step(s.ffb_diag.total,float(in.profile.ffb)*0.01f,speed,now,fed,seconds);
            else guard.rest();
        }else{
            ffb_engine.reset();
            guard.rest();
        }
        const bool streaming=streaming_.load();
        // While the stream runs the wheel takes its force from there.
        in.force(streaming?0.f:torque);
        torque_=torque*float(in.profile.ffb_sign);torque_at_=now;
        haptic_percent_=in.profile.haptics;
        stream_wheel_=in.profile.trueforce?(uint32_t(in.profile.vid)<<16|in.profile.pid):0u;
        s.forces=forces&&in.effect!=nullptr;s.streaming=streaming;s.torque=torque;s.cuts=guard.cuts();
        publish(s);
    }
    key_bridge.release_all();sync_held_bits(key_bridge);
    stream_wheel_=0;torque_=0.f;
    State s;s.note="closed";publish(s);
}
void Device::stream() noexcept {
    Beat beat;
    Haptics haptics;
    HANDLE wheel=INVALID_HANDLE_VALUE;
    tf::Window window=tf::quiet();
    uint8_t seq=0;
    uint64_t next_open=0,due=0,quiet_since=0;
    unsigned failures=0;
    bool live=false;
    const HANDLE wake=static_cast<HANDLE>(wake_);
    const auto end_stream=[&]{
        if(!live)return;
        send(wheel,tf::stop(++seq));Sleep(2);send(wheel,tf::arm(++seq));
        live=false;streaming_=false;window=tf::quiet();
    };
    const auto close=[&]{
        end_stream();
        if(wheel!=INVALID_HANDLE_VALUE)CloseHandle(wheel);
        wheel=INVALID_HANDLE_VALUE;
    };
    while(!stop_){
        const uint32_t who=stream_wheel_.load();
        const bool wanted=want_stream_.load()&&want_forces_.load()&&who;
        if(!wanted){
            close();
            if(WaitForSingleObject(wake,50)==WAIT_OBJECT_0)break;
            continue;
        }
        const uint64_t now=GetTickCount64();
        Command command;uint64_t fed=0;
        {const std::lock_guard lock(mutex_);command=command_;fed=command_at_;}
        const bool active=command.active&&now-fed<=ForceGuard::stale_ms;
        if(wheel==INVALID_HANDLE_VALUE){
            if(now<next_open||!active){if(WaitForSingleObject(wake,20)==WAIT_OBJECT_0)break;continue;}
            next_open=now+3000;
            wheel=open_stream(uint16_t(who>>16),uint16_t(who&0xffff));
            if(wheel==INVALID_HANDLE_VALUE)continue;
            bool opened=true;
            const auto opening=tf::opening(900.f);
            for(int pass=0;pass<2&&opened&&!stop_;++pass)
                for(const auto& p:opening){
                    if(!send(wheel,p)){opened=false;break;}
                    if(!beat.wait(wake,2000))break;
                }
            if(!opened){CloseHandle(wheel);wheel=INVALID_HANDLE_VALUE;continue;}
            seq=uint8_t(opening.size());failures=0;due=microseconds();
        }
        if(!active){
            if(!quiet_since)quiet_since=now;
            // Half a second with nothing to say: end the stream, stay ready.
            if(now-quiet_since>500){end_stream();if(WaitForSingleObject(wake,20)==WAIT_OBJECT_0)break;continue;}
        }else quiet_since=0;
        if(!live){live=true;streaming_=true;due=microseconds();}
        const uint64_t us=microseconds();
        due+=1000000/tf::packets_per_second;
        if(due+5000<us)due=us;  // fallen behind: do not burst to catch up
        if(due>us&&!beat.wait(wake,int64_t(due-us)))break;
        float samples[tf::fresh_per_packet]{};
        if(active){
            Buzz buzz=command.buzz;
            TyreAxleState axle{};uint64_t phys_age=UINT64_MAX;
            if(physics_&&physics_->read_axle(now,ForceGuard::stale_ms,axle,phys_age)){
                buzz.surface=axle.surface;
                buzz.comp_kick=axle.comp_speed_diff;
            }
            haptics.render(buzz,float(haptic_percent_.load())*0.01f,samples,tf::fresh_per_packet);
        }
        tf::advance(window,samples,tf::fresh_per_packet);
        const float torque=GetTickCount64()-torque_at_.load()<=ForceGuard::stale_ms&&active?torque_.load():0.f;
        if(send(wheel,tf::stream(++seq,tf::wire(torque),window,tf::fresh_per_packet)))failures=0;
        else if(++failures>20){live=false;streaming_=false;CloseHandle(wheel);wheel=INVALID_HANDLE_VALUE;}
    }
    close();
}
}
