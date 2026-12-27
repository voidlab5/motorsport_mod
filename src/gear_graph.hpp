#pragma once
#include "gear_setup.hpp"
#include <vector>

// The gearing graph, as in the reference game: engine speed against road speed, one
// line per gear up to the redline, and a bar for the final gear. Geometry,
// mouse hit tests and drawing into an RGBA picture; no game or host calls.
namespace motorsport {
// Sizes are in logical units; a picture is these times its scale.
inline constexpr float graph_width=640.f,graph_height=300.f;
inline constexpr float plot_left=76.f,plot_right=624.f,plot_top=12.f,plot_bottom=222.f;
inline constexpr float final_y=276.f,final_left=190.f,final_right=600.f;
inline constexpr float mph_per_ms=2.2369363f,typical_wheel_radius=0.33f;
struct GraphData {
    GearStock stock{};
    GearSetup current{};
    float redline_rad{},wheel_radius{};
    int selected{};
    bool operator==(const GraphData&) const noexcept=default;
};
inline float graph_radius(const GraphData& g) noexcept {
    return g.wheel_radius>0.1f&&g.wheel_radius<1.5f?g.wheel_radius:typical_wheel_radius;
}
inline bool graph_drawable(const GraphData& g) noexcept {
    return setup_fits(g.stock,g.current)&&std::isfinite(g.redline_rad)&&g.redline_rad>50.f&&g.redline_rad<3000.f;
}
// Road speed in mph at the redline in a gear of this ratio and final gear.
inline float redline_speed(const GraphData& g,float ratio,float final_drive) noexcept {
    return g.redline_rad*graph_radius(g)/(ratio*final_drive)*mph_per_ms;
}
inline float gear_top_speed(const GraphData& g,int gear) noexcept {
    return redline_speed(g,g.current.ratio[gear],g.current.final_drive);
}
// The speed at the right edge: room for the car's own top gear on the longest
// final gear, rounded to a readable number. It depends on the car alone, so the
// graph never rescales while the gearing is changed. A top gear lengthened past
// that runs off the edge.
inline float graph_axis(const GraphData& g) noexcept {
    if(!graph_drawable(g))return 100.f;
    const float longest=redline_speed(g,g.stock.ratios[g.stock.count-1],g.stock.final_drive*final_low);
    return std::max(40.f,std::ceil(longest*1.08f/40.f)*40.f);
}
inline float graph_x(const GraphData& g,float mph) noexcept {
    return plot_left+(plot_right-plot_left)*mph/graph_axis(g);
}
// Height for a share of the redline (1 at the redline).
inline float graph_y(float share) noexcept {return plot_bottom-(plot_bottom-plot_top-10.f)*share;}
inline float final_x(const GraphData& g,float final_drive) noexcept {
    const float t=(final_drive/g.stock.final_drive-final_low)/(final_high-final_low);
    return final_left+(final_right-final_left)*std::clamp(t,0.f,1.f);
}
struct Segment {float x0{},y0{},x1{},y1{};};
// A gear's line starts at the speed where the gear below meets the redline.
inline Segment gear_line(const GraphData& g,int gear) noexcept {
    const float top=gear_top_speed(g,gear);
    const float from=gear?gear_top_speed(g,gear-1):0.f;
    return {graph_x(g,from),graph_y(from/top),graph_x(g,top),graph_y(1.f)};
}
inline float segment_distance(float x,float y,const Segment& s) noexcept {
    const float dx=s.x1-s.x0,dy=s.y1-s.y0,length=dx*dx+dy*dy;
    const float t=length>0.f?std::clamp(((x-s.x0)*dx+(y-s.y0)*dy)/length,0.f,1.f):0.f;
    return std::hypot(x-s.x0-t*dx,y-s.y0-t*dy);
}
// What the pointer is on: a gear's row, the final gear's (row == gears), or
// nothing. `handle` is the knob at a line's top end.
struct GraphHit {int row{-1};bool handle{};};
inline GraphHit graph_hit(const GraphData& g,float x,float y) noexcept {
    GraphHit hit{};
    if(!graph_drawable(g))return hit;
    if(std::abs(y-final_y)<=14.f&&x>=final_left-10.f&&x<=final_right+10.f)return {g.current.gears,true};
    float best=13.f;
    for(int i=0;i<g.current.gears;++i){
        const auto line=gear_line(g,i);
        const float d=std::hypot(x-line.x1,y-line.y1);
        if(d<best){best=d;hit={i,true};}
    }
    if(hit.row>=0)return hit;
    best=9.f;
    for(int i=0;i<g.current.gears;++i){
        const float d=segment_distance(x,y,gear_line(g,i));
        if(d<best){best=d;hit={i,false};}
    }
    return hit;
}
// The setup with what was grabbed moved to the pointer. A knob sets the top
// speed directly; a line is swung so that it passes under the pointer.
inline GearSetup graph_drag(const GraphData& g,GraphHit hit,float x,float y) noexcept {
    if(!graph_drawable(g)||hit.row<0||hit.row>g.current.gears||!std::isfinite(x)||!std::isfinite(y))return g.current;
    if(hit.row==g.current.gears){
        const float t=std::clamp((x-final_left)/(final_right-final_left),0.f,1.f);
        return set_gear(g.stock,g.current,hit.row,g.stock.final_drive*(final_low+t*(final_high-final_low)));
    }
    float top=(x-plot_left)/(plot_right-plot_left)*graph_axis(g);
    if(!hit.handle){
        const float share=(plot_bottom-y)/(plot_bottom-plot_top-10.f);
        top/=std::clamp(share,0.15f,1.f);
    }
    top=std::max(top,5.f);
    return set_gear(g.stock,g.current,hit.row,redline_speed(g,1.f,g.current.final_drive)/top);
}

struct Picture {
    int width{},height{};
    std::vector<uint8_t> rgba;
};
namespace graph_paint {
struct Colour {uint8_t r,g,b;};
inline constexpr Colour background{16,18,24},grid{44,52,68},axis{96,108,128},label{150,160,176},
    gear{232,236,244},chosen{236,64,104},redline{204,48,84},ghost{86,94,112},knob{146,210,255};
struct Canvas {
    Picture& out;float scale;
    void dot(int x,int y,Colour c,float cover) noexcept {
        if(x<0||y<0||x>=out.width||y>=out.height||!(cover>0.f))return;
        cover=std::min(cover,1.f);
        uint8_t* p=&out.rgba[(static_cast<size_t>(y)*out.width+x)*4];
        const auto mix=[cover](uint8_t under,uint8_t over){return static_cast<uint8_t>(under+(over-under)*cover+0.5f);};
        p[0]=mix(p[0],c.r);p[1]=mix(p[1],c.g);p[2]=mix(p[2],c.b);
    }
    // A straight stroke with smooth edges; `dash` leaves gaps every that many units.
    void line(Segment s,float thick,Colour c,float dash=0.f) noexcept {
        s={s.x0*scale,s.y0*scale,s.x1*scale,s.y1*scale};
        const float half=thick*scale*0.5f,length=std::hypot(s.x1-s.x0,s.y1-s.y0);
        const int x0=static_cast<int>(std::floor(std::min(s.x0,s.x1)-half-1)),x1=static_cast<int>(std::ceil(std::max(s.x0,s.x1)+half+1));
        const int y0=static_cast<int>(std::floor(std::min(s.y0,s.y1)-half-1)),y1=static_cast<int>(std::ceil(std::max(s.y0,s.y1)+half+1));
        for(int y=std::max(0,y0);y<=std::min(out.height-1,y1);++y)for(int x=std::max(0,x0);x<=std::min(out.width-1,x1);++x){
            const float px=x+0.5f,py=y+0.5f;
            if(dash>0.f&&length>0.f){
                const float along=((px-s.x0)*(s.x1-s.x0)+(py-s.y0)*(s.y1-s.y0))/length;
                if(std::fmod(std::abs(along),dash*scale*2.f)>dash*scale)continue;
            }
            dot(x,y,c,half+0.5f-segment_distance(px,py,s));
        }
    }
    void disc(float cx,float cy,float radius,Colour c) noexcept {
        cx*=scale;cy*=scale;radius*=scale;
        for(int y=static_cast<int>(cy-radius-1);y<=static_cast<int>(cy+radius+1);++y)
            for(int x=static_cast<int>(cx-radius-1);x<=static_cast<int>(cx+radius+1);++x)
                dot(x,y,c,radius+0.5f-std::hypot(x+0.5f-cx,y+0.5f-cy));
    }
};
// Five by seven, one byte a row, the left pixel in bit 4. Only what the graph writes.
inline const uint8_t* glyph(char c) noexcept {
    struct Glyph {char c;uint8_t rows[7];};
    static constexpr Glyph glyphs[]{
        {'0',{14,17,19,21,25,17,14}},{'1',{4,12,4,4,4,4,14}},{'2',{14,17,1,2,4,8,31}},{'3',{31,2,4,2,1,17,14}},
        {'4',{2,6,10,18,31,2,2}},{'5',{31,16,30,1,1,17,14}},{'6',{6,8,16,30,17,17,14}},{'7',{31,1,2,4,8,8,8}},
        {'8',{14,17,17,14,17,17,14}},{'9',{14,17,17,15,1,2,12}},{'.',{0,0,0,0,0,12,12}},
        {'R',{30,17,17,30,20,18,17}},{'P',{30,17,17,30,16,16,16}},{'M',{17,27,21,21,17,17,17}},{'F',{31,16,16,30,16,16,16}},
        {'I',{14,4,4,4,4,4,14}},{'N',{17,17,25,21,19,17,17}},{'A',{14,17,17,31,17,17,17}},{'L',{16,16,16,16,16,16,31}},
        {'x',{0,0,17,10,4,10,17}},{'m',{0,0,26,21,21,21,21}},{'p',{0,0,22,25,25,30,16}},{'h',{16,16,22,25,17,17,17}},
        {'e',{0,0,14,17,31,16,14}},{'s',{0,0,15,16,14,1,30}},{'t',{8,8,28,8,8,9,6}},
        {'(',{2,4,8,8,8,4,2}},{')',{8,4,2,2,2,4,8}}};
    for(const auto& g:glyphs)if(g.c==c)return g.rows;
    return nullptr;
}
inline constexpr float glyph_unit=1.9f,advance=6.f*glyph_unit;
inline float text_width(const std::string& s) noexcept {return s.empty()?0.f:s.size()*advance-glyph_unit;}
// Text from its top left corner; `up` writes it bottom to top, turned a quarter.
inline void text(Canvas& canvas,float x,float y,const std::string& s,Colour c,bool up=false) noexcept {
    const float unit=glyph_unit*canvas.scale;
    float along=0.f;
    for(const char ch:s){
        if(const auto* rows=glyph(ch)){
            const float ox=(up?x:x+along)*canvas.scale,oy=(up?y-along:y)*canvas.scale;
            const int w=static_cast<int>(std::ceil((up?7:5)*unit)),h=static_cast<int>(std::ceil((up?5:7)*unit));
            const int left=static_cast<int>(std::floor(ox)),top=static_cast<int>(std::floor(up?oy-5*unit:oy));
            for(int py=top;py<=top+h;++py)for(int px=left;px<=left+w;++px){
                int hit=0;
                for(int sy=0;sy<3;++sy)for(int sx=0;sx<3;++sx){
                    const float dx=px+(sx+0.5f)/3.f-ox,dy=py+(sy+0.5f)/3.f-oy;
                    const float gx=up?-dy/unit:dx/unit,gy=up?dx/unit:dy/unit;
                    if(gx>=0.f&&gx<5.f&&gy>=0.f&&gy<7.f&&(rows[static_cast<int>(gy)]&(16>>static_cast<int>(gx))))++hit;
                }
                canvas.dot(px,py,c,hit/9.f);
            }
        }
        along+=advance;
    }
}
inline std::string number(float v,int places) noexcept {
    char buffer[32]{};
    const auto r=std::to_chars(buffer,buffer+sizeof(buffer),v,std::chars_format::fixed,places);
    return {buffer,r.ptr};
}
// Up to two places, without trailing zeros: 6, 5.25, 7.5.
inline std::string axis_number(float v) noexcept {
    std::string s=number(v,2);
    while(!s.empty()&&s.back()=='0')s.pop_back();
    if(!s.empty()&&s.back()=='.')s.pop_back();
    return s;
}
}
// The graph at `scale`; empty when there is nothing to draw.
inline Picture draw_graph(const GraphData& g,float scale) {
    Picture out;
    if(!graph_drawable(g)||!std::isfinite(scale))return out;
    scale=std::clamp(scale,0.5f,1024.f/graph_width);
    out.width=static_cast<int>(graph_width*scale);out.height=static_cast<int>(graph_height*scale);
    using namespace graph_paint;
    out.rgba.assign(static_cast<size_t>(out.width)*out.height*4,255);
    for(size_t i=0;i<out.rgba.size();i+=4){out.rgba[i]=background.r;out.rgba[i+1]=background.g;out.rgba[i+2]=background.b;}
    Canvas canvas{out,scale};
    const float x_max=graph_axis(g);
    const float rpm=g.redline_rad*9.5492966f;
    for(int i=0;i<=8;++i){
        const float x=plot_left+(plot_right-plot_left)*i/8.f;
        canvas.line({x,plot_top,x,plot_bottom},1.f,grid);
    }
    // A grid line at every thousand rpm below the redline.
    for(int i=1;i*1000.f<rpm*0.99f;++i){const float y=graph_y(i*1000.f/rpm);canvas.line({plot_left,y,plot_right,y},1.f,grid);}
    canvas.line({plot_left,plot_bottom,plot_right,plot_bottom},1.5f,axis);
    canvas.line({plot_left,plot_top,plot_left,plot_bottom},1.5f,axis);
    for(int i=0;i<=2;++i){
        const auto speed=number(x_max*i/2.f,0);
        const float x=plot_left+(plot_right-plot_left)*i/2.f;
        text(canvas,std::min(x-text_width(speed)*0.5f,plot_right-text_width(speed)),plot_bottom+8.f,speed,gear);
    }
    // Rest, a whole number about halfway, and the redline itself.
    for(const float thousands:{0.f,std::round(rpm/2000.f),rpm/1000.f}){
        const auto revs=axis_number(thousands);
        text(canvas,plot_left-8.f-text_width(revs),graph_y(thousands*1000.f/rpm)-7.f,revs,gear);
    }
    const bool measured=g.wheel_radius>0.1f&&g.wheel_radius<1.5f;
    const std::string unit=measured?"mph":"mph (est.)";
    text(canvas,(plot_left+plot_right-text_width(unit))*0.5f,plot_bottom+28.f,unit,label);
    const std::string title="RPM x1000";
    text(canvas,6.f,(plot_top+plot_bottom+text_width(title))*0.5f,title,label,true);
    canvas.line({plot_left,graph_y(1.f),plot_right,graph_y(1.f)},3.f,redline);
    // The car's own gearing behind, where it differs.
    if(!same_as_stock(g.stock,g.current)){
        GraphData own=g;own.current=stock_setup(g.stock);
        for(int i=0;i<own.current.gears;++i)canvas.line(gear_line(own,i),1.5f,ghost,5.f);
    }
    const bool final_chosen=g.selected==g.current.gears;
    // The chosen gear last, so it lies over its neighbours.
    for(int pass=0;pass<2;++pass)for(int i=0;i<g.current.gears;++i){
        const bool mine=i==g.selected;
        if(mine!=(pass==1))continue;
        const auto line=gear_line(g,i);
        const Colour colour=mine?chosen:gear;
        if(line.x0<plot_right){
            Segment seen=line;
            if(seen.x1>plot_right){
                const float t=(plot_right-seen.x0)/(seen.x1-seen.x0);
                seen.y1=seen.y0+(seen.y1-seen.y0)*t;seen.x1=plot_right;
            }
            canvas.line(seen,mine?3.6f:2.6f,colour);
            if(line.x1<=plot_right)canvas.disc(line.x1,line.y1,mine?6.f:4.5f,colour);
        }
    }
    // Final gear bar.
    text(canvas,12.f,final_y-7.f,"FINAL "+number(g.current.final_drive,3),final_chosen?chosen:gear);
    canvas.line({final_left,final_y,final_right,final_y},4.f,grid);
    const float own_at=final_x(g,g.stock.final_drive);
    canvas.line({own_at,final_y-9.f,own_at,final_y+9.f},2.f,ghost);
    canvas.disc(final_x(g,g.current.final_drive),final_y,8.f,final_chosen?chosen:knob);
    return out;
}
}
