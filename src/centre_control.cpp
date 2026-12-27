#include "centre_control.hpp"
#include "diagnostic_io.hpp"
#include <cstring>
#include <locale>
#include <sstream>
#include <windows.h>

namespace motorsport {
namespace {
struct Title {
    bool read(uintptr_t at,void* out,size_t size) const noexcept {return TopSpeedBackend::copy(at,out,size);}
    bool write(uintptr_t at,const void* from,size_t size) const noexcept {
        __try {std::memcpy(reinterpret_cast<void*>(at),from,size);return true;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
};
}

void CentreControl::use(const CentreBook& book,bool file_ok) noexcept {
    try {book_=book;file_ok_=file_ok;}catch(...){book_.clear();file_ok_=false;}
}
void CentreControl::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool change) noexcept {
    try {
        CentreView view{};view.file_ok=file_ok_;shares_.clear();
        Title title;std::optional<CentreWheels> wheels;int wanted=0;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            wheels=backend->observe_centre(driver->vehicle);
            if(const auto at=book_.find(driver->model);at!=book_.end())wanted=at->second;
        }
        if(wheels){
            view.available=true;
            // The car's own split: what the keeper read, or what the wheels hold
            // while nothing of ours is on them.
            float front=0.f,total=0.f;
            std::ostringstream list;list.imbue(std::locale::classic());
            for(int i=0;i<wheels->count;++i){
                float share{};
                if(!title.read(wheels->wheel[size_t(i)].drive+drive_share,&share,sizeof(share)))share=0.f;
                list<<(i?";":"")<<(wheels->wheel[size_t(i)].front?'f':'r')<<share;
                total+=share;if(wheels->wheel[size_t(i)].front)front+=share;
            }
            shares_=list.str();
            view.state=change?keeper_.apply(title,*wheels,wanted):CentreState::off;
            if(!change)keeper_.restore(title);
            const auto own=keeper_.holding()?keeper_.own().front:total>0.f?front/total:0.f;
            view.own_front=int(own*100.f+0.5f);
        }else keeper_.restore(title);
        view_=view;
        report();
    }catch(...){idle();}
}
void CentreControl::idle() noexcept {
    const bool held=keeper_.holding();
    Title title;keeper_.restore(title);
    if(!held&&!view_.available)return;
    view_={};view_.file_ok=file_ok_;shares_.clear();
    report(true);
}
void CentreControl::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        const auto at=book_.find(view_.model);
        std::ostringstream out;out.imbue(std::locale::classic());
        // shares is what the wheels held before this tick wrote, front f, rear r.
        out<<"schema=motorsport.centre.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nstate="<<centre_state_name(view_.state)
           <<"\nholding="<<keeper_.holding()<<"\nwrites="<<keeper_.writes()<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked
           <<"\nwanted_front="<<(at!=book_.end()?at->second:0)<<"\nown_front="<<view_.own_front<<"\nshares="<<shares_<<'\n';
        (void)diagnostic_io::replace(dir_/"centre-status.txt",out.str());
    }catch(...){}
}
}
