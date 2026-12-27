#include "weight_control.hpp"
#include "diagnostic_io.hpp"
#include <array>
#include <cstring>
#include <locale>
#include <sstream>
#include <windows.h>

namespace motorsport {
namespace {
// 0x140fae400 (preferred): gives a set of figures its own copy of the group of
// one kind, from the model's set, and returns it; the copy it already has
// otherwise. The title frees it when it next builds the car's figures.
constexpr uintptr_t own_group_rva=0x0fae400;
constexpr std::array<uint8_t,21> own_group_bytes{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x48,
    0x8b,0x42,0x20,0x4c,0x89,0xc6,0x85,0xc0,0x0f};
using OwnGroup=uintptr_t(*)(uint64_t kind,uintptr_t model_set,uintptr_t car_set);
struct Title {
    uintptr_t image{};
    bool own_copy(uintptr_t model_set,uintptr_t car_set,uint32_t kind) const noexcept {
        std::array<uint8_t,own_group_bytes.size()> found{};
        if(!image||!model_set||!read(image+own_group_rva,found.data(),found.size())||found!=own_group_bytes)return false;
        __try {return reinterpret_cast<OwnGroup>(image+own_group_rva)(kind,model_set,car_set)!=0;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool read(uintptr_t at,void* out,size_t size) const noexcept {return TopSpeedBackend::copy(at,out,size);}
    bool write(uintptr_t at,const void* from,size_t size) const noexcept {
        __try {std::memcpy(reinterpret_cast<void*>(at),from,size);return true;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
};
// What the physics has for the car, for the status file only: the mass of the
// archetype of the car object's collider.
float body_mass(uintptr_t car) noexcept {
    uintptr_t collider{},archetype{};float mass{};
    if(!TopSpeedBackend::copy(car+0x38,&collider,sizeof(collider))||!collider||
       !TopSpeedBackend::copy(collider+0x08,&archetype,sizeof(archetype))||!archetype||
       !TopSpeedBackend::copy(archetype+0x4c,&mass,sizeof(mass)))return 0.f;
    return mass;
}
}

void WeightControl::use(const std::map<uint64_t,WeightBuild>& builds,bool file_ok) noexcept {
    try {builds_=builds;file_ok_=file_ok;}catch(...){builds_.clear();file_ok_=false;}
}
void WeightControl::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool change) noexcept {
    try {
        WeightView view{};view.file_ok=file_ok_;
        Title title;seen_={};found_=WeightState::off;body_kg_=0.f;
        uintptr_t component{};
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            if(const auto parts=backend->observe_parts(driver->vehicle)){component=parts->figures;title.image=image_=parts->image;}
            if(const auto car=backend->observe_entity(driver->vehicle))body_kg_=body_mass(*car);
            if(const auto at=builds_.find(driver->model);at!=builds_.end())view.build=at->second;
            if(driver->model==burnt_model_)view.build.parts_kg-=burnt_kg_;
        }
        if(component)found_=find_weight(title,component,seen_);
        if(found_==WeightState::applied||found_==WeightState::shared){
            view.available=true;view.stock=seen_.model_mass;view.mass=weight_for(view.stock,view.build);
            view.state=change?keeper_.apply(title,component,view.build):WeightState::off;
            if(!change)keeper_.restore(title);
        }else keeper_.restore(title);
        view_=view;
        report();
    }catch(...){idle();}
}
void WeightControl::idle() noexcept {
    const bool held=keeper_.holding();
    Title title{image_};keeper_.restore(title);
    if(!held&&!view_.available)return;
    view_={};view_.file_ok=file_ok_;seen_={};found_=WeightState::off;body_kg_=0.f;
    report(true);
}
void WeightControl::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::ostringstream out;out.imbue(std::locale::classic());
        const auto& b=view_.build;
        // figures_kg is what the car's own figures held before this tick wrote;
        // body_kg what the physics drives it with.
        out<<"schema=motorsport.weight.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nstate="<<weight_state_name(view_.state)
           <<"\nfound="<<(found_==WeightState::applied?"ok":weight_state_name(found_))
           <<"\nholding="<<keeper_.holding()<<"\nwrites="<<keeper_.writes()<<"\ncopies="<<keeper_.copies()<<"\nsetups="<<builds_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec
           <<"\nparked="<<view_.parked<<"\nbuild=share:"<<b.share<<" parts_kg:"<<b.parts_kg<<" ballast:"<<b.ballast
           <<"\nmodel_kg="<<view_.stock<<"\nwanted_kg="<<view_.mass<<"\nfigures_kg="<<seen_.mass<<"\nbody_kg="<<body_kg_
           <<"\nfigures="<<std::hex<<seen_.group<<"\nmodel_figures="<<seen_.model_group<<std::dec<<'\n';
        (void)diagnostic_io::replace(dir_/"weight-status.txt",out.str());
    }catch(...){}
}
}
