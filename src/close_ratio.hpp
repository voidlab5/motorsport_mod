#pragma once
// The reference's close-ratio gearbox on the car's own number of gears
// (docs/DRIVETRAIN_REMAINDER.md). The reference game keeps no ratios for it: it has one figure,
// the speed the box is to reach, and works the gears out from that. The top
// gear reaches that speed at the rev limit, each gear below is a step shorter
// than the one above it, the step grows a little with every gear, and first has
// a factor of its own. The figures are the reference's, one set each for 5, 6 and 7
// gears. The speed used here is the one the car's own top gear reaches, so top
// speed stays and the gears under it close up.
#include "gear_setup.hpp"

namespace motorsport {
// The reference's six figures for a gear count: the step, the step's growth and first
// gear's factor, each as the value at 400 km/h and at 150 km/h, in the form
// 200 / figure.
struct CloseShape {int step_fast,step_slow,growth_fast,growth_slow,first_fast,first_slow;};
inline constexpr std::array<CloseShape,3> close_shapes{{
    {155,165,188,190,190,200},{165,175,190,192,190,200},{170,180,192,194,190,200}}};
// Counts under five use the reference's five-speed figures, over seven its seven-speed.
inline const CloseShape& close_shape(int gears) noexcept {return close_shapes[size_t(std::clamp(gears,5,7)-5)];}
// The range of the reference's speed setting, km/h.
inline constexpr float close_speed_min=100.f,close_speed_max=420.f;

// The close box's ratios for a car. `redline_rad` is the engine's limit in
// rad/s and `radius` the driven wheels', in m. False when they are not known or
// the box does not come out as one.
inline bool close_setup(const GearStock& s,float redline_rad,float radius,GearSetup& out) noexcept {
    if(!valid_stock(s)||!(redline_rad>50.f&&redline_rad<3000.f)||!(radius>0.1f&&radius<1.5f))return false;
    const int gears=s.count-s.first;
    if(gears<2)return false;
    const float top=s.ratios[s.count-1];
    const float kmh=std::clamp(redline_rad*radius/(top*s.final_drive)*3.6f,close_speed_min,close_speed_max);
    const float at=(kmh-150.f)/250.f;
    const auto figure=[at](int fast,int slow){return 200.f/float(slow)+at*(200.f/float(fast)-200.f/float(slow));};
    const auto& k=close_shape(gears);
    float step=figure(k.step_fast,k.step_slow);
    const float growth=figure(k.growth_fast,k.growth_slow),first=figure(k.first_fast,k.first_slow);
    GearSetup u{};
    u.gears=gears;u.final_drive=s.final_drive;u.ratio[gears-1]=top;
    float ratio=top;
    for(int i=gears-2;i>=1;--i){
        ratio*=step;step*=growth;
        u.ratio[i]=std::round(ratio*1000.f)/1000.f;
    }
    u.ratio[0]=std::round(first*ratio*step*1000.f)/1000.f;
    if(!valid_setup(u))return false;
    out=u;return true;
}
}
