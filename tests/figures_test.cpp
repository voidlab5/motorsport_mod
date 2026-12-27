// The car figures: the reference's points formula, the top speed against the body's
// resistance, the figures of a car's parts, and their lines on the pages.
#include "figures.hpp"
#include "handling_menu.hpp"
#include "host_overlay_client.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b,float by) {return std::fabs(a-b)<=by;}

// Worked from the reference's instructions (0x557228) one at a time, not from this code.
void points() {
    PointsInputs road{};road.power_kw=110.3f;road.torque_nm=147.f;road.mass_kg=1100.f;road.grip_front=road.grip_rear=1.2f;
    require(about(performance_points(road),346.15f,0.5f),"150 PS, 1100 kg, rear drive");
    PointsInputs both{};both.power_kw=353.f;both.torque_nm=588.f;both.mass_kg=1740.f;both.front_share=0.53f;
    both.grip_front=both.grip_rear=1.3f;both.front_driven=both.rear_driven=true;
    require(about(performance_points(both),494.23f,0.5f),"480 PS, 1740 kg, four wheel drive");
    PointsInputs light{};light.power_kw=60.f;light.torque_nm=100.f;light.mass_kg=800.f;light.front_share=0.6f;
    light.grip_front=light.grip_rear=1.45f;light.front_driven=true;light.rear_driven=false;
    require(about(performance_points(light),348.37f,0.5f),"a light front wheel drive car gets the reference's bonus");
    PointsInputs wing{};wing.power_kw=300.f;wing.torque_nm=500.f;wing.mass_kg=1500.f;wing.grip_front=wing.grip_rear=1.8f;
    wing.downforce_front=0.1134f;wing.downforce_rear=0.1701f;
    require(about(performance_points(wing),575.95f,0.5f),"with downforce and Racing Soft grip");
    require(performance_points({})==0.f,"nothing to go on, no points");
}
// A flat 300 Nm to 600 rad/s through one gear of 4 on 0.3 m wheels pushes with
// 4000 N at any speed, up to 45 m/s.
void speed() {
    EngineCurve curve{};curve.idle=80.f;curve.limit=600.f;
    for(int i=0;i<curve_points;++i){
        curve.speed[size_t(i)]=curve.idle+(curve.limit-curve.idle)*float(i)/float(curve_points-1);curve.full[size_t(i)]=300.f;
    }
    GearSetup one{};one.gears=1;one.final_drive=4.f;one.ratio[0]=1.f;
    require(about(top_speed(curve,one,0.3f,1500.f,0.f,0.f,0.f),45.f,0.11f),"with nothing against it, the limiter ends it");
    // 1000 kg x (0.01 + 0.01 v + 0.003 v^2) = 4000 N at v = 34.8406.
    require(about(top_speed(curve,one,0.3f,1000.f,0.01f,0.01f,0.003f),34.8406f,0.11f),"the body's resistance ends it sooner");
    require(top_speed(curve,one,0.3f,1000.f,0.01f,0.01f,0.003f,1.f)<34.f,"added drag holds it back further");
    require(top_speed(curve,one,0.f,1000.f,0.f,0.f,0.f)==0.f&&top_speed(curve,{},0.3f,1000.f,0.f,0.f,0.f)==0.f,"no wheel or no gears, no figure");
}
CarFacts facts() {
    CarFacts out{};
    out.curve.idle=80.f;out.curve.limit=600.f;
    for(int i=0;i<curve_points;++i){
        out.curve.speed[size_t(i)]=80.f+520.f*float(i)/float(curve_points-1);out.curve.full[size_t(i)]=400.f;
    }
    out.mass=1500.f;out.resist=out.resist_speed=0.01f;out.resist_square=0.0006f;
    out.grip_front=out.grip_rear=1.6f;out.rear_driven=true;
    out.gears.count=4;out.gears.first=1;out.gears.final_drive=3.f;out.gears.ratios={-3.f,3.f,1.6f,1.f};
    out.wheel_radius=0.33f;
    return out;
}
void of_parts() {
    const auto car=facts();
    const auto stock=car_figures(car,{},{},{},{});
    require(stock.has_value(),"a car with no record has its own figures");
    require(about(stock->power_kw,240.f,0.1f)&&stock->torque_nm==400.f&&stock->mass_kg==1500.f,"400 Nm to 600 rad/s is 240 kW");
    require(stock->top_mps>40.f&&stock->top_mps<=66.1f&&stock->points>200.f&&stock->points<900.f,"a top speed within the gearing, and points");

    GarageBook cars;const uint64_t model=7;
    require(toggle_part(cars,model,*find_part("weight-1")),"fit a weight stage");
    WeightTable weights;weights["weight-1"]={930,0};
    const auto light=car_figures(car,cars[model],{},{},weights);
    require(light&&about(light->mass_kg,1395.f,0.1f)&&light->points>stock->points,"lighter, more points");

    GarageBook shod;
    require(toggle_part(shod,model,*find_part("tyre-comfort-hard")),"fit Comfort Hard");
    const auto hard=car_figures(car,shod[model],{},{},{});
    require(hard&&hard->points<stock->points&&hard->power_kw==stock->power_kw,"less grip, fewer points, the same power");

    GarageBook winged;
    require(toggle_part(winged,model,*find_part("aero-wing")),"fit the wing");
    const auto wing=car_figures(car,winged[model],{},{},{});
    require(wing&&wing->points>stock->points&&wing->top_mps<=stock->top_mps,"downforce adds points and costs speed");

    CarFacts none=car;none.mass=0.f;
    require(!car_figures(none,{},{},{},{}),"no mass, no figures");
}
std::string page(GaragePage kind,const FiguresPanel& figures) {
    MenuPanel panel{};
    panel.garage.visible=true;panel.garage.page=kind;
    panel.garage.view.available=panel.garage.view.parked=true;panel.garage.view.model=7;
    panel.garage.view.systems=0x7ff;
    panel.figures=figures;
    return encode_host_panel(panel,false);
}
// The host takes 14 rows of 60 characters; a row is its style and its text.
void fits(const std::string& out) {
    int rows=0;size_t at=0;
    while(at<out.size()){
        const auto end=out.find('\n',at);
        const size_t length=(end==std::string::npos?out.size():end)-at;
        require(length<=62,"a row the host can show");
        ++rows;if(end==std::string::npos)break;at=end+1;
    }
    require(rows<=14,"no more than 14 rows");
}
void pages() {
    FiguresPanel figures;figures.now=CarFigures{240.f,400.f,1500.f,62.f,451.f};
    const auto hub=page(GaragePage::hub,figures);
    require(hub.find("Performance Points 451 (the reference's formula)")!=std::string::npos,"the hub names the points");
    require(hub.find("326 PS, 400 Nm, 1500 kg, top about 139 mph")!=std::string::npos,"and the rest");
    const std::string line="PP 451  326 PS  400 Nm  1500 kg  top 139 mph";
    require(page(GaragePage::settings,figures).find(line)!=std::string::npos,"the settings list's status line");
    require(page(GaragePage::parts,figures).find(line)!=std::string::npos,"the shop, a row that changes nothing");
    figures.with=CarFigures{300.f,520.f,1400.f,66.f,498.f};
    require(page(GaragePage::parts,figures).find("PP 451>498 PS 326>408 Nm 400>520 kg 1500>1400 mph 139>148")!=std::string::npos,
            "before and after");
    // 1000 kW is 1360 PS: with four-figure torque the line is past 60.
    figures.now=CarFigures{900.f,1200.f,1500.f,62.f,751.f};figures.with=CarFigures{1000.f,1300.f,1400.f,66.f,798.f};
    require(page(GaragePage::parts,figures).find("PP 751>798 PS 1224>1360 kg 1500>1400 mph 139>148")!=std::string::npos,
            "a longer one without torque");
    for(const auto kind:{GaragePage::hub,GaragePage::settings,GaragePage::parts,GaragePage::categories}){
        fits(page(kind,figures));fits(page(kind,{}));
    }
    require(page(GaragePage::hub,{}).find("Performance")==std::string::npos,"no figures, no lines");
}
}
int main() {
    points();speed();of_parts();pages();
    std::cout<<"Figures tests passed\n";
    return 0;
}
