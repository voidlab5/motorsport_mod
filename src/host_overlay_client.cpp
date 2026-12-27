#include "host_overlay_client.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace motorsport {
namespace {
void row(std::string& out,char tone,const char* text) {
    if(!out.empty())out+='\n';
    out+=tone;out+=text;
}
// The rows of a settings page whose part is not on the car.
void locked_rows(std::string& out,const char* how,std::initializer_list<const char*> names) {
    row(out,'W',how);
    for(const char* name:names){
        char line[61]{};std::snprintf(line,sizeof(line),"%-20s locked",name);row(out,'D',line);
    }
    row(out,'D',"Backspace: back");
}
// The gearbox page. The host takes 14 rows, so long gearboxes scroll.
void gear_page(std::string& out,const GearPanel& g,bool with_graph) {
    constexpr int window=9;
    const auto& v=g.view;char line[61]{};
    row(out,'H',"MOTORSPORT / GEARBOX");
    if(!v.available||!valid_stock(v.stock)){
        row(out,'D',"Waiting for the gearbox of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        row(out,'W',"Locked: fit the Customisable Transmission in the shop");
        const int gears=v.stock.count-v.stock.first;
        for(int i=0;i<=std::min(gears,10);++i){
            if(i==std::min(gears,10))std::snprintf(line,sizeof(line),"%-6s %6.3f   locked","Final",v.stock.final_drive);
            else std::snprintf(line,sizeof(line),"%-6d %6.3f   locked",i+1,v.stock.ratios[size_t(v.stock.first+i)]);
            row(out,'D',line);
        }
        row(out,'D',"Backspace: back");
        return;
    }
    const bool fits=v.setup&&setup_fits(v.stock,*v.setup);
    const GearSetup current=fits?*v.setup:stock_setup(v.stock);
    // The speed a ratio reaches at the rev limit, when the car's figures are known.
    const GraphData speeds=graph_data(g);
    const bool paced=std::isfinite(v.redline_rad)&&v.redline_rad>50.f&&v.redline_rad<3000.f;
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.close)row(out,v.applied?'T':'W',v.applied?"Reference close ratios are in use":"Close ratios are not in use yet");
    else if(v.setup&&!fits)row(out,'W',"Saved setup is for another gearbox | Ins: discard");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(fits)row(out,v.applied?'T':'W',v.applied?"Your ratios are in use":"Your ratios are not in use yet");
    else row(out,'D',"The car's own ratios");
    const int rows=current.gears+1,selected=std::min(static_cast<int>(g.selected),rows-1);
    const int top=std::clamp(selected-window/2,0,std::max(0,rows-window));
    for(int i=top;i<std::min(rows,top+window);++i){
        const bool final_row=i==current.gears;
        const float value=final_row?current.final_drive:current.ratio[i];
        const float own=final_row?v.stock.final_drive:v.stock.ratios[v.stock.first+i];
        char name[8]{};
        if(final_row)std::snprintf(name,sizeof(name),"Final");
        else std::snprintf(name,sizeof(name),"%d",i+1);
        // Beside each gear the speed at the limit; beside the final gear, top
        // gear's, which is the car's most.
        char speed[16]{};
        if(paced){
            const float ratio=final_row?current.ratio[current.gears-1]:value;
            std::snprintf(speed,sizeof(speed),final_row?"max %.0f mph":"%.0f mph",redline_speed(speeds,ratio,current.final_drive));
        }
        if(std::abs(value-own)>0.0005f)std::snprintf(line,sizeof(line),"%-6s %6.3f   %-13s (car: %.3f)",name,value,speed,own);
        else std::snprintf(line,sizeof(line),"%-6s %6.3f   %s",name,value,speed);
        row(out,i==selected?'S':'T',line);
    }
    if(v.close){
        row(out,'D',"A close-ratio box: its gears are not adjusted");
        row(out,'D',"Up/Down: look | Backspace: back");
        return;
    }
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: car's value | Ins: all | Backspace: back");
    if(with_graph)row(out,'D',"Mouse: drag a gear's line, or the FINAL dot");
}
// The differential page: each axle the game's own or the reference's three settings.
void diff_page(std::string& out,const DiffPanel& d) {
    const auto& v=d.view;char line[61]{};
    row(out,'H',"MOTORSPORT / DIFFERENTIAL");
    if(!v.available){
        row(out,'D',"Waiting for the gearbox of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        locked_rows(out,"Locked: fit the Customisable LSD in the shop",{"Initial torque","Acceleration","Braking"});
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see diff-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(any_custom(v.setup))row(out,v.applied?'T':'W',v.applied?"Your settings are in use":"Your settings are not in use yet");
    else row(out,'D',"The car's own differential");
    std::array<DiffRow,8> rows{};
    const unsigned count=diff_rows(v,rows);
    const unsigned selected=count?std::min(d.selected,count-1):0u;
    unsigned at=0;
    for(int axle=0;axle<2;++axle){
        const char* name=axle?"Rear":"Front";
        const AxleSetup& a=axle?v.setup.rear:v.setup.front;
        if(!(axle?v.rear_driven:v.front_driven)){
            std::snprintf(line,sizeof(line),"%-6s not driven",name);row(out,'D',line);continue;
        }
        for(;at<count&&rows[at].axle==axle;++at){
            switch(rows[at].field){
            case DiffField::mode: std::snprintf(line,sizeof(line),"%-6s %s",name,a.custom?"custom":"car's own");break;
            case DiffField::initial: std::snprintf(line,sizeof(line),"  Initial torque   %2d",a.initial);break;
            case DiffField::accel: std::snprintf(line,sizeof(line),"  Acceleration     %2d",a.accel);break;
            case DiffField::brake: std::snprintf(line,sizeof(line),"  Braking          %2d",a.brake);break;
            }
            row(out,at==selected?'S':'T',line);
        }
    }
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: car's own | Ins: both | Backspace: back");
}
// The tyre page: each axle the game's own or one of the reference's grades.
void tyre_page(std::string& out,const TyrePanel& t) {
    const auto& v=t.view;char line[61]{};
    row(out,'H',"MOTORSPORT / TYRES");
    if(!v.available){
        row(out,'D',"Waiting for the wheels of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        locked_rows(out,"Locked: buy tyres in the shop",{"Front","Rear"});
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see tyre-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(any_grade(v.setup))row(out,v.applied?'T':'W',v.applied?"Your tyres are in use":"Your tyres are not in use yet");
    else row(out,'D',"The car's own tyres");
    const auto axle_row=[&](unsigned index,const char* name,int grade,float own){
        const float grip=grade?grade_cornering(grade):own;
        if(grip>0.f)std::snprintf(line,sizeof(line),"%-6s %-17s grip %.2f",name,tyre_grade_table[size_t(grade)].name,grip);
        else std::snprintf(line,sizeof(line),"%-6s %s",name,tyre_grade_table[size_t(grade)].name);
        row(out,t.selected==index?'S':'T',line);
    };
    if(v.setup.front==v.setup.rear)std::snprintf(line,sizeof(line),"%-6s %s","Both",tyre_grade_table[size_t(v.setup.front)].name);
    else std::snprintf(line,sizeof(line),"%-6s front and rear differ","Both");
    row(out,t.selected==0?'S':'T',line);
    axle_row(1,"Front",v.setup.front,v.own_front);
    axle_row(2,"Rear",v.setup.rear,v.own_rear);
    row(out,'D',"Cornering grip; braking and drive 95%, Super Soft 100%");
    if(v.own_front>0.f&&v.own_rear>0.f){
        std::snprintf(line,sizeof(line),"Car's own, front: corners %.2f, brakes %.2f",v.own_front,v.long_front);row(out,'D',line);
        std::snprintf(line,sizeof(line),"Car's own, rear:  corners %.2f, brakes %.2f",v.own_rear,v.long_rear);row(out,'D',line);
    }
    if((v.owned&0xffe)!=0xffe)row(out,'D',"Only tyres you own: buy others in the shop");
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: car's own | Ins: all | Backspace: back");
}
// The brake page: the title's brakes, or the reference's with its two balances.
void brake_page(std::string& out,const BrakePanel& b) {
    const auto& v=b.view;char line[61]{};
    row(out,'H',"MOTORSPORT / BRAKES");
    if(!v.available){
        row(out,'D',"Waiting for the wheels of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        locked_rows(out,"Locked: fit the Brake Balance Controller in the shop",{"Reference brakes","Front balance","Rear balance"});
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see brake-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(v.setup.ref)row(out,v.applied?'T':'W',v.applied?"Reference brakes are in use":"Reference brakes are not in use yet");
    else row(out,'D',"The car's own brakes");
    std::snprintf(line,sizeof(line),"%-13s %s","Brakes",v.setup.ref?"the reference game":"car's own");
    row(out,b.selected==0?'S':'T',line);
    if(v.setup.ref){
        std::snprintf(line,sizeof(line),"  Front balance  %2d",v.setup.front);row(out,b.selected==1?'S':'T',line);
        std::snprintf(line,sizeof(line),"  Rear balance   %2d",v.setup.rear);row(out,b.selected==2?'S':'T',line);
        if(v.abs_wheels>0){
            std::snprintf(line,sizeof(line),"  Anti-lock      %s",v.setup.abs_off?" 0 (off)":" 1");row(out,b.selected==3?'S':'T',line);
        }
        row(out,'D',"0 to 10, as in the reference; every car starts at 5 and 5");
    }
    if(v.abs_wheels<=0)row(out,'D',"This car has no anti-lock: the wheels can lock");
    else if(v.setup.ref&&v.setup.abs_off)row(out,'D',"Anti-lock off: the wheels can lock");
    else {
        if(v.abs_wheels<v.wheels){
            std::snprintf(line,sizeof(line),"Anti-lock on %d of %d wheels",v.abs_wheels,v.wheels);row(out,'D',line);
        }else if(v.setup.ref){
            std::snprintf(line,sizeof(line),"Anti-lock holds front %d%%, rear %d%% of peak slip",
                int(ref_slip_share(v.setup.front,true)*100.f+0.5f),int(ref_slip_share(v.setup.rear,false)*100.f+0.5f));
            row(out,'D',line);
        }else row(out,'D',"This car has anti-lock");
    }
    if(v.setup.ref)row(out,'D',"Force from the tyres: front 1.2x, rear 1.5x their grip");
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: reset row | Ins: car's own | Backspace: back");
}
// One value of the suspension page, bracketed where picked.
void suspension_cell(char (&out)[12],const SuspensionView& v,int i,int axle,bool picked) {
    const AxleSuspension& a=axle?v.setup.rear:v.setup.front;
    const int value=field(a,i);
    const auto put=[&out,picked](const char* text){std::snprintf(out,sizeof(out),picked?"[%s]":" %s ",text);};
    char text[8]{};
    if(!cell_open(v,unsigned(1+i*2+axle))){put("-");return;}
    // Anti-roll 0 is the car's own, a bar or none.
    if(i==roll_field&&!value)put(v.no_bar?"none":"own");
    else if(i==camber_field&&!value)put("own");
    else if(i==toe_field){std::snprintf(text,sizeof(text),value?"%+.2f":"own",double(value)*0.01);put(text);}
    else if(v.kit.kind==SuspensionKind::height&&(i==compression_field||i==extension_field)){
        std::snprintf(text,sizeof(text),"%d",value-kit_level_low+1);put(text);
    }else{std::snprintf(text,sizeof(text),i==height_field||i==camber_field?"%+d":"%d",value);put(text);}
}
// What the row picked means.
void suspension_hint(char (&line)[61],const SuspensionView& v,unsigned cell) {
    const bool kit=v.kit.kind==SuspensionKind::height;
    const int i=cell&&cell!=lock_cell?int((cell-1)/2):-1;
    if(cell&&!cell_open(v,cell)){
        if((i==toe_field||cell==lock_cell)&&v.kit.kind==SuspensionKind::full)
            std::snprintf(line,sizeof(line),"Toe and steering are not switched on");
        else std::snprintf(line,sizeof(line),"Needs the Fully Customisable Suspension Kit");
        return;
    }
    if(!cell){
        if(v.kit.kind==SuspensionKind::sports)std::snprintf(line,sizeof(line),"Reference sports kit: nothing to set");
        else std::snprintf(line,sizeof(line),kit?"Height-adjustable kit: from the reference's own figures":"Fully customisable: from the car's own figures");
        return;
    }
    if(cell==lock_cell){
        if(v.own_lock_degrees>0.f)std::snprintf(line,sizeof(line),"Car's own %.0f degrees; with yours %.0f",v.own_lock_degrees,v.own_lock_degrees+float(v.setup.lock));
        else std::snprintf(line,sizeof(line),"Degrees more or less than the car's own");
        return;
    }
    switch(i){
    case height_field:std::snprintf(line,sizeof(line),kit?"mm above the kit's height":"mm above the car's own height");break;
    case spring_field:
        if(v.own_front_rate>0.f&&v.own_rear_rate>0.f)
            std::snprintf(line,sizeof(line),"Car's own springs: front %.1f, rear %.1f kgf/mm",v.own_front_rate,v.own_rear_rate);
        else std::snprintf(line,sizeof(line),kit?"Percent of the kit's spring rate":"Percent of the car's own spring rate");
        break;
    case compression_field: case extension_field:
        std::snprintf(line,sizeof(line),kit?"Reference three levels, 2 the kit's own":"1 to 10, 5 the car's own");break;
    case roll_field:std::snprintf(line,sizeof(line),v.no_bar?"Car has no anti-roll bar; the reference's muscle cars run 2":"1 to 7 are the reference's levels, 4 the car's own");break;
    case camber_field:std::snprintf(line,sizeof(line),"Negative leans the wheels' tops in");break;
    default:std::snprintf(line,sizeof(line),"Degrees: + is toe-in, - is toe-out");break;
    }
}
// The suspension page: the title's, or the kit's settings for each axle.
void suspension_page(std::string& out,const SuspensionPanel& panel) {
    const auto& v=panel.view;char line[61]{};
    row(out,'H',"MOTORSPORT / SUSPENSION");
    if(!v.available){
        row(out,'D',"Waiting for the wheels of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        locked_rows(out,"Locked: fit a suspension kit in the shop",
                    {"Ride height","Spring rate","Damper, compression","Damper, extension","Anti-roll bar","Camber","Toe","Max steering angle"});
        return;
    }
    const bool sports=v.kit.kind==SuspensionKind::sports;
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see suspension-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(sports)row(out,v.applied?'T':'W',v.applied?"Reference sports suspension is in use":"Sports suspension is not in use yet");
    else if(v.setup.custom)row(out,v.applied?'T':'W',v.applied?"Your settings are in use":"Your settings are not in use yet");
    else if(v.kit.kind==SuspensionKind::height)row(out,v.applied?'T':'W',v.applied?"The kit's own settings are in use":"The kit is not in use yet");
    else row(out,'D',"The car's own suspension");
    const char* whose=sports?"sports kit":v.setup.custom?"custom":v.kit.kind==SuspensionKind::height?"kit's own":"car's own";
    std::snprintf(line,sizeof(line),"%-20s %s","Suspension",whose);
    row(out,panel.selected==0?'S':'T',line);
    std::snprintf(line,sizeof(line),"%-20s %7s %7s","","Front","Rear");row(out,'D',line);
    constexpr std::array<const char*,suspension_fields> names{"Ride height, mm","Spring rate, %","Damper, compression",
                                                              "Damper, extension","Anti-roll bar","Camber, steps","Toe, degrees"};
    for(int i=0;i<suspension_fields;++i){
        char cell[2][12]{};
        for(int axle=0;axle<2;++axle)suspension_cell(cell[axle],v,i,axle,panel.selected==unsigned(1+i*2+axle));
        const bool here=panel.selected==unsigned(1+i*2)||panel.selected==unsigned(2+i*2);
        std::snprintf(line,sizeof(line),"%-20s %7s %7s",names[size_t(i)],cell[0],cell[1]);
        row(out,here?'S':'T',line);
    }
    {
        const bool picked=panel.selected==lock_cell;
        char cell[12]{},text[8]{};
        if(!cell_open(v,lock_cell))std::snprintf(cell,sizeof(cell),picked?"[%s]":" %s ","-");
        else{
            std::snprintf(text,sizeof(text),v.setup.lock?"%+d":"own",v.setup.lock);
            std::snprintf(cell,sizeof(cell),picked?"[%s]":" %s ",text);
        }
        std::snprintf(line,sizeof(line),"%-20s %7s","Max steering angle",cell);
        row(out,picked?'S':'T',line);
    }
    suspension_hint(line,v,panel.selected);row(out,'D',line);
    // One row of help: the host takes 14.
    row(out,'D',"Arrows: pick, change | Del: cell | Ins: car's | Bksp: back");
}
// The engine page: the power limiter and what the fitted parts give.
void engine_page(std::string& out,const EnginePanel& e) {
    const auto& v=e.view;char line[61]{};
    row(out,'H',"MOTORSPORT / ENGINE");
    if(!v.available){
        row(out,'D',"Waiting for the engine of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see engine-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(v.parts||v.nitrous_s||v.additive||v.setup.limiter<limiter_max)row(out,v.applied?'T':'W',v.applied?"Your engine is in use":"Your engine is not in use yet");
    else row(out,'D',"The car's own engine");
    std::snprintf(line,sizeof(line),"%-16s < %d%% >","Power limiter",v.setup.limiter);row(out,'S',line);
    if(v.parts){
        const auto& t=v.torque;
        if(t.mid<=0.f&&std::abs(t.low-t.high)<0.0005f)
            std::snprintf(line,sizeof(line),"%d engine part%s: torque x %.3f",v.parts,v.parts==1?"":"s",t.high);
        else std::snprintf(line,sizeof(line),"%d engine parts: torque x %.3f low, %.3f high",v.parts,t.low,t.high);
        row(out,'D',line);
    }else row(out,'D',"No engine parts fitted");
    if(v.forced.fitted){
        if(v.forced.charger)row(out,'D',"Supercharger: boost at once");
        else {
            std::snprintf(line,sizeof(line),"Turbo: up to %.2f bar by %.0f rpm, lag %.2f s",v.forced.boost,
                          std::max(v.forced.turbine_rpm[0],v.forced.turbine_rpm[1]),v.forced.response>0.f?40.f/v.forced.response:0.f);
            row(out,'D',line);
        }
    }
    if(v.nitrous_s){
        if(v.tank)std::snprintf(line,sizeof(line),"Nitrous: %d s, +30%% power; full again in 30 s",v.nitrous_s);
        else std::snprintf(line,sizeof(line),"Nitrous: waiting; some cars take none");
        row(out,v.tank?'D':'W',line);
    }
    if(v.additive){
        std::snprintf(line,sizeof(line),"Additive: +%d%% power until you drive another car",v.additive);
        row(out,'D',line);
    }
    if(v.stock_hp>0.f){
        std::snprintf(line,sizeof(line),"Peak power: %.0f hp, the car's own %.0f hp",v.fitted_hp,v.stock_hp);
        row(out,'D',line);
    }
    row(out,'D',"Left/Right: change (hold to repeat) | Del: 100%");
    row(out,'D',"Backspace: back");
}
// The weight page: the reference's ballast and what the car weighs.
void weight_page(std::string& out,const WeightPanel& w) {
    const auto& v=w.view;char line[61]{};
    row(out,'H',"MOTORSPORT / WEIGHT");
    if(!v.available){
        row(out,'D',"Waiting for the weight of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(v.state==WeightState::applied)row(out,'T',"Your weight is in use");
    else if(changes_weight(v.build))row(out,'W',"Not in use on this car: see weight-status.txt");
    else row(out,'D',"The car's own weight");
    std::snprintf(line,sizeof(line),"%-16s < %d kg >","Ballast",v.setup.ballast);row(out,'S',line);
    std::snprintf(line,sizeof(line),"Car's own: %.0f kg",v.stock);row(out,'D',line);
    std::snprintf(line,sizeof(line),"With parts and ballast: %.0f kg (%+.0f)",v.mass,v.mass-v.stock);row(out,'D',line);
    if(v.parts)std::snprintf(line,sizeof(line),"%d weight part%s: x %.3f, %d kg",v.parts,v.parts==1?"":"s",v.build.share,v.build.parts_kg);
    else std::snprintf(line,sizeof(line),"No weight parts fitted");
    row(out,'D',line);
    row(out,'D',"Left/Right: 5 kg (hold to repeat) | Del: none");
    row(out,'D',"Backspace: back");
}
// The aero page: the reference's downforce on each end.
void aero_page(std::string& out,const AeroPanel& a) {
    const auto& v=a.view;char line[61]{};
    row(out,'H',"MOTORSPORT / AERO");
    if(!v.available){
        row(out,'D',"Waiting for the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(!v.front_part&&!v.rear_part){
        locked_rows(out,"Locked: fit an aero part in the shop",{"Downforce, front","Downforce, rear"});
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see aero-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else row(out,v.applied?'T':'W',v.applied?"Your downforce is in use":"Your downforce is not in use yet");
    const auto end_row=[&](unsigned index,const char* name,bool part,int value,const char* need){
        if(part)std::snprintf(line,sizeof(line),"%-18s < %2d >",name,value);
        else std::snprintf(line,sizeof(line),"%-18s locked: %s",name,need);
        row(out,a.selected==index?'S':part?'T':'D',line);
    };
    end_row(0,"Downforce, front",v.front_part,v.setup.front,"Front Aero Kit");
    end_row(1,"Downforce, rear",v.rear_part,v.setup.rear,"Rear Wing");
    // What it adds at 100 and 150 mph, in kilograms of force.
    AeroBuild build{v.front_part?v.setup.front:0,v.rear_part?v.setup.rear:0};
    for(const int mph:{100,150}){
        const auto f=aero_force(build,float(mph)*0.44704f);
        std::snprintf(line,sizeof(line),"At %d mph: %+.0f kg front, %+.0f kg rear",mph,f.front/9.80665f,f.rear/9.80665f);
        row(out,'D',line);
    }
    row(out,'D',"Added to the downforce the car has of its own");
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: the reference's value | Ins: both | Backspace: back");
}
// The four wheel drive page: the front's share of the drive.
void centre_page(std::string& out,const CentrePanel& c) {
    const auto& v=c.view;char line[61]{};
    row(out,'H',"MOTORSPORT / 4WD SPLIT");
    if(!v.available){
        row(out,'D',"Waiting for the wheels of the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(v.locked){
        locked_rows(out,"Locked: fit the Centre Differential in the shop",{"Front torque"});
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.state==CentreState::not_four_wheel)row(out,'W',"This car is not four wheel drive");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(v.state==CentreState::applied)row(out,'T',"Your split is in use");
    else row(out,'W',"Not in use on this car: see centre-status.txt");
    std::snprintf(line,sizeof(line),"%-16s < %d%% >","Front torque",v.setup.front);row(out,'S',line);
    std::snprintf(line,sizeof(line),"Front %d, rear %d",v.setup.front,100-v.setup.front);row(out,'D',line);
    if(v.own_front>0){std::snprintf(line,sizeof(line),"Car's own: front %d, rear %d",v.own_front,100-v.own_front);row(out,'D',line);}
    row(out,'D',"Left/Right: change (hold to repeat) | Del: reference 35");
    row(out,'D',"Backspace: back");
}
// The driving options page: the reference's traction control and stability management.
void aid_page(std::string& out,const AidPanel& a) {
    const auto& v=a.view;char line[61]{};
    row(out,'H',"MOTORSPORT / DRIVING OPTIONS");
    if(!v.available){
        row(out,'D',"Waiting for the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(v.failed)row(out,'W',"Not available on this game: see aids-status.txt");
    else if(!v.parked)row(out,'W',"Park to change");
    else row(out,'D',any_aid(v.setup)?"Your options are on":"All off, as the car drives without them");
    const auto level_row=[&](unsigned index,const char* name,int value,bool open){
        char text[8]{};
        if(value)std::snprintf(text,sizeof(text),"%d",value);else std::snprintf(text,sizeof(text),"Off");
        if(open)std::snprintf(line,sizeof(line),"%-22s < %-3s >",name,text);
        else std::snprintf(line,sizeof(line),"%-22s not switched on",name);
        row(out,a.selected==index?'S':open?'T':'D',line);
    };
    level_row(0,"Traction Control (TCS)",v.setup.tcs,v.traction);
    level_row(1,"ASM, oversteer",v.setup.oversteer,v.stability);
    level_row(2,"ASM, understeer",v.setup.understeer,v.stability);
    const auto use_row=[&](unsigned index,const char* name,int value,bool open){
        constexpr std::array<const char*,4> texts{"Off","x1","x3","x5"};
        if(open)std::snprintf(line,sizeof(line),"%-22s < %-3s >",name,texts[size_t(std::clamp(value,0,use_levels))]);
        else std::snprintf(line,sizeof(line),"%-22s not switched on",name);
        row(out,a.selected==index?'S':open?'T':'D',line);
    };
    use_row(3,"Tyre wear",v.setup.wear,v.wearing);
    use_row(4,"Fuel use",v.setup.fuel,v.fuelling);
    if(v.setup.wear){
        std::snprintf(line,sizeof(line),"Tyres worn: front %.0f%%, rear %.0f%%",v.front_wear*100.f,v.rear_wear*100.f);
        row(out,'D',line);
    }
    if(v.setup.fuel&&v.tank_litres>0.f){
        std::snprintf(line,sizeof(line),"Fuel: %.1f of %.0f litres",v.fuel_litres,v.tank_litres);
        row(out,'D',line);
    }
    constexpr std::array<const char*,aid_rows> hints{"Cuts engine torque when the driven wheels spin",
        "Brakes the outer front wheel when the car turns too far","Brakes the inner rear wheel when the car runs wide",
        "New tyres: turn it off and on, or change tyres","Off fills the tank back to where it was"};
    row(out,'D',hints[size_t(std::min(a.selected,aid_rows-1u))]);
    row(out,'D',"Up/Down: pick | Left/Right: change (hold to repeat)");
    row(out,'D',"Del: off | Ins: all off | Backspace: back");
}
// The rows of the garage's lists that fit beside the title and the help.
constexpr unsigned garage_window=9,category_window=11;
const char* system_name(System system) {
    constexpr std::array<const char*,system_count> names{"Transmission","Differential","Tyres","Brakes","Suspension","Engine","Drivetrain","Weight","Aero","4WD split","Driving options"};
    return names[size_t(system)];
}
// What the sheet in use has for one system, or what opens it.
void system_summary(char* text,size_t size,const CarRecord& car,System system) {
    if(!system_open(car,system)){
        const char* need="buy tyres";
        for(const auto& part:catalog)if(part.opens==system&&!part.grade){need=part.kit?"a suspension kit":part.name.data();break;}
        // Its full name is a letter too long for the row.
        if(system==System::centre)need="a centre differential";
        std::snprintf(text,size,"locked: %s",need);return;
    }
    const auto s=in_use(car);
    const char* shown="car's own";
    switch(system){
    case System::gears: if(s.gears)shown="your ratios";else if(close_fitted(car))shown="close ratios";break;
    case System::differential: if(any_custom(s.diff))shown="custom";break;
    case System::suspension:
        if(suspension_kind(car)==SuspensionKind::sports)shown="Reference sports kit";
        else if(s.suspension.custom)shown="custom";
        else if(suspension_kind(car)==SuspensionKind::height)shown="height kit's own";
        break;
    case System::engine:{
        int parts=0;
        for(size_t i=0;i<catalog.size();++i)if(catalog[i].opens==System::engine&&(car.fitted&part_bit(i)))++parts;
        std::snprintf(text,size,"%d part%s, limiter %d%%",parts,parts==1?"":"s",s.engine.limiter);return;
    }
    case System::weight:{
        int parts=0;
        for(size_t i=0;i<catalog.size();++i)if(catalog[i].opens==System::weight&&(car.fitted&part_bit(i)))++parts;
        std::snprintf(text,size,"%d part%s, ballast %d kg",parts,parts==1?"":"s",s.weight.ballast);return;
    }
    case System::aero:{
        const auto build=aero_build(car);
        if(build.front&&build.rear)std::snprintf(text,size,"downforce %d / %d",build.front,build.rear);
        else std::snprintf(text,size,"%s %d",build.front?"front":"rear",build.front?build.front:build.rear);
        return;
    }
    case System::centre: std::snprintf(text,size,"front %d / rear %d",s.centre.front,100-s.centre.front);return;
    case System::aids:
        if(any_aid(s.aids))std::snprintf(text,size,"TCS %d ASM %d/%d%s%s",s.aids.tcs,s.aids.oversteer,s.aids.understeer,
                                         s.aids.wear?" wear":"",s.aids.fuel?" fuel":"");
        else std::snprintf(text,size,"all off");
        return;
    case System::brakes:
        if(s.brakes.ref){std::snprintf(text,size,"the reference game, balance %d / %d%s",s.brakes.front,s.brakes.rear,s.brakes.abs_off?", no ABS":"");return;}
        break;
    case System::tyres:
        if(s.tyres.front!=s.tyres.rear){
            std::snprintf(text,size,"%s / %s",tyre_grade_table[size_t(s.tyres.front)].name,tyre_grade_table[size_t(s.tyres.rear)].name);return;
        }
        shown=tyre_grade_table[size_t(s.tyres.front)].name;break;
    }
    std::snprintf(text,size,"%s",shown);
}
// The car's figures on one line, or those with the shop row's part the other
// way. Torque is left out of a comparison too long for the page.
int rounded(float v) noexcept {return int(std::lround(v));}
void figures_line(char (&line)[61],const FiguresPanel& f) {
    const auto ps=[](const CarFigures& c){return rounded(c.power_kw/0.73549875f);};
    const auto mph=[](const CarFigures& c){return rounded(c.top_mps*2.2369363f);};
    const CarFigures& a=*f.now;
    if(!f.with){
        std::snprintf(line,sizeof(line),"PP %d  %d PS  %d Nm  %d kg  top %d mph",rounded(a.points),ps(a),rounded(a.torque_nm),rounded(a.mass_kg),mph(a));
        return;
    }
    const CarFigures& b=*f.with;
    const int wanted=std::snprintf(line,sizeof(line),"PP %d>%d PS %d>%d Nm %d>%d kg %d>%d mph %d>%d",rounded(a.points),rounded(b.points),ps(a),ps(b),
                                   rounded(a.torque_nm),rounded(b.torque_nm),rounded(a.mass_kg),rounded(b.mass_kg),mph(a),mph(b));
    if(wanted>=int(sizeof(line)))
        std::snprintf(line,sizeof(line),"PP %d>%d PS %d>%d kg %d>%d mph %d>%d",rounded(a.points),rounded(b.points),ps(a),ps(b),
                      rounded(a.mass_kg),rounded(b.mass_kg),mph(a),mph(b));
}
// What the player can pay with, where things cost money.
void money_row(std::string& out,const GarageView& v) {
    if(!v.prices)return;
    char line[61]{};
    std::snprintf(line,sizeof(line),"Cash %s   Bank %s",money::text_of(v.balance.cash).c_str(),money::text_of(v.balance.bank).c_str());
    row(out,'D',line);
}
// GT Auto: its services, and the choices of one.
void gt_auto_page(std::string& out,const GaragePanel& g) {
    const auto& v=g.view;char line[61]{},text[24]{};
    const auto& offer=*v.offer;
    const bool items=g.page==GaragePage::auto_items&&g.category<offer.shelves.size();
    if(items){
        std::snprintf(line,sizeof(line),"GT AUTO / %s",gtauto::categories[offer.shelves[g.category].category].name);
        for(char* c=line;*c;++c)*c=char(std::toupper(static_cast<unsigned char>(*c)));
        row(out,'H',line);
    }else row(out,'H',"MOTORSPORT / GT AUTO");
    if(!v.parked)row(out,'W',"Park to change");
    else if(!v.message.empty())row(out,'W',v.message.c_str());
    money_row(out,v);
    const auto price=[&v](gtauto::Kind kind){return v.prices?gtauto::price_of(*v.prices,kind,v.car_value):0;};
    const auto cost=[&v,&text](int credits){
        if(!v.prices)text[0]=0;
        else std::snprintf(text,sizeof(text),"%s",money::text_of(credits).c_str());
    };
    const unsigned window=garage_window-1;
    const auto first=[window](unsigned selected,unsigned rows){
        return std::min(selected>=window/2?selected-window/2:0u,rows>window?rows-window:0u);
    };
    if(!items){
        const unsigned rows=unsigned(offer.shelves.size());
        if(!rows)return;
        const unsigned selected=std::min(g.selected,rows-1),top=first(selected,rows);
        for(unsigned i=top;i<std::min(rows,top+window);++i){
            const auto& category=gtauto::categories[offer.shelves[i].category];
            if(category.kind==gtauto::Kind::wash){
                if(!v.dirty)std::snprintf(text,sizeof(text),"clean");else cost(price(category.kind));
            }else if(category.kind==gtauto::Kind::repair){
                const int damage=(v.body_hurt?gtauto::repair_bodywork:0)+(v.engine_hurt?gtauto::repair_engine:0);
                if(!damage)std::snprintf(text,sizeof(text),"not damaged");else cost(damage);
            }else cost(price(category.kind));
            std::snprintf(line,sizeof(line),"%-30s %s",category.name,text);
            row(out,selected==i?'S':'T',line);
        }
        row(out,'D',"Enter: open | Backspace: back");
        return;
    }
    const auto& shelf=offer.shelves[g.category];
    const auto& category=gtauto::categories[shelf.category];
    const unsigned rows=1+unsigned(shelf.choices.size());
    const unsigned selected=std::min(g.selected,rows-1),top=first(selected,rows);
    const auto fitted=v.fitted_items.find(category.slot);
    const uint32_t on=fitted!=v.fitted_items.end()?fitted->second:0;
    const auto look=v.car.looks.find(category.slot);
    for(unsigned i=top;i<std::min(rows,top+window);++i){
        if(!i){
            std::snprintf(line,sizeof(line),"%-44s %s","Car's own",look==v.car.looks.end()?"on the car":"");
        }else{
            const auto& choice=shelf.choices[i-1];
            if(look!=v.car.looks.end()&&look->second.item==choice.item)std::snprintf(text,sizeof(text),"on the car");
            else if(look==v.car.looks.end()&&on==choice.item)std::snprintf(text,sizeof(text),"came with");
            else if(has_paid(v.car,item_key(choice.item)))std::snprintf(text,sizeof(text),"owned");
            else cost(price(category.kind));
            std::snprintf(line,sizeof(line),"%-46.46s %s",choice.name.c_str(),text);
        }
        row(out,selected==i?'S':'T',line);
    }
    std::snprintf(line,sizeof(line),"%u of %u | Left/Right: ten at a time",selected,rows-1);
    row(out,'D',line);
    row(out,'D',"Enter: buy and fit | Backspace: back");
}
// The Tuning Shop, the Car Settings list and the hub above them.
void garage_page(std::string& out,const GaragePanel& g,const FiguresPanel& figures) {
    const auto& v=g.view;char line[61]{},text[48]{};
    const auto categories=shop_categories(v.systems);
    if((g.page==GaragePage::auto_menu||g.page==GaragePage::auto_items)&&v.offer&&v.available){gt_auto_page(out,g);return;}
    if(g.page==GaragePage::hub)row(out,'H',"MOTORSPORT / GARAGE");
    else if(g.page==GaragePage::settings)row(out,'H',"MOTORSPORT / CAR SETTINGS");
    else if(g.page==GaragePage::parts&&g.category<categories.size()){
        std::snprintf(line,sizeof(line),"TUNING SHOP / %.*s",int(categories[g.category].size()),categories[g.category].data());
        for(char& c:line)c=char(std::toupper(static_cast<unsigned char>(c)));
        row(out,'H',line);
    }else row(out,'H',"MOTORSPORT / TUNING SHOP");
    if(!v.available){
        row(out,'D',"Waiting for the car you are driving");
        row(out,'D',"Backspace: back");
        return;
    }
    const bool known=figures.now.has_value();
    if(!v.file_ok)row(out,'W',"garage-v1.txt is unreadable; changes are not saved");
    else if(!v.parked)row(out,'W',"Park to change");
    else if(!v.message.empty())row(out,'W',v.message.c_str());
    else if(v.no_parts&&(g.page==GaragePage::categories||g.page==GaragePage::parts))
        row(out,'W',"Tuning parts are sold for cars only");
    // The settings list is full: there the figures take this line's place.
    else if(known&&g.page==GaragePage::settings){figures_line(line,figures);row(out,'D',line);}
    else {
        std::snprintf(line,sizeof(line),"Settings sheet %c in use",sheet_name(v.car.sheet));
        row(out,'D',line);
    }
    const auto pick=[&](unsigned index,const char* text_row){row(out,g.selected==index?'S':'T',text_row);};
    const auto sheet_row=[&](unsigned index){
        std::snprintf(line,sizeof(line),"%-16s < %c >","Settings sheet",sheet_name(v.car.sheet));pick(index,line);
    };
    switch(g.page){
    case GaragePage::hub:
        pick(0,"Tuning Shop");pick(1,"Car Settings");sheet_row(2);
        if(v.offer)pick(3,"GT Auto");
        money_row(out,v);
        if(known){
            const CarFigures& a=*figures.now;
            std::snprintf(line,sizeof(line),"Performance Points %d (the reference's formula)",rounded(a.points));row(out,'D',line);
            std::snprintf(line,sizeof(line),"%d PS, %d Nm, %d kg, top about %d mph",rounded(a.power_kw/0.73549875f),rounded(a.torque_nm),
                          rounded(a.mass_kg),rounded(a.top_mps*2.2369363f));
            row(out,'D',line);
        }
        row(out,'D',"Up/Down: pick | Enter: open | Left/Right: sheet");
        row(out,'D',"F4 or Backspace: close");
        break;
    case GaragePage::categories:{
        const unsigned count=unsigned(categories.size()),at=std::min(g.selected,count?count-1:0u);
        const unsigned first=std::min(at>=category_window/2?at-category_window/2:0u,count>category_window?count-category_window:0u);
        for(size_t i=first;i<std::min<size_t>(count,first+category_window);++i){
            unsigned on=0,owned=0,total=0;bool tyres=false;
            for(const auto part:category_parts(categories[i],v.systems)){
                ++total;tyres=tyres||catalog[part].grade;
                if(v.car.owned&part_bit(part))++owned;
                if(part_on(v.car,part))++on;
            }
            if(tyres)std::snprintf(text,sizeof(text),"%u of %u owned",owned,total);
            else std::snprintf(text,sizeof(text),"%u of %u fitted",on,total);
            std::snprintf(line,sizeof(line),"%-16.*s %s",int(categories[i].size()),categories[i].data(),text);
            pick(unsigned(i),line);
        }
        row(out,'D',"Enter: open | Backspace: back");
        break;
    }
    case GaragePage::parts:{
        if(g.category>=categories.size())break;
        const auto parts=category_parts(categories[g.category],v.systems);
        if(parts.empty())break;
        const unsigned rows=unsigned(parts.size()),selected=std::min(g.selected,rows-1);
        // One row fewer where the figures have theirs.
        money_row(out,v);
        const unsigned window=(known?garage_window-1:garage_window)-(v.prices?1:0);
        const unsigned top=std::min(selected>=window/2?selected-window/2:0u,rows>window?rows-window:0u);
        for(unsigned i=top;i<std::min(rows,top+window);++i){
            const auto& part=catalog[parts[i]];
            const bool owned=(v.car.owned&part_bit(parts[i]))!=0;
            const char* state=owned?"owned":"";
            if(part.four_wheel&&!v.four_wheel)state="4WD only";
            char cost[16]{};
            if(v.no_parts&&!owned)state="cars only";
            if(v.prices&&!owned&&!v.no_parts&&!(part.four_wheel&&!v.four_wheel))
                if(const auto price=money::part_price(*v.prices,part.id,v.car_value)){
                    std::snprintf(cost,sizeof(cost),"%s",money::text_of(*price).c_str());state=cost;
                }
            if(part_on(v.car,parts[i]))state=part.grade?"on the car":"fitted";
            else if(owned&&part.grade){
                const auto& worn=v.car.sheets[size_t(v.car.sheet)].tyres;
                if(worn.front==part.grade)state="on front";
                else if(worn.rear==part.grade)state="on rear";
            }
            std::snprintf(line,sizeof(line),"%-35.*s %s",int(part.name.size()),part.name.data(),state);
            pick(i,line);
        }
        const auto& effect=catalog[parts[selected]].effect;
        std::snprintf(line,sizeof(line),"%.*s",int(effect.size()),effect.data());
        row(out,'D',line);
        if(known){figures_line(line,figures);row(out,'D',line);}
        row(out,'D',"Enter: fit or take off | Backspace: back");
        break;
    }
    case GaragePage::settings:{
        sheet_row(0);
        const auto systems=settings_systems(v.systems);
        for(size_t i=0;i<systems.size();++i){
            system_summary(text,sizeof(text),v.car,systems[i]);
            std::snprintf(line,sizeof(line),systems[i]==System::aids?"%-15s %s":"%-13s %s",system_name(systems[i]),text);
            pick(unsigned(i+1),line);
        }
        row(out,'D',"Enter: open | Left/Right: sheet | Backspace: back");
        break;
    }
    default: break;
    }
}
}
std::string encode_host_panel(const MenuPanel& p,bool with_graph) {
    std::string out;
    out.reserve(512);
    if(p.gears.visible){gear_page(out,p.gears,with_graph);return out;}
    if(p.diff.visible){diff_page(out,p.diff);return out;}
    if(p.tyres.visible){tyre_page(out,p.tyres);return out;}
    if(p.brakes.visible){brake_page(out,p.brakes);return out;}
    if(p.suspension.visible){suspension_page(out,p.suspension);return out;}
    if(p.engine.visible){engine_page(out,p.engine);return out;}
    if(p.weight.visible){weight_page(out,p.weight);return out;}
    if(p.aero.visible){aero_page(out,p.aero);return out;}
    if(p.centre.visible){centre_page(out,p.centre);return out;}
    if(p.aids.visible){aid_page(out,p.aids);return out;}
    if(p.garage.visible){garage_page(out,p.garage,p.figures);return out;}
    const auto& v=p.tuning;
    if(!p.visible&&(p.manual.active||p.manual.arming)){
        row(out,'H',"MOTORSPORT / MANUAL");char line[61]{};
        if(p.manual.arming){row(out,'T',"Checking driver gearbox...");}
        else {
            char gear[12]{},wanted[12]{};
            if(p.manual.engaged==p.manual.reverse)std::snprintf(gear,sizeof(gear),"R");
            else if(p.manual.engaged>=p.manual.first)std::snprintf(gear,sizeof(gear),"%d",p.manual.engaged-p.manual.first+1);
            else std::snprintf(gear,sizeof(gear),"?");
            if(p.manual.target>=p.manual.first)std::snprintf(wanted,sizeof(wanted),"%d",p.manual.target-p.manual.first+1);
            else std::snprintf(wanted,sizeof(wanted),"-");
            std::snprintf(line,sizeof(line),"Gear %s  /  target %s  |  %.0f RPM",gear,wanted,p.manual.rpm);row(out,'S',line);
            if(p.manual.stalled)row(out,'W',"Stalled: hold clutch and gas, keep gas as you let go");
            else if(p.manual.reason==ManualResult::shifting)row(out,'D',"Shift in progress");
            else if(p.manual.reason==ManualResult::boundary)row(out,'D',"Gear limit reached");
            else if(p.manual.reason==ManualResult::reverse)row(out,'D',"Reverse: stop and press ; for 1st");
        }
        std::snprintf(line,sizeof(line),"; up  ' down  |  %s: automatic",p.manual.key);row(out,'D',line);return out;
    }
    row(out,'H',"MOTORSPORT / HANDLING");
    if(v.validation_busy){
        row(out,'W',"Automated parked validation controls locked");
        row(out,'T',"Keep the game live and the vehicle stationary");
        row(out,'D',"Backspace: cancel validation | F8: close");
        return out;
    }
    row(out,'T',"Top-speed modifier | experimental");
    char line[61]{};
    if(v.target){std::snprintf(line,sizeof(line),"Original: %.2f raw units",v.target->observation.value());row(out,'D',line);}
    else row(out,'D',"Park as driver; waiting for verified baseline");
    if(v.state==TrialState::idle){
        for(unsigned i=0;i<HandlingMenu::deltas.size();++i){
            const auto delta=HandlingMenu::deltas[i];
            if(v.target)std::snprintf(line,sizeof(line),"%+.0f | target %.2f",delta,v.target->observation.value()+delta);
            else std::snprintf(line,sizeof(line),"%+.0f raw units",delta);
            row(out,i==p.selected?'S':(v.target?'T':'D'),line);
        }
        row(out,p.confirming?'W':'T',p.confirming?"Enter again to Apply to this vehicle":"Park to Apply | 10 min development watchdog");
        if(!v.presets_ok)row(out,'W',"Preset file unavailable; presets disabled");
        else if(v.preset_delta){std::snprintf(line,sizeof(line),"Saved for model: %+.0f | End: select",*v.preset_delta);row(out,'T',line);}
        else row(out,'D',"No saved preset for this model");
        row(out,'D',"Home: save selected delta | End: select preset");
    }else{
        std::snprintf(line,sizeof(line),"%s: %s (%.2f)",v.menu_trial?"Session":"Trial",trial_state_name(v.state),v.requested);
        row(out,v.restore_verified?'T':'W',line);
        if(v.live){std::snprintf(line,sizeof(line),"Last verified readback: %.2f raw units",*v.live);row(out,'T',line);}
        else row(out,'W',"Readback unavailable");
        if(v.state==TrialState::active){
            std::snprintf(line,sizeof(line),"Watchdog remaining: %u:%02u",v.remaining_seconds/60,v.remaining_seconds%60);row(out,'T',line);
            row(out,'S',v.menu_trial?"Enter / Backspace: Restore":"File trial active");
            row(out,'D',"F8 closes panel without restoring");
        }else if(v.state==TrialState::restore_pending){
            row(out,'W',"Restoration pending; keep game live");
        }else if(v.state==TrialState::conflict){
            row(out,'W',"Modifier conflict: writes locked");
        }else{
            row(out,v.restore_verified?'T':'W',v.restore_verified?"Original value restored":"Set refused");
            if(v.can_rearm)row(out,'S',"Park and press Enter for a fresh baseline");
            else row(out,'D',"No further Apply permitted this launch");
        }
    }
    if(v.state==TrialState::idle)row(out,'D',"Up / Down: select | Enter: confirm");
    if(p.manual.available)row(out,'D',"Manual: close F8, then the manual key");
    row(out,'D',"F8: close");
    return out;
}

bool HostOverlayClient::open() noexcept {
    if(owner_)return true;
    if(!api_.complete())return false;
    owner_=api_.claim();
    return owner_!=0;
}
void HostOverlayClient::hide() noexcept {
    if(owner_&&ticket_)api_.hide(owner_);
    picture_=0;ticket_=0;revision_=no_overlay_revision;submitted_at_=0;acknowledged_=false;payload_.clear();
}
void HostOverlayClient::close() noexcept {
    if(owner_){hide();api_.release(owner_);owner_=0;}
}
std::optional<OverlayPlace> HostOverlayClient::place() const noexcept {
    uint32_t v[7]{};
    if(!graphics()||api_.layout(owner_,v)!=1||!v[2]||!v[3]||!v[4]||!v[5])return {};
    return OverlayPlace{v[0],v[1],v[2],v[3],v[4],v[5],v[6]};
}
void HostOverlayClient::want_pointer(bool wanted) const noexcept {
    if(graphics())api_.pointer(owner_,wanted?1u:0u);
}
void HostOverlayClient::hold_input(const InputHold& hold) const noexcept {
    if(owner_&&api_.input)api_.input(owner_,hold.all?1u:0u,hold.keys.data(),hold.count);
}
OverlayFrame HostOverlayClient::update(const MenuPanel& p,bool foreground,bool snapshot_fresh,uint64_t now,
                                       const Picture* picture,uint64_t version) {
    if(!owner_)return {};
    if(!foreground){hide();return {};}
    if(!p.visible&&!setup_page_visible(p)&&!p.manual.active&&!p.manual.arming){hide();return {true,false,no_overlay_revision,0};}
    if(!snapshot_fresh){hide();return {};}
    const bool pictured=p.gears.visible&&picture&&!picture->rgba.empty()&&api_.graphics();
    const auto payload=encode_host_panel(p,pictured);
    if(!pictured)version=0;
    const auto revision=p.gears.visible?p.gears.revision:p.diff.visible?p.diff.revision:p.tyres.visible?p.tyres.revision:p.brakes.visible?p.brakes.revision:p.suspension.visible?p.suspension.revision:p.engine.visible?p.engine.revision:p.weight.visible?p.weight.revision:p.aero.visible?p.aero.revision:p.centre.visible?p.centre.revision:p.aids.visible?p.aids.revision:p.garage.visible?p.garage.revision:p.visible?p.revision:no_overlay_revision;
    if(!ticket_||revision_!=revision||payload_!=payload||picture_!=version){
        const auto* text=reinterpret_cast<const uint8_t*>(payload.data());
        const auto size=static_cast<uint32_t>(payload.size());
        const auto next=pictured?api_.image(owner_,text,size,picture->rgba.data(),static_cast<uint32_t>(picture->width),static_cast<uint32_t>(picture->height))
                                :api_.submit(owner_,text,size);
        if(!next){hide();return {};}
        ticket_=next;submitted_at_=now;revision_=revision;acknowledged_=false;payload_=payload;picture_=version;
    }
    const bool fresh=api_.recorded(owner_,ticket_)==1;
    if(fresh)acknowledged_=true;
    const bool grace=!acknowledged_&&now>=submitted_at_&&now-submitted_at_<750;
    return {fresh||grace,fresh,fresh?revision_:no_overlay_revision,ticket_};
}
}


