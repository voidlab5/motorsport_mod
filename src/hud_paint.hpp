#pragma once
// The dashboard, painted into the same list of quads as the shop's pages, in the
// bottom right corner: the title's map has the bottom left. Our own design, shapes
// and numerals (ui/hud). Canvas pixels, 1080 down.
#include "hud_logic.hpp"
#include "ui_draw.hpp"
#include <cstdio>

namespace motorsport::hud {
namespace shade {
using ui::Colour;
// An evening over the sea: our palette.
inline constexpr Colour ink{18,13,32},cream{255,243,230},coral{255,79,135},tangerine{255,156,61},
    lagoon{46,226,212},violet{158,108,255},lime{178,240,104},red{255,62,70};
inline constexpr Colour alpha(Colour c,int a) noexcept {return {c.r,c.g,c.b,uint8_t(a)};}
inline Colour mix(Colour a,Colour b,float t) noexcept {
    t=std::clamp(t,0.f,1.f);
    const auto at=[t](uint8_t x,uint8_t y){return uint8_t(float(x)+(float(y)-float(x))*t+0.5f);};
    return {at(a.r,b.r),at(a.g,b.g),at(a.b,b.b),at(a.a,b.a)};
}
}
inline constexpr float pi=3.14159265f;
class Painter {
public:
    Painter(const View& view,ui::Canvas& to):v_(view),to_(to) {}
    void paint() {
        switch(v_.layout){
        case Mode::full: full();break;
        case Mode::minimal: minimal();break;
        case Mode::telemetry: telemetry();break;
        default: messages(to_.right(1880.f),1040.f);break;
        }
    }
    // The tyre's short name on the widget; nothing for the car's own.
    static const char* grade_code(int grade) noexcept {
        static constexpr const char* codes[]{"","CH","CM","CS","SH","SM","SS","RH","RM","RS","S+","R+"};
        return grade>0&&grade<int(std::size(codes))?codes[grade]:"";
    }
private:
    static constexpr float radius=150.f,first_angle=135.f,sweep=270.f;
    static constexpr int segments=45;
    bool blink(float a_second=5.f) const noexcept {return std::fmod(v_.time*a_second,1.f)<0.5f;}
    void disc(float x,float y,float d,ui::Colour c) {to_.shape("circle",{x-d*0.5f,y-d*0.5f,d,d},c);}
    void glow(float x,float y,float w,float h,int a) {to_.shape("glow",{x-w*0.5f,y-h*0.5f,w,h},shade::alpha(shade::ink,a));}
    void icon(const char* name,float x,float y,float size,ui::Colour c) {to_.icon(name,{x-size*0.5f,y-size*0.5f,size,size},c);}
    // Text with a shadow, so it reads over a bright street. `y` is its middle.
    float words(const std::string& text,float x,float y,float cap,ui::Colour c,ui::Align align=ui::Align::centre,ui::Face face=ui::Face::bold) {
        const ui::TextStyle style{face,cap,0.4f};
        to_.text(text,x+1.5f,y-cap*0.5f+1.5f,style,shade::alpha(shade::ink,c.a*3/4),align);
        return to_.text(text,x,y-cap*0.5f,style,c,align);
    }
    // One of our numerals, `high` canvas pixels tall, about its middle.
    void numeral(char which,float x,float y,float high,ui::Colour c) {
        char name[]="num_0";name[4]=which;
        const float cell=high/0.883f;
        to_.shape(name,{x-cell*0.5f+2.f,y-cell*0.5f+2.f,cell,cell},shade::alpha(shade::ink,c.a/2));
        to_.shape(name,{x-cell*0.5f,y-cell*0.5f,cell,cell},c);
    }
    // A whole number centred on x.
    void number(int value,float x,float y,float high,ui::Colour c) {
        char text[8]{};std::snprintf(text,sizeof(text),"%d",std::clamp(value,0,999));
        const int length=int(std::char_traits<char>::length(text));
        const float step=high/0.883f*0.64f;
        for(int i=0;i<length;++i)numeral(text[i],x+step*(float(i)-float(length-1)*0.5f),y,high,c);
    }
    // The rev counter: our arc of segments.
    void arc(float cx,float cy) {
        const float inner=radius-24.f;
        for(int i=0;i<segments;++i){
            const float share=(float(i)+0.5f)/float(segments),rpm=share*v_.dial;
            const float angle=(first_angle+sweep*share)*pi/180.f;
            const bool red=v_.redline>0.f&&rpm>=v_.redline,lit=rpm<=v_.rpm;
            const float ratio=v_.redline>0.f?rpm/v_.redline:rpm/v_.dial;
            ui::Colour c=ratio<0.8f?shade::mix(shade::lagoon,shade::violet,ratio/0.8f):shade::mix(shade::tangerine,shade::coral,(ratio-0.8f)/0.2f);
            if(red)c=shade::red;
            if(lit&&v_.shift_now&&blink(8.f))c=shade::cream;
            if(!lit)c=shade::alpha(red?shade::red:shade::cream,red?90:40);
            const float deep=lit?24.f:18.f,middle=inner+deep*0.5f,wide=2.f*pi*radius*(sweep/360.f)/float(segments)*0.62f;
            to_.shape("white",{cx+std::cos(angle)*middle-deep*0.5f,cy+std::sin(angle)*middle-wide*0.5f,deep,wide},c,angle);
        }
        // Thousands, inside the arc.
        for(int k=0;float(k)*1000.f<=v_.dial+1.f;++k){
            const float angle=(first_angle+sweep*float(k)*1000.f/v_.dial)*pi/180.f;
            char text[8]{};std::snprintf(text,sizeof(text),"%d",k);
            const bool red=v_.redline>0.f&&float(k)*1000.f>=v_.redline;
            words(text,cx+std::cos(angle)*(inner-18.f),cy+std::sin(angle)*(inner-18.f),12.f,red?shade::red:shade::alpha(shade::cream,185));
        }
    }
    void gear_chip(float x,float y,float size) {
        const ui::Colour ring=v_.car.manual?shade::coral:shade::lagoon;
        disc(x,y,size,ring);
        disc(x,y,size-9.f,shade::alpha(shade::ink,240));
        const bool between=v_.car.reason==ManualResult::shifting;
        if(v_.gear)numeral(v_.gear,x,y,size*0.52f,shade::alpha(shade::cream,between?120:255));
        words(v_.car.manual?"MANUAL":"AUTO",x,y+size*0.5f+11.f,11.f,ring);
    }
    // A level as a standing row of blocks, its sign under it.
    void bar(float x,float foot,const char* sign,float share,ui::Colour c,const std::string& figure) {
        constexpr int blocks=10;
        for(int i=0;i<blocks;++i){
            const bool on=share*float(blocks)>float(i)+0.05f;
            to_.rect({x-7.f,foot-float(i+1)*11.f,14.f,8.f},on?c:shade::alpha(shade::cream,38));
        }
        icon(sign,x,foot+18.f,24.f,shade::alpha(c,230));
        if(!figure.empty())words(figure,x,foot-float(blocks)*11.f-10.f,11.f,shade::alpha(shade::cream,200));
    }
    bool low_fuel() const noexcept {return v_.car.tank>0.f&&v_.car.fuel<v_.car.tank*0.12f;}
    // The bars the car has, from the right. Returns where the next thing to the left may go.
    float bars(float x,float foot) {
        const auto& car=v_.car;
        char text[16]{};
        if(car.tank>0.f){
            std::snprintf(text,sizeof(text),"%d L",int(car.fuel+0.5f));
            const bool low=low_fuel();
            bar(x,foot,"lamp_fuel",car.fuel/car.tank,low?(blink(2.f)?shade::red:shade::alpha(shade::red,110)):shade::lime,text);
            x-=46.f;
        }
        if(car.nitrous_size>0.f){
            std::snprintf(text,sizeof(text),"%d%%",int(car.nitrous/car.nitrous_size*100.f+0.5f));
            bar(x,foot,"lamp_nitrous",car.nitrous/car.nitrous_size,car.nitrous_firing&&blink(10.f)?shade::cream:shade::violet,text);
            x-=46.f;
        }
        if(car.boost){
            std::snprintf(text,sizeof(text),"%.1f",double(std::max(*car.boost,0.f)));
            bar(x,foot,"lamp_turbo",car.boost_full>0.f?*car.boost/car.boost_full:0.f,shade::tangerine,text);
            x-=46.f;
        }
        return x;
    }
    static ui::Colour tyre_colour(float worn) noexcept {
        return worn<0.5f?shade::mix(shade::lagoon,shade::tangerine,worn*2.f):shade::mix(shade::tangerine,shade::red,(worn-0.5f)*2.f);
    }
    static const char* surface_tag(uint8_t s) noexcept {
        static constexpr const char* tags[]{"","ASPHALT","KERB","GRAVEL","DIRT","GRASS","SAND","SNOW"};
        return s<std::size(tags)?tags[s]:"";
    }
    // Four tyres as seen from above: colour for wear, thermal rim when hot,
    // letters for the grade, and active road surface tag underneath.
    void tyres(float x,float y) {
        // The body with its corners off, and the two windows.
        const ui::Colour body=shade::alpha(shade::cream,44);
        to_.rect({x-7.f,y-30.f,14.f,4.f},body);to_.rect({x-10.f,y-26.f,20.f,52.f},body);to_.rect({x-7.f,y+26.f,14.f,4.f},body);
        to_.rect({x-7.f,y-13.f,14.f,8.f},shade::alpha(shade::cream,100));
        to_.rect({x-7.f,y+13.f,14.f,5.f},shade::alpha(shade::cream,80));
        for(int i=0;i<4;++i){
            const auto& tyre=v_.car.tyres[size_t(i)];
            const float tx=x+((i&1)?19.f:-19.f),ty=y+(i<2?-21.f:21.f);
            ui::Colour c=tyre_colour(std::clamp(tyre.worn,0.f,1.f));
            if(tyre.burst)c=blink(4.f)?shade::red:shade::alpha(shade::red,60);
            // Highlight tyre casing outline when native thermal spike (+0xBD8) is elevated.
            ui::Colour casing=shade::alpha(shade::ink,230);
            if(tyre.temp>=105.f)casing=shade::coral;
            else if(tyre.temp>=55.f)casing=shade::tangerine;
            to_.rect({tx-8.f,ty-15.f,16.f,30.f},casing);
            if(tyre.temp>=55.f)to_.rect({tx-7.f,ty-14.f,14.f,28.f},shade::alpha(shade::ink,230));
            // What is left of it, from the foot up.
            const float left=26.f*(1.f-std::clamp(tyre.worn,0.f,0.85f));
            to_.rect({tx-6.f,ty-13.f,12.f,26.f},shade::alpha(c,55));
            to_.rect({tx-6.f,ty+13.f-left,12.f,left},c);
            if(*grade_code(tyre.grade))words(grade_code(tyre.grade),tx+((i&1)?24.f:-24.f),ty,11.f,shade::alpha(shade::cream,210));
        }
        if(const char* tag=surface_tag(v_.car.road_surface);*tag){
            const ui::Colour sc=v_.car.road_surface==1?shade::alpha(shade::cream,150):
                v_.car.road_surface==2?shade::coral:shade::tangerine;
            words(tag,x,y+44.f,10.f,sc,ui::Align::centre,ui::Face::condensed);
        }
    }
    void chip(float x,float y,const std::string& text,ui::Colour c,bool lit) {
        to_.rect({x-30.f,y-13.f,60.f,26.f},lit?c:shade::alpha(shade::ink,200));
        to_.rect({x-30.f,y+11.f,60.f,2.f},c);
        words(text,x,y,12.f,lit?shade::ink:shade::alpha(shade::cream,200));
    }
    // The warning lamps and the aids, from the right. A lamp shows only when it
    // has something to say.
    void lamps(float x,float y,bool quiet) {
        const auto& car=v_.car;
        const auto lamp=[&](const char* name,ui::Colour c){icon(name,x-17.f,y,34.f,c);x-=44.f;};
        if(car.handbrake)lamp("lamp_handbrake",shade::red);
        if(car.engine_health<0.5f||!car.engine_running)lamp("lamp_engine",car.engine_health<0.2f?shade::red:shade::tangerine);
        if(low_fuel())lamp("lamp_fuel",shade::tangerine);
        bool burst=false;for(const auto& tyre:car.tyres)burst=burst||tyre.burst;
        if(burst)lamp("lamp_tyre",shade::red);
        const auto aid=[&](const std::string& text,bool lit,ui::Colour c){chip(x-30.f,y,text,c,lit&&blink(9.f));x-=68.f;};
        if(car.tcs>0&&(!quiet||v_.traction_lit))aid("TCS "+std::to_string(car.tcs),v_.traction_lit,shade::tangerine);
        if((car.oversteer>0||car.understeer>0)&&(!quiet||v_.stability_lit))aid("ASM",v_.stability_lit,shade::lagoon);
    }
    void messages(float right,float foot) {
        if(!v_.notice.empty()){
            words(v_.notice,right,foot,15.f,shade::cream,ui::Align::right);
            foot-=28.f;
        }
        if(!v_.warning.empty())words(v_.warning,right,foot,17.f,blink(2.f)?shade::red:shade::coral,ui::Align::right);
    }
    static std::string distance(float km,bool metric,int places) {
        char text[32]{};std::snprintf(text,sizeof(text),"%.*f %s",places,double(metric?km:km*0.621371f),metric?"KM":"MI");
        return text;
    }
    // The trip, the run from a standstill and the fastest of this sitting.
    void records(float right,float y) {
        std::string line="ODO "+distance(v_.odometer_km,v_.metric,0)+"    TRIP "+distance(v_.trip_km,v_.metric,1);
        words(line,right,y,12.f,shade::alpha(shade::cream,190),ui::Align::right,ui::Face::condensed);
        char text[96]{};
        const char* run=v_.metric?"0-100":"0-60";
        const float shown=v_.launch>=0.f?v_.launch:v_.best;
        if(shown>=0.f)std::snprintf(text,sizeof(text),"%s  %.2f S    TOP %d",run,double(shown),int(v_.top+0.5f));
        else std::snprintf(text,sizeof(text),"TOP %d",int(v_.top+0.5f));
        words(text,right,y+22.f,13.f,v_.launching?shade::coral:v_.launch>=0.f?shade::lime:shade::alpha(shade::cream,215),ui::Align::right,ui::Face::condensed);
        if(v_.brake_dist_m>=0.f){
            const float d=v_.metric?v_.brake_dist_m:v_.brake_dist_m*3.28084f;
            std::snprintf(text,sizeof(text),"%s  %.1f %s (%.2f S)",v_.metric?"100-0":"60-0",double(d),v_.metric?"M":"FT",double(v_.brake_s));
            words(text,right,y-20.f,12.f,shade::lagoon,ui::Align::right,ui::Face::condensed);
        }else if(v_.quarter_s>=0.f){
            const float trap=v_.quarter_trap*(v_.metric?kmh_per_mps:mph_per_mps);
            std::snprintf(text,sizeof(text),"1/4 MI  %.2f S @ %d",double(v_.quarter_s),int(trap+0.5f));
            words(text,right,y-20.f,12.f,shade::lime,ui::Align::right,ui::Face::condensed);
        }else if(v_.rolling_s>=0.f){
            std::snprintf(text,sizeof(text),"%s  %.2f S",v_.metric?"100-200":"60-100",double(v_.rolling_s));
            words(text,right,y-20.f,12.f,shade::tangerine,ui::Align::right,ui::Face::condensed);
        }
    }
    void full() {
        const float cx=to_.right(1920.f-236.f),cy=1080.f-190.f;
        glow(cx,cy,520.f,480.f,205);
        glow(cx-250.f,cy+40.f,340.f,300.f,170);
        arc(cx,cy);
        number(v_.speed,cx,cy-6.f,66.f,shade::cream);
        words(v_.metric?"KM/H":"MPH",cx,cy+43.f,13.f,shade::alpha(shade::cream,175));
        if(v_.shift_now&&blink(8.f))icon("hud_shift_up",cx,cy-62.f,34.f,shade::coral);
        gear_chip(cx,cy+108.f,74.f);
        // The pedals, right of the arc.
        const auto pedal=[&](float x,float share,ui::Colour c){
            to_.rect({x,cy-30.f,8.f,110.f},shade::alpha(shade::cream,38));
            const float high=110.f*std::clamp(share,0.f,1.f);
            to_.rect({x,cy+80.f-high,8.f,high},c);
        };
        pedal(cx+radius+18.f,v_.car.brake,shade::coral);
        pedal(cx+radius+34.f,v_.car.throttle,shade::lime);
        // The g meter, over them.
        const float gx=cx+radius+38.f,gy=cy-88.f;
        disc(gx,gy,60.f,shade::alpha(shade::cream,70));
        disc(gx,gy,56.f,shade::alpha(shade::ink,215));
        to_.rect({gx-26.f,gy-0.5f,52.f,1.f},shade::alpha(shade::cream,45));
        to_.rect({gx-0.5f,gy-26.f,1.f,52.f},shade::alpha(shade::cream,45));
        disc(gx+std::clamp(v_.across/1.5f,-1.f,1.f)*24.f,gy+std::clamp(v_.along/1.5f,-1.f,1.f)*24.f,11.f,shade::coral);
        const float left=bars(cx-radius-30.f,cy+68.f);
        tyres(left-42.f,cy+28.f);
        lamps(cx-radius+14.f,cy-radius+6.f,false);
        records(cx+radius+44.f,cy-radius-44.f);
        messages(cx+radius+44.f,cy-radius-78.f);
    }
    // In the driver's seat the car's own dials are in sight: the gear, the shift
    // lights and what the car cannot show.
    void minimal() {
        const float cx=to_.right(1920.f-110.f),cy=1080.f-92.f;
        glow(cx-30.f,cy,330.f,210.f,185);
        constexpr int lights=10;
        for(int i=0;i<lights;++i){
            const bool on=v_.shift*float(lights)>float(i)+0.05f;
            ui::Colour c=i<4?shade::lagoon:i<7?shade::tangerine:shade::coral;
            if(v_.shift_now)c=blink(8.f)?shade::cream:shade::coral;
            disc(cx-58.f+float(i)*13.f,cy-52.f,10.f,on?c:shade::alpha(shade::cream,45));
        }
        gear_chip(cx,cy,66.f);
        const auto& car=v_.car;
        float top=cy-86.f;
        if(!car.first_person){
            number(v_.speed,cx,cy-98.f,36.f,shade::cream);
            words(v_.metric?"KM/H":"MPH",cx,cy-72.f,10.f,shade::alpha(shade::cream,175));
            top=cy-136.f;
        }
        float x=cx-58.f;
        const auto small=[&](const char* sign,float share,ui::Colour c,float y){
            icon(sign,x-70.f,y,20.f,c);
            to_.rect({x-56.f,y-4.f,56.f,8.f},shade::alpha(shade::cream,40));
            to_.rect({x-56.f,y-4.f,56.f*std::clamp(share,0.f,1.f),8.f},c);
        };
        float y=cy-8.f;
        if(car.nitrous_size>0.f){small("lamp_nitrous",car.nitrous/car.nitrous_size,shade::violet,y);y+=24.f;}
        if(car.boost){small("lamp_turbo",car.boost_full>0.f?*car.boost/car.boost_full:0.f,shade::tangerine,y);y+=24.f;}
        bool worn=false;for(const auto& tyre:car.tyres)worn=worn||tyre.burst||tyre.worn>0.35f;
        if(worn)tyres(cx-208.f,cy-6.f);
        lamps(cx-(worn?254.f:150.f),cy-6.f,true);
        messages(cx+46.f,top);
    }
    // Stage 12: Live Telemetry Page (FL/FR/RL/RR corners, inputs, fluids, traps).
    // Drawn on a solid dark card with single-pass text to stay well under the
    // title's sprite-list budget (<350 quads total).
    void telemetry() {
        const float w=480.f,h=356.f;
        const float x0=to_.right(1920.f-w-28.f),y0=1080.f-h-28.f;
        to_.rect({x0,y0,w,h},shade::alpha(shade::ink,232));
        to_.rect({x0,y0,w,3.f},shade::lagoon);
        const auto label=[&](const std::string& text,float x,float y,float cap,ui::Colour c,ui::Align align=ui::Align::left){
            const ui::TextStyle style{ui::Face::condensed,cap,0.35f};
            to_.text(text,x,y-cap*0.5f,style,c,align);
        };
        const auto& car=v_.car;
        char buf[128]{};
        const char* surf=surface_tag(car.road_surface);
        std::snprintf(buf,sizeof(buf),"TELEM  %d %s  G:%c  %d/%d  %s",
            v_.speed,v_.metric?"KM/H":"MPH",v_.gear?char(std::toupper(static_cast<unsigned char>(v_.gear))):'-',
            int(v_.rpm+0.5f),int(v_.redline+0.5f),*surf?surf:"");
        label(buf,x0+14.f,y0+20.f,13.f,shade::cream);

        // 4 corners in canonical [FL, FR, RL, RR] order.
        static constexpr const char* corner_names[4]{"FL","FR","RL","RR"};
        for(int i=0;i<4;++i){
            const auto& t=car.tyres[size_t(i)];
            const float cx=x0+14.f+float(i&1)*232.f;
            const float cy=y0+42.f+float(i>>1)*82.f;
            to_.rect({cx,cy,220.f,74.f},shade::alpha(shade::cream,16));
            ui::Colour bar_c=tyre_colour(std::clamp(t.worn,0.f,1.f));
            if(t.burst)bar_c=shade::red;
            else if(t.temp>=105.f)bar_c=shade::coral;
            else if(t.temp>=55.f)bar_c=shade::tangerine;
            to_.rect({cx,cy,4.f,74.f},bar_c);
            const char* csurf=surface_tag(t.surface);
            std::snprintf(buf,sizeof(buf),"%s %s W:%d%%",corner_names[i],*csurf?csurf:"-",int(std::clamp(t.worn,0.f,1.f)*100.f+0.5f));
            label(buf,cx+12.f,cy+15.f,12.f,shade::cream);
            std::snprintf(buf,sizeof(buf),"%dN  H:%s",int(std::max(t.load,0.f)+0.5f),t.temp>=0.f?std::to_string(int(t.temp+0.5f)).c_str():"-");
            label(buf,cx+12.f,cy+37.f,11.f,t.temp>=105.f?shade::coral:t.temp>=55.f?shade::tangerine:shade::alpha(shade::cream,210));
            std::snprintf(buf,sizeof(buf),"S %+.2f / %+.2f",double(t.slip_lat),double(t.slip_long));
            label(buf,cx+12.f,cy+58.f,11.f,shade::alpha(shade::lagoon,220));
        }

        // Inputs, steering, and G-forces.
        const float iy=y0+214.f;
        const auto bar_row=[&](float bx,float by,const char* lbl,float share,ui::Colour c){
            label(lbl,bx,by+7.f,11.f,shade::alpha(shade::cream,190));
            to_.rect({bx+34.f,by+2.f,98.f,10.f},shade::alpha(shade::cream,32));
            to_.rect({bx+34.f,by+2.f,98.f*std::clamp(share,0.f,1.f),10.f},c);
        };
        bar_row(x0+14.f,iy,"THR",car.throttle,shade::lime);
        bar_row(x0+164.f,iy,"BRK",car.brake,shade::coral);
        bar_row(x0+314.f,iy,"CLT",car.clutch,shade::violet);

        std::snprintf(buf,sizeof(buf),"STR %+.0f  LAT %+.2fG  LON %+.2fG",
            double(car.steer_deg),double(v_.across),double(v_.along));
        label(buf,x0+14.f,iy+32.f,12.f,shade::alpha(shade::cream,220));

        // Real fuel tank, engine health, manual/auto.
        std::snprintf(buf,sizeof(buf),"FUEL %.1f/%.1fL  ENG %d%%  %s",
            double(car.fuel),double(car.tank),int(std::clamp(car.engine_health,0.f,1.f)*100.f+0.5f),
            car.manual?"MAN":"AUTO");
        label(buf,x0+14.f,iy+56.f,12.f,low_fuel()?shade::coral:shade::alpha(shade::cream,215));

        // Performance traps summary.
        const char* sprint_lbl=v_.metric?"0-100":"0-60";
        const float sprint_val=v_.launch>=0.f?v_.launch:v_.best;
        std::string perf_line=std::string(sprint_lbl)+" "+(sprint_val>=0.f?std::to_string(sprint_val).substr(0,4)+"s":"--");
        if(v_.quarter_s>=0.f){
            char q[48]{};std::snprintf(q,sizeof(q),"  1/4 %.2fs@%d",double(v_.quarter_s),int(v_.quarter_trap*(v_.metric?kmh_per_mps:mph_per_mps)+0.5f));
            perf_line+=q;
        }
        if(v_.brake_dist_m>=0.f){
            char b[48]{};std::snprintf(b,sizeof(b),"  %s %.1f%s",v_.metric?"100-0":"60-0",double(v_.metric?v_.brake_dist_m:v_.brake_dist_m*3.28084f),v_.metric?"m":"ft");
            perf_line+=b;
        }
        label(perf_line,x0+14.f,iy+82.f,12.f,shade::lime);

        // Trip & odometer footer.
        std::string odo="ODO "+distance(v_.odometer_km,v_.metric,0)+"  TRIP "+distance(v_.trip_km,v_.metric,1)+"  TOP "+std::to_string(int(v_.top+0.5f));
        label(odo,x0+14.f,iy+108.f,11.f,shade::alpha(shade::cream,175));
        messages(x0+w,y0-14.f);
    }
    const View& v_;
    ui::Canvas& to_;
};
inline void paint(const View& view,ui::Canvas& to) {Painter(view,to).paint();}
}
