#include "drive_record.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
using namespace motorsport;
namespace {
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
}
int main(){
    check(drive_row_due(1000,0,20.f,0.f),"moving, coasting");
    check(drive_row_due(1000,0,0.f,1.f),"standing with the throttle down: a launch");
    check(drive_row_due(1000,0,0.f,-1.f),"standing on the brake or reversing");
    check(!drive_row_due(1000,0,0.2f,0.f),"parked");
    check(!drive_row_due(1000,950,20.f,1.f),"ten a second at most");
    check(drive_row_due(1050,950,20.f,1.f),"the next one");
    check(!drive_row_due(1000,0,-1.f,1.f),"speed unknown");
    check(!drive_row_due(1000,0,std::numeric_limits<float>::quiet_NaN(),1.f),"speed not a number");

    DriveRow r{};
    r.tick=1234;r.model=0x48ae8b3ad2bcf538ULL;r.speed=25.5f;r.engine_rpm=3000;r.redline_rpm=5250;r.throttle=1;
    r.wheel_rad_s=80;r.wheel_radius=0.3225f;r.gear=2;r.shifting=false;r.manual=true;r.own=false;
    r.setup.gears=3;r.setup.final_drive=3.5f;r.setup.ratio={2.76f,1.56f,1.f};
    std::ostringstream out;write_drive_row(out,r);
    check(out.str()=="1234,48ae8b3ad2bcf538,25.5,3000,5250,1,80,0.3225,2,0,1,0,3.5,2.76;1.56;1\n","row");
    const std::string header=drive_header,row=out.str();
    check(std::count(header.begin(),header.end(),',')==std::count(row.begin(),row.end(),','),"a value for every column");
    std::cout<<"Drive record tests passed: when a row is due, and its columns.\n";
}
