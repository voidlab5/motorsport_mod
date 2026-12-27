// Expected behaviour comes from docs/REFERENCE_IMPLEMENTATION_PLAN.md step 8, the reference's
// data (a stage leaves a share of the car's weight, the carbon bonnet and light
// windows take kilograms off, ballast adds them, the reference's set-up takes the share
// first), the file format in src/weight.hpp, and the title's figures as
// docs/WEIGHT_PARTS.md gives them: the component holds the car's own set at
// +0x10 and points at the model's at +0x58; a set lists its groups; the body
// group's type answers b4e0f8b0 and holds the mass at +8.
#include "weight.hpp"
#include "weight_menu.hpp"
#include "garage.hpp"
#include "host_overlay_client.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool near(float a,float b,float within=0.001f){return std::abs(a-b)<=within;}
// The reference's medians for its three stages, and its bonnet and windows.
constexpr WeightPart stage_one{920,0},stage_three{840,0},bonnet{1000,-5},windows{1000,-10};
WeightTable figures(){return {{"weight-1",stage_one},{"weight-2",{880,0}},{"weight-3",stage_three},
    {"carbon-bonnet",bonnet},{"light-windows",windows}};}

void file_checks(){
    const auto table=read_weight_figures("motorsport-ref-weight-v1\n# part permille kg\r\nweight-1 920 0\r\ncarbon-bonnet 1000 -5\n\n");
    require(table&&table->size()==2&&table->at("weight-1")==stage_one&&table->at("carbon-bonnet")==bonnet,"two figures a part");
    require(!read_weight_figures("weight-1 920 0\n")&&!read_weight_figures(""),"a header");
    for(const char* bad:{"weight-1 920","weight-1 920 0 1","weight-1 920 x","weight-1 499 0","weight-1 1001 0",
            "weight-1 1000 1","weight-1 1000 -201","weight-1  920 0"})
        require(!read_weight_figures(std::string("motorsport-ref-weight-v1\n")+bad+"\n"),bad);
    require(!read_weight_figures("motorsport-ref-weight-v1\nx 900 0\nx 900 0\n"),"a part once");
}
void arithmetic_checks(){
    WeightBuild b{};
    require(!changes_weight(b)&&weight_for(1560.f,b)==1560.f,"nothing fitted changes nothing");
    fit_weight(b,stage_three);fit_weight(b,bonnet);fit_weight(b,windows);
    // 1560 x 0.84 - 5 - 10.
    require(changes_weight(b)&&near(weight_for(1560.f,b),1295.4f),"share first, then the kilograms");
    b.ballast=100;require(near(weight_for(1560.f,b),1395.4f),"and ballast");
    require(weight_for(200.f,WeightBuild{1.f,0,200})==400.f,"never over twice its own");
    require(weight_for(20.f,WeightBuild{0.84f,-15,0})==10.f,"nor under half");

}

// The title's memory: figures components with their sets and groups.
struct Title {
    static constexpr uintptr_t base=0x10000,car_size=0x1000;
    static constexpr uintptr_t type_code=base+0x8000,type_info=base+0x8100,table=base+0x8200,other_table=base+0x8300;
    std::vector<uint8_t> bytes=std::vector<uint8_t>(0x9000,0);
    int writes=0,copies=0;
    bool can_copy=true;
    // As the title's: the car's set takes a copy of the model's group of that
    // kind in place of the model's own.
    bool own_copy(uintptr_t model_set,uintptr_t car_set,uint32_t kind){
        if(!can_copy||kind!=body_figures)return false;
        const auto model_group=get<uintptr_t>(get<uintptr_t>(model_set+0x18)+8);
        const uintptr_t copy=car_set-figures_own+0x600;
        put(copy,table);put(copy+group_mass,get<float>(model_group+group_mass));
        put(get<uintptr_t>(car_set+0x18)+8,copy);++copies;return true;
    }
    Title(){
        // A group's table: its second function returns the type's record, whose
        // word at +0x68 is the type.
        put_type(table,type_code,type_info,body_figures);
        put_type(other_table,type_code+0x40,type_info+0x80,0x12345678);
    }
    void put_type(uintptr_t at,uintptr_t code,uintptr_t info,uint32_t kind){
        put(at+8,code);
        const std::array<uint8_t,3> mov{0x48,0x8b,0x05};put(code,mov);put(code+7,uint8_t{0xc3});
        put(code+3,int32_t(intptr_t(code+0x20)-intptr_t(code+7)));
        put(code+0x20,info);put(info+0x68,kind);
    }
    bool read(uintptr_t at,void* out,size_t size) const {
        if(at<base||at+size>base+bytes.size())return false;
        std::memcpy(out,bytes.data()+(at-base),size);return true;
    }
    bool write(uintptr_t at,const void* from,size_t size){
        if(at<base||at+size>base+bytes.size())return false;
        std::memcpy(bytes.data()+(at-base),from,size);++writes;return true;
    }
    template<class T> void put(uintptr_t at,const T& v){std::memcpy(bytes.data()+(at-base),&v,sizeof(v));}
    template<class T> T get(uintptr_t at) const {T v{};std::memcpy(&v,bytes.data()+(at-base),sizeof(v));return v;}
    // A set at `set` with another group and the body group at `group`.
    void put_set(uintptr_t set,uintptr_t list,uintptr_t other,uintptr_t group,float mass){
        put(set+0x14,uint32_t{2});put(set+0x18,list);put(list,other);put(list+8,group);
        put(other,other_table);put(group,table);put(group+group_mass,mass);
    }
    // Car number n of `mass` kg, with its own copy of the figures.
    uintptr_t add_car(int n,float mass){
        const uintptr_t component=base+uintptr_t(n)*car_size,model=component+0x200;
        put_set(component+figures_own,component+0x300,component+0x320,component+0x340,mass);
        put(component+figures_model,model);
        put_set(model,component+0x400,component+0x420,component+0x440,mass);
        return component;
    }
    float own(int n) const {return get<float>(base+uintptr_t(n)*car_size+0x340+group_mass);}
    float model(int n) const {return get<float>(base+uintptr_t(n)*car_size+0x440+group_mass);}
};
constexpr WeightBuild stripped{0.84f,-15,0};

void keeper_checks(){
    {
        Title t;const auto car=t.add_car(0,1560.f);
        WeightKeeper keeper;
        require(keeper.apply(t,car,stripped)==WeightState::applied&&near(t.own(0),1295.4f)&&t.model(0)==1560.f,
                "the car is lighter, its model is not");
        const int after=t.writes;
        require(keeper.apply(t,car,stripped)==WeightState::applied&&t.writes==after&&near(t.own(0),1295.4f),
                "once is enough; it does not compound");
        require(keeper.apply(t,car,WeightBuild{0.84f,-15,100})==WeightState::applied&&near(t.own(0),1395.4f),
                "ballast counts from the car's own weight");
        t.put(car+0x340+group_mass,1560.f);
        require(keeper.apply(t,car,WeightBuild{0.84f,-15,100})==WeightState::applied&&near(t.own(0),1395.4f),
                "written again after the title rebuilds the figures");
        require(keeper.apply(t,car,{})==WeightState::off&&t.own(0)==1560.f&&!keeper.holding(),"parts off: exactly its own again");
    }
    {
        Title t;const auto first=t.add_car(0,1560.f),second=t.add_car(1,900.f);
        WeightKeeper keeper;
        keeper.apply(t,first,stripped);
        require(keeper.apply(t,second,stripped)==WeightState::applied&&t.own(0)==1560.f&&near(t.own(1),741.f),
                "another car: the first gets its weight back");
        require(keeper.restore(t)&&t.own(1)==900.f,"and the second on leaving it");
    }
    {   // A car on its model's figures gets its own copy; the model is not written.
        Title t;const auto car=t.add_car(0,1560.f);
        t.put(t.get<uintptr_t>(car+figures_own+0x18)+8,car+0x440);
        WeightKeeper keeper;
        require(keeper.apply(t,car,stripped)==WeightState::applied&&t.copies==1&&t.model(0)==1560.f&&
                near(t.get<float>(car+0x600+group_mass),1295.4f),"its own copy is lighter");
        require(keeper.apply(t,car,stripped)==WeightState::applied&&t.copies==1,"one copy is enough");
        require(keeper.restore(t)&&t.get<float>(car+0x600+group_mass)==1560.f&&t.model(0)==1560.f,"and its own mass comes back");
    }
    {   // Without a copy, figures the car shares are left alone.
        Title t;const auto car=t.add_car(0,1560.f);
        t.put(t.get<uintptr_t>(car+figures_own+0x18)+8,car+0x440);t.can_copy=false;
        WeightKeeper keeper;
        require(keeper.apply(t,car,stripped)==WeightState::shared&&t.writes==0&&t.model(0)==1560.f,"shared figures are not written");
    }
    {   // Nothing is copied while there is nothing to change.
        Title t;const auto car=t.add_car(0,1560.f);
        t.put(t.get<uintptr_t>(car+figures_own+0x18)+8,car+0x440);
        WeightKeeper keeper;
        require(keeper.apply(t,car,{})==WeightState::off&&t.copies==0,"a stock car is not touched");
    }
    {
        Title t;const auto car=t.add_car(0,1560.f);
        t.put(car+0x340+group_mass,2000.f);
        WeightKeeper keeper;
        require(keeper.apply(t,car,stripped)==WeightState::other_figures&&t.writes==0,"a mass that is not the car's is left");
    }
    {   // A new copy of the mod meets a car the last one left lighter.
        Title t;const auto car=t.add_car(0,1560.f);
        {WeightKeeper keeper;keeper.apply(t,car,stripped);}
        WeightKeeper keeper;
        require(keeper.apply(t,car,stripped)==WeightState::applied&&near(t.own(0),1295.4f),"it is taken on");
        require(keeper.restore(t)&&t.own(0)==1560.f,"and its own comes back");
    }
    {   // The car is gone and its memory holds another: nothing is put back.
        Title t;const auto car=t.add_car(0,1560.f);
        WeightKeeper keeper;keeper.apply(t,car,stripped);
        t.add_car(0,900.f);const int before=t.writes;
        require(keeper.restore(t)&&t.writes==before&&t.own(0)==900.f,"a reused place is left alone");
    }
    {
        Title t;WeightKeeper keeper;
        require(keeper.apply(t,0,stripped)==WeightState::unreadable&&keeper.apply(t,Title::base+0x7000,stripped)==WeightState::unreadable&&
                t.writes==0,"no figures, nothing written");
    }
}

size_t part(const char* id){const auto found=find_part(id);require(found.has_value(),id);return *found;}
void garage_checks(){
    constexpr uint64_t car=0x3d6dbe82f6e9fc1ull;
    GarageBook cars;
    require(set_weight_setting(cars,car,{50})&&weight_build(cars[car],figures())==WeightBuild{1.f,0,50},"ballast needs no part");
    require(!set_weight_setting(cars,car,{201})&&!set_weight_setting(cars,car,{-1}),"0 to 200 kg");
    toggle_part(cars,car,part("weight-1"));toggle_part(cars,car,part("weight-3"));
    require(!part_on(cars[car],part("weight-1"))&&part_on(cars[car],part("weight-3")),"one stage at a time");
    toggle_part(cars,car,part("carbon-bonnet"));toggle_part(cars,car,part("light-windows"));
    const auto build=weight_build(cars[car],figures());
    require(near(build.share,0.84f)&&build.parts_kg==-15&&build.ballast==50&&near(weight_for(1560.f,build),1345.4f),"all together");
    require(!changes_weight(weight_build(CarRecord{},figures()))&&weight_build(cars[car],{})==WeightBuild{1.f,0,50},
            "a part without its figure changes nothing");
    const auto books=books_in_use(cars,{},{},figures());
    require(books.weights.size()==1&&books.weights.at(car)==build,"the book the mod drives with");

    const auto text=write_garage(cars);
    require(text.find("A weight 50\n")!=std::string::npos,"the ballast is saved");
    const auto back=read_garage(text);
    require(back&&*back==cars,"and read back");
    require(!read_garage("motorsport-garage-v1\ncar 5 A\nA weight 201\n")&&
            !read_garage("motorsport-garage-v1\ncar 5 A\nA weight 5 5\n")&&
            !read_garage("motorsport-garage-v1\ncar 5 A\nA weight 5\nA weight 5\n"),"a damaged ballast is refused");
}
void page_checks(){
    WeightMenu menu;WeightView view{};view.available=view.parked=true;view.model=5;view.stock=1560.f;view.mass=1560.f;
    menu.open();
    auto change=menu.update(MenuKey::right,true,true,view);
    require(change&&change->setup.ballast==5&&change->model==5,"Right adds 5 kg");
    require(!menu.update(MenuKey::left,true,true,view),"not under none");
    view.setup.ballast=200;require(!menu.update(MenuKey::right,true,true,view),"not over 200");
    change=menu.update(MenuKey::reset_row,true,true,view);
    require(change&&change->setup.ballast==0,"Del takes it out");
    view.setup.ballast=20;
    require(!menu.update(MenuKey::right,true,false,view),"the page must be on screen");
    view.parked=false;require(!menu.update(MenuKey::right,true,true,view),"and the car parked");

    MenuPanel p{};p.weight.visible=true;auto& v=p.weight.view;v.available=v.parked=true;v.model=5;
    v.stock=1560.f;v.mass=1295.4f;v.parts=3;v.build=stripped;v.state=WeightState::applied;
    const auto wire=encode_host_panel(p);
    require(wire.find("TYour weight is in use")!=std::string::npos&&wire.find("SBallast          < 0 kg >")!=std::string::npos&&
            wire.find("DCar's own: 1560 kg")!=std::string::npos&&
            wire.find("DWith parts and ballast: 1295 kg (-265)")!=std::string::npos&&
            wire.find("D3 weight parts: x 0.840, -15 kg")!=std::string::npos&&
            std::count(wire.begin(),wire.end(),'\n')<14,"the page says what the car weighs");
    v.state=WeightState::shared;
    require(encode_host_panel(p).find("WNot in use on this car")!=std::string::npos,"and when it cannot");
}
}
int main(){
    file_checks();arithmetic_checks();keeper_checks();garage_checks();page_checks();
    std::cout<<"Weight tests passed: reference figures, arithmetic, the figures writer, the garage and the page.\n";
}
