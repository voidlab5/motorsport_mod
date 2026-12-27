#pragma once
// The garage: one record per car model with the parts it owns and has on, three
// settings sheets as on the reference's car settings screen, and which sheet is in use. A
// setting counts only while the part it needs is on the car. Plain data and
// rules, saved in garage-v1.txt; the menus are views of it.
#include "aero.hpp"
#include "aids.hpp"
#include "brakes.hpp"
#include "centre.hpp"
#include "differential.hpp"
#include "drivetrain_parts.hpp"
#include "engine_parts.hpp"
#include "gear_setup.hpp"
#include "gt_auto_undo.hpp"
#include "suspension.hpp"
#include "tyres.hpp"
#include "weight.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>

namespace motorsport {
// The tuning system a part opens. The drivetrain's parts have no settings page.
enum class System { gears, differential, tyres, brakes, suspension, engine, drivetrain, weight, aero, centre, aids };
inline constexpr int system_count=11;

struct Part {
    // Stable: garage-v1.txt names parts by it.
    std::string_view id;
    // The reference's shop category.
    std::string_view category;
    std::string_view name;
    System opens;
    // A tyre's grade; 0 for other parts.
    int grade;
    std::string_view effect;
    // Nothing costs anything yet.
    int price;
    // Parts with the same number above 0 replace each other.
    int slot{};
    // The reference's nitrous: how many seconds a tank lasts. Its special additives: the
    // percent of power. Both are in the parts' names and texts, not in a
    // figures table.
    int nitrous_s{};
    int additive{};
    // Only a four wheel drive car can have it.
    bool four_wheel{};
    // A suspension kit: which of the reference's three (SuspensionKind), 0 for the rest.
    int kit{};
};
// The one forced induction part a car can have, its one nitrous tank and its
// one additive, its one clutch, its one flywheel and its one stage of weight
// reduction.
inline constexpr int forced_slot=5,nitrous_slot=6,additive_slot=7,clutch_slot=8,flywheel_slot=9,weight_slot=10,gearbox_slot=11,
    suspension_slot=12;
// In the shop's order. Only parts that do something are listed. The engine
// parts' figures are the reference's, read by tools/ref_parts.py.
inline constexpr std::array<Part,62> catalog{{
    {"ecu-sports","Engine","Sports ECU",System::engine,0,"More torque, by the reference's figure",0},
    {"na-stage-1","Engine","NA Engine Tuning Stage 1",System::engine,0,"More torque, by the reference's figure",0,4},
    {"na-stage-2","Engine","NA Engine Tuning Stage 2",System::engine,0,"More torque, by the reference's figure",0,4},
    {"na-stage-3","Engine","NA Engine Tuning Stage 3",System::engine,0,"More torque, by the reference's figure",0,4},
    {"air-sports","Intake","Sports Air Filter",System::engine,0,"Less intake resistance: more torque",0,1},
    {"air-racing","Intake","Racing Air Filter",System::engine,0,"Least intake resistance: more torque",0,1},
    {"intake-manifold","Intake","Intake Manifold",System::engine,0,"Better intake flow: more torque",0},
    {"exhaust-sports","Exhaust","Sports Exhaust",System::engine,0,"Better exhaust flow: more torque",0,3},
    {"exhaust-semi","Exhaust","Semi-Racing Exhaust",System::engine,0,"Better exhaust flow still: more torque",0,3},
    {"exhaust-racing","Exhaust","Racing Exhaust",System::engine,0,"Best exhaust flow: more torque",0,3},
    {"exhaust-manifold","Exhaust","Exhaust Manifold",System::engine,0,"Better combustion: more torque",0},
    {"cat-sports","Exhaust","Sports Catalytic Converter",System::engine,0,"Less exhaust resistance: more torque",0,2},
    {"cat-racing","Exhaust","Racing Catalytic Converter",System::engine,0,"Least exhaust resistance: more torque",0,2},
    {"turbo-low","Turbo","Low RPM Range Turbo Kit",System::engine,0,"Boost early: strong at low and middle revs",0,forced_slot},
    {"turbo-mid","Turbo","Mid RPM Range Turbo Kit",System::engine,0,"Boost for the middle of the rev range",0,forced_slot},
    {"turbo-high","Turbo","High RPM Range Turbo Kit",System::engine,0,"Boost at high revs; a little less low down",0,forced_slot},
    {"turbo-super","Turbo","Super High RPM Range Turbo Kit",System::engine,0,"Big boost up top, weaker low down, slower to build",0,forced_slot},
    {"turbo-ultra","Turbo","Ultra High RPM Range Turbo Kit",System::engine,0,"Big boost up top, slower to build",0,forced_slot},
    {"supercharger","Turbo","Supercharger",System::engine,0,"Boost with no lag, strongest low and middle",0,forced_slot},
    {"nitro-5","Nitrous","Nitro, 5 Seconds",System::engine,0,"+30% power while firing, for 5 s; full again in 30 s",0,nitrous_slot,5},
    {"nitro-10","Nitrous","Nitro, 10 Seconds",System::engine,0,"+30% power while firing, for 10 s; full again in 30 s",0,nitrous_slot,10},
    {"nitro-20","Nitrous","Nitro, 20 Seconds",System::engine,0,"+30% power while firing, for 20 s; full again in 30 s",0,nitrous_slot,20},
    {"nitro-30","Nitrous","Nitro, 30 Seconds",System::engine,0,"+30% power while firing, for 30 s; full again in 30 s",0,nitrous_slot,30},
    {"nitro-60","Nitrous","Nitro, 60 Seconds",System::engine,0,"+30% power while firing, for 60 s; full again in 30 s",0,nitrous_slot,60},
    {"nitro-90","Nitrous","Nitro, 90 Seconds",System::engine,0,"+30% power while firing, for 90 s; full again in 30 s",0,nitrous_slot,90},
    {"nitro-120","Nitrous","Nitro, 120 Seconds",System::engine,0,"+30% power while firing, for 120 s; full again in 30 s",0,nitrous_slot,120},
    {"additive-1","Additives","Special Additive, Level 1",System::engine,0,"+5% power until you drive another car",0,additive_slot,0,5},
    {"additive-2","Additives","Special Additive, Level 2",System::engine,0,"+10% power until you drive another car",0,additive_slot,0,10},
    {"additive-3","Additives","Special Additive, Level 3",System::engine,0,"+20% power until you drive another car",0,additive_slot,0,20},
    {"gearbox-full","Transmission","Fully Customisable Transmission",System::gears,0,"Set each gear ratio and the final gear",0,gearbox_slot},
    {"gearbox-close","Transmission","Close-Ratio Transmission",System::gears,0,"Reference close gears, same top speed",0,gearbox_slot},
    {"clutch-single","Drivetrain","Single-Plate Clutch",System::drivetrain,0,"Reference clutch: a little less inertia",0,clutch_slot},
    {"clutch-twin","Drivetrain","Twin-Plate Clutch",System::drivetrain,0,"Less inertia, a stronger clutch: quicker changes",0,clutch_slot},
    {"clutch-triple","Drivetrain","Triple-Plate Clutch",System::drivetrain,0,"Least inertia, the strongest clutch",0,clutch_slot},
    {"flywheel-sports","Drivetrain","Sports Flywheel",System::drivetrain,0,"Lighter: the revs rise and fall faster",0,flywheel_slot},
    {"flywheel-semi","Drivetrain","Semi-Racing Flywheel",System::drivetrain,0,"Lighter still: the revs change faster",0,flywheel_slot},
    {"flywheel-racing","Drivetrain","Racing Flywheel",System::drivetrain,0,"Lightest: the revs change fastest",0,flywheel_slot},
    {"propshaft-carbon","Drivetrain","Carbon Propeller Shaft",System::drivetrain,0,"A light driveshaft: a little less to turn",0},
    {"lsd","Drivetrain","Customisable LSD",System::differential,0,"Set initial torque, acceleration and braking",0},
    {"centre-diff","Drivetrain","Torque-Distributing Centre Differential",System::centre,0,"4WD only: set the front's share, 10 to 50%",0,0,0,0,true},
    {"suspension-sports","Suspension","Fixed Sports Suspension Kit",System::suspension,0,"Reference lower, stiffer suspension; nothing to set",0,suspension_slot,0,0,false,1},
    {"suspension-height","Suspension","Height-Adjustable Sports Kit",System::suspension,0,"the reference's, with height, springs, dampers, camber",0,suspension_slot,0,0,false,2},
    {"suspension-full","Suspension","Fully Customisable Suspension Kit",System::suspension,0,"Set everything: the car's own as it stands",0,suspension_slot,0,0,false,3},
    {"brake-balance","Brakes","Brake Balance Controller",System::brakes,0,"Reference brakes, with front and rear balance",0},
    {"tyre-comfort-hard","Tyres",tyre_grade_table[1].name,System::tyres,1,"Grip 1.00 cornering, 95% of it braking and driving",0},
    {"tyre-comfort-medium","Tyres",tyre_grade_table[2].name,System::tyres,2,"Grip 1.10 cornering, 95% of it braking and driving",0},
    {"tyre-comfort-soft","Tyres",tyre_grade_table[3].name,System::tyres,3,"Grip 1.20 cornering, 95% of it braking and driving",0},
    {"tyre-sports-hard","Tyres",tyre_grade_table[4].name,System::tyres,4,"Grip 1.30 cornering, 95% of it braking and driving",0},
    {"tyre-sports-medium","Tyres",tyre_grade_table[5].name,System::tyres,5,"Grip 1.40 cornering, 95% of it braking and driving",0},
    {"tyre-sports-soft","Tyres",tyre_grade_table[6].name,System::tyres,6,"Grip 1.50 cornering, 95% of it braking and driving",0},
    {"tyre-sports-super-soft","Tyres",tyre_grade_table[sports_super_soft].name,System::tyres,sports_super_soft,"Grip 1.55 cornering, braking and driving",0},
    {"tyre-racing-hard","Tyres",tyre_grade_table[7].name,System::tyres,7,"Grip 1.60 cornering, 95% of it braking and driving",0},
    {"tyre-racing-medium","Tyres",tyre_grade_table[8].name,System::tyres,8,"Grip 1.70 cornering, 95% of it braking and driving",0},
    {"tyre-racing-soft","Tyres",tyre_grade_table[9].name,System::tyres,9,"Grip 1.80 cornering, 95% of it braking and driving",0},
    {"tyre-racing-super-soft","Tyres",tyre_grade_table[racing_super_soft].name,System::tyres,racing_super_soft,"Grip 1.85 cornering, braking and driving",0},
    {"weight-1","Body","Weight Reduction, Stage 1",System::weight,0,"Strips the car: lighter by the reference's figure",0,weight_slot},
    {"weight-2","Body","Weight Reduction, Stage 2",System::weight,0,"Strips more: lighter still",0,weight_slot},
    {"weight-3","Body","Weight Reduction, Stage 3",System::weight,0,"Strips the most: lightest",0,weight_slot},
    {"carbon-bonnet","Body","Carbon Bonnet",System::weight,0,"Reference 5 kg off",0},
    {"light-windows","Body","Window Weight Reduction",System::weight,0,"Reference 10 kg off",0},
    {"aero-front","Aero","Front Aero Kit",System::aero,0,"Front downforce you set, 5 to 20",0},
    {"aero-wing","Aero","Rear Wing",System::aero,0,"Reference wing: rear downforce you set, 5 to 20",0}}};
static_assert(catalog.size()<=64);
inline constexpr uint64_t part_bit(size_t part) noexcept {return 1ull<<part;}
inline std::optional<size_t> find_part(std::string_view id) noexcept {
    for(size_t i=0;i<catalog.size();++i)if(catalog[i].id==id)return i;
    return {};
}

// One of a car's three settings sheets. What is left at its default is the
// car's own.
struct SettingsSheet {
    std::optional<GearSetup> gears;
    DiffSetup diff;
    TyreSetup tyres;
    BrakeSetup brakes;
    SuspensionSetup suspension;
    EngineSetup engine;
    WeightSetup weight;
    AeroSetup aero;
    CentreSetup centre;
    AidSetup aids;
    bool operator==(const SettingsSheet&) const noexcept=default;
};
inline constexpr int sheet_count=3;
inline constexpr char sheet_name(int sheet) noexcept {return char('A'+sheet);}
// One charge: a part's id, "item:<hex>" for a part of the title's bought at GT
// Auto, or a service.
struct Purchase {
    std::string what;
    int credits{};
    bool operator==(const Purchase&) const noexcept=default;
};
// What GT Auto put in one of the title's part slots, and what the car had there
// before (0: nothing).
struct Look {
    uint32_t item{},own{};
    // What fitting it pushed out of other slots, to go back with the car's own.
    gtauto::Fitted was;
    bool operator==(const Look&) const noexcept=default;
};
struct CarRecord {
    // A bit for each part of the catalog. Tyres are only owned: which are on
    // the car is a setting of each sheet, as in the reference game.
    uint64_t owned{},fitted{};
    int sheet{};
    std::array<SettingsSheet,sheet_count> sheets{};
    std::vector<Purchase> paid;
    std::map<uint32_t,Look> looks;
    bool operator==(const CarRecord&) const noexcept=default;
};
// Enough for every section of the title's shop. A build from before 2026-12-26
// takes 100 and 32, and refuses a file with more without saving over it.
inline constexpr size_t max_paid=400,max_looks=128,max_displaced=64;
inline std::string item_key(uint32_t item) {
    static constexpr char digits[]="0123456789abcdef";
    std::string out="item:";
    for(int i=0;i<8;++i)out+=digits[(item>>(28-4*i))&15];
    return out;
}
// Keeps with a look what it pushed out of other slots, so the car's own can come
// back. A look that was in one of them is over, and what it kept is kept here.
inline void keep_moved(CarRecord& car,uint32_t slot,const gtauto::Fitted& lost) {
    if(!car.looks.count(slot))return;
    auto was=car.looks.at(slot).was;
    for(const auto& part:lost){
        const auto other=car.looks.find(part.first);
        if(part.first==slot||other==car.looks.end())continue;
        gtauto::Fitted own{{part.first,other->second.own}};
        gtauto::keep_first(own,other->second.was);
        std::erase_if(own,[slot](const auto& p){return p.first==slot;});
        gtauto::keep_first(was,own);
        car.looks.erase(other);
    }
    gtauto::keep_first(was,lost);
    if(was.size()>max_displaced)was.resize(max_displaced);
    car.looks.at(slot).was=std::move(was);
}
// A part of the title's bought once for this model stays bought.
inline bool has_paid(const CarRecord& car,std::string_view what) noexcept {
    for(const auto& p:car.paid)if(p.what==what)return true;
    return false;
}
// The ledger keeps every part; the oldest washes and repairs make room.
inline bool record_charge(CarRecord& car,std::string what,int credits) {
    if(car.paid.size()>=max_paid){
        const auto old=std::find_if(car.paid.begin(),car.paid.end(),[](const Purchase& p){return p.what=="wash"||p.what=="repair";});
        if(old==car.paid.end())return false;
        car.paid.erase(old);
    }
    car.paid.push_back({std::move(what),credits});
    return true;
}
using GarageBook=std::map<uint64_t,CarRecord>;
inline constexpr size_t max_garage_cars=256,max_garage_file=1048576;

// Whether the car has what a system's settings need. The engine page holds the
// power limiter and the weight page the ballast, which need no part, and the
// driving options need none.
inline bool system_open(const CarRecord& car,System system) noexcept {
    if(system==System::engine||system==System::weight||system==System::aids)return true;
    const uint64_t have=system==System::tyres?car.owned:car.fitted;
    for(size_t i=0;i<catalog.size();++i)if(catalog[i].opens==system&&(have&part_bit(i)))return true;
    return false;
}
// A bit for each grade the car owns, bit 1 Comfort Hard to bit 9 Racing Soft.
inline uint32_t owned_grades(const CarRecord& car) noexcept {
    uint32_t out=0;
    for(size_t i=0;i<catalog.size();++i)if(catalog[i].grade&&(car.owned&part_bit(i)))out|=1u<<catalog[i].grade;
    return out;
}
inline bool has_grade(const CarRecord& car,int grade) noexcept {
    return !grade||(valid_grade(grade)&&((owned_grades(car)>>grade)&1u));
}
// A close-ratio box is the reference's gears, not the player's.
inline bool close_fitted(const CarRecord& car) noexcept {
    const auto part=find_part("gearbox-close");
    return part&&(car.fitted&part_bit(*part));
}
// Which suspension kit is on a car.
inline SuspensionKind suspension_kind(const CarRecord& car) noexcept {
    for(size_t i=0;i<catalog.size();++i)if(catalog[i].kit&&(car.fitted&part_bit(i)))return SuspensionKind(catalog[i].kit);
    return SuspensionKind::none;
}
// The kit on a car with its figures. The full kit needs none; a smaller kit
// without figures changes nothing.
inline SuspensionKit suspension_kit(const CarRecord& car,const SuspensionKitTable& figures={}) {
    const auto kind=suspension_kind(car);
    if(kind==SuspensionKind::full)return full_kit();
    SuspensionKit kit{};
    if(kind!=SuspensionKind::none)
        if(const auto f=figures.find(kind==SuspensionKind::sports?"sports":"height");f!=figures.end())kit=f->second;
    kit.kind=kind;
    return kit;
}
// What the car drives with: the sheet in use, without what its parts do not open.
inline SettingsSheet in_use(const CarRecord& car) noexcept {
    SettingsSheet out{};
    if(car.sheet<0||car.sheet>=sheet_count)return out;
    const auto& s=car.sheets[size_t(car.sheet)];
    if(system_open(car,System::gears)&&!close_fitted(car))out.gears=s.gears;
    if(system_open(car,System::differential))out.diff=s.diff;
    if(system_open(car,System::tyres))
        out.tyres={has_grade(car,s.tyres.front)?s.tyres.front:0,has_grade(car,s.tyres.rear)?s.tyres.rear:0};
    if(system_open(car,System::brakes))out.brakes=s.brakes;
    // Camber is a part of the title's, so what the kit does not open is left
    // out here; the rest of a kit's limits are its figures' (on_kit).
    if(system_open(car,System::suspension)&&s.suspension.custom){
        out.suspension=s.suspension;
        const auto kind=suspension_kind(car);
        if(kind!=SuspensionKind::full){
            const bool camber=kit_opens(kind,camber_field);
            for(auto* axle:{&out.suspension.front,&out.suspension.rear}){
                axle->camber=camber?std::clamp(axle->camber,-camber_max/2,camber_max/2):0;
                axle->toe=0;axle->roll=roll_own;
            }
            out.suspension.lock=0;
            if(kind!=SuspensionKind::height)out.suspension={};
        }
    }
    out.engine=s.engine;
    out.weight=s.weight;
    out.aids=s.aids;
    if(system_open(car,System::aero))out.aero=s.aero;
    if(system_open(car,System::centre))out.centre=s.centre;
    return out;
}

// Whether a part is on the car: fitted, or for a tyre worn on both axles in the
// sheet in use.
inline bool part_on(const CarRecord& car,size_t part) noexcept {
    if(part>=catalog.size())return false;
    const int grade=catalog[part].grade;
    if(!grade)return (car.fitted&part_bit(part))!=0;
    const auto& tyres=car.sheets[size_t(car.sheet)].tyres;
    return (car.owned&part_bit(part))&&tyres.front==grade&&tyres.rear==grade;
}
// Changes one car's record. A record with nothing in it is not kept. True when
// something changed.
template<class Change>
bool edit_car(GarageBook& cars,uint64_t model,Change&& change) {
    if(!model)return false;
    const auto found=cars.find(model);
    const CarRecord before=found!=cars.end()?found->second:CarRecord{};
    CarRecord after=before;
    change(after);
    if(after==before)return false;
    if(after==CarRecord{}){cars.erase(model);return true;}
    if(found==cars.end()&&cars.size()>=max_garage_cars)return false;
    cars[model]=after;
    return true;
}
// Buys the part if need be and puts it on; takes it off when it already is.
// What was set stays in the sheets for when the part goes back on.
inline bool toggle_part(GarageBook& cars,uint64_t model,size_t part) {
    if(part>=catalog.size())return false;
    return edit_car(cars,model,[part](CarRecord& car){
        const bool on=part_on(car,part);
        const int grade=catalog[part].grade;
        car.owned|=part_bit(part);
        if(!grade){
            // Another of the same kind comes off.
            if(const int slot=catalog[part].slot;slot&&!on)
                for(size_t i=0;i<catalog.size();++i)if(catalog[i].slot==slot)car.fitted&=~part_bit(i);
            car.fitted^=part_bit(part);return;
        }
        auto& tyres=car.sheets[size_t(car.sheet)].tyres;
        tyres=on?TyreSetup{}:TyreSetup{grade,grade};
    });
}
// The reference's additive lasts one race. Here it is spent when the player drives
// another car.
inline bool use_up_additive(GarageBook& cars,uint64_t model) {
    return edit_car(cars,model,[](CarRecord& car){
        for(size_t i=0;i<catalog.size();++i)if(catalog[i].additive)car.fitted&=~part_bit(i);
    });
}
inline bool select_sheet(GarageBook& cars,uint64_t model,int sheet) {
    if(sheet<0||sheet>=sheet_count)return false;
    return edit_car(cars,model,[sheet](CarRecord& car){car.sheet=sheet;});
}
// A settings page's change, into the sheet in use. Refused without the part.
template<class Change>
bool edit_sheet(GarageBook& cars,uint64_t model,System system,Change&& change) {
    const auto found=cars.find(model);
    if(!system_open(found!=cars.end()?found->second:CarRecord{},system))return false;
    return edit_car(cars,model,[&](CarRecord& car){change(car.sheets[size_t(car.sheet)]);});
}
inline bool set_gear_setting(GarageBook& cars,uint64_t model,const std::optional<GearSetup>& setup) {
    if(setup&&!valid_setup(*setup))return false;
    if(const auto at=cars.find(model);at!=cars.end()&&close_fitted(at->second))return false;
    return edit_sheet(cars,model,System::gears,[&](SettingsSheet& s){s.gears=setup;});
}
inline bool set_diff_setting(GarageBook& cars,uint64_t model,const DiffSetup& setup) {
    if(!valid_axle(setup.front)||!valid_axle(setup.rear))return false;
    return edit_sheet(cars,model,System::differential,[&](SettingsSheet& s){s.diff=setup;});
}
inline bool set_tyre_setting(GarageBook& cars,uint64_t model,const TyreSetup& setup) {
    if(!valid_tyres(setup))return false;
    const auto found=cars.find(model);
    if(found==cars.end()||!has_grade(found->second,setup.front)||!has_grade(found->second,setup.rear))return false;
    return edit_sheet(cars,model,System::tyres,[&](SettingsSheet& s){s.tyres=setup;});
}
inline bool set_brake_setting(GarageBook& cars,uint64_t model,const BrakeSetup& setup) {
    if(!valid_brakes(setup))return false;
    return edit_sheet(cars,model,System::brakes,[&](SettingsSheet& s){s.brakes=setup.ref?setup:BrakeSetup{};});
}
// The page's change on the kit: what the kit does not open stays in the sheet.
inline bool set_suspension_setting(GarageBook& cars,uint64_t model,const SuspensionSetup& setup,const SuspensionKit& kit=full_kit()) {
    if(!valid_suspension(setup))return false;
    return edit_sheet(cars,model,System::suspension,[&](SettingsSheet& s){s.suspension=merge_suspension(kit,s.suspension,setup);});
}

inline bool set_engine_setting(GarageBook& cars,uint64_t model,const EngineSetup& setup) {
    if(!valid_engine(setup))return false;
    return edit_sheet(cars,model,System::engine,[&](SettingsSheet& s){s.engine=setup;});
}
// What the parts on a car and its limiter make of its engine. Parts without
// figures change nothing.
inline EngineBuild engine_build(const CarRecord& car,const PartTable& figures) {
    EngineBuild build{};
    build.limiter=in_use(car).engine.limiter;
    for(size_t i=0;i<catalog.size();++i){
        if(catalog[i].opens!=System::engine||!(car.fitted&part_bit(i)))continue;
        if(catalog[i].nitrous_s){build.nitrous_s=catalog[i].nitrous_s;continue;}
        if(catalog[i].additive){build.additive=1.f+float(catalog[i].additive)*0.01f;continue;}
        const auto f=figures.find(catalog[i].id);
        if(f==figures.end())continue;
        if(catalog[i].slot==forced_slot)build.forced=forced_induction(f->second);
        else fit_figures(build.torque,f->second);
    }
    return build;
}

inline bool set_weight_setting(GarageBook& cars,uint64_t model,const WeightSetup& setup) {
    if(!valid_weight(setup))return false;
    return edit_sheet(cars,model,System::weight,[&](SettingsSheet& s){s.weight=setup;});
}
// What the weight parts on a car and its ballast make of its weight. Parts
// without figures change nothing.
inline WeightBuild weight_build(const CarRecord& car,const WeightTable& figures) {
    WeightBuild build{};
    build.ballast=in_use(car).weight.ballast;
    for(size_t i=0;i<catalog.size();++i){
        if(catalog[i].opens!=System::weight||!(car.fitted&part_bit(i)))continue;
        if(const auto f=figures.find(catalog[i].id);f!=figures.end())fit_weight(build,f->second);
    }
    return build;
}

// What the parts on a car make of its drivetrain: the flywheel's, clutch's and
// shaft's figures, and how far its engine parts move the revs. Parts without
// figures change nothing.
inline DrivetrainBuild drivetrain_build(const CarRecord& car,const DrivetrainTable& figures,const PartTable& engine={}) {
    DrivetrainBuild build{};
    for(size_t i=0;i<catalog.size();++i){
        if(!(car.fitted&part_bit(i)))continue;
        if(catalog[i].opens==System::drivetrain){
            if(const auto f=figures.find(catalog[i].id);f!=figures.end())fit_drivetrain(build,f->second);
        }else if(catalog[i].opens==System::engine){
            if(const auto f=engine.find(catalog[i].id);f!=engine.end()){
                build.rev_rpm+=f->second.limit;build.curve_rpm+=f->second.shift;
            }
        }
    }
    return build;
}

inline bool set_aero_setting(GarageBook& cars,uint64_t model,const AeroSetup& setup) {
    if(!valid_aero(setup))return false;
    return edit_sheet(cars,model,System::aero,[&](SettingsSheet& s){s.aero=setup;});
}
// What the aero parts on a car and its settings make of its downforce: an end
// without a part gets none.
inline AeroBuild aero_build(const CarRecord& car) {
    AeroBuild build{};
    const auto setup=in_use(car).aero;
    if(const auto kit=find_part("aero-front");kit&&(car.fitted&part_bit(*kit)))build.front=setup.front;
    if(const auto wing=find_part("aero-wing");wing&&(car.fitted&part_bit(*wing)))build.rear=setup.rear;
    return build;
}

inline bool set_centre_setting(GarageBook& cars,uint64_t model,const CentreSetup& setup) {
    if(!valid_centre(setup))return false;
    return edit_sheet(cars,model,System::centre,[&](SettingsSheet& s){s.centre=setup;});
}

inline bool set_aid_setting(GarageBook& cars,uint64_t model,const AidSetup& setup) {
    if(!valid_aids(setup))return false;
    return edit_sheet(cars,model,System::aids,[&](SettingsSheet& s){s.aids=setup;});
}

// The setups each system drives with, one per car model that changes anything.
struct SystemBooks {
    GearBook gears;
    DiffBook diffs;
    TyreBook tyres;
    BrakeBook brakes;
    SuspensionBook suspension;
    std::map<uint64_t,EngineBuild> engines;
    std::map<uint64_t,DrivetrainBuild> drivetrains;
    std::map<uint64_t,WeightBuild> weights;
    AeroBook aeros;
    CentreBook centres;
    std::map<uint64_t,AidSetup> aids;
    // The models with a close-ratio box, whose ratios are worked out in the car.
    std::set<uint64_t> close;
};
inline SystemBooks books_in_use(const GarageBook& cars,const PartTable& figures={},const DrivetrainTable& drivetrain={},
                                const WeightTable& weight={},const SuspensionKitTable& kits={}) {
    SystemBooks out;
    for(const auto& [model,car]:cars){
        const auto s=in_use(car);
        if(s.gears)out.gears[model]=*s.gears;
        if(s.diff!=DiffSetup{})out.diffs[model]=s.diff;
        if(any_grade(s.tyres))out.tyres[model]=s.tyres;
        if(s.brakes.ref)out.brakes[model]=s.brakes;
        if(system_open(car,System::suspension)){
            const auto& sheet=car.sheets[size_t(car.sheet)].suspension;
            if(const auto effective=effective_suspension(suspension_kit(car,kits),sheet);effective.custom)out.suspension[model]=effective;
        }
        if(const auto build=engine_build(car,figures);changes_engine(build))out.engines[model]=build;
        if(const auto build=drivetrain_build(car,drivetrain,figures);changes_drivetrain(build))out.drivetrains[model]=build;
        if(const auto build=weight_build(car,weight);changes_weight(build))out.weights[model]=build;
        if(const auto build=aero_build(car);changes_aero(build))out.aeros[model]=build;
        if(system_open(car,System::centre))out.centres[model]=s.centre.front;
        if(any_aid(s.aids))out.aids[model]=s.aids;
        if(close_fitted(car))out.close.insert(model);
    }
    return out;
}

// The file:
//   motorsport-garage-v1
//   car <model> <A, B or C: the sheet in use>
//   owned <part> ...
//   fitted <part> ...
//   <A, B or C> <gears, diff, tyres, brakes, suspension, engine, weight, aero,
//       centre or aids> <figures>
// The figures are those of the system's own file format; for the engine, the
// power limiter in percent, for the weight, the ballast in kilograms, for the
// aero, the front and rear downforce, for the centre differential, the front's
// share in percent, and for the driving aids, the traction control level and
// the stability management's oversteer and understeer levels and, where set,
// the tyre wear and fuel use rates.
namespace garage_detail {
// The figures of one system's setup, as its own file writes them.
template<class Book,class Write>
std::string figures(const typename Book::mapped_type& setup,Write write) {
    const std::string text=write(Book{{1,setup}});
    const auto line=text.find('\n')+1;
    if(line>=text.size())return {};
    return text.substr(line+2,text.size()-line-3);
}
// Read back by that system's reader, so a sheet takes exactly what it takes.
template<class Read>
auto parse(const char* header,std::string_view figures,Read read) {
    std::string text=header;text+="\n1 ";text+=figures;
    const auto book=read(std::string_view(text));
    using Setup=typename std::remove_reference_t<decltype(*book)>::mapped_type;
    if(!book||book->size()!=1)return std::optional<Setup>{};
    return std::optional<Setup>{book->begin()->second};
}
inline std::string_view word(std::string_view& line) noexcept {
    const auto end=line.find(' ');
    const auto out=line.substr(0,end);
    line.remove_prefix(end==std::string_view::npos?line.size():end+1);
    return out;
}
inline bool read_system(SettingsSheet& sheet,std::string_view system,std::string_view rest,unsigned& seen) {
    const auto once=[&seen](System s){const unsigned bit=1u<<unsigned(s);if(seen&bit)return false;seen|=bit;return true;};
    if(system=="gears"){
        const auto v=parse("motorsport-gears-v1",rest,read_gears);
        if(!v||!once(System::gears))return false;
        sheet.gears=*v;return true;
    }
    if(system=="diff"){
        const auto v=parse("motorsport-diff-v1",rest,read_diffs);
        if(!v||!once(System::differential))return false;
        sheet.diff=*v;return true;
    }
    if(system=="tyres"){
        const auto v=parse("motorsport-tyres-v1",rest,read_tyres);
        if(!v||!once(System::tyres))return false;
        sheet.tyres=*v;return true;
    }
    if(system=="brakes"){
        const auto v=parse("motorsport-brakes-v1",rest,read_brakes);
        if(!v||!once(System::brakes))return false;
        sheet.brakes=*v;return true;
    }
    if(system=="suspension"){
        const auto v=parse("motorsport-suspension-v1",rest,read_suspension);
        if(!v||!once(System::suspension))return false;
        sheet.suspension=*v;return true;
    }
    if(system=="engine"){
        EngineSetup v{};
        const auto r=std::from_chars(rest.data(),rest.data()+rest.size(),v.limiter);
        if(r.ec!=std::errc{}||r.ptr!=rest.data()+rest.size()||!valid_engine(v)||!once(System::engine))return false;
        sheet.engine=v;return true;
    }
    if(system=="weight"){
        WeightSetup v{};
        const auto r=std::from_chars(rest.data(),rest.data()+rest.size(),v.ballast);
        if(r.ec!=std::errc{}||r.ptr!=rest.data()+rest.size()||!valid_weight(v)||!once(System::weight))return false;
        sheet.weight=v;return true;
    }
    if(system=="aero"){
        AeroSetup v{};
        const char* at=rest.data();const char* stop=rest.data()+rest.size();
        const auto front=std::from_chars(at,stop,v.front);
        if(front.ec!=std::errc{}||front.ptr>=stop||*front.ptr!=' ')return false;
        const auto rear=std::from_chars(front.ptr+1,stop,v.rear);
        if(rear.ec!=std::errc{}||rear.ptr!=stop||!valid_aero(v)||!once(System::aero))return false;
        sheet.aero=v;return true;
    }
    if(system=="centre"){
        CentreSetup v{};
        const auto r=std::from_chars(rest.data(),rest.data()+rest.size(),v.front);
        if(r.ec!=std::errc{}||r.ptr!=rest.data()+rest.size()||!valid_centre(v)||!once(System::centre))return false;
        sheet.centre=v;return true;
    }
    if(system=="aids"){
        AidSetup v{};
        const char* at=rest.data();const char* stop=rest.data()+rest.size();
        const auto number=[&at,stop](int& value,bool first){
            if(!first){if(at>=stop||*at!=' ')return false;++at;}
            const auto r=std::from_chars(at,stop,value);
            at=r.ptr;return r.ec==std::errc{};
        };
        if(!number(v.tcs,true)||!number(v.oversteer,false)||!number(v.understeer,false))return false;
        if(at!=stop&&(!number(v.wear,false)||!number(v.fuel,false)))return false;
        if(at!=stop||!valid_aids(v)||!once(System::aids))return false;
        sheet.aids=v;return true;
    }
    return false;
}
inline bool read_parts(std::string_view rest,uint64_t& out) noexcept {
    while(!rest.empty()){
        const auto part=find_part(word(rest));
        if(!part||(out&part_bit(*part)))return false;
        out|=part_bit(*part);
    }
    return true;
}
}
// A damaged file is refused whole, so nothing is ever saved over it.
inline std::optional<GarageBook> read_garage(std::string_view text) {
    using namespace garage_detail;
    if(text.size()>max_garage_file)return {};
    GarageBook cars;bool header=false;
    CarRecord* car=nullptr;
    // Lines already met for the car being read.
    std::array<unsigned,sheet_count> seen{};unsigned lists=0;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-garage-v1")return {};header=true;continue;}
        if(line.empty())continue;
        const auto key=word(line);
        if(key=="car"){
            const auto name=word(line);uint64_t model{};
            const auto r=std::from_chars(name.data(),name.data()+name.size(),model,16);
            if(r.ec!=std::errc{}||r.ptr!=name.data()+name.size()||!model)return {};
            if(line.size()!=1||line[0]<'A'||line[0]>='A'+sheet_count||cars.size()>=max_garage_cars)return {};
            const auto [at,fresh]=cars.emplace(model,CarRecord{});
            if(!fresh)return {};
            car=&at->second;car->sheet=line[0]-'A';seen={};lists=0;
        }else if(!car)return {};
        else if(key=="paid"){
            const auto what=word(line);int credits{};
            const auto r=std::from_chars(line.data(),line.data()+line.size(),credits);
            if(what.empty()||what.size()>32||r.ec!=std::errc{}||r.ptr!=line.data()+line.size()||
               credits<0||credits>100'000'000||car->paid.size()>=max_paid)return {};
            for(const char c:what)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c==':'))return {};
            car->paid.push_back({std::string(what),credits});
        }else if(key=="look"){
            const auto hex=[&line](uint32_t& out){
                const auto text=word(line);
                const auto r=std::from_chars(text.data(),text.data()+text.size(),out,16);
                return !text.empty()&&r.ec==std::errc{}&&r.ptr==text.data()+text.size();
            };
            uint32_t slot{};Look look{};
            if(!hex(slot)||!hex(look.item)||!hex(look.own)||!slot||!look.item)return {};
            // Then "slot:item" for each part it pushed out.
            while(!line.empty()){
                const auto entry=word(line);
                const auto* last=entry.data()+entry.size();
                std::pair<uint32_t,uint32_t> part{};
                const auto at=std::from_chars(entry.data(),last,part.first,16);
                if(at.ec!=std::errc{}||at.ptr==last||*at.ptr!=':'||!part.first||look.was.size()>=max_displaced)return {};
                const auto to=std::from_chars(at.ptr+1,last,part.second,16);
                if(to.ec!=std::errc{}||to.ptr!=last)return {};
                look.was.push_back(part);
            }
            std::sort(look.was.begin(),look.was.end());
            if(car->looks.size()>=max_looks||!car->looks.emplace(slot,std::move(look)).second)return {};
        }
        else if(key=="owned"||key=="fitted"){
            const unsigned bit=key=="owned"?1u:2u;
            if((lists&bit)||!read_parts(line,key=="owned"?car->owned:car->fitted))return {};
            lists|=bit;
        }else{
            if(key.size()!=1||key[0]<'A'||key[0]>='A'+sheet_count)return {};
            const int at=key[0]-'A';
            const auto system=word(line);
            if(!read_system(car->sheets[size_t(at)],system,line,seen[size_t(at)]))return {};
        }
    }
    if(!header)return {};
    // A fitted part is an owned one.
    for(const auto& [model,record]:cars)if(record.fitted&~record.owned)return {};
    return cars;
}
inline std::string write_garage(const GarageBook& cars) {
    using namespace garage_detail;
    std::string out="motorsport-garage-v1\n";
    for(const auto& [model,car]:cars){
        if(!model||car.sheet<0||car.sheet>=sheet_count)continue;
        char number[32];const auto r=std::to_chars(number,number+sizeof(number),model,16);
        out+="car ";out.append(number,r.ptr);out+=' ';out+=sheet_name(car.sheet);out+='\n';
        for(const auto& [label,bits]:{std::pair{"owned",car.owned},std::pair{"fitted",car.fitted}}){
            if(!bits)continue;
            out+=label;
            for(size_t i=0;i<catalog.size();++i)if(bits&part_bit(i)){out+=' ';out+=catalog[i].id;}
            out+='\n';
        }
        for(const auto& p:car.paid){out+="paid ";out+=p.what;out+=' ';out+=std::to_string(p.credits);out+='\n';}
        for(const auto& [slot,look]:car.looks){
            out+="look";
            for(const uint32_t v:{slot,look.item,look.own}){
                char hex[16];const auto end=std::to_chars(hex,hex+sizeof(hex),v,16);
                out+=' ';out.append(hex,end.ptr);
            }
            for(const auto& [at,item]:look.was){
                char hex[32];auto end=std::to_chars(hex,hex+sizeof(hex),at,16).ptr;
                *end++=':';end=std::to_chars(end,hex+sizeof(hex),item,16).ptr;
                out+=' ';out.append(hex,end);
            }
            out+='\n';
        }
        for(int i=0;i<sheet_count;++i){
            const auto& s=car.sheets[size_t(i)];
            const auto line=[&out,i](const char* system,const std::string& values){
                if(values.empty())return;
                out+=sheet_name(i);out+=' ';out+=system;out+=' ';out+=values;out+='\n';
            };
            if(s.gears)line("gears",figures<GearBook>(*s.gears,write_gears));
            if(s.diff!=DiffSetup{})line("diff",figures<DiffBook>(s.diff,write_diffs));
            if(any_grade(s.tyres))line("tyres",figures<TyreBook>(s.tyres,write_tyres));
            if(s.brakes.ref)line("brakes",figures<BrakeBook>(s.brakes,write_brakes));
            if(s.suspension.custom)line("suspension",figures<SuspensionBook>(s.suspension,write_suspension));
            if(s.engine!=EngineSetup{})line("engine",std::to_string(s.engine.limiter));
            if(s.weight!=WeightSetup{})line("weight",std::to_string(s.weight.ballast));
            if(s.aero!=AeroSetup{})line("aero",std::to_string(s.aero.front)+" "+std::to_string(s.aero.rear));
            if(s.centre!=CentreSetup{})line("centre",std::to_string(s.centre.front));
            if(any_aid(s.aids)){
                std::string v=std::to_string(s.aids.tcs)+" "+std::to_string(s.aids.oversteer)+" "+std::to_string(s.aids.understeer);
                if(s.aids.wear||s.aids.fuel)v+=" "+std::to_string(s.aids.wear)+" "+std::to_string(s.aids.fuel);
                line("aids",v);
            }
        }
    }
    return out;
}

// The setups of v0.18.0 and before as each car's sheet A, with what they need
// already owned and fitted.
inline GarageBook import_setups(const SystemBooks& old) {
    GarageBook cars;
    const auto give=[&cars](uint64_t model,std::string_view id)->CarRecord*{
        if(!model||(!cars.count(model)&&cars.size()>=max_garage_cars))return nullptr;
        auto& car=cars[model];
        if(const auto part=find_part(id)){
            car.owned|=part_bit(*part);
            if(!catalog[*part].grade)car.fitted|=part_bit(*part);
        }
        return &car;
    };
    for(const auto& [model,setup]:old.gears)if(auto* car=give(model,"gearbox-full"))car->sheets[0].gears=setup;
    for(const auto& [model,setup]:old.diffs)if(auto* car=give(model,"lsd"))car->sheets[0].diff=setup;
    for(const auto& [model,setup]:old.tyres)
        for(const int grade:{setup.front,setup.rear}){
            if(!grade)continue;
            for(size_t i=0;i<catalog.size();++i)
                if(catalog[i].grade==grade)if(auto* car=give(model,catalog[i].id))car->sheets[0].tyres=setup;
        }
    for(const auto& [model,setup]:old.brakes)if(auto* car=give(model,"brake-balance"))car->sheets[0].brakes=setup;
    for(const auto& [model,setup]:old.suspension)if(auto* car=give(model,"suspension-full"))car->sheets[0].suspension=setup;
    return cars;
}

inline constexpr const char* garage_file_name="garage-v1.txt";
struct GarageLoad {
    GarageBook cars;
    // False: garage-v1.txt is there and cannot be read, so nothing is saved.
    bool file_ok{true};
    // The file did not exist: write it.
    bool imported{};
    // Old setup files that could not be read, for the status file.
    std::string unread;
};
// Empty when there is no such file. A file that cannot be taken in comes back
// as text no reader accepts.
inline std::optional<std::string> read_setup_file(const std::filesystem::path& path,size_t limit) {
    std::error_code ec;
    if(!std::filesystem::exists(path,ec))return ec?std::optional<std::string>{"?"}:std::nullopt;
    const auto size=std::filesystem::file_size(path,ec);
    if(ec||size>limit)return std::string("?");
    std::ifstream in(path,std::ios::binary);
    if(!in)return std::string("?");
    return std::string(std::istreambuf_iterator<char>(in),{});
}
// Reads the garage; without one, takes over the old setup files, which stay
// where they are. Reads files: not for the game's threads.
inline GarageLoad load_garage(const std::filesystem::path& dir) {
    GarageLoad out;
    if(const auto text=read_setup_file(dir/garage_file_name,max_garage_file)){
        auto parsed=read_garage(*text);
        out.file_ok=parsed.has_value();
        if(parsed)out.cars=std::move(*parsed);
        return out;
    }
    SystemBooks old;
    const auto take=[&](const char* name,auto read,auto& book){
        const auto text=read_setup_file(dir/name,32768);
        if(!text)return;
        if(auto parsed=read(std::string_view(*text)))book=std::move(*parsed);
        else {if(!out.unread.empty())out.unread+=' ';out.unread+=name;}
    };
    take("gears-v1.txt",read_gears,old.gears);
    take("diff-v1.txt",read_diffs,old.diffs);
    take("tyres-v1.txt",read_tyres,old.tyres);
    take("brakes-v1.txt",read_brakes,old.brakes);
    take("suspension-v1.txt",read_suspension,old.suspension);
    out.cars=import_setups(old);
    out.imported=true;
    return out;
}
}
