#pragma once
// A car's figures: power, torque, weight, top speed and the reference's Performance
// Points, as the shop and the settings list show them, for the car as it is or
// with any part on or off (docs/FIGURES_RESEARCH.md).
#include "aero.hpp"
#include "close_ratio.hpp"
#include "drivetrain_parts.hpp"
#include "engine_probe.hpp"
#include "garage.hpp"
#include "tyres.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace motorsport {
// What is read from the car itself, before any part of ours.
struct CarFacts {
    // The title's torque curve, the engine alone.
    EngineCurve curve{};
    // The model's mass, kg.
    float mass{};
    // The body's own resistance, m/s^2: a constant, and factors on the speed and
    // on its square.
    float resist{},resist_speed{},resist_square{};
    // The title's peak friction of the car's own tyres.
    float grip_front{},grip_rear{};
    bool front_driven{},rear_driven{};
    GearStock gears{};
    float wheel_radius{};
};
struct CarFigures {
    float power_kw{},torque_nm{},mass_kg{},top_mps{},points{};
    bool operator==(const CarFigures&) const noexcept=default;
};

// What the reference's formula takes.
struct PointsInputs {
    float power_kw{},torque_nm{},mass_kg{};
    float front_share{0.5f};
    float grip_front{1.f},grip_rear{1.f};
    // Downforce, newtons per (m/s) squared, and the drag coefficient.
    float downforce_front{},downforce_rear{},drag{0.4f};
    bool front_driven{},rear_driven{true};
};
// The reference's Performance Points (its program at 0x557228): the power squared, the
// grip left for cornering while the driven wheels put that power down, the
// torque and the mass. Its per-car tyre factors are taken as 1 and its tyre
// load curve as flat.
inline float performance_points(const PointsInputs& in) noexcept {
    const float power=in.power_kw/0.73549875f,torque=in.torque_nm/9.8f,mass=in.mass_kg;
    if(!(power>0.f&&torque>0.f&&mass>50.f&&in.grip_front>0.f&&in.grip_rear>0.f))return 0.f;
    float light=1.f;
    if(const float under=mass-1050.f;under<0.f)light=std::max(under*under/144400.f+0.85f,1.f);
    // What the driven wheels must pass on, at the reference's reference speed.
    const bool both=in.front_driven&&in.rear_driven;
    const float drive=7.84f*power;
    const float front_drive=both?drive*0.5f:in.front_driven?drive:0.f;
    const float rear_drive=both?drive*0.5f:in.front_driven?0.f:drive;
    const auto left=[](float share,float downforce,float weight,float grip,float used){
        // The axle's grip in newtons at the reference's 50 m/s.
        const float force=(weight*share+downforce*2500.f)*grip;
        return std::max(std::sqrt(std::max(force*force-used*used,0.f))/force,0.1f);
    };
    const float weight=mass*9.8f,front=in.front_share,rear=1.f-front;
    const float cornering=0.5f*(in.grip_front*left(front,in.downforce_front,weight,in.grip_front,front_drive)+
                                in.grip_rear*left(rear,in.downforce_rear,weight,in.grip_rear,rear_drive));
    const float step=std::sqrt(std::sqrt(1.1025f*std::sqrt(1.05f)))-1.f;
    const float tyre=1.f+step*29.f*((in.grip_front*front+in.grip_rear*rear)/1.45f-1.f);
    const float air=(in.downforce_front+in.downforce_rear)*0.5f-((in.drag-0.4f)*0.4f+0.4f)+1.f;
    const float held=cornering*tyre;
    const float x=power*power*held*held*std::sqrt(torque)/(mass*std::sqrt(mass))*air*light;
    if(!(x>0.f))return 0.f;
    const float t=std::sqrt(std::sqrt(std::sqrt(x)))/2.5f-0.1f;
    const float rest=1.f-0.6f*t;
    return std::max(0.f,1000.f*(1.f-rest*rest));
}

// The highest speed at which some gear still pushes at least as hard as the car
// is held back: the air, the body's own resistance, and no revs past the limit.
// `drag` is added air drag, newtons per (m/s) squared.
inline float top_speed(const EngineCurve& curve,const GearSetup& gears,float radius,float mass,
                       float resist,float resist_speed,float resist_square,float drag=0.f) noexcept {
    if(!(radius>0.1f&&radius<1.5f&&mass>0.f&&curve.limit>0.f)||gears.gears<1||!(gears.final_drive>0.f))return 0.f;
    float top=0.f;
    for(int i=1;i<=1500;++i){
        const float v=float(i)*0.1f;
        const float held=mass*(resist+resist_speed*v+resist_square*v*v)+drag*v*v;
        for(int g=0;g<gears.gears&&g<int(gears.ratio.size());++g){
            const float ratio=gears.ratio[size_t(g)]*gears.final_drive,turns=v*ratio/radius;
            if(!(ratio>0.f)||turns>curve.limit)continue;
            if(curve_at(curve,std::max(turns,curve.idle),true)*ratio/radius>=held){top=v;break;}
        }
    }
    return top;
}

// The figures of the car with what its record has on it.
inline std::optional<CarFigures> car_figures(const CarFacts& facts,const CarRecord& car,const PartTable& parts,
                                             const DrivetrainTable& drivetrain,const WeightTable& weights) {
    if(!(facts.mass>50.f&&facts.curve.limit>0.f))return {};
    const auto engine=engine_build(car,parts);
    const auto drive=drivetrain_build(car,drivetrain,parts);
    const auto curve=scaled_curve(facts.curve,engine,curve_shift_rad(drive.curve_rpm),raised_limit(1.f,drive.rev_rpm)-1.f);
    const auto peaks=curve_peaks(curve);
    const auto sheet=in_use(car);
    const auto aero=aero_build(car);
    const bool front=valid_downforce(aero.front),rear=valid_downforce(aero.rear);
    const int above=(front?aero.front-downforce_min:0)+(rear?aero.rear-downforce_min:0);
    CarFigures out{};
    out.power_kw=peaks.power_kw;out.torque_nm=peaks.torque_nm;
    out.mass_kg=weight_for(facts.mass,weight_build(car,weights));
    GearSetup gears{};
    if(valid_stock(facts.gears)){
        gears=stock_setup(facts.gears);
        if(close_fitted(car)){
            GearSetup box{};
            if(close_setup(facts.gears,curve.limit,facts.wheel_radius,box))gears=box;
        }else if(sheet.gears&&setup_fits(facts.gears,*sheet.gears))gears=*sheet.gears;
    }
    out.top_mps=top_speed(curve,gears,facts.wheel_radius,out.mass_kg,facts.resist,facts.resist_speed,facts.resist_square,
                          aero_pressure*float(above)*drag_per_step);
    PointsInputs in{};
    in.power_kw=out.power_kw;in.torque_nm=out.torque_nm;in.mass_kg=out.mass_kg;
    in.grip_front=sheet.tyres.front?grade_cornering(sheet.tyres.front):facts.grip_front;
    in.grip_rear=sheet.tyres.rear?grade_cornering(sheet.tyres.rear):facts.grip_rear;
    in.downforce_front=front?aero_pressure*float(aero.front)*0.01f:0.f;
    in.downforce_rear=rear?aero_pressure*float(aero.rear)*0.01f:0.f;
    in.front_driven=facts.front_driven;in.rear_driven=facts.rear_driven;
    out.points=performance_points(in);
    return out;
}
// The figures the pages show: the car now, and with the shop row's part the
// other way, when that changes anything.
struct FiguresPanel {
    std::optional<CarFigures> now,with;
    bool operator==(const FiguresPanel&) const noexcept=default;
};
}
