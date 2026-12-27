// The shop's catalog, screens and drawing list, without the game. With
// --stills <atlas file> <folder> it writes each screen as a list of quads for
// tools/render_screens.py.
#include "shop_sample.hpp"
#include "shop_sprites.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace motorsport;
using namespace motorsport::shopui;
using namespace shopsample;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
// Goes to a section by name, as the keys would.
Screen at_section(const Catalog& c,Tab tab,const char* title,bool open=true) {
    Screen s{};s.tab=tab;
    const auto list=c.of(tab);
    for(size_t i=0;i<list.size();++i)if(c.sections[list[i]].title==title){
        s.rows[size_t(tab)]=int(i);
        if(open)require(!step(s,Action::select,c),"opening a section does nothing else");
        return s;
    }
    require(false,title);return s;
}
const Section& find(const Catalog& c,Tab tab,const char* title) {
    for(const auto& s:c.sections)if(s.tab==tab&&s.title==title)return s;
    require(false,title);std::abort();
}

void catalog_tree() {
    std::set<std::tuple<uint32_t,int,int>> seen;
    for(const auto& p:places)
        for(const int kind:{0,1})if(p.who==For::both||int(p.who)==kind)
            require(seen.insert({p.slot,int(p.split),kind}).second,"a slot has one place on a car and one on a bike, but the curated liveries' four");
    require(std::is_sorted(ui::sheet_cells.begin(),ui::sheet_cells.end(),[](const auto& a,const auto& b){return a.name<b.name;}),"the picture's list is sorted");
    for(const auto& s:our_sections)require(ui::find_cell(s.icon)&&ui::find_cell(std::string(s.icon)+"+"),"every section has its icon");
    for(const auto& i:setup_info)require(ui::find_cell(i.icon),"every setting group has its icon");
    const auto c=make_catalog(sample());
    require(!c.of(Tab::performance).empty()&&c.of(Tab::interior).empty(),"a tab holds what the car has");
    require(std::find(c.tabs.begin(),c.tabs.end(),Tab::interior)==c.tabs.end(),"an empty tab is not shown");
    // Every part of the mod is sold in one section and no more.
    std::set<size_t> parts;size_t count=0;
    for(const auto& s:c.sections)for(const auto& i:s.items)if(i.kind==Item::Kind::part){parts.insert(i.part);++count;}
    require(parts.size()==motorsport::catalog.size()&&count==parts.size(),"all 62 parts, once each");
    const auto& wheels=find(c,Tab::wheels,"Rim Style");
    require(wheels.items.size()==1&&wheels.groups.size()==5,"many rims are grouped by their first word");
    const auto& wings=find(c,Tab::bodywork,"Spoiler").groups[0];
    require(wings.items.size()==5&&wings.items[0].kind==Item::Kind::own_look&&wings.items[1].name=="Aggressive Ducktail"&&wings.items[1].have==Have::came_with,
            "only what is sold, cheapest first, after the car's own");
    require(find(c,Tab::bodywork,"Hood").groups[0].items[1].name=="Style 1","a part without a name is numbered");
    auto bike=sample();bike.bike=true;
    const auto b=make_catalog(bike);
    require(b.of(Tab::performance).empty()&&b.of(Tab::setup).empty()&&!b.of(Tab::wheels).empty(),"a motorcycle gets the title's parts only");
    auto away=sample();away.setup_only=true;
    require(make_catalog(away).tabs==std::vector<Tab>{Tab::setup},"away from a shop there is only Setup");
}
const Group& group(const Section& s,const char* title) {
    for(const auto& g:s.groups)if(g.title==title)return g;
    require(false,title);std::abort();
}
void colours() {
    auto v=sample();auto c=make_catalog(v);
    const auto& paint=find(c,Tab::cosmetics,"Respray");
    require(paint.items.size()==1&&paint.items[0].kind==Item::Kind::own_look&&paint.items[0].name=="Stock Color","the car's own colour on the page itself");
    require(paint.groups.size()==14&&paint.groups[0].title=="Paint Type"&&paint.groups[1].title=="Recommended"&&paint.groups[2].title=="Black"&&
            paint.groups.back().title=="Beige","the paint types, then the families in the title's order");
    require(group(paint,"Paint Type").items.size()==11&&group(paint,"Paint Type").items[1].name=="Gloss","a paint type without a name is not listed");
    const auto& red=group(paint,"Red");
    require(red.show==Show::swatches&&red.items.size()==22&&red.items[0].price==400&&red.items[0].kind==Item::Kind::look,"a colour with its paint type, as the title prices them");
    require(red.items[0].extra_item==0x600&&red.items[0].extra_price==300&&red.items[0].name.ends_with(", Gloss")&&paint.types==10&&paint.type==0,"gloss until another is picked");
    const auto light=[](uint32_t at){return (at&0xff)*3+(at>>8&0xff)*6+(at>>16&0xff);};
    require(std::is_sorted(red.items.begin(),red.items.end(),[&](const Item& a,const Item& b){return light(a.colour)<light(b.colour);}),"from dark to light");
    // The car does not keep a colour itself, only the parts it fits.
    const uint32_t wanted=red.items[4].item;
    const auto have=[&](uint32_t item){
        const auto made=make_catalog(v);
        for(const auto& g:find(made,Tab::cosmetics,"Respray").groups)for(const auto& i:g.items)if(i.item==item&&i.kind==Item::Kind::look)return i.have;
        return Have::none;};
    v.on_car={wanted+0x1000,wanted+0x2000};
    require(have(wanted)==Have::none,"two of its three paints are another colour");
    v.on_car.insert(wanted+0x3000);
    require(have(wanted)==Have::came_with,"all of them: the car came in it");
    v.garage.car.looks[colour_slot]={wanted+1,0};v.garage.car.paid.push_back({item_key(wanted+1),100});
    require(have(wanted+1)==Have::fitted&&have(wanted)==Have::none,"one bought is known by what was bought");
    v.garage.car.looks.clear();
    require(have(wanted+1)==Have::owned,"and stays bought when it is off");
    v.garage.fitted_items[livery_slot]=0x901;
    require(!group(find(make_catalog(v),Tab::cosmetics,"Respray"),"Red").items[0].help.empty(),"a livery that a colour takes off is told of");
    // What one kind of shop sells.
    auto parts=*v.parts;
    for(auto& p:parts)p.sellers=p.slot==colour_slot?1ull<<16:p.item==0x101?1ull<<10:0;
    v.parts=std::make_shared<const std::vector<shop::Part>>(parts);
    v.kind=10;
    const auto tuner=make_catalog(v);
    require(find(tuner,Tab::bodywork,"Spoiler").groups[0].items.size()==2,"a tuner sells its one spoiler");
    require(std::none_of(tuner.sections.begin(),tuner.sections.end(),[](const Section& s){return s.title=="Hood";}),"and no hood");
    require(group(find(tuner,Tab::cosmetics,"Respray"),"Red").items.size()==22,"the common list is sold there too");
}
// The title's rules at the brightnesses where they can be worked by hand.
void blending() {
    using namespace swatches;
    const uint32_t tint=0xff2060c0;
    const auto red=[](uint32_t c){return int(c&0xff);};
    const auto near=[](uint32_t a,uint32_t b,int off){for(int i=0;i<3;++i)if(std::abs(int(a>>(8*i)&0xff)-int(b>>(8*i)&0xff))>off)return false;return true;};
    for(const Blend how:{Blend::overlay,Blend::hard,Blend::soft})require(near(blended(tint,0,{1,how,1.f,0.f},0.5f),tint,1),"a middle grey leaves the colour");
    require(blended(tint,0,{1,Blend::soft,0.f,0.f},1.f)==tint,"no strength leaves it too");
    require(blended(0xff000000,0,{1,Blend::overlay,1.f,0.f},1.f)==0xff000000&&blended(0xffffffff,0,{1,Blend::overlay,1.f,0.f},0.f)==0xffffffff,"overlay keeps black and white");
    // Red 192 is 0.52712 of full light: squared 0.27785, which is 144; its root 0.72603, which is 221.
    require(std::abs(red(blended(tint,0,{1,Blend::soft,1.f,0.f},0.f))-144)<=1&&std::abs(red(blended(tint,0,{1,Blend::soft,1.f,0.f},1.f))-221)<=1,"soft goes from the square to the root");
    require(blended(tint,0xff0000ff,{1,Blend::second,1.f,0.f},1.f)==0xff0000ff&&(blended(tint,0xff0000ff,{1,Blend::second,1.f,0.f},0.f)&0xffffff)==0,"a flip turns to its second colour");
    // At no brightness a film shows only the darkened colour: 1 - 0.52712 of it.
    require(std::abs(red(blended(tint,0,{1,Blend::film,1.f,1.5f},0.f))-137)<=1,"a film starts from the colour");
    const auto turned=[&](float t){return blended(tint,0,{1,Blend::film,1.f,1.5f},t);};
    require(!near(turned(0.6f),turned(0.9f),20),"and turns with the light");

    const auto list=read_pictures("motorsport-finishes-v1\n00000000000000ff 3 0.10000 0.50000 0.90000\n");
    require(list&&list->at(0xff).first==3&&list->at(0xff).cuts.size()==3,"the list of layers");
    require(!read_pictures("motorsport-finishes-v1\nff 3 0.5\n")&&!read_pictures("motorsport-finishes-v1\nff 3 0.5 0.4\n")&&!read_pictures("motorsport-finishes-v1\nff 79 0.1 0.2 0.3\n")&&
            !read_pictures("other\n"),"a wrong one is refused");
    const ui::Atlas none{};ui::Canvas canvas(none);
    const Finish finish{0xff,Blend::soft,1.f,0.f};
    canvas.swatch({0.f,0.f,56.f,56.f},tint,0,&finish,&*list);
    require(canvas.quads().size()==3&&canvas.quads()[0].sheet==ui::Sheet::ours&&canvas.quads()[2].sheet==ui::Sheet::finishes,"a ground and two layers");
    require(std::abs(canvas.quads()[1].u0*sheet_w-192.5f)<0.01f&&canvas.quads()[1].v1*sheet_h<64.f,"the fourth small cell");
    ui::Canvas band(none);band.swatch({0.f,0.f,511.f,150.f},tint,0,&finish,&*list);
    require(std::abs(band.quads()[1].u0*sheet_w-768.5f)<0.01f&&std::abs(band.quads()[1].v0*sheet_h-192.5f)<0.01f,"and the fourth wide one");
    ui::Canvas plain(none);plain.swatch({0.f,0.f,56.f,56.f},tint,0,&finish,nullptr);
    require(plain.quads().size()==1&&plain.quads()[0].colour==ui::Colour{0xc0,0x60,0x20,0xff},"no picture, a plain square");
}
void finishes() {
    auto v=sample();
    const auto shown=[&](const char* title,size_t row){return group(find(make_catalog(v),Tab::cosmetics,"Respray"),title).items[row];};
    require(shown("Paint Type",1).name=="Gloss"&&shown("Paint Type",1).colour==0xff808080,"finishes on a grey while the car's colour is not known");
    require(shown("Red",0).finish&&shown("Red",0).finish->picture==0x100,"colours in gloss while its finish is not");
    const auto red=shown("Red",3);
    v.garage.car.looks[colour_slot]={red.item,0};v.garage.car.looks[finish_slot]={0x609,0};
    require(shown("Paint Type",4).colour==red.colour&&shown("Paint Type",4).finish->picture==0x103,"each finish on the car's colour");
    require(shown("Blue",0).finish->picture==0x109&&shown("Blue",0).colour!=red.colour,"each colour in the car's finish");
    require(group(find(make_catalog(v),Tab::cosmetics,"Respray"),"Paint Type").show==Show::swatches,"finishes are swatches too");
    // Full and accent layouts are with the rims' colours, told apart where the title does not.
    auto parts=*v.parts;
    const auto add=[&parts](uint32_t slot,uint32_t item,const char* name){shop::Part p{};p.slot=slot;p.item=item;p.name=name;p.price=75;p.sold=true;p.sellers=1ull<<11;p.children={item+1};parts.push_back(p);};
    add(0x9377c44b,0xb01,"Color fill");add(0x9377c44b,0xb03,"Color fill");add(0x9377c44b,0xb05,"Color fill with accent");add(0xe3bfb1ac,0xb07,"London");
    v.parts=std::make_shared<const std::vector<shop::Part>>(parts);
    const auto rims_page=find(make_catalog(v),Tab::wheels,"Rim Colors");
    require(rims_page.items.size()==1&&rims_page.groups[0].title=="Layout"&&rims_page.groups[0].items.size()==4,"layouts beside the rims' colours");
    require(rims_page.groups[0].items[1].name=="Color fill"&&rims_page.groups[0].items[2].name=="Color fill 2"&&!rims_page.groups[0].items[3].help.empty(),"full, full again, and accents");
}
// Q and E pick the paint type; a colour is bought in it, both at once.
// Where the title puts the long side of a sprite it is sent, in pixels of a
// screen 1080 high: it turns it counter-clockwise in units of 0 to 1, then
// stretches those to the screen (measured from the gear graph in game).
void slanted_lines() {
    for(const float wide:{16.f/9.f,4.f/3.f,21.f/9.f}){
        const float screen=1080.f*wide;
        for(const auto& [dx,dy]:{std::pair{76.f,-229.f},std::pair{48.f,-88.f},std::pair{100.f,40.f},std::pair{200.f,0.f},std::pair{-30.f,0.f}}){
            const float length=std::hypot(dx,dy),thick=3.f;
            const auto s=ui::turned(ui::Sprite{1,1,0.f,0.f,length/screen,thick/1080.f,std::atan2(dy,dx),{},0,0,1,1},length,thick,std::atan2(dy,dx),wide);
            const float across=s.w*std::cos(s.turn)*screen,down=-s.w*std::sin(s.turn)*1080.f;
            require(std::abs(across-dx)<0.01f&&std::abs(down-dy)<0.01f,"a line ends where it was drawn to");
            // Turning keeps the area in the title's units, so this is the thickness.
            require(std::abs(s.w*screen*s.h*1080.f/length-thick)<0.01f,"and is as thick");
        }
    }
}
void paint_types() {
    auto v=sample();auto c=make_catalog(v);
    auto s=at_section(c,Tab::cosmetics,"Respray");
    const auto again=[&]{v.paint_type=s.type;c=make_catalog(v);settle(s,c);};
    require(!step(s,Action::tab_left,c)&&s.type[0]==9,"Q goes round to the last type");
    again();
    require(find(c,Tab::cosmetics,"Respray").type_name=="Chrome"&&s.page==Page::section,"Chrome, on the same page");
    for(int i=0;i<3;++i)step(s,Action::down,c);
    step(s,Action::select,c);
    require(s.page==Page::group&&highlighted(s,c)->name.ends_with(", Chrome")&&highlighted(s,c)->price==10000&&highlighted(s,c)->finish->picture==0x109,"colours in it, shown and priced");
    step(s,Action::tab_right,c);again();
    require(highlighted(s,c)->name.ends_with(", Gloss")&&highlighted(s,c)->price==400,"E goes on");
    require(!step(s,Action::select,c)&&s.confirm,"asked");
    const auto made=step(s,Action::select,c);
    const auto& both=std::get<LookChange>(*made);
    require(both.slot==colour_slot&&both.price==400&&both.with_slot==finish_slot&&both.with_item==0x600&&both.with_price==300,"the colour and its type");
    // The car's own colour is not offered again until a type is picked.
    const uint32_t wanted=both.item;
    auto w=sample();w.on_car={wanted+0x1000,wanted+0x2000,wanted+0x3000};
    const auto shown=[&]{const auto made=make_catalog(w);for(const auto& g:find(made,Tab::cosmetics,"Respray").groups)for(const auto& i:g.items)
        if(g.title!="Paint Type"&&(i.item==wanted||i.item==0x604))return i;return Item{};};
    require(shown().have==Have::came_with&&!shown().extra_item,"the car's own, as it is");
    w.paint_type={4,-1};
    const auto only=shown();
    require(only.item==0x604&&only.slot==finish_slot&&only.price==725&&only.name.ends_with(", Solid Metallic"),"picking a type sells just the type");
}
void repairing() {
    auto v=sample();
    const auto fix=[&]{const auto c=make_catalog(v);return find(c,Tab::service,"Repair");};
    require(fix().action->blocked=="Not damaged","nothing to repair");
    v.garage.body_hurt=true;v.repair=345;
    require(fix().action->price==345&&fix().action->blocked.empty(),"the title's price");
    v.repair=0;require(fix().action->blocked.empty()&&fix().summary=="Free","a scratch is mended for nothing");
    v.garage.body_hurt=false;v.repair=250;v.worn=2;
    require(fix().action->blocked.empty()&&fix().help.find("2 worn parts")!=std::string::npos,"worn parts alone are a repair");
}
// A part of the title's that a car shop's common list sells.
shop::Part sold(uint32_t slot,uint32_t item,const char* name,int price,uint32_t category=0) {
    shop::Part p{};p.slot=slot;p.item=item;p.key=item+0x70000;p.name=name;p.price=price;p.sold=true;p.sellers=1ull<<11;p.category=category;return p;
}
void add_parts(ShopView& v,std::initializer_list<shop::Part> more) {
    auto parts=v.parts?*v.parts:std::vector<shop::Part>{};
    parts.insert(parts.end(),more);
    v.parts=std::make_shared<const std::vector<shop::Part>>(std::move(parts));
}
const Item* named(const Section& s,const char* name) {
    for(const auto& i:s.items)if(i.name==name)return &i;
    for(const auto& g:s.groups)for(const auto& i:g.items)if(i.name==name)return &i;
    return nullptr;
}
bool has_section(const Catalog& c,const char* title) {
    return std::any_of(c.sections.begin(),c.sections.end(),[title](const Section& s){return s.title==title;});
}
// Only what a mod shop sells and the title would list; what is locked says so.
void listing() {
    auto v=sample();
    auto unsold=sold(spoiler,0x801,"Nobody Sells",100);unsold.sellers=0;
    auto sprayed=sold(spoiler,0x802,"Spray Only",100);sprayed.sellers=1ull<<38;
    auto hidden=sold(spoiler,0x803,"Hidden",100);hidden.shown=false;
    auto locked=sold(spoiler,0x804,"Locked Wing",100);locked.locked=true;locked.key=0x014a16f1;
    add_parts(v,{unsold,sprayed,hidden,locked});
    auto c=make_catalog(v);
    const auto& wings=find(c,Tab::bodywork,"Spoiler");
    require(!named(wings,"Nobody Sells")&&!named(wings,"Spray Only")&&!named(wings,"Hidden"),"unsold, spray-only and hidden parts are not listed");
    require(named(wings,"Locked Wing")&&named(wings,"Locked Wing")->blocked=="Locked: win races or stunts","a locked part shows, locked");
    auto extras=std::make_shared<shop::Extras>();extras->goal_texts[shop::goal_of(0x014a16f1)]="Win every ~b~race~s~";
    v.extras=extras;c=make_catalog(v);
    require(named(find(c,Tab::bodywork,"Spoiler"),"Locked Wing")->blocked=="Locked: Win every race","and names its goal");
    v.garage.car.paid.push_back({item_key(0x803),100});
    require(named(find(make_catalog(v),Tab::bodywork,"Spoiler"),"Hidden"),"what was bought stays, hidden or not");
}
// The title's sections and groups.
void sections() {
    auto v=sample();
    add_parts(v,{sold(livery_slot,0x910,"Bespoke One",900,0xb20a72b0),sold(livery_slot,0x911,"Red Gloss",900,0x34d2f3fc),
        sold(livery_slot,0x912,"Blue Color",900,0xd2eab0ed),sold(livery_slot,0x913,"Green Color",900,0x033ff937),
        sold(livery_slot,0x914,"Camo Wrap",900,0xe9fa1b9e),sold(livery_slot,0x915,"Bad One",900,0xd1418c5a),
        sold(0xa239ac32,0x922,"Beach Plate",100,0x35950d56),sold(rims,0x920,"Zed Alloy",500,0x06e8c766),sold(rims,0x921,"Zed Mag",500,0x724930e0),sold(0xd3933991,0x930,"",570)});
    const auto c=make_catalog(v);
    const auto& jobs=find(c,Tab::cosmetics,"Paint Jobs");
    require(jobs.groups.size()==2&&jobs.groups[0].title=="Color"&&jobs.groups[0].items.size()==2&&jobs.groups[1].title=="Gloss","paint jobs by finish, the two colours as one");
    require(named(find(c,Tab::cosmetics,"Curated Wraps"),"Camo Wrap")&&named(find(c,Tab::cosmetics,"Willie's Creations"),"Bad One"),"wraps and Willie's on their own");
    const auto& curated=find(c,Tab::cosmetics,"Curated Liveries");
    require(named(curated,"Bespoke One")&&!named(curated,"Camo Wrap")&&!named(curated,"Red Gloss"),"and only the rest under Curated");
    const auto& wheels=find(c,Tab::wheels,"Rim Style");
    require(wheels.groups.size()==3&&wheels.groups[0].title=="Alloy"&&wheels.groups[1].title=="Mag"&&wheels.groups[2].title=="Others","the title's rim groups, in its order");
    require(!group(find(c,Tab::bodywork,"Snorkel"),"Body").items.empty(),"the snorkel's body has its place");
    require(group(find(c,Tab::cosmetics,"Plate Style"),"Wildlife").items.size()==1,"plates by the title's kinds");
    require(std::none_of(c.sections.begin(),c.sections.end(),[](const Section& s){return s.title=="Roof"&&std::any_of(s.groups.begin(),s.groups.end(),[](const Group& g){return g.title=="Color";});}),"no roof colour page");
}
void matching() {
    auto v=sample();
    auto body=sold(gtauto::first_paint,0xb40,"",0);body.raw=0xff112233u;
    auto same=sold(0xe3bfb1ac,0xb41,"London",75,0xd2c5ee5a);same.raw=0xff112233u;same.coloured=true;
    auto other=sold(0xe3bfb1ac,0xb42,"Denim",75,0xd2c5ee5a);other.raw=0xff445566u;other.coloured=true;
    add_parts(v,{body,same,other});
    require(!named(find(make_catalog(v),Tab::wheels,"Rim Colors"),"Match Body Color"),"not while the body's colour is unknown");
    v.garage.fitted_items[gtauto::first_paint]=0xb40;
    const auto c=make_catalog(v);
    const auto* match=named(find(c,Tab::wheels,"Rim Colors"),"Match Body Color");
    require(match&&match->item==0xb41&&match->price==75,"the rim colour of the body's own value");
}
std::shared_ptr<shop::Extras> extras_with_rows() {
    auto e=std::make_shared<shop::Extras>();
    for(const auto& [slot,key]:shop::stock_rows)e->stock[slot]={150,{}};
    e->none={50,{}};e->finish={185,{}};
    for(const auto& r:shop::restores)e->restores[r.slot]=200;
    return e;
}
// Back to stock is paid for, as the title's row is.
void stock_prices() {
    auto v=sample();v.extras=extras_with_rows();
    v.garage.car.looks[spoiler]={0x101,0x103};v.garage.fitted_items[spoiler]=0x101;
    auto c=make_catalog(v);
    auto s=at_section(c,Tab::bodywork,"Spoiler");step(s,Action::select,c);
    require(highlighted(s,c)->have==Have::fitted&&highlighted(s,c)->back==150,"a fitted look knows what taking it off costs");
    require(!step(s,Action::remove,c)&&s.confirm&&s.removing&&asked_about(s,c)->price==150,"and X asks first");
    const auto off=step(s,Action::select,c);
    require(off&&std::get<LookChange>(*off).item==0&&std::get<LookChange>(*off).price==150&&!s.confirm&&!s.removing,"then takes it off at that price");
    for(int i=0;i<12&&highlighted(s,c)->kind!=Item::Kind::own_look;++i)step(s,Action::up,c);
    require(highlighted(s,c)->price==150,"the Stock row has the same price");
    v.garage.balance.cash=10;c=make_catalog(v);
    for(int i=0;i<12&&highlighted(s,c)->have!=Have::fitted;++i)step(s,Action::down,c);
    require(!step(s,Action::remove,c)&&!s.confirm,"not without the money");
    require(make_catalog(v).sections.size()&&find(make_catalog(v),Tab::service,"Put It Back").action->price==150,"putting all back costs each slot's row");
}
void discounting() {
    auto v=sample();
    auto part=sold(spoiler,0x805,"Cheap Wing",1000);part.rules={0x2071fce8};
    add_parts(v,{part});
    auto e=extras_with_rows();e->discounts[0x2071fce8]=0.9f;v.extras=e;
    const auto price=[&]{const auto c=make_catalog(v);return named(find(c,Tab::bodywork,"Spoiler"),"Cheap Wing")->price;};
    require(price()==1000,"no discount the title does not give");
    v.discounts={0x2071fce8};
    require(price()==900,"a tenth off when it does");
}
void restoring() {
    auto v=sample();v.extras=extras_with_rows();
    auto fix=sold(0xfde34ad2,0x940,"Restore Bodywork",200);fix.key=0x7521f812;fix.sellers=0;
    auto hood_fix=sold(0xc4b2fb37,0x941,"Restore Hood",50);hood_fix.key=0x2d2b039b;hood_fix.sellers=0;
    add_parts(v,{fix,hood_fix});
    require(!has_section(make_catalog(v),"Restore"),"nothing worn, nothing to restore");
    v.worn_slots={0xfde34ad2,0xc4b2fb37};
    const auto c=make_catalog(v);
    const auto& list=find(c,Tab::bodywork,"Restore");
    require(list.items.size()==2&&list.items[0].kind==Item::Kind::restore&&list.items[0].item==0x940&&list.items[0].price==200,"each worn thing has its restore");
    const auto* wing=named(find(c,Tab::bodywork,"Spoiler"),"Aggressive Top Mounted Wing");
    require(wing&&wing->restore==200&&wing->restore_item==0x940&&!wing->note.empty(),"a worn body is restored with anything bought for it");
    require(!named(find(c,Tab::wheels,"Rim Style"),"Stock")->restore,"and other tabs are not");
    auto s=at_section(c,Tab::bodywork,"Restore");
    step(s,Action::select,c);const auto made=step(s,Action::select,c);
    require(made&&std::get<RestoreChange>(*made).item==0x940&&std::get<RestoreChange>(*made).price==200,"and alone");
    s=at_section(c,Tab::bodywork,"Spoiler");step(s,Action::select,c);
    while(highlighted(s,c)->name!="Aggressive Top Mounted Wing")step(s,Action::down,c);
    require(!step(s,Action::select,c)&&s.confirm,"asked");
    const auto both=step(s,Action::select,c);
    require(both&&std::get<LookChange>(*both).price==1410&&std::get<LookChange>(*both).restore==200&&std::get<LookChange>(*both).restore_item==0x940,"both at once");
    v.garage.balance={300,1500};
    require(!status_of(*named(find(make_catalog(v),Tab::bodywork,"Spoiler"),"Aggressive Top Mounted Wing"),v).can==false,"1,410 from the bank and 200 in cash");
    v.garage.balance={100,1500};
    require(status_of(*named(find(make_catalog(v),Tab::bodywork,"Spoiler"),"Aggressive Top Mounted Wing"),v).text=="Not enough cash","the restore is paid too");
}
// What a shop will not do.
void rules() {
    auto v=sample();v.kind=10;v.repair=300;v.garage.body_hurt=true;
    auto c=make_catalog(v);
    require(named(find(c,Tab::bodywork,"Spoiler"),"ASP Spoiler")->blocked=="Repair the car first","a shop mends the car before it changes it");
    require(find(c,Tab::service,"Repair").action->blocked.empty(),"the repair itself is on sale");
    v.repair=0;require(named(find(make_catalog(v),Tab::bodywork,"Spoiler"),"ASP Spoiler")->blocked.empty(),"a scratch does not stop it");
    v.refused="No service while wanted";
    require(make_catalog(v).tabs==std::vector<Tab>{Tab::setup},"a shop that will not have the car leaves only Setup");
    v.refused.clear();v.tried={0x101,{0xa0e3ab7f},{0x1b5879f1}};
    c=make_catalog(v);
    require(named(find(c,Tab::bodywork,"Spoiler"),"ASP Spoiler")->note=="Installing this will remove Side Skirts. Comes with Spoiler Material","what the part being looked at moves is said");
}
void removals() {
    auto v=sample();v.extras=extras_with_rows();
    auto unique=sold(livery_slot,0x950,"One Off",0);unique.sellers=0;
    add_parts(v,{unique});
    auto c=make_catalog(v);
    require(find(c,Tab::service,"Remove Livery & Stickers").action->blocked=="Nothing on the car","nothing to take off");
    v.garage.fitted_items[livery_slot]=0x950;
    c=make_catalog(v);
    const auto& off=*find(c,Tab::service,"Remove Livery & Stickers").action;
    require(off.blocked.empty()&&off.price==50&&off.strip==std::vector<uint32_t>{0x950}&&!off.note.empty(),"a livery can come off, and a unique one is warned of");
    require(!named(find(c,Tab::cosmetics,"Curated Liveries"),"Street Racer")->note.empty(),"as is replacing it");
    require(!has_section(c,"Restore Paint Job"),"no spray on this car");
    auto spray=sold(colour_slot,0x960,"Red",200,0x3ad345a6);spray.sellers=1ull<<38;spray.coloured=true;spray.children={0x961,0x962};
    add_parts(v,{spray});v.on_car={0x961,0x962};
    c=make_catalog(v);
    const auto& paint=*find(c,Tab::service,"Restore Paint Job").action;
    require(paint.price==185&&paint.strip.size()==2,"sprayed paint comes off at the finish's price");
    auto s=at_section(c,Tab::service,"Restore Paint Job",false);
    step(s,Action::select,c);const auto made=step(s,Action::select,c);
    require(made&&std::get<StripChange>(*made).items.size()==2&&std::get<StripChange>(*made).price==185,"as one change");
}
void states() {
    auto v=sample();
    const auto item=[&](const char* id){return detail::part_item(*find_part(id),v);};
    require(status_of(item("ecu-sports"),v).text=="Fitted"&&!status_of(item("ecu-sports"),v).can,"fitted");
    require(status_of(item("na-stage-1"),v).text=="Owned"&&status_of(item("na-stage-1"),v).can&&item("na-stage-1").price==0,"an owned part is free");
    require(item("aero-wing").price==2000,"a share of the car's price");
    require(status_of(item("turbo-ultra"),v).text=="Not enough BuckMe funds","1,000 and more is paid from the bank");
    require(status_of(item("turbo-high"),v).can,"20,000 from the bank");
    v.garage.balance.cash=200;
    require(status_of(item("air-sports"),v).text=="Not enough cash","less is paid from cash, whatever the bank holds");
    require(status_of(item("centre-diff"),v).text=="Four wheel drive cars only","four wheel drive");
    v.garage.four_wheel=true;require(status_of(item("centre-diff"),v).can,"and on such a car it is sold");
    v.garage.parked=false;require(status_of(item("turbo-high"),v).text=="Park to change","nothing on a moving car");
    v.garage.parked=true;v.busy=true;require(!status_of(item("turbo-high"),v).can,"nor while the title is changing it");
    require(!money::shop_payment({5000,500},1200)&&money::shop_payment({5000,1200},1200)->bank==1200&&money::shop_payment({999,0},999)->cash==999,
            "never from both");
}
void buying() {
    auto v=sample();auto c=make_catalog(v);
    auto s=at_section(c,Tab::performance,"Turbo");
    require(s.page==Page::section&&highlighted(s,c)->name=="Supercharger","a list opens on what is fitted");
    for(int i=0;i<3;++i)step(s,Action::up,c);
    require(highlighted(s,c)->name=="High RPM Range Turbo Kit","three up");
    require(!step(s,Action::select,c)&&s.confirm,"a price is asked about first");
    require(!step(s,Action::right,c)&&highlighted(s,c)->name=="High RPM Range Turbo Kit","the list stays put meanwhile");
    step(s,Action::down,c);require(s.refuse&&!step(s,Action::select,c)&&!s.confirm,"picking no");
    step(s,Action::select,c);require(!s.refuse,"asked again, yes is picked first");
    require(!step(s,Action::back,c)&&!s.confirm,"no is no");
    step(s,Action::select,c);
    const auto buy=step(s,Action::select,c);
    require(buy&&std::get<GarageChange>(*buy).kind==GarageChange::Kind::part&&std::get<GarageChange>(*buy).value==int(*find_part("turbo-high")),"yes buys it");
    require(!s.confirm,"and closes the question");
    step(s,Action::down,c);step(s,Action::down,c);
    require(!step(s,Action::select,c)&&!s.confirm,"what cannot be paid is not asked about");
    step(s,Action::down,c);
    const auto off=step(s,Action::remove,c);
    require(off&&std::get<GarageChange>(*off).value==int(*find_part("supercharger")),"X takes the fitted part off");
    s=at_section(c,Tab::performance,"Engine");
    step(s,Action::down,c);
    while(highlighted(s,c)->name!="NA Engine Tuning Stage 1")step(s,Action::down,c);
    require(step(s,Action::select,c).has_value(),"an owned part goes on without a question");
    // A question dies with what it was about.
    s=at_section(c,Tab::performance,"Turbo");step(s,Action::up,c);step(s,Action::up,c);step(s,Action::up,c);step(s,Action::select,c);
    v.garage.balance.bank=0;c=make_catalog(v);settle(s,c);
    require(!s.confirm,"the money went while asking");
}
void looks() {
    const auto c=make_catalog(sample());
    auto s=at_section(c,Tab::wheels,"Rim Style");
    step(s,Action::down,c);step(s,Action::select,c);
    require(s.page==Page::group&&highlighted(s,c)&&highlighted(s,c)->name.starts_with("Atomic"),"a group opens");
    require(!step(s,Action::back,c)&&s.page==Page::section&&s.section_row==1,"and back to its row");
    for(int i=0;i<4;++i)step(s,Action::down,c);
    step(s,Action::select,c);
    require(highlighted(s,c)->item==0x304&&highlighted(s,c)->have==Have::fitted,"the group with the fitted rim opens on it");
    const auto off=step(s,Action::remove,c);
    require(off&&std::get<LookChange>(*off).slot==rims&&std::get<LookChange>(*off).item==0,"X puts the car's own back");
    s=at_section(c,Tab::cosmetics,"Respray");for(int i=0;i<2;++i)step(s,Action::down,c);step(s,Action::select,c);
    require(s.page==Page::group&&s.group_row==0,"a family opens");
    step(s,Action::right,c);step(s,Action::down,c);
    require(s.group_row==9,"colours are walked across and down");
    step(s,Action::page_right,c);require(s.group_row==39,"and a page at a time, to the last one");
    s=at_section(c,Tab::bodywork,"Spoiler");step(s,Action::select,c);
    require(highlighted(s,c)->have==Have::came_with&&!step(s,Action::remove,c),"what the car came with stays");
}
void moving() {
    const auto c=make_catalog(sample());
    Screen s{};
    require(!step(s,Action::tab_right,c)&&s.tab==Tab::wheels,"the next tab");
    step(s,Action::tab_right,c);require(s.tab==Tab::setup,"over the empty one");
    for(int i=0;i<9;++i)step(s,Action::tab_right,c);
    require(s.tab==Tab::service,"the last tab is the end");
    const auto out=step(s,Action::back,c);
    require(out&&std::holds_alternative<CloseShop>(*out),"back on a tab leaves");
    require(!step(s,Action::select,c)&&!s.confirm,"nothing to repair");
    s=Screen{};step(s,Action::down,c);require(s.rows[size_t(Tab::performance)]==3,"tiles are walked down a row");
    step(s,Action::right,c);step(s,Action::up,c);require(s.rows[size_t(Tab::performance)]==1,"across and up");
    require(opens_setup(*highlighted(at_section(c,Tab::performance,"Transmission"),c))==SetupGroup::gears&&!opens_setup(*highlighted(at_section(c,Tab::performance,"Turbo"),c)),"which parts open settings");
    // From every page, back leads out.
    for(const auto tab:c.tabs)for(size_t i=0;i<c.of(tab).size();++i){
        Screen at{};at.tab=tab;at.rows[size_t(tab)]=int(i);
        step(at,Action::select,c);step(at,Action::down,c);step(at,Action::select,c);
        int steps=0;
        for(std::optional<Command> done;!(done&&std::holds_alternative<CloseShop>(*done));++steps){require(steps<6,"back always gets out");done=step(at,Action::back,c);}
    }
    // No key anywhere on an empty catalog.
    const Catalog none{};Screen e{};
    for(int a=0;a<=int(Action::camera);++a)step(e,Action(a),none);
    Repeat hold;
    require(hold.poll(Action::down,1000)==Action::down&&hold.poll(Action::down,1399)==Action::none&&hold.poll(Action::down,1400)==Action::down&&
        hold.poll(Action::down,1489)==Action::none&&hold.poll(Action::down,1490)==Action::down,"a held direction repeats");
    require(hold.poll(Action::select,1500)==Action::select&&hold.poll(Action::select,9000)==Action::none,"a button does not");
    hold.swallow(Action::back);require(hold.poll(Action::back,9001)==Action::none&&hold.poll(Action::none,9002)==Action::none&&hold.poll(Action::back,9003)==Action::back,"a swallowed key waits for its release");
}
void setting() {
    auto v=sample();const auto c=make_catalog(v);
    auto s=at_section(c,Tab::setup,"Suspension");
    require(s.page==Page::setup,"a group opens its settings");
    step(s,Action::down,c);
    auto change=step(s,Action::left,c);
    require(change&&std::get<SuspensionChange>(std::get<SetupChange>(*change)).setup.front.height==-15,"5 mm lower in front");
    step(s,Action::select,c);change=step(s,Action::right,c);
    require(change&&std::get<SuspensionChange>(std::get<SetupChange>(*change)).setup.rear.height==5,"A moves to the rear");
    step(s,Action::down,c);require(s.axle==1,"which is kept on the next row");
    const auto sheet=step(s,Action::page_right,c);
    require(sheet&&std::get<GarageChange>(*sheet).kind==GarageChange::Kind::sheet&&std::get<GarageChange>(*sheet).value==1,"the next sheet");
    require(!step(s,Action::page_left,c),"no sheet before A");
    v.setup.suspension.setup.lock=4;
    const auto all=setup_key(SetupGroup::suspension,v.setup,0,MenuKey::reset_all);
    require(all&&std::get<SuspensionChange>(*all).setup.lock==4&&std::get<SuspensionChange>(*all).setup.front.height==0,"resetting the struts leaves the steering");
    // Every cell of every group is the row of its own page that it says it is.
    for(int g=0;g<setup_groups;++g){
        if(SetupGroup(g)==SetupGroup::centre)continue;
        const auto page=setup_page(SetupGroup(g),v.setup,v.garage.car);
        require(page.ready&&page.locked.empty()&&!page.rows.empty(),setup_info[size_t(g)].title);
        for(const auto& row:page.rows)for(const auto& cell:row.cell){
            if(!cell.used||!cell.open)continue;
            require(setup_key(SetupGroup(g),v.setup,cell.row,MenuKey::left)||setup_key(SetupGroup(g),v.setup,cell.row,MenuKey::right),row.name.c_str());
        }
    }
    auto locked=at_section(c,Tab::setup,"Aerodynamics");
    require(!step(locked,Action::right,c)==false,"the front kit is on, so its downforce moves");
    v.garage.car.fitted&=~part_bit(*find_part("lsd"));
    const auto bare=make_catalog(v);
    s=at_section(bare,Tab::setup,"Differential");
    require(!step(s,Action::right,bare),"nothing to set without the part");
    step(s,Action::select,bare);
    require(s.tab==Tab::performance&&s.page==Page::section&&section_of(s,bare)->title=="Drivetrain","A goes to where it is sold");
}

// Letters all alike: 10 wide on a 20 pixel font with 14 pixel capitals.
ui::Atlas plain_atlas() {
    ui::Atlas a{};a.key=1;a.width=a.height=100.f;
    ui::Font f{};f.size=20.f;f.cap_top=3.f;f.cap=14.f;
    for(uint32_t c=32;c<127;++c)f.glyphs.push_back({c,0.f,0.f,10.f,20.f,0.f,10.f});
    f.glyphs.push_back({0x2026,0.f,0.f,10.f,20.f,0.f,10.f});
    a.fonts.push_back(f);return a;
}
std::string plain(const std::vector<uint32_t>& t){std::string s;for(const auto c:t)s+=c==0x2026?'~':char(c);return s;}
void text() {
    const auto atlas=plain_atlas();
    const auto set=ui::set_text(atlas,{ui::Face::heavy,14.f,0.f});
    require(set.font&&set.scale==1.f&&set.width(ui::letters("abcd"))==40.f,"a missing face is drawn plain; the capitals set the size");
    require(plain(ui::cut(set,ui::letters("abcdefgh"),80.f))=="abcdefgh"&&plain(ui::cut(set,ui::letters("abcd efgh"),60.f))=="abcd~","cut with dots, no space before them");
    const auto lines=ui::wrap(set,ui::letters("one two three four"),80.f,2);
    require(lines.size()==2&&plain(lines[0])=="one two"&&plain(lines[1])=="three f~","wrapped at spaces, the last line cut");
    require(ui::letters("\xc2\xb0""a")==std::vector<uint32_t>{0xb0,'a'}&&ui::letters("\xc3")==std::vector<uint32_t>{'?'}&&ui::letters("\xff")==std::vector<uint32_t>{'?'},"UTF-8, and what is not");
    ui::Canvas canvas(atlas);
    canvas.text("a b",100.f,50.f,{ui::Face::plain,14.f},{},ui::Align::right);
    require(canvas.quads().size()==2&&canvas.quads()[1].x==95.f&&canvas.quads()[0].y==57.f,"no quad for a space; right aligned; from the capitals' top");
    canvas.rect({-20.f,0.f,10.f,10.f},{});require(canvas.quads().size()==2,"nothing off the canvas");
    require(ui::Canvas(atlas,2560.f).right(1880.f)==2520.f,"a wider screen moves the right side out");
    ui::Canvas empty(ui::Atlas{});require(empty.text("a",0.f,0.f,{},{})==0.f&&empty.quads().empty(),"no font, no text");
}
void budget() {
    const auto atlas=plain_atlas();
    // Every finish in the most layers there are.
    auto v=sample();swatches::Pictures pictures;
    for(int i=0;i<10;++i)pictures[0x100u+unsigned(i)]={i*8,{0.1f,0.2f,0.3f,0.4f,0.5f,0.6f,0.7f,0.8f,0.9f}};
    v.finishes=std::make_shared<const swatches::Pictures>(pictures);
    const auto c=make_catalog(v);
    size_t most=0;
    for(const float width:{1728.f,1920.f,2560.f,3840.f})for(const auto tab:c.tabs)for(size_t i=0;i<c.of(tab).size();++i)for(const bool in:{false,true}){
        Screen s{};s.tab=tab;s.rows[size_t(tab)]=int(i);if(in)step(s,Action::select,c);
        // And a family of colours, the fullest page.
        if(in&&c.sections[c.of(tab)[i]].title=="Respray"){step(s,Action::down,c);step(s,Action::down,c);step(s,Action::select,c);}
        ui::Canvas canvas(atlas,width);paint(s,c,{},canvas);
        most=std::max(most,canvas.quads().size());
        for(const auto& q:canvas.quads())require(q.w>0.f&&q.h>0.f&&q.u0>=0.f&&q.u1<=1.f&&q.v0>=0.f&&q.v1<=1.f,"every quad is sound");
    }
    require(most<2000,"every page fits the sprite list");
    ui::Canvas none(atlas);paint(Screen{},Catalog{},{},none);
    std::cout<<"most sprites on a page: "<<most<<'\n';
}

std::optional<ui::Atlas> read_atlas(const char* path) {
    std::ifstream in(path);in.imbue(std::locale::classic());
    std::string word;ui::Atlas a{};
    if(!(in>>word>>a.width>>a.height)||word!="atlas")return {};
    while(in>>word){
        if(word=="font"){ui::Font f{};int face{};in>>face>>f.size>>f.cap_top>>f.cap;f.face=ui::Face(face);a.fonts.push_back(f);}
        else if(word=="g"){ui::Glyph g{};in>>g.code>>g.x>>g.y>>g.w>>g.h>>g.offset>>g.advance;a.fonts.back().glyphs.push_back(g);}
    }
    return a;
}
// The title's own colours and finishes, as tools/shop_swatches.py --colours
// writes them; those are kept out of the repository.
void use_real_colours(ShopView& v,const char* path) {
    std::ifstream in(path);std::string line;
    auto parts=*v.parts;
    std::erase_if(parts,[](const shop::Part& p){return p.slot==colour_slot||p.slot==finish_slot;});
    std::getline(in,line);
    while(std::getline(in,line)){
        std::vector<std::string> w;std::stringstream s(line);
        for(std::string f;std::getline(s,f,',');)w.push_back(f);
        if(w.size()!=12)continue;
        const auto hex=[&](size_t i){return uint32_t(std::stoul(w[i],nullptr,16));};
        shop::Part p{};p.slot=hex(0);p.item=hex(1);p.key=hex(2);p.category=hex(3);p.name=w[4];p.price=std::stoi(w[5]);p.sold=true;
        p.paint=hex(6);p.second=hex(7);p.coloured=p.paint!=0;if(p.slot!=0x1966440b)p.children={p.item^1u};
        if(const auto picture=std::stoull(w[8],nullptr,16))p.finish=swatches::Finish{picture,swatches::Blend(std::stoul(w[9])),std::stof(w[10]),std::stof(w[11])};
        parts.push_back(std::move(p));
    }
    v.parts=std::make_shared<const std::vector<shop::Part>>(std::move(parts));
}
// The manual gearbox is switched from the gearbox's own page, parked, whether or
// not the ratios are open.
void manual_switch() {
    const auto asks=[](const std::optional<Command>& out){return out&&std::holds_alternative<ToggleManual>(*out);};
    auto v=sample();
    auto c=make_catalog(v);
    auto s=at_section(c,Tab::setup,"Transmission");
    require(!asks(step(s,Action::camera,c)),"nothing without the mod's gearbox");
    v.manual_available=true;c=make_catalog(v);
    require(asks(step(s,Action::camera,c)),"C asks for manual");
    v.garage.parked=false;c=make_catalog(v);require(!step(s,Action::camera,c),"not while moving");
    v.garage.parked=true;v.garage.car={};c=make_catalog(v);
    s=at_section(c,Tab::setup,"Transmission");
    require(asks(step(s,Action::camera,c)),"with no gearbox part either");
    s=at_section(c,Tab::setup,"Suspension");
    const auto other=step(s,Action::camera,c);
    require(other&&std::holds_alternative<NextCamera>(*other),"on the gearbox's page only");
}
int stills(const char* atlas_path,const std::filesystem::path& folder,const char* colours,const char* finishes) {
    const auto atlas=read_atlas(atlas_path);
    if(!atlas)return 2;
    std::filesystem::create_directories(folder);
    const auto save=[&](const char* name,const Screen& s,const Catalog& c,float width=1920.f,bool pad=true){
        ui::Canvas canvas(*atlas,width);paint(s,c,{pad,true},canvas);
        std::ofstream out(folder/(std::string(name)+".quads"));out.imbue(std::locale::classic());
        out<<width<<' '<<canvas.quads().size()<<'\n';
        for(const auto& q:canvas.quads())
            out<<int(q.sheet)<<' '<<q.x<<' '<<q.y<<' '<<q.w<<' '<<q.h<<' '<<q.turn<<' '<<int(q.colour.r)<<' '<<int(q.colour.g)<<' '<<int(q.colour.b)<<' '<<int(q.colour.a)
               <<' '<<q.u0<<' '<<q.v0<<' '<<q.u1<<' '<<q.v1<<'\n';
    };
    auto v=sample();
    if(colours&&finishes){
        std::ifstream in(finishes,std::ios::binary);std::stringstream text;text<<in.rdbuf();
        auto found=swatches::read_pictures(text.str());
        if(!found)return 3;
        v.finishes=std::make_shared<const swatches::Pictures>(std::move(*found));use_real_colours(v,colours);
    }
    auto c=make_catalog(v);
    save("1-performance",at_section(c,Tab::performance,"Turbo",false),c);
    v.figures.with=CarFigures{339.f,561.f,1560.f,65.4f,435.f};v.bars_with=Bars{{5.2f,5.9f,3.6f,4.5f,3.0f},{391,420}};c=make_catalog(v);
    auto s=at_section(c,Tab::performance,"Turbo");for(int i=0;i<3;++i)step(s,Action::up,c);
    save("2-turbo",s,c);save("8-turbo-wide",s,c,2560.f);
    auto f=s;f.figures=true;save("3-turbo-figures",f,c);
    step(s,Action::select,c);save("4-confirm",s,c);
    v.figures.with.reset();v.bars_with.reset();c=make_catalog(v);
    s=at_section(c,Tab::setup,"Suspension");step(s,Action::down,c);save("5-setup",s,c);
    v.manual_available=true;c=make_catalog(v);
    s=at_section(c,Tab::setup,"Transmission");step(s,Action::down,c);step(s,Action::down,c);save("6-gears",s,c);
    v.manual_on=true;c=make_catalog(v);save("6-gears-manual",s,c);
    // With the keyboard the hints name keys in place of the pad's buttons.
    save("6-gears-keys",s,c,1920.f,false);v.manual_on=false;c=make_catalog(v);
    s=at_section(c,Tab::cosmetics,"Respray");save("14-respray",s,c);
    for(int i=0;i<7;++i)step(s,Action::down,c);
    step(s,Action::select,c);for(int i=0;i<27;++i)step(s,Action::right,c);save("7-paint",s,c);
    s=at_section(c,Tab::cosmetics,"Respray");step(s,Action::down,c);step(s,Action::select,c);for(int i=0;i<4;++i)step(s,Action::right,c);save("15-paint-type",s,c);
    // The car in a colour and a finish: each page takes the other from it.
    const auto pick=[&](uint32_t slot,const char* name){for(const auto& p:*v.parts)if(p.slot==slot&&p.name==name){v.garage.car.looks[slot]={p.item,0};return;}};
    if(colours){
        for(const auto& [name,finish]:{std::pair{"metallic","Solid Metallic"},std::pair{"matte","Solid Matte"},std::pair{"chrome","Chrome"},std::pair{"flake","Large Flake Glitter"},std::pair{"flip","Flip"}}){
            pick(finish_slot,finish);c=make_catalog(v);
            s=at_section(c,Tab::cosmetics,"Respray");for(int i=0;i<7;++i)step(s,Action::down,c);
            step(s,Action::select,c);for(int i=0;i<20;++i)step(s,Action::right,c);save((std::string("16-blue-")+name).c_str(),s,c);
        }
        pick(colour_slot,"Absinthe");c=make_catalog(v);
        s=at_section(c,Tab::cosmetics,"Respray");step(s,Action::down,c);step(s,Action::select,c);save("17-types-on-absinthe",s,c);
        s=at_section(c,Tab::wheels,"Rim Colors");save("18-rims",s,c);
        step(s,Action::down,c);step(s,Action::select,c);step(s,Action::down,c);save("19-rim-layout",s,c);
        v.garage.car.looks.erase(finish_slot);v.garage.car.looks.erase(colour_slot);c=make_catalog(v);
    }
    s=at_section(c,Tab::wheels,"Tyre Grade");save("9-tyres",s,c);
    s=at_section(c,Tab::performance,"Transmission");save("11-gearbox",s,c);
    s=at_section(c,Tab::setup,"Tyres",false);save("12-setup-tab",s,c);
    s=at_section(c,Tab::bodywork,"Hood",false);save("13-bodywork",s,c);
    v.garage.dirty=v.garage.body_hurt=true;v.repair=345;v.worn=2;c=make_catalog(v);
    s=at_section(c,Tab::service,"Repair",false);save("10-service",s,c);
    // In a shop: its sign, what the car suits, a worn body and the new sections.
    auto w=sample();auto extras=extras_with_rows();extras->suits=(1ull<<5)|(1ull<<10);w.extras=extras;w.kind=10;w.specialty="Tuner";
    auto fix=sold(0xfde34ad2,0x940,"Restore Bodywork",200);fix.key=0x7521f812;
    auto one=sold(livery_slot,0x950,"One Off",0);one.sellers=0;
    add_parts(w,{fix,one,sold(livery_slot,0x911,"Red Gloss",900,0x34d2f3fc),sold(livery_slot,0x912,"Blue Color",900,0xd2eab0ed),
        sold(livery_slot,0x914,"Camo Wrap",900,0xe9fa1b9e),sold(livery_slot,0x915,"Bad One",900,0xd1418c5a)});
    w.worn_slots={0xfde34ad2};w.garage.fitted_items[livery_slot]=0x950;
    c=make_catalog(w);
    s=at_section(c,Tab::bodywork,"Spoiler");step(s,Action::select,c);while(highlighted(s,c)->name!="Aggressive Top Mounted Wing")step(s,Action::down,c);
    save("21-in-a-shop",s,c);step(s,Action::select,c);save("22-confirm-restore",s,c);
    s=at_section(c,Tab::cosmetics,"Paint Jobs");save("23-paint-jobs",s,c);
    s=at_section(c,Tab::service,"Remove Livery & Stickers",false);save("24-remove",s,c);step(s,Action::select,c);save("25-confirm-remove",s,c);
    return 0;
}
}
int main(int argc,char** argv) {
    if((argc==4||argc==6)&&std::string(argv[1])=="--stills")return stills(argv[2],argv[3],argc==6?argv[4]:nullptr,argc==6?argv[5]:nullptr);
    text();catalog_tree();listing();sections();matching();paint_types();slanted_lines();stock_prices();discounting();restoring();rules();removals();blending();colours();finishes();repairing();states();buying();looks();moving();setting();budget();manual_switch();
    std::cout<<"shop screens tests passed\n";
}
