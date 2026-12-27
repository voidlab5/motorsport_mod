#include "gear_menu.hpp"
#include "host_overlay_client.hpp"
#include "manual_policy.hpp"
#include <cstdlib>
#include <iostream>
using namespace motorsport;
namespace {
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
bool near(float a,float b){return std::abs(a-b)<0.0005f;}
// The first car measured in game: reverse, three gears and a 2.8681 final.
GearStock car(){return {4,1,2.8681f,{-2.8f,2.76f,1.56f,1.f}};}
// The eight-speed car measured in game, at 6000 rpm and 0.33 m wheels.
GraphData eight(){
    GraphData g{};
    g.stock={9,1,4.65602f,{-3.5f,3.58f,2.48f,1.94f,1.49f,1.24f,1.03f,0.89f,0.78f}};
    g.current=stock_setup(g.stock);g.redline_rad=628.3185f;g.wheel_radius=0.33f;
    return g;
}
bool shows(const Picture& p,float scale,float x,float y,uint8_t r,uint8_t g,uint8_t b){
    for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx){
        const int px=static_cast<int>(x*scale)+dx,py=static_cast<int>(y*scale)+dy;
        if(px<0||py<0||px>=p.width||py>=p.height)continue;
        const auto* at=&p.rgba[(static_cast<size_t>(py)*p.width+px)*4];
        if(at[0]==r&&at[1]==g&&at[2]==b)return true;
    }
    return false;
}
// The host's picture calls, noted.
struct Host {uint64_t owner{},ticket{},recorded{};unsigned texts{},pictures{},pointer{9};uint32_t width{},height{};std::string text;} host;
uint64_t h_claim(){return host.owner=3;}
uint64_t h_submit(uint64_t,const uint8_t* b,uint32_t n){++host.texts;host.text.assign(reinterpret_cast<const char*>(b),n);return ++host.ticket;}
uint64_t h_hide(uint64_t){return 1;}
uint64_t h_recorded(uint64_t,uint64_t){return 1;}
uint64_t h_image(uint64_t,const uint8_t* b,uint32_t n,const uint8_t*,uint32_t w,uint32_t h){
    ++host.pictures;host.text.assign(reinterpret_cast<const char*>(b),n);host.width=w;host.height=h;return ++host.ticket;}
uint64_t h_layout(uint64_t,uint32_t* out){const uint32_t v[7]{1400,300,480,225,1920,1080,750};for(int i=0;i<7;++i)out[i]=v[i];return 1;}
uint64_t h_pointer(uint64_t,uint32_t wanted){host.pointer=wanted;return 1;}
void graph_checks(){
    const auto g=eight();
    check(graph_drawable(g),"drawable");
    // 6000 rpm is 628.32 rad/s; times 0.33 m, over 0.78 x 4.65602, is 57.09 m/s.
    check(std::abs(redline_speed(g,0.78f,4.65602f)-127.72f)<0.05f,"mph at the redline");
    // 127.72 mph on the car's own, 212.9 on the shortest-numbered final gear.
    check(graph_axis(g)==240.f,"room for the longest final gear");
    // Nothing the player chooses may move the scale: a graph that rescales
    // under the pointer, or when the button is let go, jumps.
    auto longest=g;longest.current.final_drive=g.stock.final_drive*final_low;
    auto shortest=g;shortest.current.final_drive=g.stock.final_drive*final_high;
    auto stretched=g;stretched.current.ratio[7]=0.39f;
    check(graph_axis(longest)==240.f&&graph_axis(shortest)==240.f&&graph_axis(stretched)==240.f,"the scale stays with the car");
    check(gear_line(longest,7).x1<plot_right,"the longest final gear still fits");
    const auto first=gear_line(g,0),second=gear_line(g,1);
    check(near(first.x0,plot_left)&&near(first.y0,plot_bottom)&&near(first.y1,graph_y(1.f)),"first gear starts at rest");
    check(near(second.x0,first.x1)&&second.y0>second.y1&&second.y0<plot_bottom,"each gear starts where the one below peaks");

    const auto last=gear_line(g,7);
    auto hit=graph_hit(g,last.x1+3.f,last.y1-3.f);check(hit.row==7&&hit.handle,"knob");
    hit=graph_hit(g,(last.x0+last.x1)/2.f,(last.y0+last.y1)/2.f);check(hit.row==7&&!hit.handle,"line");
    hit=graph_hit(g,final_x(g,g.stock.final_drive),final_y+4.f);check(hit.row==8,"final bar");
    check(graph_hit(g,first.x0+(first.x1-first.x0)*0.15f,first.y0+(first.y1-first.y0)*0.15f).row==0,"first gear near rest");
    check(graph_hit(g,plot_right-10.f,plot_bottom-10.f).row<0,"nothing in the empty corner");

    // Dragging a knob to a speed makes that the gear's speed at the redline.
    auto to=graph_drag(g,{7,true},graph_x(g,140.f),graph_y(1.f));
    check(std::abs(redline_speed(g,to.ratio[7],to.final_drive)-140.f)<0.2f&&to.ratio[7]<0.78f,"longer top gear");
    check(to.ratio[6]==g.current.ratio[6]&&to.final_drive==g.current.final_drive,"only the dragged gear");
    to=graph_drag(g,{7,true},plot_right+500.f,0.f);check(near(to.ratio[7],0.39f),"at most half");
    to=graph_drag(g,{3,true},plot_left,0.f);check(near(to.ratio[3],1.93f),"stops at the gear below");
    // Swinging a line by its middle passes it under the pointer.
    const float mx=graph_x(g,60.f),my=graph_y(0.5f);
    to=graph_drag(g,{7,false},mx,my);
    check(std::abs(redline_speed(g,to.ratio[7],to.final_drive)-120.f)<0.2f,"half the redline at 60 means 120 at it");
    check(graph_drag(g,{7,true},last.x1,last.y1).ratio[7]==0.78f,"back onto the car's own");
    to=graph_drag(g,{8,true},final_left-50.f,final_y);check(near(to.final_drive,4.65602f*0.6f),"final low end");
    to=graph_drag(g,{8,true},final_right,final_y);check(near(to.final_drive,4.65602f*1.6f),"final high end");
    check(graph_drag(g,{-1,false},0.f,0.f)==g.current,"nothing held");

    for(const float scale:{0.75f,1.f,1.6f}){
        GraphData marked=g;marked.selected=7;
        const auto picture=draw_graph(marked,scale);
        check(picture.width==static_cast<int>(640*scale)&&picture.rgba.size()==static_cast<size_t>(picture.width)*picture.height*4,"size");
        check(shows(picture,scale,(last.x0+last.x1)/2.f,(last.y0+last.y1)/2.f,236,64,104),"picked gear is red");
        check(shows(picture,scale,(second.x0+second.x1)/2.f,(second.y0+second.y1)/2.f,232,236,244),"other gears are white");
        check(shows(picture,scale,plot_right-20.f,graph_y(1.f),204,48,84),"redline");
    }
    check(graph_paint::axis_number(5.25f)=="5.25"&&graph_paint::axis_number(6.f)=="6"&&graph_paint::axis_number(7.5f)=="7.5"&&graph_paint::axis_number(0.f)=="0","rpm labels");
    // The widest rpm label must clear the upright title beside it.
    check(plot_left-8.f-graph_paint::text_width("5.25")>6.f+7.f*graph_paint::glyph_unit+4.f,"labels do not touch");
    check(draw_graph(g,100.f).width<=1024,"never wider than the host takes");
    auto none=g;none.redline_rad=0.f;check(draw_graph(none,1.f).rgba.empty(),"no engine, no graph");
    auto unknown=g;unknown.wheel_radius=0.f;check(!draw_graph(unknown,1.f).rgba.empty()&&near(graph_radius(unknown),0.33f),"estimated wheel");

    // The pointer on the page: press picks, holding drags, letting go ends.
    GearView v{};v.available=true;v.parked=true;v.model=9;v.stock=g.stock;v.redline_rad=g.redline_rad;v.wheel_radius=0.33f;
    GearMenu menu;menu.update(MenuKey::gears,true,false,v);
    const float s=0.75f;
    auto at=[&](float x,float y,bool down,bool pressed,float px,float py){return GraphPointer{480,225,x*s,y*s,px*s,py*s,down,pressed};};
    auto c=menu.pointer(at(last.x1,last.y1,true,true,last.x1,last.y1),v);
    check(!c&&menu.holding()&&menu.panel().selected==7,"press picks and holds");
    c=menu.pointer(at(last.x1+40.f,last.y1,true,false,last.x1,last.y1),v);
    check(c&&c->setup&&c->setup->ratio[7]<0.78f,"drag lengthens the gear");
    v.setup=c->setup;menu.refresh(v);check(menu.panel().view.setup==v.setup,"graph follows");
    c=menu.pointer(at(last.x1,last.y1,false,false,last.x1,last.y1),v);
    check(c&&!c->setup&&!menu.holding(),"let go on the car's own drops the setup");
    v.setup.reset();
    c=menu.pointer(at(last.x1,last.y1,true,true,last.x1,last.y1),v);
    c=menu.pointer(at(last.x1,last.y1,false,false,last.x1,last.y1),v);
    check(!c&&!menu.holding(),"a click alone changes nothing");
    auto moving=v;moving.parked=false;
    const auto middle=gear_line(g,1);
    c=menu.pointer(at(middle.x1,middle.y1,true,true,middle.x1,middle.y1),moving);
    check(!c&&!menu.holding()&&menu.panel().selected==1,"moving: picks, never drags");
    check(!menu.pointer({},v)&&!menu.holding(),"no pointer");

    // The client sends the picture, and only when it changes.
    HostOverlayApi api{h_claim,h_submit,h_hide,h_recorded,h_hide,h_image,h_layout,h_pointer};
    HostOverlayClient client(api);check(client.open()&&client.graphics(),"graphics host");
    MenuPanel p{};p.gears.visible=true;p.gears.revision=gear_revisions|1;p.gears.view=v;
    const auto picture=draw_graph(graph_data(p.gears),0.75f);
    client.update(p,true,true,10,&picture,1);client.update(p,true,true,20,&picture,1);
    check(host.pictures==1&&host.texts==0&&host.width==480&&host.height==225,"picture sent once");
    check(host.text.find("Mouse:")!=std::string::npos,"mouse help with the picture");
    client.update(p,true,true,30,&picture,2);check(host.pictures==2,"new pixels are sent");
    size_t lines=1;for(const char ch:host.text)lines+=ch=='\n';
    check(lines<=14,"rows with the mouse help");
    const auto place=client.place();check(place&&place->x==1400&&place->scale_milli==750,"place");
    client.want_pointer(true);check(host.pointer==1,"asks for the mouse");
    HostOverlayClient plain({h_claim,h_submit,h_hide,h_recorded,h_hide});check(plain.open()&&!plain.graphics(),"text host");
    plain.update(p,true,true,40,&picture,1);
    check(host.texts==1&&host.pictures==2&&host.text.find("Mouse:")==std::string::npos&&!plain.place(),"falls back to text");
}
}
int main(){
    const auto stock=car();
    const auto own=stock_setup(stock);
    check(valid_stock(stock)&&own.gears==3&&near(own.ratio[0],2.76f)&&near(own.ratio[2],1.f)&&near(own.final_drive,2.8681f),"car's own setup");
    check(same_as_stock(stock,own)&&setup_fits(stock,own),"own setup is stock");

    // The game multiplies each entry by the car's own final gear, so the
    // product must come out as the chosen ratio times the chosen final gear.
    auto u=own;u.ratio={3.2f,2.f,1.2f};u.final_drive=3.5f;
    std::array<float,16> list{};
    check(build_ratios(stock,u,list),"build");
    for(int i=0;i<3;++i)check(near(list[1+i]*stock.final_drive,u.ratio[i]*u.final_drive),"effective ratio");
    check(near(list[0]*stock.final_drive,-2.8f*3.5f),"reverse takes the final gear");
    ManualFrame f{4,0,3,1,1,1,0,1,650,5250,list,false};
    check(valid_manual_frame(f),"the built list passes the gearbox checks");
    check(build_ratios(stock,own,list)&&near(list[1],2.76f)&&near(list[0],-2.8f),"own setup changes nothing");
    auto wrong=own;wrong.gears=2;
    check(!build_ratios(stock,wrong,list),"another gear count is not applied");
    auto crossed=own;crossed.ratio[1]=3.f;
    check(!valid_setup(crossed)&&!build_ratios(stock,crossed,list),"gears out of order are not applied");

    // Edits stay between the neighbours and within half to twice the car's own.
    auto e=adjust_gear(stock,own,0,gear_step);check(near(e.ratio[0],2.77f),"one step up");
    e=adjust_gear(stock,e,0,-gear_step);check(e.ratio[0]==stock.ratios[1],"stepping back restores the exact value");
    e=own;for(int i=0;i<1000;++i)e=adjust_gear(stock,e,1,gear_step);
    check(near(e.ratio[1],2.75f),"a gear stops short of the one below");
    e=own;for(int i=0;i<1000;++i)e=adjust_gear(stock,e,0,gear_step);
    check(near(e.ratio[0],5.52f),"at most twice");
    e=own;for(int i=0;i<1000;++i)e=adjust_gear(stock,e,2,-gear_step);
    check(near(e.ratio[2],0.5f),"at least half");
    e=own;for(int i=0;i<1000;++i)e=adjust_gear(stock,e,3,gear_step);
    check(near(e.final_drive,2.8681f*1.6f),"final gear upper limit");
    for(int i=0;i<1000;++i)e=adjust_gear(stock,e,3,-gear_step);
    check(near(e.final_drive,2.8681f*0.6f),"final gear lower limit");
    check(adjust_gear(stock,own,4,gear_step)==own&&adjust_gear(stock,own,-1,gear_step)==own,"no such row");
    e=own;e.ratio={5.f,4.f,3.f};
    check(reset_gear(stock,e,2).ratio[2]==1.f,"reset a gear");
    check(reset_gear(stock,e,0)==e,"a reset never puts gears out of order");

    GearBook book{{0x48ae8b3ad2bcf538ULL,u},{0x1234,own}};
    const auto text=write_gears(book);
    check(read_gears(text)==book,"saved setups round trip exactly");
    check(read_gears("motorsport-gears-v1\r\n")&&read_gears("motorsport-gears-v1\r\n")->empty(),"empty file");
    for(const char* bad:{"","x\n","motorsport-gears-v1\n0 3 2 1\n","motorsport-gears-v1\nab 3 1 2\n","motorsport-gears-v1\nab 3\n",
                         "motorsport-gears-v1\nab 3 2 1 trailing\n","motorsport-gears-v1\nab nan 2 1\n",
                         "motorsport-gears-v1\nab 3 2 1\nab 3 2 1\n","motorsport-gears-v1\nab -3 2 1\n"})
        check(!read_gears(bad),"damaged file refused");

    // The page: opens by its key, edits only when parked and on screen.
    GearMenu m;GearView v{};v.available=true;v.parked=true;v.model=7;v.stock=stock;
    check(!m.update(MenuKey::right,true,true,v)&&!m.panel().visible,"hidden page ignores keys");
    m.update(MenuKey::gears,true,false,v);check(m.panel().visible,"opens");
    check(!m.update(MenuKey::right,true,false,v),"no edit before the page is on screen");
    auto moving=v;moving.parked=false;
    check(!m.update(MenuKey::right,true,true,moving),"no edit while moving");
    m.update(MenuKey::next,true,true,v);check(m.panel().selected==1,"next row");
    auto c=m.update(MenuKey::right,true,true,v);
    check(c&&c->model==7&&c->setup&&near(c->setup->ratio[1],1.57f)&&near(c->setup->ratio[0],2.76f),"edit the picked gear");
    v.setup=c->setup;
    c=m.update(MenuKey::left,true,true,v);
    check(c&&!c->setup,"back at the car's own values the setup is dropped");
    c=m.update(MenuKey::reset_all,true,true,v);check(c&&!c->setup,"reset all");
    v.setup.reset();check(!m.update(MenuKey::reset_all,true,true,v),"nothing to reset");
    m.update(MenuKey::previous,true,true,v);m.update(MenuKey::previous,true,true,v);
    check(m.panel().selected==3,"wraps to the final gear");
    c=m.update(MenuKey::right,true,true,v);check(c&&near(c->setup->final_drive,2.878f),"edit the final gear");
    const auto shown=m.panel().revision;
    m.update(MenuKey::back,true,true,v);check(!m.panel().visible&&m.panel().revision!=shown&&m.panel().revision>=gear_revisions,"closes with its own revisions");
    m.update(MenuKey::gears,true,true,v);m.update(MenuKey::none,false,true,v);check(!m.panel().visible,"focus loss closes");

    // Every row meets the host's limits, however long the gearbox.
    GearStock many{11,1,4.656f,{}};
    many.ratios[0]=-3.5f;for(int i=1;i<11;++i)many.ratios[i]=5.f-0.4f*static_cast<float>(i);
    check(valid_stock(many),"ten forward gears");
    MenuPanel p{};p.gears.visible=true;
    p.gears.view={true,true,true,true,9,many,{},0.f,0.f};
    auto changed=stock_setup(many);changed=adjust_gear(many,changed,0,0.5f);
    for(int selected=0;selected<=10;++selected)for(int variant=0;variant<4;++variant){
        p.gears.selected=static_cast<unsigned>(selected);
        p.gears.view.setup=variant==0?std::optional<GearSetup>{}:variant==3?std::optional<GearSetup>(own):changed;
        p.gears.view.parked=variant!=2;p.gears.view.file_ok=variant!=1;
        const auto wire=encode_host_panel(p);size_t start=0,rows=0,picked=0;
        for(size_t end=0;end<=wire.size();++end)if(end==wire.size()||wire[end]=='\n'){
            check(end>start+1&&end-start<=61,"wire row length");
            picked+=wire[start]=='S';++rows;start=end+1;
        }
        check(rows<=14&&wire.size()<=2048&&picked==1,"wire limits and one picked row");
    }
    p.gears.view.available=false;
    check(encode_host_panel(p).find("you are driving")!=std::string::npos,"not in a car");
    graph_checks();
    std::cout<<"Gear tests passed: effective ratios, order and limits, saved setups, settings page, graph, mouse dragging and wire rows.\n";
}
