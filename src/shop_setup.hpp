#pragma once
// The Setup tab: every setting of the sheet in use, as rows with a front and a
// rear cell. What a key does to a cell is asked of the page that has always
// owned that setting (*_menu.hpp), so ranges, steps and locks are in one place.
#include "aero_menu.hpp"
#include "aids_menu.hpp"
#include "brake_menu.hpp"
#include "centre_menu.hpp"
#include "diff_menu.hpp"
#include "engine_menu.hpp"
#include "garage.hpp"
#include "garage_menu.hpp"
#include "suspension_menu.hpp"
#include "tyre_menu.hpp"
#include "weight_menu.hpp"
#include <cstdio>
#include <string>
#include <variant>
#include <vector>

namespace motorsport::shopui {
enum class SetupGroup { tyres, aero, suspension, steering, differential, centre, gears, brakes, engine, weight, aids };
inline constexpr int setup_groups=11;
struct SetupInfo {
    const char *title,*icon,*help;
    System system;
    // What it needs on the car and the section that sells it; null for nothing.
    const char *needs,*sold_in;
};
inline constexpr std::array<SetupInfo,setup_groups> setup_info{{
    {"Tyres","set_tyres","Which grade each axle wears.",System::tyres,"a tyre grade","Tyre Grade"},
    {"Aerodynamics","set_aero","Downforce, front and rear.",System::aero,"the Front Aero Kit or the Rear Wing","Aero"},
    {"Suspension","set_suspension","Height, springs, dampers, anti-roll bars, camber and toe.",System::suspension,"a suspension kit","Suspension"},
    {"Steering","set_steering","How far the front wheels turn.",System::suspension,"the Fully Customisable Suspension Kit","Suspension"},
    {"Differential","set_lsd","How the driven wheels share their torque.",System::differential,"the Customisable LSD","Drivetrain"},
    {"4WD Split","set_centre","How the drive is shared front to rear.",System::centre,"the Torque-Distributing Centre Differential","Drivetrain"},
    {"Transmission","set_gearbox","Each gear and the final gear.",System::gears,"the Fully Customisable Transmission","Transmission"},
    {"Brakes","set_brakes","Brake balance and anti-lock.",System::brakes,"the Brake Balance Controller","Brakes"},
    {"Engine","set_engine","The power limiter.",System::engine,nullptr,nullptr},
    {"Weight","set_weight","Ballast.",System::weight,nullptr,nullptr},
    {"Driving Options","set_aids","Traction control, stability, tyre wear and fuel use.",System::aids,nullptr,nullptr}}};
inline const SetupInfo& info(SetupGroup g) noexcept {return setup_info[size_t(g)];}

struct SetupViews {
    TyreView tyres;AeroView aero;SuspensionView suspension;DiffView diff;CentreView centre;
    GearView gears;BrakeView brakes;EngineView engine;WeightView weight;AidView aids;
    bool operator==(const SetupViews&) const noexcept=default;
};
struct SetupCell {
    // There is such a cell, and what is on the car lets it be changed.
    bool used{},open{};
    std::string text;
    // Where the value and the car's own lie in the range, 0 to 1; no slider for
    // a choice.
    bool slider{},changed{};
    float at{},own{};
    // The row of the setting's own page.
    unsigned row{};
};
struct SetupRow {
    std::string name,help;
    // Front and rear; a setting of the whole car has the first only.
    std::array<SetupCell,2> cell;
    // What the ends of its slider mean.
    const char *low{"Less"},*high{"More"};
    [[nodiscard]] bool axles() const noexcept {return cell[1].used;}
};
struct SetupPage {
    // The car's figures for it have been read.
    bool ready{};
    // Why nothing here can be set, and whether the shop sells what is missing.
    std::string locked;
    bool for_sale{};
    std::vector<SetupRow> rows;
};
using SetupChange=std::variant<TyreChange,AeroChange,SuspensionChange,DiffChange,CentreChange,GearChange,BrakeChange,EngineChange,WeightChange,AidChange>;

namespace detail {
inline std::string number(int v,const char* unit="",bool sign=false) {
    char text[32]{};std::snprintf(text,sizeof(text),sign?"%+d%s":"%d%s",v,unit);return text;
}
inline std::string decimals(float v,int places,const char* unit="",bool sign=false) {
    char text[32]{};std::snprintf(text,sizeof(text),sign?"%+.*f%s":"%.*f%s",places,double(v),unit);return text;
}
inline float share(float v,float low,float high) noexcept {return high>low?std::clamp((v-low)/(high-low),0.f,1.f):0.f;}
inline SetupCell slider(std::string text,float v,float own,float low,float high,unsigned row,bool open=true) {
    SetupCell c{true,open,std::move(text),true,v!=own,share(v,low,high),share(own,low,high),row};return c;
}
inline SetupCell choice(std::string text,bool changed,unsigned row,bool open=true) {
    SetupCell c{};c.used=true;c.open=open;c.text=std::move(text);c.changed=changed;c.row=row;return c;
}
inline SetupRow one(const char* name,const char* help,SetupCell cell) {return {name,help,{std::move(cell),SetupCell{}},"Less","More"};}

inline void tyres(SetupPage& p,const TyreView& v) {
    p.ready=v.available;
    const auto cell=[](int grade,unsigned row){return choice(grade?tyre_grade_table[size_t(grade)].name:"Car's own",grade!=0,row);};
    const bool same=v.setup.front==v.setup.rear;
    p.rows.push_back(one("Both axles","Softer grips more and wears faster. Only grades you own.",
                         same?cell(v.setup.front,0):choice("Different",true,0)));
    SetupRow each{"Each axle","More grip at one end moves the balance to it.",{cell(v.setup.front,1),cell(v.setup.rear,2)},"Harder","Softer"};
    p.rows.push_back(std::move(each));
}
inline void aero(SetupPage& p,const AeroView& v) {
    p.ready=v.available;
    const auto cell=[](int value,int own,bool part,unsigned row){
        return part?slider(number(value),float(value),float(own),float(downforce_min),float(downforce_max),row):
            choice(row?"Needs the Rear Wing":"Needs the Aero Kit",false,row,false);
    };
    p.rows.push_back({"Downforce","More grip at speed for a little drag.",
        {cell(v.setup.front,front_downforce_default,v.front_part,0),cell(v.setup.rear,rear_downforce_default,v.rear_part,1)},"Less","More"});
}
inline std::string strut_text(const SuspensionView& v,int i,int value) {
    if(i==roll_field&&!value)return v.no_bar?"None":"Own";
    if(i==camber_field&&!value)return "Own";
    if(i==toe_field)return value?decimals(float(value)*0.01f,2,"\xc2\xb0",true):"Own";
    if(i==height_field)return number(value," mm",value!=0);
    if(i==spring_field)return number(value," %");
    if(i==camber_field)return number(value,"",true);
    if(v.kit.kind==SuspensionKind::height&&(i==compression_field||i==extension_field))return number(value-kit_level_low+1);
    return number(value);
}
inline void suspension(SetupPage& p,const SuspensionView& v) {
    p.ready=v.available;
    if(v.kit.kind==SuspensionKind::sports){p.locked="The Fixed Sports kit has nothing to set";return;}
    const bool full=v.kit.kind==SuspensionKind::full;
    p.rows.push_back(one("Suspension",full?"The car's own figures, or yours.":"The kit's own figures, or yours.",
                         choice(v.setup.custom?"Yours":full?"Car's own":"Kit's own",v.setup.custom,0)));
    struct Line {const char *name,*help;int field;const char *low,*high;};
    constexpr std::array<Line,suspension_fields> lines{{
        {"Ride height","Lower leans less; too low bottoms out.",height_field,"Lower","Higher"},
        {"Spring rate","Harder moves less, and grips less on bumps.",spring_field,"Softer","Stiffer"},
        {"Damper, compression","How fast the spring is let down.",compression_field,"Softer","Stiffer"},
        {"Damper, extension","How fast the spring comes back.",extension_field,"Softer","Stiffer"},
        {"Anti-roll bar","Less body lean; more at one end loosens that end.",roll_field,"Softer","Stiffer"},
        {"Camber","Negative leans the wheels' tops in.",camber_field,"Leans in","Leans out"},
        {"Toe","Toe in (+) steadies the car, toe out (-) turns it in.",toe_field,"Toe out","Toe in"}}};
    for(const auto& l:lines){
        SetupRow r{l.name,l.help,{},l.low,l.high};
        const auto range=kit_range(v.kit,l.field);
        for(int axle=0;axle<2;++axle){
            const unsigned cell=1u+unsigned(l.field)*2u+unsigned(axle);
            const int value=field(axle?v.setup.rear:v.setup.front,l.field);
            r.cell[size_t(axle)]=cell_open(v,cell)?
                slider(strut_text(v,l.field,value),float(value),float(range.own),float(range.low),float(range.high),cell):
                choice("Needs the Full kit",false,cell,false);
        }
        p.rows.push_back(std::move(r));
    }
}
inline void steering(SetupPage& p,const SuspensionView& v) {
    p.ready=v.available;
    if(v.kit.kind!=SuspensionKind::full){p.locked="Needs the Fully Customisable Suspension Kit";p.for_sale=true;return;}
    auto text=v.setup.lock?number(v.setup.lock,"\xc2\xb0",true):std::string("Own");
    if(v.own_lock_degrees>0.f)text+=" ("+number(int(v.own_lock_degrees+0.5f)+v.setup.lock,"\xc2\xb0")+")";
    p.rows.push_back(one("Maximum angle","More turns tighter, and is twitchier at speed.",
                         slider(std::move(text),float(v.setup.lock),0.f,float(-lock_max),float(lock_max),lock_cell,cell_open(v,lock_cell))));
}
inline void differential(SetupPage& p,const DiffView& v) {
    p.ready=v.available&&(v.front_driven||v.rear_driven);
    std::array<DiffRow,8> rows{};
    const unsigned count=diff_rows(v,rows);
    struct Line {const char *name,*help;DiffField field;};
    constexpr std::array<Line,4> lines{{
        {"Differential","The car's own, or yours.",DiffField::mode},
        {"Initial torque","How hard it locks before power is applied.",DiffField::initial},
        {"Acceleration","Locking while accelerating.",DiffField::accel},
        {"Braking","Locking while braking.",DiffField::brake}}};
    for(const auto& l:lines){
        SetupRow r{l.name,l.help,{},"Looser","Tighter"};
        for(int axle=0;axle<2;++axle){
            auto& c=r.cell[size_t(axle)];
            c.used=true;
            if(!(axle?v.rear_driven:v.front_driven)){c.text="Not driven";continue;}
            const auto& a=axle?v.setup.rear:v.setup.front;
            c.text="-";
            for(unsigned i=0;i<count;++i){
                if(rows[i].axle!=axle||rows[i].field!=l.field)continue;
                const int value=l.field==DiffField::initial?a.initial:l.field==DiffField::accel?a.accel:a.brake;
                c=l.field==DiffField::mode?choice(a.custom?"Yours":"Car's own",a.custom,i):
                    slider(number(value),float(value),0.f,0.f,float(diff_max),i);
            }
        }
        p.rows.push_back(std::move(r));
    }
}
inline void centre(SetupPage& p,const CentreView& v) {
    p.ready=v.available;
    if(v.state==CentreState::not_four_wheel){p.locked="Four wheel drive cars only";return;}
    p.rows.push_back(one("Front share","More to the rear turns more readily.",
        slider(number(v.setup.front," : ")+number(100-v.setup.front),float(v.setup.front),float(centre_default),float(centre_min),float(centre_max),0)));
}
inline void gears(SetupPage& p,const GearView& v) {
    p.ready=v.available&&valid_stock(v.stock);
    if(!p.ready)return;
    const auto now=shown_setup(v);
    const auto own=stock_setup(v.stock);
    GearPanel panel{};panel.view=v;
    const auto graph=graph_data(panel);
    const bool paced=graph_drawable(graph);
    for(int i=0;i<=now.gears;++i){
        const bool final_row=i==now.gears;
        const auto l=gear_limits(v.stock,now,i);
        const float value=final_row?now.final_drive:now.ratio[size_t(i)],stock=final_row?own.final_drive:own.ratio[size_t(i)];
        auto text=decimals(value,3);
        if(paced)text+="   "+number(int(final_row?gear_top_speed(graph,now.gears-1)+0.5f:gear_top_speed(graph,i)+0.5f)," mph");
        const float low=stock*(final_row?final_low:gear_low),high=stock*(final_row?final_high:gear_high);
        auto cell=slider(std::move(text),value,stock,low,high,unsigned(i),!v.close&&l.ok);
        cell.changed=std::abs(value-stock)>0.0005f;
        p.rows.push_back(one(final_row?"Final gear":"",final_row?"Moves every gear together.":"A higher number pulls harder and tops out sooner.",std::move(cell)));
        if(!final_row)p.rows.back().name="Gear "+number(i+1);
        p.rows.back().low="Top speed";p.rows.back().high="Acceleration";
    }
}
inline void brakes(SetupPage& p,const BrakeView& v) {
    p.ready=v.available;
    p.rows.push_back(one("Brakes","The car's own, or sized to its tyres with a balance to set.",choice(v.setup.ref?"Yours":"Car's own",v.setup.ref,0)));
    const auto cell=[&](int value,unsigned row){
        return v.setup.ref?slider(number(value),float(value),float(brake_balance_default),0.f,float(brake_balance_max),row):choice("-",false,row,false);
    };
    p.rows.push_back({"Balance","Which end brakes harder.",{cell(v.setup.front,1),cell(v.setup.rear,2)},"Less","More"});
    const bool abs=v.abs_wheels>0;
    p.rows.push_back(one("Anti-lock","Off: the wheels can lock.",
        choice(!abs?"This car has none":v.setup.abs_off?"Off":"On",abs&&v.setup.abs_off,3,abs&&v.setup.ref)));
}
inline void engine(SetupPage& p,const EngineView& v) {
    p.ready=v.available;
    p.rows.push_back(one("Power limiter","Holds the power down.",
        slider(number(v.setup.limiter," %"),float(v.setup.limiter),float(limiter_max),float(limiter_min),float(limiter_max),0)));
}
inline void weight(SetupPage& p,const WeightView& v) {
    p.ready=v.available;
    p.rows.push_back(one("Ballast","Adds weight.",slider(number(v.setup.ballast," kg"),float(v.setup.ballast),0.f,0.f,float(ballast_max),0)));
}
inline void aids(SetupPage& p,const AidView& v) {
    p.ready=v.available;
    const auto level=[](int value,unsigned row,bool open){return slider(value?number(value):"Off",float(value),0.f,0.f,float(aid_max),row,open);};
    const auto use=[](int value,unsigned row,bool open){
        constexpr std::array<const char*,size_t(use_levels)+1> names{"Off","x1","x3","x5"};
        return choice(names[size_t(std::clamp(value,0,use_levels))],value!=0,row,open);
    };
    p.rows.push_back(one("Traction control","Cuts power when the driven wheels spin.",level(v.setup.tcs,0,v.traction)));
    p.rows.push_back(one("Stability, oversteer","Brakes a wheel to catch a slide.",level(v.setup.oversteer,1,v.stability)));
    p.rows.push_back(one("Stability, understeer","Brakes a wheel to tighten the turn.",level(v.setup.understeer,2,v.stability)));
    p.rows.push_back(one("Tyre wear","Tyres lose grip as they wear.",use(v.setup.wear,3,v.wearing)));
    p.rows.push_back(one("Fuel use","The tank empties as you drive.",use(v.setup.fuel,4,v.fuelling)));
}
// Does to a setting's own page what the keys would: to its row, then the key.
template<class Menu,class View> std::optional<SetupChange> press(const View& view,unsigned row,MenuKey key) {
    Menu menu;menu.open();
    (void)menu.update(MenuKey::none,true,true,view);
    for(unsigned i=0;i<row;++i)(void)menu.update(MenuKey::next,true,true,view);
    if(auto change=menu.update(key,true,true,view))return SetupChange{std::move(*change)};
    return {};
}
}

// Whether the car has what a group needs. A close-ratio box is shown, not set.
inline bool group_open(SetupGroup g,const CarRecord& car) noexcept {
    if(g==SetupGroup::steering)return suspension_kind(car)==SuspensionKind::full;
    return system_open(car,info(g).system);
}
inline SetupPage setup_page(SetupGroup g,const SetupViews& v,const CarRecord& car) {
    SetupPage p{};
    if(!group_open(g,car)){
        p.ready=true;p.for_sale=true;
        p.locked=std::string("Needs ")+info(g).needs;
        return p;
    }
    switch(g){
    case SetupGroup::tyres:detail::tyres(p,v.tyres);break;
    case SetupGroup::aero:detail::aero(p,v.aero);break;
    case SetupGroup::suspension:detail::suspension(p,v.suspension);break;
    case SetupGroup::steering:detail::steering(p,v.suspension);break;
    case SetupGroup::differential:detail::differential(p,v.diff);break;
    case SetupGroup::centre:detail::centre(p,v.centre);break;
    case SetupGroup::gears:detail::gears(p,v.gears);break;
    case SetupGroup::brakes:detail::brakes(p,v.brakes);break;
    case SetupGroup::engine:detail::engine(p,v.engine);break;
    case SetupGroup::weight:detail::weight(p,v.weight);break;
    case SetupGroup::aids:detail::aids(p,v.aids);break;
    }
    return p;
}
// `key` is left, right, reset_row or reset_all. Nothing when it changes nothing.
inline std::optional<SetupChange> setup_key(SetupGroup g,const SetupViews& v,unsigned row,MenuKey key) {
    using namespace detail;
    switch(g){
    case SetupGroup::tyres:return press<TyreMenu>(v.tyres,row,key);
    case SetupGroup::aero:return press<AeroMenu>(v.aero,row,key);
    case SetupGroup::suspension:{
        auto change=press<SuspensionMenu>(v.suspension,row,key);
        // The steering angle has a group of its own, so it stays.
        if(change&&key==MenuKey::reset_all&&v.suspension.setup.lock){
            auto& setup=std::get<SuspensionChange>(*change).setup;
            setup.custom=true;setup.lock=v.suspension.setup.lock;
            if(setup==v.suspension.setup)return {};
        }
        return change;
    }
    // Its reset is the angle's alone; the page it shares would reset every strut.
    case SetupGroup::steering:return press<SuspensionMenu>(v.suspension,lock_cell,key==MenuKey::reset_all?MenuKey::reset_row:key);
    case SetupGroup::differential:return press<DiffMenu>(v.diff,row,key);
    case SetupGroup::centre:return press<CentreMenu>(v.centre,row,key);
    case SetupGroup::gears:return press<GearMenu>(v.gears,row,key);
    case SetupGroup::brakes:return press<BrakeMenu>(v.brakes,row,key);
    case SetupGroup::engine:return press<EngineMenu>(v.engine,row,key);
    case SetupGroup::weight:return press<WeightMenu>(v.weight,row,key);
    default:return press<AidMenu>(v.aids,row,key);
    }
}
}
