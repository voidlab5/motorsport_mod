#include "diagnostic_io.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
namespace motorsport::diagnostic_io {
namespace {
using namespace std::chrono_literals;
constexpr std::array<std::wstring_view,61> markers{L"enable-diagnostics",L"enable-experimental-top-speed",L"enable-automated-validation",L"enable-experimental-reduced-grip",L"enable-control-diagnostics",L"enable-handling-menu",L"top-speed-cancel",L"top-speed-request.txt",L"validation-request.txt",L"enable-experimental-manual",L"enable-manual-writes",L"enable-manual-test",L"manual-request.txt",L"enable-experimental-shift-timing",L"shift-timing-slow",L"shift-timing-fast",L"enable-clutch-probe",L"enable-manual-road-test",L"enable-experimental-clutch",L"enable-experimental-ref-launch",L"enable-traffic-check",L"enable-input-trace",L"enable-diff-probe",L"enable-experimental-differential",L"enable-experimental-tyres",L"enable-experimental-brakes",L"enable-experimental-suspension",L"enable-engine-probe",L"enable-experimental-engine",L"enable-parts-probe",L"enable-experimental-native-parts",L"enable-engine-audio-probe",L"enable-engine-audio",L"enable-nitrous-probe",L"enable-experimental-drivetrain",L"enable-drivetrain-probe",L"enable-experimental-weight",L"enable-weight-probe",L"enable-experimental-aero",L"enable-aero-probe",L"enable-experimental-centre",L"enable-centre-probe",L"enable-experimental-alignment",L"enable-experimental-aids",L"enable-test-fuel",L"enable-test-engine-start",L"enable-experimental-figures",L"enable-figures-probe",L"enable-experimental-money",L"enable-experimental-gtauto",L"enable-shop-test",L"enable-experimental-shop-ui",L"enable-experimental-cameras",L"enable-experimental-hud",L"enable-experimental-wheel",L"enable-wheel-ffb",L"enable-wheel-trueforce",L"enable-wheel-steer-test",L"enable-experimental-pad",L"enable-wheel-samples",L"enable-trace-logs"};
// One bit each, and one for the background marker.
static_assert(markers.size()<64);
constexpr uint64_t bit(size_t i) noexcept {return uint64_t{1}<<i;}
constexpr auto background=L"enable-background-diagnostics";
struct Work{std::filesystem::path path;std::string data;bool append;};
std::mutex mutex;std::condition_variable cv;std::deque<Work> queue;std::thread worker;
std::filesystem::path directory;std::atomic<uint64_t> sampled{};std::atomic<uint64_t> bits{};
std::atomic<bool> fault{},running{};bool stopping{};
std::mutex request_mutex;std::string manual_command,parts_command,shop_command;
// The file someone else may change. `text` is shared; `time` and `seen`
// belong to the worker thread.
struct Watch {
    std::wstring_view name;
    std::string text;std::atomic<uint64_t> version{};
    std::filesystem::file_time_type time{};bool seen{};
};
Watch watch{watched_name};
void scan_watched() noexcept {
    try {
        const auto path=directory/watch.name;std::error_code ec;
        const auto time=std::filesystem::last_write_time(path,ec);
        const bool exists=!ec;
        if(exists?(watch.seen&&time==watch.time):!watch.seen)return;
        std::string text;
        if(exists){
            const auto size=std::filesystem::file_size(path,ec);
            if(ec)return;
            if(size<=watched_limit){
                std::ifstream in(path,std::ios::binary);
                if(!in)return;
                text.assign(std::istreambuf_iterator<char>(in),{});
            }else text="?";
        }
        {std::lock_guard lk(request_mutex);watch.text=std::move(text);}
        watch.seen=exists;watch.time=time;watch.version.fetch_add(1,std::memory_order_release);
    }catch(...){}
}
void scan() noexcept {
    try {
        uint64_t b=0;std::error_code ec;
        for(size_t i=0;i<markers.size();++i){ec.clear();if(std::filesystem::is_regular_file(directory/markers[i],ec)&&!ec)b|=bit(i);}
        ec.clear();if(std::filesystem::is_regular_file(directory/background,ec)&&!ec)b|=bit(markers.size());
        // Bounded command read on the I/O thread only, never on a game tick.
        std::string command;
        if((b&(bit(11)|bit(17)))&&(b&bit(12))){
            const auto path=directory/L"manual-request.txt";ec.clear();const auto size=std::filesystem::file_size(path,ec);
            if(!ec&&size>0&&size<=256){std::ifstream in(path,std::ios::binary);char data[257]{};in.read(data,257);const auto n=in.gcount();if(n>0&&n<=256)command.assign(data,static_cast<size_t>(n));}
        }
        std::string part;
        // Only with the parts probe switched on (marker 29).
        if(b&bit(29)){
            const auto path=directory/L"parts-test-request.txt";ec.clear();const auto size=std::filesystem::file_size(path,ec);
            if(!ec&&size>0&&size<=256){std::ifstream in(path,std::ios::binary);part.assign(std::istreambuf_iterator<char>(in),{});if(part.size()>256)part.clear();}
        }
        std::string shop;
        // Only with the shop test switched on (marker 50).
        if(b&bit(50)){
            const auto path=directory/L"shop-test-request.txt";ec.clear();const auto size=std::filesystem::file_size(path,ec);
            if(!ec&&size>0&&size<=256){std::ifstream in(path,std::ios::binary);shop.assign(std::istreambuf_iterator<char>(in),{});if(shop.size()>256)shop.clear();}
        }
        {std::lock_guard lk(request_mutex);manual_command=std::move(command);parts_command=std::move(part);shop_command=std::move(shop);}
        scan_watched();
        bits.store(b,std::memory_order_relaxed);sampled.store(GetTickCount64(),std::memory_order_release);
    }catch(...){sampled=0;fault=true;}
}
// A reader of the old file (a test script, a scanner) blocks the swap for a
// moment; only a lasting refusal is a fault.
bool publish(const std::filesystem::path& from,const std::filesystem::path& to) noexcept {
    for(int attempt=0;attempt<40;++attempt){
        if(MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING))return true;
        const auto error=GetLastError();
        if(error!=ERROR_ACCESS_DENIED&&error!=ERROR_SHARING_VIOLATION)break;
        Sleep(5);
    }
    return false;
}
void run() noexcept {
    try {
        auto next=std::chrono::steady_clock::now();
        for(;;){
            if(std::chrono::steady_clock::now()>=next){scan();next=std::chrono::steady_clock::now()+150ms;}
            Work job{};
            {std::unique_lock lk(mutex);cv.wait_until(lk,next,[]{return stopping||!queue.empty();});
                if(queue.empty()){if(stopping)break;continue;}
                job=std::move(queue.front());queue.pop_front();}
            if(job.append){std::ofstream out(job.path,std::ios::binary|std::ios::app);out<<job.data;out.close();if(!out)fault=true;}
            else {auto tmp=job.path;tmp+=L".tmp";std::ofstream out(tmp,std::ios::binary|std::ios::trunc);out<<job.data;out.close();
                if(!out||!publish(tmp,job.path))fault=true;
                else if(job.path==directory/watch.name){
                    std::error_code ec;const auto time=std::filesystem::last_write_time(job.path,ec);
                    if(!ec){watch.time=time;watch.seen=true;}
                }}
        }
    }catch(...){fault=true;sampled=0;}running=false;
}
bool post(const std::filesystem::path& path,std::string data,bool append_mode) noexcept {
    try {
        std::lock_guard lk(mutex);if(!running||stopping||fault)return false;
        if(!append_mode){for(auto& job:queue)if(!job.append&&job.path==path){job.data=std::move(data);return true;}}
        else if(!queue.empty()&&queue.back().append&&queue.back().path==path&&queue.back().data.size()+data.size()<65536){queue.back().data+=data;return true;}
        if(queue.size()>=256){fault=true;return false;}
        queue.push_back({path,std::move(data),append_mode});cv.notify_one();return true;
    }catch(...){fault=true;return false;}
}
}
bool start(const std::filesystem::path& path) noexcept {
    try {if(worker.joinable())return false;directory=path;fault=false;sampled=0;bits=0;stopping=false;queue.clear();
        watch.text.clear();watch.version=0;watch.seen=false;
        running=true;worker=std::thread(run);return true;}
    catch(...){running=false;fault=true;return false;}
}
void stop() noexcept { {std::lock_guard lk(mutex);stopping=true;cv.notify_one();} if(worker.joinable())worker.join();sampled=0;bits=0; }
bool failed() noexcept {return fault.load();}
bool present(std::wstring_view name) noexcept {
    const auto at=sampled.load(std::memory_order_acquire),now=GetTickCount64();
    // Stale authorization cannot persist; treat cancel as present in this case.
    if(!at||now<at||now-at>1000||fault)return name==L"top-speed-cancel";
    const auto b=bits.load(std::memory_order_relaxed);
    for(size_t i=0;i<markers.size();++i)if(name==markers[i])return (b&bit(i))!=0;
    return name==background&&(b&bit(markers.size()))!=0;
}
std::string manual_request() noexcept {
    try {if((!present(L"enable-manual-test")&&!present(L"enable-manual-road-test"))||!present(L"manual-request.txt"))return {};std::unique_lock lk(request_mutex,std::try_to_lock);return lk.owns_lock()?manual_command:std::string{};}catch(...){return {};}
}
std::string parts_request() noexcept {
    try {if(!present(L"enable-parts-probe"))return {};std::unique_lock lk(request_mutex,std::try_to_lock);return lk.owns_lock()?parts_command:std::string{};}catch(...){return {};}
}
std::string shop_request() noexcept {
    try {if(!present(L"enable-shop-test"))return {};std::unique_lock lk(request_mutex,std::try_to_lock);return lk.owns_lock()?shop_command:std::string{};}catch(...){return {};}
}
bool watched_changed(uint64_t& version,std::string& text) noexcept {
    try {
        const auto now=watch.version.load(std::memory_order_acquire);
        if(now==version)return false;
        std::unique_lock lk(request_mutex,std::try_to_lock);
        if(!lk.owns_lock())return false;
        text=watch.text;version=now;return true;
    }catch(...){return false;}
}
bool replace(const std::filesystem::path& p,std::string data) noexcept {return post(p,std::move(data),false);}
bool append(const std::filesystem::path& p,std::string data) noexcept {return post(p,std::move(data),true);}
}

