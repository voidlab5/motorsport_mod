// The driving cameras' keys and seats.
#include "drive_camera.hpp"
#include <cstdlib>
#include <iostream>
using namespace motorsport::drive;
static void require(bool ok,const char* what){if(!ok){std::cerr<<"failed: "<<what<<'\n';std::exit(1);}}
static void keys() {
    Selector s;
    s.keys(false,false);require(!s.on,"the title's camera until asked");
    s.keys(true,false);require(s.on&&s.mode==Mode::chase,"C turns ours on");
    s.keys(true,false);require(s.mode==Mode::chase,"a key held is one press");
    s.keys(false,false);s.keys(true,false);require(s.mode==Mode::cockpit,"C again steps on");
    for(int i=0;i<3;++i){s.keys(false,false);s.keys(true,false);}
    require(s.mode==Mode::chase,"round to the first");
    s.keys(false,false);s.keys(true,false);s.keys(false,true);require(!s.on,"arrow down gives the title's back");
    s.keys(false,false);s.keys(true,false);require(s.on&&s.mode==Mode::cockpit,"and C brings back the last one");
    s.keys(false,false);s.deaf();s.keys(true,true);require(s.on&&s.mode==Mode::cockpit,"a key held in a menu is not a press after it");
    Selector p;
    p.pad(true);require(p.on&&p.mode==Mode::chase,"the pad's button turns ours on");
    p.pad(true);require(p.mode==Mode::chase,"held is one press");
    for(int i=0;i<3;++i){p.pad(false);p.pad(true);}
    require(p.on&&p.mode==Mode::bumper,"through all four");
    p.pad(false);p.pad(true);require(!p.on,"then the title's cameras");
    p.pad(true);require(!p.on,"and stays there while held");
    p.pad(false);p.pad(true);require(p.on&&p.mode==Mode::chase,"round again");
    p.pad(false);p.deaf();p.pad(true);require(p.mode==Mode::chase,"held in a menu is not a press");
}
static void seats() {
    const Size car{-0.95f,-2.3f,-0.6f,0.95f,2.3f,0.8f};
    require(sensible(car)&&!sensible({})&&!sensible({0,0,0,100,4,1}),"a car's size");
    const auto chase=seat_of(Mode::chase,car,{}),bumper=seat_of(Mode::bumper,car,{}),bonnet=seat_of(Mode::bonnet,car,{}),cockpit=seat_of(Mode::cockpit,car,{});
    require(chase.forward<car.min_y&&chase.up>car.max_z&&chase.level&&chase.dip>0.f,"chase: behind and above, looking down, level");
    require(bumper.forward>car.max_y&&bumper.up<0.f&&!bumper.level,"bumper: ahead of the nose, low");
    require(bonnet.forward>0.f&&bonnet.forward<car.max_y&&!bonnet.level,"bonnet: over the front half");
    require(cockpit.right<0.f&&cockpit.up<car.max_z&&cockpit.up>0.f,"cockpit without a head: the left seat, under the roof");
    const auto seen=seat_of(Mode::cockpit,car,vise::Vec3{-0.4f,-0.2f,0.45f});
    require(seen.right==-0.4f&&seen.forward>-0.2f&&seen.up>0.45f,"cockpit: just ahead of the face");
}
// As read from a seated driver: the crown and face, and the hands on the wheel
// out ahead and to the sides, about as high.
static void faces() {
    const Size car{-0.95f,-2.3f,-0.6f,0.95f,2.3f,0.8f};
    std::vector<vise::Vec3> bones{{-0.41f,-0.24f,0.78f},{-0.50f,-0.14f,0.69f},{-0.34f,-0.14f,0.68f},{-0.42f,-0.11f,0.66f},{-0.42f,-0.11f,0.65f},
                                  {-0.42f,-0.11f,0.64f},{-0.43f,-0.02f,0.63f},{-0.42f,-0.02f,0.62f},{-0.42f,-0.08f,0.57f},
                                  {-0.65f,0.35f,0.65f},{-0.56f,0.35f,0.60f},{-0.58f,0.41f,0.58f},{-0.4f,-0.3f,0.1f},{-900.f,1200.f,-30.f}};
    const auto face=face_of(bones,car);
    require(face&&std::abs(face->x+0.42f)<0.011f&&face->y>-0.02f&&face->y<0.05f&&face->z>0.6f&&face->z<0.7f,"the face, not the hands");
    require(!face_of(std::vector<vise::Vec3>{{0.f,0.f,0.5f}},car)&&!face_of({},car),"no head, no face");
}
// A turn to the left is positive, and so is a camera looking left.
static void swaying() {
    const Size car{-0.95f,-2.3f,-0.6f,0.95f,2.3f,0.8f};
    const Motion straight{0.f,30.f,0.f},left{0.6f,30.f,0.f},slide{0.f,30.f,-6.f},back{0.f,-8.f,0.5f};
    require(sway_for(Mode::chase,straight).yaw==0.f&&sway_for(Mode::cockpit,straight).yaw==0.f,"straight: nothing gives");
    require(sway_for(Mode::chase,left).yaw<0.f,"chase trails the car into a turn");
    require(sway_for(Mode::chase,slide).yaw>0.f,"chase follows where a sliding car goes");
    require(sway_for(Mode::chase,back).yaw==0.f,"and takes no notice of reversing");
    const auto eyes=sway_for(Mode::cockpit,left);
    require(eyes.yaw>0.f,"cockpit: a glance into the corner");
    require(std::abs(sway_for(Mode::bumper,left).yaw)<eyes.yaw,"the bumper hardly gives");
    require(std::abs(sway_for(Mode::chase,{50.f,30.f,0.f}).yaw)<=0.09f,"never far");
    Lean lean;const auto first=lean.step({0.2f},0.03f);
    require(first.yaw>0.f&&first.yaw<0.07f,"it gives over a moment");
    for(int i=0;i<100;++i)lean.step({0.2f},0.03f);
    require(std::abs(lean.now.yaw-0.2f)<0.001f,"and gets there");
    // The camera is never moved by it: only its look.
    for(const Mode mode:{Mode::chase,Mode::cockpit}){
        const auto seat=seat_of(mode,car,{}),turned=swayed(seat,{-0.2f});
        require(turned.right==seat.right&&turned.forward==seat.forward&&turned.up==seat.up&&turned.yaw==-0.2f,"only the look turns");
    }
}
void map_headings() {
    require(map_heading(0.f)==0&&map_heading(90.4f)==90&&map_heading(-90.f)==-90,"as they are");
    require(map_heading(190.f)==-170&&map_heading(-190.f)==170&&map_heading(360.f)==0&&map_heading(-360.f)==0,"brought round");
    require(map_heading_rad(0.f)==0&&map_heading_rad(1.5707963f)==90&&map_heading_rad(-1.5707963f)==-90,"radians converted to whole degrees");
    require(std::abs(map_heading_rad(3.1415926f))==180,"pi radians is +-180 degrees");
}
int main(){keys();seats();faces();swaying();map_headings();std::cout<<"drive camera tests passed\n";}
