#include "engine_audio.hpp"
#include "audio/car_engines.hpp"
#include "audio/game_voice.hpp"
#include "call_watch.hpp"
#include "clutch_pedal.hpp"
#include "diagnostic_io.hpp"
#include "engine_probe.hpp"
#include "exhaust_pipes.hpp"
#include <atomic>
#include <fstream>
#include <locale>
#include <sstream>
#include <thread>
#include <utility>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
constexpr uint64_t lease_ms=1000,max_rows=600000;
// Every exhaust pop of any car starts here, whatever asked for it: the lift,
// the gear changes and the rest are tested in the car's engine sound update
// (0x140837590), and the starter (0x1408407b0) turns away what comes too soon
// after the last one or where the car has no sound for it. Only a pop that does
// start makes this call. The flame at the pipe comes with it.
constexpr uintptr_t flame_site=0x8409e6,flame_target=0x4a72c0;
constexpr uintptr_t settings_level=0x150; // of the sound about to start, dB
using StartSound=uintptr_t(*)(uintptr_t engine,uint64_t asset,uintptr_t handle,uintptr_t settings,uint8_t attached);

double seconds() noexcept {
    static const double per=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return 1./double(f.QuadPart);}();
    LARGE_INTEGER now{};QueryPerformanceCounter(&now);
    return double(now.QuadPart)*per;
}

// Shared with the game's threads. The module is pinned once the relay is
// reachable, so these outlive a hot reload.
audio::Feed feed;
audio::Ring<audio::EngineTick,4096> trace_ticks;
audio::Ring<audio::Flame,256> trace_flames;
std::atomic<uintptr_t> heard_engine{};
std::atomic<uint32_t> heard_entity{},heard_car{};
std::atomic<uint64_t> heard_until{},steps{},cut_steps{},flames_mine{},flames_all{};
std::atomic<uint32_t> last_flame_entity{};
std::atomic<uintptr_t> stock_start{};
CallWatch flame_watch; // script thread only

// The car's entity id, and which flame at what intensity from the effect's
// settings: a count at +0x44 and pairs of name and value from +0x48.
bool read_flame(uintptr_t vehicle,uintptr_t settings,uint32_t& entity,uint32_t& effect,float& intensity) noexcept {
    __try {
        const auto car=*reinterpret_cast<const uintptr_t*>(vehicle+0x40);
        const auto owner=*reinterpret_cast<const uintptr_t*>(car+0xb0);
        entity=*reinterpret_cast<const uint32_t*>(owner+0x9c);
        const uint32_t count=*reinterpret_cast<const uint32_t*>(settings+0x44);
        for(uint32_t i=0;i<count&&i<16;++i){
            const auto at=settings+0x48+uintptr_t(i)*8;
            const uint32_t name=*reinterpret_cast<const uint32_t*>(at);
            if(name==0x56b9106cu)effect=*reinterpret_cast<const uint32_t*>(at+4);
            else if(name==0xefcd993du)intensity=*reinterpret_cast<const float*>(at+4);
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The level the title gives the pop, exchanged for ours.
bool swap_level(uintptr_t settings,float& level) noexcept {
    __try {std::swap(*reinterpret_cast<float*>(settings+settings_level),level);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
uintptr_t flame_call(uintptr_t engine,uint64_t asset,uintptr_t handle,uintptr_t settings,uint8_t attached) {
    flames_all.fetch_add(1,std::memory_order_relaxed);
    uint32_t entity{},effect{};float intensity=-1.f;
    bool unheard=false;float level=-100.f;
    if(GetTickCount64()<=heard_until.load(std::memory_order_relaxed)&&read_flame(engine,settings,entity,effect,intensity)){
        last_flame_entity.store(entity,std::memory_order_relaxed);
        if(entity&&entity==heard_entity.load(std::memory_order_acquire)){
            flames_mine.fetch_add(1,std::memory_order_relaxed);
            const audio::Flame f{seconds(),heard_car.load(std::memory_order_relaxed),effect,intensity};
            (void)feed.flames.push(f);(void)trace_flames.push(f);
        }
        // Started all the same, for whatever else goes with it, but unheard.
        unheard=stock_engine_held(entity)&&swap_level(settings,level);
    }
    const auto result=reinterpret_cast<StartSound>(stock_start.load(std::memory_order_acquire))(engine,asset,handle,settings,attached);
    if(unheard)(void)swap_level(settings,level);
    return result;
}
bool watch_flames(uintptr_t image) noexcept {
    // What loads the arguments before the call.
    constexpr uint8_t before[]={0x48,0x8d,0x7c,0x24,0x28,0xc4,0xc1,0x7a,0x11,0x84,0x24,0x8c,0x03,0x00,0x00,
                                0x49,0x89,0xf8,0x48,0x8b,0x4e,0x10,0xc6,0x44,0x24,0x20,0x01};
    return flame_watch.install(image,flame_site,flame_target,before,reinterpret_cast<uintptr_t>(&flame_call),stock_start);
}
void stop_hearing() noexcept {
    heard_engine.store(0,std::memory_order_release);heard_entity.store(0,std::memory_order_release);
    heard_until.store(0,std::memory_order_relaxed);
}
}

bool hearing_engine(uintptr_t engine) noexcept {
    return engine&&engine==heard_engine.load(std::memory_order_acquire)&&GetTickCount64()<=heard_until.load(std::memory_order_relaxed);
}
void hear_engine_step(uintptr_t engine,float rpm,float throttle,bool cut,float spool,float bar) noexcept {
    audio::EngineTick t;
    __try {
        t.running=*reinterpret_cast<const uint8_t*>(engine+0xec)==1;
        // The title's own misfiring (low fuel, a damaged engine) cuts its
        // engine in pulses; ours cuts with it, pedal down or not.
        cut=cut||*reinterpret_cast<const uint8_t*>(engine+0x94)!=0;
        t.boost=*reinterpret_cast<const float*>(engine+0x44);
    }__except(EXCEPTION_EXECUTE_HANDLER){return;}
    t.at=seconds();t.car=heard_car.load(std::memory_order_relaxed);
    t.rpm=rpm;t.throttle=throttle;t.cut=cut;t.spool=spool;t.bar=bar;
    steps.fetch_add(1,std::memory_order_relaxed);
    if(cut)cut_steps.fetch_add(1,std::memory_order_relaxed);
    (void)feed.ticks.push(t);(void)trace_ticks.push(t);
}

// The synth, either to the sound device or, silent, on a thread of its own that
// asks for a block every 10 ms and throws it away.
struct EngineAudio::Player {
    audio::GameVoice voice{feed,&seconds};
    audio::WasapiOutput output;
    HANDLE quit{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::thread worker;
    const bool aloud;
    explicit Player(bool to_device):aloud(to_device) {
        voice.level=0;
        if(aloud){(void)output.open(voice);return;}
        if(!quit)return;
        worker=std::thread([this]{
            constexpr int rate=48000,frames=480;
            float block[2*frames];
            if(!voice.start(rate))return;
            double due=seconds();
            for(;;){
                due+=double(frames)/rate;
                const double wait=due-seconds();
                if(wait<-.2)due=seconds();
                if(WaitForSingleObject(quit,wait>0?DWORD(wait*1000)+1:0)==WAIT_OBJECT_0)return;
                voice.fill(block);
            }
        });
    }
    ~Player() {
        output.stop();
        if(quit)SetEvent(quit);
        if(worker.joinable())worker.join();
        if(quit)CloseHandle(quit);
    }
};

EngineAudio::EngineAudio(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){
    try {std::ifstream in(dir_/"engine-sound-key.txt");std::string name;std::getline(in,name);
         const auto key=parse_function_key(name,12);if(key.code<0x74||key.code>0x7A)key_=key.code;}catch(...){}
}
EngineAudio::~EngineAudio(){idle();}

// Our engine or the title's, by a key while the game has the keyboard.
void EngineAudio::listen_for_key() noexcept {
    DWORD owner=0;GetWindowThreadProcessId(GetForegroundWindow(),&owner);
    const auto state=GetAsyncKeyState(key_); // the low bit: pressed since last asked
    const bool down=(state&0x8000)!=0;
    if(owner==GetCurrentProcessId()&&!key_down_&&(down||(state&1)))ours_=!ours_;
    key_down_=down;
}
// engine-audio-volume.txt: 0 to 100, looked at once a second.
void EngineAudio::read_volume(uint64_t now) noexcept {
    if(now<next_volume_)return;
    next_volume_=now+1000;
    WIN32_FILE_ATTRIBUTE_DATA file{};
    const bool there=GetFileAttributesExW((dir_/L"engine-audio-volume.txt").c_str(),GetFileExInfoStandard,&file)!=0;
    const uint64_t stamp=there?(uint64_t(file.ftLastWriteTime.dwHighDateTime)<<32|file.ftLastWriteTime.dwLowDateTime):0;
    if(stamp==volume_stamp_)return;
    volume_stamp_=stamp;volume_=audio::gain_of(default_percent);
    if(!there)return;
    std::ifstream in(dir_/L"engine-audio-volume.txt");int percent{};
    if(in>>percent)volume_=audio::gain_of(percent);
}
// The ends the car shows now. Another set counts once it has been read twice:
// parts come and go one at a time while a car is being built.
bool EngineAudio::pipes_changed(uintptr_t image,uint32_t entity,bool new_car,uint64_t now) {
    if(!new_car&&now<next_pipes_)return false;
    next_pipes_=now+500;
    audio::Outlets seen;
    const auto read=[](uintptr_t at,void* out,size_t size){return TopSpeedBackend::copy(at,out,size);};
    const bool known=exhaust::read_outlets(read,image,entity,seen);
    if(new_car){pipes_=next_=known?seen:audio::Outlets{};return true;}
    if(!known||audio::same_pipes(seen,pipes_)){next_=pipes_;return false;}
    const bool settled=audio::same_pipes(seen,next_);
    next_=seen;
    if(settled)pipes_=seen;
    return settled;
}

void EngineAudio::tick(const std::optional<VehicleReading>& driver,uint64_t model,TopSpeedBackend* backend,const Forced& forced,bool aloud) noexcept {
    try {
        running_=true;
        const auto now=GetTickCount64();
        if(aloud){listen_for_key();read_volume(now);}
        std::optional<ManualTarget> car;
        if(driver&&backend)car=backend->observe_manual_target(driver->vehicle);
        EngineFigures figures{};
        bool in_charge=false;
        if(car&&car->engine&&read_engine_figures(car->engine,figures)){
            // Without its flames the engine is still heard.
            (void)watch_flames(car->image);
            const int kit=forced.fitted?forced.charger?2:1:0;
            const bool other=car->identity.entity_id!=entity_||model!=model_;
            const bool pipes=pipes_changed(car->image,car->identity.entity_id,other||!engine_,now);
            if(car->engine!=engine_||other||kit!=kit_||pipes){
                // Another car, or this one with other parts: nothing of the old
                // one may be taken for the new.
                stop_hearing();
                engine_=car->engine;entity_=car->identity.entity_id;model_=model;kit_=kit;++car_;
                const bool known=plausible_rev_range(figures.idle,figures.limit);
                const audio::Target to{car_,audio::engine_of(model),known?figures.idle*engine_rpm_per_rad:0.f,
                                       known?figures.limit*engine_rpm_per_rad:0.f,audio::Kit(kit),pipes_};
                feed.target.put(to);
                if(io::present(L"enable-trace-logs")){
                    std::ostringstream row;row.imbue(std::locale::classic());
                    const double at=seconds();
                    row<<"C,"<<audio::stamp(at)<<','<<car_<<','<<int(to.engine)<<','<<std::hex<<model<<std::dec<<','<<to.idle<<','<<to.redline<<','<<kit<<",,\n";
                    audio::write_rows(row,at,car_,pipes_);
                    if(!header_)header_=io::append(dir_/("engine-audio-feed-"+token_+".csv"),std::string(audio::feed_header)+row.str());
                    else (void)io::append(dir_/("engine-audio-feed-"+token_+".csv"),row.str());
                }
            }
            heard_car.store(car_,std::memory_order_relaxed);
            heard_until.store(now+lease_ms,std::memory_order_relaxed);
            heard_entity.store(entity_,std::memory_order_release);
            heard_engine.store(engine_,std::memory_order_release);
            if(player_&&player_->aloud!=aloud){stock_.give_back();player_.reset();}
            if(!player_){player_=std::make_unique<Player>(aloud);blocks_=0;}
            // The title's engine goes quiet only while ours can be heard: the
            // device runs, the engine is the one of this car, and the steps
            // come. In a pause they stop too, but so do the title's updates.
            const auto& s=player_->voice.stats();
            const auto blocks=s.blocks.load(),taken=steps.load(),passed=stock_engine_stats().updates;
            if(blocks!=blocks_){blocks_=blocks;blocks_at_=now;}
            if(taken!=steps_){steps_=taken;updates_=passed;}
            in_charge=aloud&&ours_&&player_->output.hz>0&&now-blocks_at_<500&&s.car==car_&&passed-updates_<2000;
            in_charge=in_charge&&stock_.hold(car->image,entity_);
        }else {stop_hearing();engine_=0;}
        if(!in_charge)stock_.give_back();
        if(player_)player_->voice.level=in_charge?volume_:0.f;
        in_charge_=in_charge;
        write_trace();
        report();
    }catch(...){idle();}
}
void EngineAudio::idle() noexcept {
    if(!running_&&!player_&&!flame_watch.on())return;
    stop_hearing();
    // The title's engine first, then ours away.
    stock_.release();flame_watch.release();
    player_.reset();
    engine_=0;entity_=0;model_=0;running_=in_charge_=false;
    write_trace();report(true);
}
void EngineAudio::write_trace() noexcept {
    try {
        const bool log=io::present(L"enable-trace-logs");
        std::ostringstream out;out.imbue(std::locale::classic());
        audio::EngineTick t;audio::Flame f;
        const auto rows=rows_;
        while(trace_ticks.pop(t))if(log&&rows_<max_rows){++rows_;audio::write_row(out,t);}
        while(trace_flames.pop(f))if(log&&rows_<max_rows){++rows_;audio::write_row(out,f);}
        if(log&&header_&&rows_>rows)(void)io::append(dir_/("engine-audio-feed-"+token_+".csv"),out.str());
    }catch(...){}
}
void EngineAudio::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+500;
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.engine-audio.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nmode="<<(!player_?"off":!player_->aloud?"silent":ours_?"ours":"stock")
           <<"\nflame_hook="<<flame_watch.reason()<<"\nflame_installed="<<flame_watch.on()<<"\nfault="<<(flame_watch.fault()||stock_.fault())
           <<"\nhearing="<<(heard_engine.load()!=0)<<"\nmodel="<<std::hex<<model_<<std::dec<<"\ncar="<<car_
           <<"\nsteps="<<steps.load()<<"\ncut_steps="<<cut_steps.load()<<"\nflames_mine="<<flames_mine.load()<<"\nflames_all="<<flames_all.load()<<"\nentity="<<std::hex<<entity_<<"\nlast_flame_entity="<<last_flame_entity.load()<<std::dec
           <<"\ntrace_rows="<<rows_<<"\ntrace_dropped="<<trace_ticks.dropped()<<"\nfeed_dropped="<<feed.ticks.dropped()<<'\n';
        const auto held=stock_engine_stats();
        out<<"stock_hook="<<stock_.reason()<<"\nstock_quiet="<<in_charge_<<"\nstock_gain="<<held.gain<<"\nstock_sounds="<<held.sounds<<"\nstock_db=";
        for(const float db:held.own_db)out<<db<<' ';
        out<<"\nstock_updates="<<held.updates<<"\nstock_quieted="<<held.quieted<<"\nstock_faults="<<held.faults
           <<"\nvolume="<<volume_<<"\npipes="<<pipes_.count<<"\npipe_places=";
        for(int i=0;i<pipes_.count;++i)out<<pipes_.at[i].right<<'/'<<pipes_.at[i].forward<<'/'<<pipes_.at[i].up<<' ';
        out<<'\n';
        if(player_){
            const auto& s=player_->voice.stats();
            out<<"device_hz="<<player_->output.hz.load()<<"\ndevice_error="<<std::hex<<uint32_t(player_->output.error.load())<<std::dec<<"\nvoice_pipes="<<s.pipes.load()<<'\n';
            const auto engine=s.engine.load();
            out<<"engine="<<(engine<audio::engine_count?audio::engines[engine].name:"none")<<"\nvoice_rpm="<<s.rpm.load()<<"\nvoice_throttle="<<s.throttle.load()
               <<"\nvoice_gain="<<s.gain.load()<<"\nblocks="<<s.blocks.load()<<"\nworst_block_ms="<<s.worst_block_ms.load()<<"\npeak="<<s.peak.load()
               <<"\nbehind_ms="<<s.behind_ms.load()<<"\ndelay_ms="<<s.delay_ms.load()<<"\nlongest_step_ms="<<s.longest_step_ms.load()<<"\nticks="<<s.ticks.load()<<"\nlate="<<s.late.load()
               <<"\ngaps="<<s.gaps.load()<<"\nclock_jumps="<<s.clock_jumps.load()<<"\ncars="<<s.cars.load()<<"\nflames="<<s.flames.load()
               <<"\nbangs="<<s.bangs.load()<<"\nstale_flames="<<s.stale_flames.load()<<"\ninvalid="<<s.invalid.load()<<'\n';
        }
        (void)io::replace(dir_/"engine-audio-status.txt",out.str());
    }catch(...){}
}
}
