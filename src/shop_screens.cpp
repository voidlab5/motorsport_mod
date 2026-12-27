#include "shop_screens.hpp"

namespace motorsport::shopui {
namespace {
constexpr int list_jump=10,swatches_across=8,swatches_down=5,tiles_across=3;
int& tab_row(Screen& s) noexcept {return s.rows[size_t(s.tab)];}
int tab_row(const Screen& s) noexcept {return s.rows[size_t(s.tab)];}

const Group* group_of(const Screen& s,const Catalog& c) noexcept {
    const auto* section=section_of(s,c);
    if(!section||s.page!=Page::group||s.group<0||size_t(s.group)>=section->groups.size())return nullptr;
    return &section->groups[size_t(s.group)];
}
int tab_count_of(const Catalog& c,Tab tab) noexcept {
    int n=0;for(const auto& s:c.sections)n+=s.tab==tab;return n;
}
SetupPage page_of(const Screen& s,const Catalog& c) {
    const auto* section=section_of(s,c);
    if(!section||!section->setup)return {};
    return setup_page(*section->setup,c.view.setup,c.view.garage.car);
}
// The rows of the list on screen, and the one picked.
int row_count(const Screen& s,const Catalog& c) {
    const auto* section=section_of(s,c);
    switch(s.page){
    case Page::tab:return tab_count_of(c,s.tab);
    case Page::section:return section?int(section->items.size()+section->groups.size()):0;
    case Page::group:{const auto* g=group_of(s,c);return g?int(g->items.size()):0;}
    default:return int(page_of(s,c).rows.size());
    }
}
int& row_of(Screen& s) noexcept {
    return s.page==Page::tab?tab_row(s):s.page==Page::section?s.section_row:s.page==Page::group?s.group_row:s.setup_row;
}
int row_of(const Screen& s) noexcept {return row_of(const_cast<Screen&>(s));}
Show show_of(const Screen& s,const Catalog& c) noexcept {
    if(const auto* g=group_of(s,c))return g->show;
    const auto* section=section_of(s,c);
    // A section with groups has rows for them, which a grid cannot show.
    return s.page==Page::section&&section&&section->groups.empty()?section->show:Show::list;
}
// Tabs whose sections all have an icon show them as tiles.
bool tiles(const Screen& s,const Catalog& c) noexcept {
    return s.page==Page::tab&&(s.tab==Tab::performance||s.tab==Tab::setup)&&tab_count_of(c,s.tab)>0;
}
// How many places a row of the page has; 0 for a list.
int across_of(const Screen& s,const Catalog& c) noexcept {
    return tiles(s,c)?tiles_across:s.page!=Page::tab&&show_of(s,c)==Show::swatches?swatches_across:0;
}
// A list opens on what is on the car.
int fitted_row(const std::vector<Item>& items) noexcept {
    for(size_t i=0;i<items.size();++i)if(items[i].have==Have::fitted&&items[i].kind!=Item::Kind::own_look)return int(i);
    for(size_t i=0;i<items.size();++i)if(items[i].have==Have::came_with)return int(i);
    return 0;
}
std::optional<Command> apply(const Item& item,const Catalog& c) {
    const auto model=c.view.garage.model;
    switch(item.kind){
    case Item::Kind::part:return GarageChange{GarageChange::Kind::part,model,int(item.part)};
    case Item::Kind::look:return LookChange{model,item.slot,item.item,item.price,item.restore,item.restore_item,item.restore_slot,
                                            item.extra_slot,item.extra_item,item.extra_price};
    case Item::Kind::own_look:return LookChange{model,item.slot,0,item.price,item.restore,item.restore_item,item.restore_slot};
    case Item::Kind::restore:return RestoreChange{model,item.slot,item.item,item.price};
    case Item::Kind::strip:return StripChange{model,item.strip,item.price};
    case Item::Kind::wash:return GarageChange{GarageChange::Kind::wash,model};
    case Item::Kind::repair:return GarageChange{GarageChange::Kind::repair,model};
    default:return PutBack{model,item.price};
    }
}
// Every charge and warning is asked about first; what is free and harmless is
// done at once.
bool asks(const Item& item) noexcept {return item.price>0||item.restore>0||!item.note.empty();}
std::optional<Command> choose(Screen& s,const Item& item,const Catalog& c) {
    if(!status_of(item,c.view).can)return {};
    if(asks(item)&&!s.confirm){s.confirm=true;s.refuse=false;return {};}
    s.confirm=false;s.removing=false;
    return apply(item,c);
}
// Taking a fitted look off, as something to be asked about and paid.
Item removal(const Item& look) {
    Item out{};out.kind=Item::Kind::own_look;out.slot=look.slot;out.name=look.name;out.help="Back to what the car came with.";
    out.have=Have::owned;out.price=out.list_price=look.back;out.restore=look.restore;out.restore_item=look.restore_item;
    out.restore_slot=look.restore_slot;out.note=look.note;
    return out;
}
void change_tab(Screen& s,const Catalog& c,int by) noexcept {
    const auto at=std::find(c.tabs.begin(),c.tabs.end(),s.tab);
    if(at==c.tabs.end())return;
    const auto next=(at-c.tabs.begin())+by;
    if(next<0||next>=std::ptrdiff_t(c.tabs.size()))return;
    s.tab=c.tabs[size_t(next)];s.page=Page::tab;
}
void go_to_shop(Screen& s,const Catalog& c,const char* title) {
    for(const Tab tab:{Tab::performance,Tab::wheels}){
        const auto list=c.of(tab);
        for(size_t i=0;i<list.size();++i)if(c.sections[list[i]].title==title){
            s.tab=tab;s.rows[size_t(tab)]=int(i);s.page=Page::section;
            s.section_row=fitted_row(c.sections[list[i]].items);return;
        }
    }
}
// The cell the player is on: a row of the whole car has only the first.
const SetupCell* cell_of(const Screen& s,const SetupPage& p) noexcept {
    if(s.setup_row<0||size_t(s.setup_row)>=p.rows.size())return nullptr;
    const auto& row=p.rows[size_t(s.setup_row)];
    return &row.cell[row.axles()&&s.axle?1:0];
}
std::optional<Command> setup_step(Screen& s,Action a,const Catalog& c) {
    const auto* section=section_of(s,c);
    if(!section||!section->setup){s.page=Page::tab;return {};}
    const auto& g=c.view.garage;
    const auto group=*section->setup;
    if(a==Action::back){s.page=Page::tab;return {};}
    if(a==Action::tab_left||a==Action::tab_right){
        const int count=tab_count_of(c,Tab::setup);
        tab_row(s)=(tab_row(s)+(a==Action::tab_right?1:count-1))%count;s.setup_row=0;
        return {};
    }
    if(a==Action::page_left||a==Action::page_right){
        const int next=g.car.sheet+(a==Action::page_right?1:-1);
        if(!g.parked||next<0||next>=sheet_count)return {};
        return GarageChange{GarageChange::Kind::sheet,g.model,next};
    }
    const auto page=page_of(s,c);
    if(a==Action::camera&&group==SetupGroup::gears){
        if(c.view.manual_available&&g.parked&&!c.view.busy)return Command{ToggleManual{}};
        return {};
    }
    if(!page.locked.empty()){
        if(a==Action::select&&page.for_sale&&!c.view.setup_only&&info(group).sold_in)go_to_shop(s,c,info(group).sold_in);
        return {};
    }
    const int count=int(page.rows.size());
    if(!count)return {};
    if(a==Action::up||a==Action::down){s.setup_row=(s.setup_row+(a==Action::down?1:count-1))%count;return {};}
    if(a==Action::select){
        if(page.rows[size_t(s.setup_row)].axles())s.axle^=1;
        return {};
    }
    const auto* cell=cell_of(s,page);
    if(!cell||!g.parked||c.view.busy)return {};
    const auto key=a==Action::left?MenuKey::left:a==Action::right?MenuKey::right:a==Action::remove?MenuKey::reset_row:
        a==Action::extra?MenuKey::reset_all:MenuKey::none;
    if(key==MenuKey::none||(key!=MenuKey::reset_all&&!cell->open))return {};
    if(auto change=setup_key(group,c.view.setup,cell->row,key))return Command{std::move(*change)};
    return {};
}
}

const Section* section_of(const Screen& s,const Catalog& c) noexcept {
    int at=0;
    for(const auto& section:c.sections)if(section.tab==s.tab&&at++==tab_row(s))return &section;
    return nullptr;
}
const Item* highlighted(const Screen& s,const Catalog& c) noexcept {
    const auto* section=section_of(s,c);
    if(!section)return nullptr;
    if(s.page==Page::tab)return section->action?&*section->action:nullptr;
    const auto pick=[](const std::vector<Item>& items,int row)->const Item*{
        return row>=0&&size_t(row)<items.size()?&items[size_t(row)]:nullptr;
    };
    if(s.page==Page::section)return pick(section->items,s.section_row);
    if(const auto* g=group_of(s,c))return pick(g->items,s.group_row);
    return nullptr;
}
std::optional<Item> asked_about(const Screen& s,const Catalog& c) {
    const auto* item=highlighted(s,c);
    if(!item)return {};
    return s.removing?removal(*item):*item;
}
Camera camera_of(const Screen& s,const Catalog& c) noexcept {
    if(const auto* g=group_of(s,c))return g->camera;
    const auto* section=section_of(s,c);
    return section&&s.page!=Page::tab?section->camera:Camera::overview;
}
void settle(Screen& s,const Catalog& c) noexcept {
    if(std::find(c.tabs.begin(),c.tabs.end(),s.tab)==c.tabs.end()){
        s.tab=c.tabs.empty()?Tab::performance:c.tabs.front();s.page=Page::tab;s.confirm=false;s.removing=false;
    }
    const auto keep=[](int& row,size_t count){row=count?std::clamp(row,0,int(count)-1):0;};
    keep(tab_row(s),size_t(tab_count_of(c,s.tab)));
    const auto* section=section_of(s,c);
    if(!section){s.page=Page::tab;s.confirm=false;s.removing=false;return;}
    if((s.page==Page::setup)!=(section->setup&&s.page!=Page::tab))s.page=Page::tab;
    if(s.page==Page::group&&(s.group<0||size_t(s.group)>=section->groups.size()))s.page=Page::section;
    if(s.page==Page::section)keep(s.section_row,section->items.size()+section->groups.size());
    if(const auto* g=group_of(s,c))keep(s.group_row,g->items.size());
    if(s.page==Page::setup)keep(s.setup_row,page_of(s,c).rows.size());
    if(s.confirm){
        const auto* at=highlighted(s,c);
        const bool gone=!at||(s.removing&&!can_remove(*at,c.view));
        const auto item=gone?std::nullopt:asked_about(s,c);
        if(!item||!asks(*item)||!status_of(*item,c.view).can)s.confirm=false;
    }
    if(!s.confirm)s.removing=false;
}
std::optional<Command> step(Screen& s,Action a,const Catalog& c) {
    if(a==Action::none)return {};
    settle(s,c);
    if(s.confirm){
        if(a==Action::back||(a==Action::select&&s.refuse)){s.confirm=false;s.removing=false;return {};}
        if(a==Action::up||a==Action::down){s.refuse=!s.refuse;return {};}
        const auto item=asked_about(s,c);
        return a==Action::select&&item?choose(s,*item,c):std::nullopt;
    }
    // On the gearbox's page that key switches the manual gearbox instead.
    if(a==Action::camera){
        const auto* at=section_of(s,c);
        if(!(s.page==Page::setup&&at&&at->setup==SetupGroup::gears&&c.view.manual_available))return NextCamera{};
    }
    if(s.page==Page::setup)return setup_step(s,a,c);
    if(s.page==Page::tab&&(a==Action::tab_left||a==Action::tab_right)){change_tab(s,c,a==Action::tab_right?1:-1);settle(s,c);return {};}
    if(a==Action::back){
        if(s.page==Page::tab)return CloseShop{};
        s.page=s.page==Page::group?Page::section:Page::tab;
        return {};
    }
    // Q and E change the paint type on the colour pages.
    if(const auto* at=section_of(s,c);at&&at->types&&s.page!=Page::tab&&(a==Action::tab_left||a==Action::tab_right)){
        s.type[size_t(at->paint)]=(at->type+(a==Action::tab_right?1:at->types-1))%at->types;
        return {};
    }
    const int count=row_count(s,c);
    if(!count)return {};
    int& row=row_of(s);
    const int across=across_of(s,c);
    const bool grid=across>0,swatch=across==swatches_across;
    // One at a time goes round; a jump stops at the ends.
    const auto jump=[&](int by){row=std::clamp(row+by,0,count-1);};
    switch(a){
    case Action::up:if(grid)jump(-across);else row=(row+count-1)%count;return {};
    case Action::down:if(grid)jump(across);else row=(row+1)%count;return {};
    case Action::left:if(grid)row=(row+count-1)%count;else jump(-list_jump);return {};
    case Action::right:if(grid)row=(row+1)%count;else jump(list_jump);return {};
    case Action::page_left:if(swatch)jump(-across*swatches_down);return {};
    case Action::page_right:if(swatch)jump(across*swatches_down);return {};
    default:break;
    }
    const auto* section=section_of(s,c);
    const auto* item=highlighted(s,c);
    if(a==Action::extra){s.figures=(s.figures+1)%3;return {};}
    if(a==Action::remove){
        if(!item||!can_remove(*item,c.view))return {};
        // Our part goes on and off by the same change.
        if(item->kind==Item::Kind::part)return apply(*item,c);
        const Item off=removal(*item);
        if(!status_of(off,c.view).can)return {};
        if(asks(off)){s.confirm=true;s.refuse=false;s.removing=true;return {};}
        return apply(off,c);
    }
    if(a!=Action::select)return {};
    if(item)return choose(s,*item,c);
    if(s.page==Page::tab){
        if(section->setup){s.page=Page::setup;s.setup_row=0;s.axle=0;}
        else {s.page=Page::section;s.section_row=fitted_row(section->items);}
        return {};
    }
    // A row that leads to a group.
    s.group=s.section_row-int(section->items.size());
    s.page=Page::group;
    s.group_row=fitted_row(section->groups[size_t(s.group)].items);
    return {};
}

namespace {
using ui::Align;using ui::Box;using ui::Canvas;using ui::Colour;using ui::Face;using ui::TextStyle;
constexpr Colour white{249,249,249},soft{210,209,216},quiet{165,163,172},hidden{249,249,249,95},ink{24,24,33},gain{143,242,248},
    warning{255,72,92},accent{253,138,180},faint{255,255,255,30},fill{255,255,255,17},dim{0,0,0,165};
constexpr TextStyle row_text{Face::plain,16.f,0.6f},small_text{Face::plain,13.5f,0.3f},title_text{Face::condensed,34.f,1.f},
    name_text{Face::condensed,22.f,0.6f},tab_text{Face::condensed,17.f,0.6f},hint_text{Face::heavy,15.5f,1.1f},
    label_text{Face::condensed,15.f,0.7f},tiny_text{Face::condensed,12.5f,0.8f};
// The left column, the bar across the top and the one along the foot.
constexpr float column=580.f,top_bar=128.f,foot=1012.f;
constexpr float list_x=33.f,list_w=511.f,list_y=157.f,pitch=56.f,row_h=52.f;
constexpr int list_rows=12;
constexpr float card_x=1474.f,card_w=406.f;
std::string capitals(std::string text) {
    for(char& c:text)if(c>='a'&&c<='z')c=char(c-32);
    return text;
}

class Painter {
public:
    Painter(const Screen& s,const Catalog& c,const Look& look,Canvas& to):s_(s),c_(c),look_(look),to_(to) {}
    void all() {
        frame();
        head();
        if(s_.page==Page::setup)setup();
        else {
            if(tiles(s_,c_))grid();
            else if(s_.page!=Page::tab&&show_of(s_,c_)==Show::swatches)swatches();
            else list();
            below();
            callout();
            card();
        }
        hints();
        if(s_.confirm)confirm();
    }
private:
    float width() const noexcept {return to_.width();}
    static float middle(float y,float h,float cap) noexcept {return y+(h-cap)*0.5f;}
    // The largest of a few settings of the row text that shows the whole of it.
    TextStyle fit(std::string_view text,float most) const {
        for(const auto& style:{row_text,TextStyle{Face::plain,16.f,0.f},TextStyle{Face::plain,15.f,-0.2f}})
            if(to_.measure(text,style)<=most)return style;
        return {Face::plain,14.f,-0.2f};
    }
    // What is picked: white, in a pink line set off from it.
    void focus(Box b) {
        to_.rect(b,white);
        to_.outline({b.x-5.f,b.y-5.f,b.w+10.f,b.h+10.f},3.f,accent);
    }
    // A heading as a bar of colour.
    void bar(Box b,std::string_view text,bool strong=true) {
        to_.rect(b,strong?accent:Colour{255,255,255,38});
        to_.text(text,b.x+16.f,middle(b.y,b.h,16.f),{Face::condensed,16.f,0.8f},strong?ink:white,Align::left,b.w-32.f);
    }
    // The title's menu cannot be kept from drawing, only covered.
    void panel(Box b) {to_.rect(b,look_.cover?ink:Colour{ink.r,ink.g,ink.b,244});}
    void frame() {
        panel({0.f,0.f,width(),top_bar});
        panel({0.f,top_bar,column,1080.f-top_bar});
        panel({column,foot,width()-column,1080.f-foot});
    }
    void head() {
        const auto& g=c_.view.garage;
        if(!g.file_ok)to_.text("Changes are not saved",width()*0.5f,20.f,small_text,warning,Align::centre);
        if(g.prices){
            const float right=to_.right(1884.f);
            const float w=to_.text(money::text_of(g.balance.cash),right,36.f,name_text,white,Align::right);
            to_.icon("st_cash",{right-w-42.f,32.f,30.f,30.f},white);
            const float b=to_.text(money::text_of(g.balance.bank),right,80.f,label_text,quiet,Align::right);
            to_.icon("st_bank",{right-b-34.f,75.f,24.f,24.f},quiet);
        }
        if(s_.page!=Page::tab){inside();return;}
        const float named=to_.text(capitals(c_.view.shop.empty()?"Car Settings":c_.view.shop),33.f,34.f,{Face::condensed,24.f,0.6f},white);
        if(!c_.view.specialty.empty())to_.text(capitals(c_.view.specialty),33.f+named+16.f,42.f,tiny_text,accent);
        float x=34.f;
        const float y=76.f,h=36.f;
        x+=key("btn_lb","Q",x,y+h*0.5f)+12.f;
        for(const Tab tab:c_.tabs){
            const char* text=tab_names[size_t(tab)];
            const float w=std::round(to_.measure(text,tab_text)+44.f);
            const bool here=tab==s_.tab;
            to_.slanted({x,y,w,h},4.f,here?white:Colour{255,255,255,24});
            if(here)to_.rect({std::round(x),y+h+4.f,w-4.f,3.f},accent);
            to_.text(text,x+22.f,middle(y,h,17.f),tab_text,here?ink:white);
            x+=w+4.f;
        }
        key("btn_rb","E",x+8.f,y+h*0.5f);
    }
    // Inside a section: where it is, then its name.
    void inside() {
        const auto* section=section_of(s_,c_);
        std::string path=tab_names[size_t(s_.tab)],title=section->title;
        if(const auto* g=group_of(s_,c_)){path+=" / "+section->title;title=g->title;}
        to_.text(capitals(path)+" /",33.f,30.f,label_text,quiet);
        to_.text(capitals(title),32.f,62.f,title_text,white,Align::left,540.f);
    }

    // The sections as tiles, three across.
    void grid() {
        const auto list=c_.of(s_.tab);
        constexpr float w=165.f,h=146.f,gap=8.f;
        const auto& car=c_.view.garage.car;
        const int slots=std::max(int(list.size()+2)/tiles_across*tiles_across,tiles_across*4);
        std::optional<Box> picked;
        for(int i=0;i<slots;++i){
            const Box b{list_x+(w+gap)*float(i%tiles_across),list_y+(h+gap)*float(i/tiles_across),w,h};
            if(size_t(i)>=list.size()){to_.rect(b,{255,255,255,7});continue;}
            const bool here=i==tab_row(s_);
            if(here){picked=b;continue;}
            tile(c_.sections[list[size_t(i)]],b,false,car);
        }
        // Last, so its line lies over its neighbours.
        if(picked){focus(*picked);tile(c_.sections[list[size_t(tab_row(s_))]],*picked,true,car);}
    }
    void tile(const Section& at,Box b,bool here,const CarRecord& car) {
        const bool shut=at.setup&&!group_open(*at.setup,car);
        const Colour c=here?ink:shut?hidden:white;
        if(!here)to_.rect(b,fill);
        to_.icon(at.icon,{b.x+(b.w-80.f)*0.5f,b.y+16.f,80.f,80.f},c);
        TextStyle style=tiny_text;
        style.cap=14.f;
        // A long name is set smaller, not cut.
        while(style.cap>11.f&&to_.measure(capitals(at.title),style)>b.w-12.f){style.cap-=0.5f;style.spacing=0.3f;}
        to_.text(capitals(at.title),b.x+b.w*0.5f,b.y+114.f,style,here?ink:shut?hidden:soft,Align::centre,b.w-12.f);
        if(shut)to_.icon("st_locked",{b.x+b.w-30.f,b.y+8.f,22.f,22.f},c);
        else if(!at.summary.empty()){
            to_.rect({b.x+b.w-30.f,b.y+8.f,22.f,22.f},accent);
            to_.icon("st_fitted",{b.x+b.w-28.f,b.y+10.f,18.f,18.f},ink);
        }
    }

    // One row: an icon, the name, and what stands at the right.
    struct Line {
        std::string name,right,chip,icon,mark;bool off{},short_of{};
        // Some of the colours in the group it opens.
        std::vector<const Item*> some{};
        // The part's own swatch.
        const Item* swatch{};
    };
    void line(int place,const Line& l,bool here) {
        const Box b{list_x,list_y+pitch*float(place),list_w,row_h};
        if(here)focus(b);else to_.rect(b,fill);
        const Colour text=here?ink:l.off?hidden:white,right=here?ink:l.off||l.short_of?hidden:quiet;
        float x=b.x+18.f,end=b.x+b.w-16.f;
        if(!l.icon.empty()){to_.icon(l.icon,{x-4.f,b.y+(b.h-34.f)*0.5f,34.f,34.f},text);x+=44.f;}
        if(l.swatch){swatch({x-2.f,b.y+10.f,48.f,b.h-20.f},*l.swatch);x+=60.f;}
        if(!l.mark.empty()){to_.icon(l.mark,{end-22.f,b.y+(b.h-24.f)*0.5f,24.f,24.f},right);end-=34.f;}
        if(!l.chip.empty()){
            const float w=std::round(to_.measure(l.chip,tiny_text)+20.f);
            const Box c{end-w,b.y+(b.h-26.f)*0.5f,w,26.f};
            const bool strong=l.chip=="FITTED";
            to_.rect(c,strong?accent:here?Colour{24,24,33,40}:Colour{255,255,255,40});
            to_.text(l.chip,c.x+w*0.5f,middle(c.y,c.h,12.5f),tiny_text,strong||here?ink:white,Align::centre);
            end-=w+14.f;
        }
        if(!l.right.empty()){
            // Long names keep most of the row.
            const TextStyle style{Face::plain,15.f,0.2f};
            const float most=std::max(110.f,end-x-to_.measure(l.name,row_text)-24.f);
            const float w=to_.text(l.right,end,middle(b.y,b.h,15.f),style,right,Align::right,most);
            // Out of reach: the title marks the sign alone.
            if(l.short_of)to_.text("$",end-w,middle(b.y,b.h,15.f),style,warning);
            end-=w+16.f;
        }
        if(!l.some.empty()){
            constexpr float w=16.f;
            const Box strip{end-w*float(l.some.size()),b.y+(b.h-26.f)*0.5f,w*float(l.some.size()),26.f};
            // Seen on the light bar and on the dark one.
            to_.rect({strip.x-2.f,strip.y-2.f,strip.w+4.f,strip.h+4.f},here?ink:Colour{255,255,255,60});
            for(size_t i=0;i<l.some.size();++i)swatch({strip.x+w*float(i),strip.y,w,strip.h},*l.some[i]);
            end=strip.x-18.f;
        }
        const auto style=fit(l.name,end-x);
        to_.text(l.name,x,middle(b.y,b.h,style.cap),style,text,Align::left,end-x);
    }
    void scroll(int first,int count) {
        if(count<=list_rows)return;
        const float all=pitch*float(list_rows)-4.f,h=std::max(40.f,all*float(list_rows)/float(count));
        to_.rect({556.f,list_y,4.f,all},{255,255,255,24});
        to_.rect({556.f,list_y+(all-h)*float(first)/float(count-list_rows),4.f,h},{255,255,255,150});
    }
    static int first_of(int row,int count) noexcept {return std::clamp(row-list_rows/2,0,std::max(0,count-list_rows));}
    Line item_line(const Item& i) const {
        Line l{};l.name=i.name;l.icon=i.icon;
        if(i.colour&&i.kind==Item::Kind::look)l.swatch=&i;
        switch(i.have){
        case Have::fitted:l.chip="FITTED";break;
        case Have::came_with:l.chip="STOCK";break;
        case Have::owned:
            if(i.kind!=Item::Kind::own_look)l.chip="OWNED";
            else if(i.price)l.right=money::text_of(i.price);
            break;
        default:
            if(!i.blocked.empty()){l.mark="st_locked";l.off=true;}
            else if(i.price){
                l.right=money::text_of(i.price);
                l.short_of=!status_of(i,c_.view).can&&c_.view.garage.parked&&!c_.view.busy;
            }
        }
        return l;
    }
    void list() {
        const auto* section=section_of(s_,c_);
        const int count=row_count(s_,c_),row=row_of(s_);
        if(!section||!count){to_.text("Nothing here for this vehicle",list_x,list_y+18.f,row_text,quiet);return;}
        const int first=first_of(row,count);
        const auto list=c_.of(s_.tab);
        const auto* group=group_of(s_,c_);
        const auto make=[&](int i){
            if(s_.page==Page::tab){
                const auto& at=c_.sections[list[size_t(i)]];
                Line l{};
                l.name=at.title;l.icon=at.icon;l.right=at.summary;
                if(at.action){
                    if(!at.action->blocked.empty()){l.right=at.action->blocked;l.off=true;}
                    else if(at.action->price)l.right=money::text_of(at.action->price);
                }
                return l;
            }
            if(group)return item_line(group->items[size_t(i)]);
            if(size_t(i)<section->items.size())return item_line(section->items[size_t(i)]);
            const auto& g=section->groups[size_t(i)-section->items.size()];
            Line l{};l.name=g.title;l.mark="arrow_right";l.right=std::to_string(g.items.size());
            if(g.show==Show::swatches){
                constexpr size_t most=6;
                const size_t from=!g.items.empty()&&g.items.front().kind==Item::Kind::own_look?1:0,n=g.items.size()-from,shown=std::min(n,most);
                for(size_t k=0;k<shown;++k)l.some.push_back(&g.items[from+(shown<2?0:k*(n-1)/(shown-1))]);
            }
            for(const auto& item:g.items)if(item.have==Have::fitted&&item.kind!=Item::Kind::own_look)l.right=item.name;
            return l;
        };
        // The one picked last, so its line lies over its neighbours.
        for(int i=first;i<std::min(count,first+list_rows);++i)if(i!=row)line(i-first,make(i),false);
        line(row-first,make(row),true);
        scroll(first,count);
    }
    void swatch(Box b,const Item& i) {to_.swatch(b,i.colour,i.second,i.finish?&*i.finish:nullptr,c_.view.finishes.get());}
    void swatches() {
        const auto* g=group_of(s_,c_);
        const auto& items=g?g->items:section_of(s_,c_)->items;
        const int count=int(items.size()),row=row_of(s_),shown=swatches_across*swatches_down;
        const int first=row/shown*shown;
        const auto place=[&](int i){return Box{list_x+65.f*float((i-first)%swatches_across),list_y+65.f*float((i-first)/swatches_across),56.f,56.f};};
        for(int i=first;i<std::min(count,first+shown);++i){
            const auto& item=items[size_t(i)];
            const Box b=place(i);
            if(item.kind==Item::Kind::own_look){to_.rect(b,{255,255,255,26});to_.icon("svc_putback",{b.x+11.f,b.y+11.f,34.f,34.f},soft);}
            else swatch(b,item);
            if(item.have==Have::fitted||item.have==Have::came_with){
                // Seen on light and dark colours alike.
                to_.rect({b.x+34.f,b.y+34.f,22.f,22.f},accent);to_.icon("st_fitted",{b.x+36.f,b.y+36.f,18.f,18.f},ink);
            }
        }
        const Box at=place(row);
        to_.outline({at.x-5.f,at.y-5.f,at.w+10.f,at.h+10.f},3.f,white);
        // The colour large, as a small square misleads.
        const auto& now=items[size_t(row)];
        const Box plate{list_x,498.f,list_w,150.f};
        if(now.kind==Item::Kind::own_look)to_.rect(plate,{255,255,255,26});else swatch(plate,now);
        // The paint type the colours are in, changed with Q and E.
        if(const auto* section=section_of(s_,c_);section&&section->types){
            to_.text("PAINT TYPE",list_x,700.f,label_text,quiet);
            to_.shape("arrow_right",{list_x,724.f,22.f,22.f},accent,3.14159265f);
            to_.text(capitals(section->type_name),list_x+34.f,726.f,name_text,white,Align::left,list_w-130.f);
            to_.icon("arrow_right",{list_x+list_w-22.f,724.f,22.f,22.f},accent);
            to_.text(std::to_string(section->type+1)+" / "+std::to_string(section->types),list_x+list_w-34.f,729.f,small_text,quiet,Align::right);
        }
        const int pages=(count+shown-1)/shown;
        if(pages>1){
            for(int i=0;i<pages;++i)to_.rect({list_x+22.f*float(i),664.f,16.f,4.f},i==row/shown?white:Colour{255,255,255,50});
        }
    }

    // Under the list: the name on a bar, the price, what it does, and what is in
    // the way.
    void below() {
        const auto* section=section_of(s_,c_);
        const auto* item=highlighted(s_,c_);
        if(!section)return;
        const Box strip{list_x,838.f,list_w,40.f};
        std::string name=section->title,right,help=section->help;
        if(s_.page!=Page::tab){
            right=std::to_string(row_of(s_)+1)+" / "+std::to_string(row_count(s_,c_));
            if(item)name=item->name;
            else {name=section->groups[size_t(s_.section_row)-section->items.size()].title;help.clear();}
        }else if(tiles(s_,c_))right=section->summary;
        if(item)help=item->help;
        to_.rect(strip,accent);
        const float w=right.empty()?0.f:to_.text(right,strip.x+strip.w-14.f,middle(strip.y,strip.h,13.5f),small_text,ink,Align::right,260.f)+20.f;
        to_.text(capitals(name),strip.x+14.f,middle(strip.y,strip.h,18.f),{Face::condensed,18.f,0.6f},ink,Align::left,strip.w-28.f-w);
        float y=898.f;
        if(item&&item->price){
            to_.icon(money::from_bank(item->price)?"st_bank":"st_cash",{list_x,y-4.f,32.f,32.f},white);
            to_.text(money::text_of(item->price),list_x+44.f,y,{Face::condensed,25.f,0.6f},white);
            y+=44.f;
        }
        to_.paragraph(help,list_x,y+2.f,{Face::plain,15.f,0.3f},soft,list_w,30.f,2);
        std::string said=c_.view.garage.message;bool bad=false;
        if(item){
            const auto status=status_of(*item,c_.view);
            if(!status.text.empty()&&status.text!="Fitted"&&status.text!="Owned"){said=status.text;bad=status.bad;}
        }else if(section->setup&&!group_open(*section->setup,c_.view.garage.car)){said=std::string("Needs ")+info(*section->setup).needs;bad=true;}
        if(said.empty()&&item&&!item->note.empty()){said=item->note;bad=true;}
        if(!said.empty()){
            to_.rect({list_x,1018.f,4.f,42.f},bad?warning:white);
            to_.paragraph(said,list_x+16.f,1020.f,row_text,bad?warning:white,list_w-16.f,24.f,2);
        }
    }
    // Beside the list, for a part that opens settings.
    void callout() {
        const auto* item=highlighted(s_,c_);
        if(!item||s_.page==Page::tab)return;
        const auto group=opens_setup(*item);
        if(!group)return;
        const std::string what=capitals(std::string(info(*group).title));
        const float w=std::max(to_.measure(what,name_text),150.f)+84.f;
        const Box b{column+24.f,list_y,std::round(w),68.f};
        panel(b);to_.rect({b.x,b.y,4.f,b.h},accent);
        to_.icon("st_open",{b.x+18.f,b.y+16.f,36.f,36.f},white);
        to_.text("OPENS IN SETUP",b.x+66.f,b.y+14.f,tiny_text,quiet);
        to_.text(what,b.x+66.f,b.y+34.f,{Face::condensed,19.f,0.6f},white);
    }

    // The points as a badge: "PP" on colour, the figure beside it. Returns its width.
    float badge(float right,float y,const std::string& points) {
        const TextStyle style{Face::condensed,18.f,0.4f};
        const float w=std::round(to_.measure(points,style)+20.f),all=w+38.f;
        to_.rect({right-all,y,all,34.f},accent);
        to_.rect({right-w-2.f,y+2.f,w,30.f},ink);
        to_.text("PP",right-w-20.f,middle(y,34.f,15.f),{Face::condensed,15.f,0.2f},ink,Align::centre);
        to_.text(points,right-w*0.5f-2.f,middle(y,34.f,18.f),style,white,Align::centre);
        return all;
    }
    static std::string whole(float v) {return std::to_string(int(v+0.5f));}
    static float hp(float kw) noexcept {return kw*1.34102f;}
    static float mph(float mps) noexcept {return mps*2.23694f;}
    // An arrow with how much; nothing for no change.
    float change(float by,float x,float y,bool less_is_gain,int decimals=0,Align align=Align::right) {
        const auto text=detail::decimals(std::abs(by),decimals);
        if(std::strtof(text.c_str(),nullptr)==0.f)return 0.f;
        const Colour c=(by>0.f)!=less_is_gain?gain:warning;
        const float w=to_.measure(text,small_text),left=align==Align::left?x:x-w-18.f;
        to_.icon(by>0.f?"st_up":"st_down",{left,y,14.f,14.f},c);
        to_.text(text,left+18.f,y+1.f,small_text,c);
        return w+18.f;
    }
    void car_name(float x,float y,float most) {
        to_.text(capitals(c_.view.maker),x,y,tiny_text,quiet,Align::left,most);
        to_.text(capitals(c_.view.car),x,y+22.f,name_text,white,Align::left,most);
    }
    // The kinds of shop the car suits, marked when this is one of them.
    void suits(float x,float y,float most) {
        const uint64_t mask=c_.view.extras?c_.view.extras->suits:0;
        std::string what;
        for(int k=0;k<shop::shop_kinds;++k)if(mask>>k&1)if(const char* name=shop::specialty_of(k)){
            if(!what.empty())what+=", ";
            what+=name;
        }
        if(what.empty())return;
        const bool here=c_.view.kind&&(mask>>*c_.view.kind&1);
        to_.text("SPECIALIST  "+capitals(what),x,y,tiny_text,here?accent:quiet,Align::left,most);
    }
    struct Figure {const char* label;float now;std::optional<float> with;const char* unit;bool less_is_gain;};
    std::vector<Figure> figures() const {
        const auto& now=c_.view.figures.now;const auto& with=c_.view.figures.with;
        if(!now)return {};
        const auto one=[&](const char* label,const char* unit,auto field,bool less=false){
            return Figure{label,field(*now),with?std::optional<float>(field(*with)):std::nullopt,unit,less};
        };
        return {one("POWER"," hp",[](const CarFigures& f){return hp(f.power_kw);}),one("TORQUE"," Nm",[](const CarFigures& f){return f.torque_nm;}),
                one("WEIGHT"," kg",[](const CarFigures& f){return f.mass_kg;},true),one("TOP SPEED"," mph",[](const CarFigures& f){return mph(f.top_mps);})};
    }
    // The figures one below the other, each with its change.
    float figure_rows(float x,float y,float w,float step) {
        for(const auto& f:figures()){
            to_.text(f.label,x,middle(y,step,15.f),label_text,quiet);
            const float value=to_.text(whole(f.with.value_or(f.now))+f.unit,x+w,middle(y,step,16.f),row_text,white,Align::right);
            if(f.with)change(*f.with-f.now,x+w-std::max(value,86.f)-16.f,middle(y,step,14.f),f.less_is_gain);
            to_.rect({x,y+step-1.f,w,1.f},faint);
            y+=step;
        }
        return y;
    }
    // The car's class, age, seats and state, as the title's card has them.
    void details(float x,float y,float w,float step) {
        const auto& f=c_.view.facts;
        const auto row=[&](const char* label,const std::string& value){
            if(value.empty())return;
            to_.text(label,x,middle(y,step,15.f),label_text,quiet);
            to_.text(capitals(value),x+w,middle(y,step,16.f),row_text,white,Align::right);
            to_.rect({x,y+step-1.f,w,1.f},faint);
            y+=step;
        };
        row("TYPE",f.type);row("ERA",f.era);row("SEATS",f.seats>0?std::to_string(f.seats):std::string{});row("BODY CONDITION",f.condition);
        if(f.type.empty()&&f.era.empty()&&f.condition.empty())to_.text("The car's details are being read",x,y+16.f,small_text,quiet);
    }
    void bars(float x,float y,float w,float step) {
        const auto& v=c_.view;
        if(!v.bars)return;
        for(size_t i=0;i<bar_names.size();++i,y+=step){
            const float a=v.bars->bar[i],b=v.bars_with?v.bars_with->bar[i]:a;
            to_.text(bar_names[i],x,y,label_text,soft);
            to_.text(detail::decimals(b,1),x+w,y,{Face::condensed,17.f,0.4f},white,Align::right);
            change(b-a,x+w-44.f,y,false,1);
            const float low=std::clamp(std::min(a,b)*0.1f,0.f,1.f),high=std::clamp(std::max(a,b)*0.1f,0.f,1.f);
            to_.rect({x,y+25.f,w,6.f},{255,255,255,40});
            to_.rect({x,y+25.f,w*low,6.f},white);
            if(high>low)to_.rect({x+w*low,y+25.f,w*(high-low),6.f},b>a?gain:warning);
            // Out of ten, so in ten.
            for(int k=1;k<10;++k)to_.rect({std::round(x+w*0.1f*float(k))-1.f,y+25.f,2.f,6.f},ink);
        }
    }
    void card() {
        // Over the title's own card when its shop is underneath.
        const bool over=look_.cover;
        const float wide=over?426.f:card_w,x=to_.right(over?1466.f:card_x),in=x+20.f,w=wide-40.f;
        const auto& v=c_.view;
        const auto& now=v.figures.now;const auto& with=v.figures.with;
        // A tab has only the car and its points, and Service nothing that changes.
        const bool only=s_.page==Page::tab&&!over;
        const bool plain=s_.figures==1||!v.bars;
        const Box b=only?Box{x,896.f,wide,96.f}:!over&&plain&&s_.figures!=2?Box{x,632.f,wide,360.f}:Box{x,496.f,wide,496.f};
        panel(b);
        const float points=now?badge(in+w,b.y+32.f,whole((with?*with:*now).points)):0.f;
        car_name(in,b.y+26.f,w-points-16.f);
        if(only)return;
        suits(in,b.y+76.f,w-90.f);
        if(now&&with)change(with->points-now->points,in+w,b.y+76.f,false);
        float y=b.y+104.f;
        to_.rect({x,b.y+94.f,wide,1.f},faint);
        if(s_.figures==2){details(in,y+2.f,w,58.f);return;}
        if(plain){
            if(now)figure_rows(in,y+2.f,w,58.f);
            else to_.text("The car's figures are being read",in,y+18.f,small_text,quiet);
            return;
        }
        bars(in,y+8.f,w,58.f);
        y=b.y+412.f;
        to_.rect({x,y,wide,1.f},faint);
        float at=in;
        for(const auto& f:figures()){
            const std::string unit=capitals(std::string(f.unit+1));
            to_.text(unit,at,y+13.f,tiny_text,quiet);
            to_.text(whole(f.with.value_or(f.now)),at,y+32.f,{Face::condensed,19.f,0.3f},white);
            if(f.with)change(*f.with-f.now,at,y+61.f,f.less_is_gain,0,Align::left);
            at+=w*0.25f+4.f;
        }
    }

    // Setup: the groups across the top, then the car's figures, the settings and
    // what the picked one does.
    void setup() {
        const auto page=page_of(s_,c_);
        const auto& g=c_.view.garage;
        const auto* section=section_of(s_,c_);
        const float left=33.f,right=to_.right(1887.f);
        // The three sheets, up beside the title.
        float at=column+20.f+to_.text("SHEET",column+20.f,72.f,label_text,quiet)+18.f;
        at+=key("btn_lt","PgUp",at,79.f)+10.f;
        for(int i=0;i<sheet_count;++i){
            const bool here=i==g.car.sheet;
            to_.slanted({at,61.f,54.f,36.f},4.f,here?white:Colour{255,255,255,24});
            if(here)to_.rect({std::round(at),101.f,50.f,3.f},accent);
            to_.text(std::string(1,sheet_name(i)),at+27.f,70.5f,tab_text,here?ink:white,Align::centre);
            at+=58.f;
        }
        key("btn_rt","PgDn",at+6.f,79.f);
        // The groups.
        panel({0.f,top_bar,width(),foot-top_bar});
        const auto list=c_.of(Tab::setup);
        const float y=136.f,h=66.f,keys=48.f,w=std::floor((right-left-2.f*keys)/float(std::max<size_t>(list.size(),1)));
        key("btn_lb","Q",left,y+h*0.5f);key("btn_rb","E",right-34.f,y+h*0.5f);
        for(size_t i=0;i<list.size();++i){
            const auto& group=c_.sections[list[i]];
            const Box b{left+keys+w*float(i),y,w-4.f,h};
            const bool here=int(i)==tab_row(s_),shut=!group_open(*group.setup,g.car);
            const Colour c=here?ink:shut?hidden:white;
            to_.rect(b,here?white:fill);
            if(here)to_.rect({b.x,b.y+b.h+3.f,b.w,3.f},accent);
            to_.icon(group.icon,{b.x+(b.w-34.f)*0.5f,b.y+6.f,34.f,34.f},c);
            to_.text(capitals(group.title),b.x+b.w*0.5f,b.y+47.f,{Face::condensed,11.5f,0.4f},c,Align::centre,b.w-8.f);
        }
        const float top=222.f,end=996.f,side=400.f,about=std::min(440.f,(right-left)*0.25f);
        const Box figures_box{left,top,side,end-top},about_box{right-about,top,about,end-top};
        const Box middle_box{left+side+8.f,top,right-left-side-about-16.f,end-top};
        figures_panel(figures_box);
        to_.rect(about_box,{255,255,255,8});
        if(section->setup==SetupGroup::gears){
            // The gearbox's own page also says how it is changed, and switches that.
            constexpr float card=132.f;
            settings(page,{middle_box.x,middle_box.y,middle_box.w,middle_box.h-card-8.f},capitals(section->title));
            manual_card({middle_box.x,middle_box.y+middle_box.h-card,middle_box.w,card});
        }else settings(page,middle_box,capitals(section->title));
        about_panel(page,about_box,section->setup==SetupGroup::gears);
    }
    void figures_panel(Box b) {
        bar({b.x,b.y,b.w,38.f},"THE CAR",false);
        const auto& now=c_.view.figures.now;
        const float in=b.x+4.f,w=b.w-8.f;
        const float points=now?badge(in+w,b.y+62.f,whole(now->points)):0.f;
        car_name(in,b.y+58.f,w-points-16.f);
        if(!now){to_.text("Its figures are being read",in,b.y+130.f,small_text,quiet);return;}
        const float y=figure_rows(in,b.y+116.f,w,52.f);
        bars(in,y+26.f,w,58.f);
    }
    void manual_card(Box b) {
        const auto& v=c_.view;
        bar({b.x,b.y,b.w,38.f},"GEAR CHANGE",false);
        to_.rect({b.x,b.y+38.f,b.w,b.h-38.f},fill);
        const char* state=!v.manual_available?"NOT AVAILABLE":v.manual_on?"MANUAL":"AUTOMATIC";
        to_.text(state,b.x+16.f,b.y+58.f,name_text,v.manual_on?accent:white);
        const std::string how=v.manual_on?"; shifts up, ' down; ' from 1st at a stop is reverse. Alt is the clutch.":
            "The gearbox shifts for itself. In manual, ; shifts up and ' down.";
        to_.paragraph(how,b.x+16.f,b.y+94.f,row_text,soft,b.w-32.f,28.f,1);
        if(v.manual_available)to_.text("WHILE DRIVING: "+v.manual_key,b.x+b.w-16.f,b.y+62.f,label_text,quiet,Align::right);
    }
    void settings(const SetupPage& page,Box b,const std::string& title) {
        to_.rect({b.x,b.y,b.w,38.f},accent);
        const TextStyle heading{Face::condensed,16.f,0.8f};
        to_.text(title,b.x+16.f,b.y+11.f,heading,ink);
        if(!page.ready||!page.locked.empty()){
            to_.icon(page.ready?"st_locked":"set_engine",{b.x+b.w*0.5f-48.f,b.y+190.f,96.f,96.f},hidden);
            to_.text(page.ready?page.locked:"Reading the car...",b.x+b.w*0.5f,b.y+316.f,row_text,white,Align::centre,b.w-60.f);
            return;
        }
        const bool axles=std::any_of(page.rows.begin(),page.rows.end(),[](const SetupRow& r){return r.axles();});
        const float names=axles?246.f:240.f,gap=6.f,half=std::floor((b.w-names-gap)*0.5f),cells=b.x+names;
        if(axles){
            to_.text("FRONT",cells+16.f,b.y+11.f,heading,ink);
            to_.text("REAR",cells+half+gap+16.f,b.y+11.f,heading,ink);
        }
        const float first=b.y+44.f,step=std::min(pitch,(b.h-48.f)/float(page.rows.size())),h=step-4.f;
        std::optional<std::pair<const SetupCell*,Box>> picked;
        for(size_t i=0;i<page.rows.size();++i){
            const auto& row=page.rows[i];
            const float y=first+step*float(i);
            const bool here=int(i)==s_.setup_row;
            to_.rect({b.x,y,names-gap,h},here?Colour{255,255,255,40}:fill);
            const auto style=fit(row.name,names-36.f);
            to_.text(row.name,b.x+16.f,middle(y,h,style.cap),style,here?white:soft,Align::left,names-36.f);
            for(int k=0;k<2;++k){
                const auto& part=row.cell[size_t(k)];
                if(!part.used)continue;
                const Box at{cells+float(k)*(half+gap),y,row.axles()?half:b.x+b.w-cells,h};
                if(here&&(k==1)==(row.axles()&&s_.axle==1))picked={&part,at};
                else {to_.rect(at,here?Colour{255,255,255,30}:fill);cell(part,at,false);}
            }
        }
        // Empty places, so a short page is the same shape as a full one.
        for(float y=first+step*float(page.rows.size());y+h<=b.y+b.h;y+=step)to_.rect({b.x,y,b.w,h},{255,255,255,6});
        if(picked){
            if(picked->first->open)focus(picked->second);
            else to_.outline(picked->second,2.f,accent);
            cell(*picked->first,picked->second,picked->first->open);
        }
    }
    // A value: a slider with its figure at the right, or a choice with arrows.
    void cell(const SetupCell& c,Box b,bool here) {
        const Colour text=here?ink:c.open?white:hidden;
        const float cap=middle(b.y,b.h,16.f),y=b.y+b.h*0.5f;
        const TextStyle style{Face::plain,16.f,0.2f};
        if(!c.slider||!c.open){
            to_.text(c.text,b.x+(here?44.f:16.f),cap,style,text,Align::left,b.w-(here?88.f:32.f));
            if(here){
                to_.shape("arrow_right",{b.x+12.f,y-11.f,22.f,22.f},text,3.14159265f);
                to_.icon("arrow_right",{b.x+b.w-34.f,y-11.f,22.f,22.f},text);
            }
            return;
        }
        const float words=std::max(b.w*0.32f,96.f);
        to_.text(c.text,b.x+b.w-16.f,cap,style,text,Align::right,words-16.f+(b.w>500.f?40.f:0.f));
        const float x=b.x+20.f,w=b.w-words-40.f-(b.w>500.f?40.f:0.f);
        to_.rect({x,y-2.f,w,4.f},here?Colour{24,24,33,70}:Colour{255,255,255,60});
        to_.rect({x,y-2.f,w*c.at,4.f},accent);
        // The car's own stays marked once the value has left it.
        if(c.changed)to_.shape("circle",{x+w*c.own-6.f,y-6.f,12.f,12.f},here?Colour{120,118,130}:quiet);
        to_.shape("circle",{x+w*c.at-10.f,y-10.f,20.f,20.f},accent);
        to_.shape("circle",{x+w*c.at-5.5f,y-5.5f,11.f,11.f},here?white:ink);
    }
    void about_panel(const SetupPage& page,Box b,bool gears) {
        bar({b.x,b.y,b.w,38.f},"WHAT IT DOES",false);
        const float in=b.x+18.f,w=b.w-36.f;
        if(!page.locked.empty()||size_t(s_.setup_row)>=page.rows.size()){
            to_.paragraph(page.for_sale?"Buy the part in this shop to open these settings.":"",in,b.y+66.f,row_text,soft,w,32.f,4);
            return;
        }
        const auto& row=page.rows[size_t(s_.setup_row)];
        to_.text(capitals(row.name),in,b.y+62.f,name_text,white,Align::left,w);
        const size_t lines=to_.paragraph(row.help,in,b.y+102.f,row_text,soft,w,32.f,4);
        const auto* at=cell_of(s_,page);
        if(at&&at->slider&&at->open){
            // What each way means.
            const float y=b.y+126.f+32.f*float(lines);
            to_.shape("arrow_right",{in-4.f,y,20.f,20.f},accent,3.14159265f);
            to_.text(capitals(row.low),in+22.f,y+3.f,label_text,white);
            to_.icon("arrow_right",{in+w-16.f,y,20.f,20.f},accent);
            to_.text(capitals(row.high),in+w-22.f,y+3.f,label_text,white,Align::right);
        }
        if(gears)graph({b.x,b.y+b.h-330.f,b.w,330.f});
    }
    // Speed across, revs up, a line for each gear.
    void graph(Box b) {
        GearPanel panel{};panel.view=c_.view.setup.gears;panel.selected=unsigned(s_.setup_row);
        const auto g=graph_data(panel);
        if(!graph_drawable(g))return;
        to_.rect({b.x,b.y,b.w,1.f},faint);
        const float x=b.x+46.f,y=b.y+24.f,w=b.w-64.f,h=b.h-74.f;
        const float sx=w/(plot_right-plot_left),sy=h/(plot_bottom-plot_top);
        const auto at=[&](float px,float py){return std::pair{x+(px-plot_left)*sx,y+(py-plot_top)*sy};};
        for(int i=0;i<=8;++i)to_.rect({std::round(x+w*float(i)*0.125f),y,1.f,h},{255,255,255,22});
        const float rpm=g.redline_rad*9.5492966f;
        for(int i=0;float(i)*1000.f<rpm;++i)to_.rect({x,std::round(at(0.f,graph_y(float(i)*1000.f/rpm)).second),w,1.f},{255,255,255,22});
        const float red=std::round(at(0.f,graph_y(1.f)).second);
        to_.rect({x,red-1.f,w,2.f},warning);
        for(const bool chosen:{false,true})for(int i=0;i<g.current.gears;++i){
            if((i==g.selected)!=chosen)continue;
            auto line=gear_line(g,i);
            if(line.x0>=plot_right)continue;
            // A gear longer than the graph ends at its edge.
            const bool whole_line=line.x1<=plot_right;
            if(!whole_line){line.y1=line.y0+(line.y1-line.y0)*(plot_right-line.x0)/(line.x1-line.x0);line.x1=plot_right;}
            const auto [x0,y0]=at(line.x0,line.y0);
            const auto [x1,y1]=at(line.x1,line.y1);
            to_.line(x0,y0,x1,y1,chosen?3.5f:2.f,chosen?accent:soft);
            if(whole_line&&chosen)to_.shape("circle",{x1-6.f,y1-6.f,12.f,12.f},accent);
        }
        to_.text(whole(rpm/1000.f),x-10.f,red-6.f,tiny_text,quiet,Align::right);
        to_.text("0",x-10.f,y+h-10.f,tiny_text,quiet,Align::right);
        to_.text(whole(graph_axis(g)*0.5f),x+w*0.5f,y+h+12.f,tiny_text,quiet,Align::centre);
        to_.text(whole(graph_axis(g))+" MPH",x+w,y+h+12.f,tiny_text,quiet,Align::right);
        to_.text("RPM X1000",x,b.y+b.h-38.f,tiny_text,quiet);
    }

    // A button of the title's, or a key drawn as one; returns its width. `x` is
    // its left edge, `y` its middle.
    float key(const char* pad,const char* name,float x,float y,Colour c=white) {
        const float w=key_width(pad,name);
        if(look_.pad)if(const auto size=to_.button_size(pad,30.f)){
            to_.button(pad,{x,y-size->h*0.5f,size->w,size->h},c);
            return size->w;
        }
        const char* text=look_.pad?letter(pad):name;
        if(look_.pad&&round(pad)){
            to_.shape("circle",{x,y-14.f,28.f,28.f},c);
            if(!*text){to_.rect({x+7.f,y-2.5f,14.f,5.f},ink);to_.rect({x+11.5f,y-7.f,5.f,14.f},ink);return w;}
            const TextStyle letters{Face::heavy,text[1]?9.5f:12.5f,0.f};
            to_.text(text,x+14.f,y-letters.cap*0.5f,letters,ink,Align::centre);
            return w;
        }
        const TextStyle style{Face::heavy,11.5f,0.3f};
        to_.rect({x+3.f,y-11.f,w-6.f,22.f},c);to_.rect({x,y-8.f,w,16.f},c);
        for(const float cx:{x,x+w-6.f})for(const float cy:{y-11.f,y+5.f})to_.shape("circle",{cx,cy,6.f,6.f},c);
        to_.text(text,x+w*0.5f,y-5.75f,style,ink,Align::centre);
        return w;
    }
    float key_width(const char* pad,const char* name) const {
        if(look_.pad)if(const auto size=to_.button_size(pad,30.f))return size->w;
        if(look_.pad&&round(pad))return 28.f;
        return std::round(std::max(32.f,to_.measure(look_.pad?letter(pad):name,{Face::heavy,11.5f,0.3f})+16.f));
    }
    static bool round(std::string_view pad) noexcept {return pad.size()==5||pad=="btn_r3"||pad=="btn_dpad_lr";}
    // Until the title's own button pictures are there.
    static const char* letter(std::string_view pad) noexcept {
        constexpr std::array<std::pair<std::string_view,const char*>,10> names{{{"btn_a","A"},{"btn_b","B"},{"btn_x","X"},{"btn_y","Y"},
            {"btn_lb","LB"},{"btn_rb","RB"},{"btn_lt","LT"},{"btn_rt","RT"},{"btn_r3","R3"},{"btn_dpad_lr",""}}};
        for(const auto& [id,text]:names)if(id==pad)return text;
        return "?";
    }
    struct Hint {const char *word,*pad,*name;bool off{};};
    void hints() {
        std::vector<Hint> out;
        const auto* item=highlighted(s_,c_);
        const auto* section=section_of(s_,c_);
        if(s_.confirm){
            out={{"SELECT","btn_a","Enter"},{"CANCEL","btn_b","Bksp"}};
        }else if(s_.page==Page::setup){
            const auto page=page_of(s_,c_);
            if(section&&section->setup==SetupGroup::gears&&c_.view.manual_available)
                out.push_back({c_.view.manual_on?"SWITCH TO AUTOMATIC":"SWITCH TO MANUAL","btn_r3","C",!c_.view.garage.parked});
            if(!page.locked.empty()){
                if(page.for_sale&&!c_.view.setup_only)out.push_back({"GO TO SHOP","btn_a","Enter"});
            }else if(const auto* at=cell_of(s_,page)){
                out.push_back({"CHANGE","btn_dpad_lr","< >",!at->open||!c_.view.garage.parked});
                if(page.rows[size_t(s_.setup_row)].axles())out.push_back({s_.axle?"TO FRONT":"TO REAR","btn_a","Enter"});
                out.push_back({"RESET","btn_x","Space",!at->changed});
                out.push_back({"RESET ALL","btn_y","F"});
            }
        }else{
            if(c_.view.can_rev&&s_.page!=Page::tab&&s_.tab==Tab::performance)out.push_back({"REV","btn_rt","W"});
            if(section&&section->types&&s_.page!=Page::tab){out.push_back({"","btn_lb","Q"});out.push_back({"PAINT TYPE","btn_rb","E"});}
            if(s_.page!=Page::tab)out.push_back({"CAMERA","btn_r3","C"});
            if(item){
                if(can_remove(*item,c_.view))out.push_back({"REMOVE","btn_x","Space"});
                else out.push_back({item->price?"BUY":item->kind==Item::Kind::part||item->kind==Item::Kind::look?"FIT":"SELECT","btn_a","Enter",
                                    !status_of(*item,c_.view).can});
            }else if(section)out.push_back({"SELECT","btn_a","Enter"});
            if(s_.page!=Page::tab)out.push_back({s_.figures==1?"DETAILS":s_.figures==2?"STATS":"FIGURES","btn_y","F"});
        }
        if(!s_.confirm)out.push_back({s_.page==Page::tab?"EXIT":"BACK","btn_b","Bksp"});
        if(s_.page==Page::setup&&!c_.view.garage.parked)to_.text("Park to change",33.f,1038.f,row_text,warning);
        // Laid from the right edge.
        float x=to_.right(1880.f);
        const float y=1046.f;
        for(size_t i=out.size();i--;){
            const auto& h=out[i];
            const Colour c=h.off?hidden:white;
            x-=key_width(h.pad,h.name);key(h.pad,h.name,x,y,c);
            x-=10.f;x-=to_.text(h.word,x,y-7.75f,hint_text,c,Align::right)+24.f;
        }
    }

    // What it costs and what it changes, then yes or no.
    void confirm() {
        const auto asked=asked_about(s_,c_);
        if(!asked)return;
        const auto* item=&*asked;
        const int total=item->price+item->restore;
        to_.rect({0.f,0.f,width(),foot},dim);
        const auto& now=c_.view.figures.now;const auto& with=c_.view.figures.with;
        const bool table=now&&with;
        const float w=660.f,x=std::round((width()-w)*0.5f),line_h=46.f;
        const float note_h=item->note.empty()?0.f:56.f;
        const float h=44.f+76.f+(table?34.f+5.f*line_h:0.f)+note_h+20.f+2.f*pitch+12.f;
        float y=std::round((1080.f-h)*0.5f-20.f);
        to_.rect({x-8.f,y-8.f,w+16.f,h+16.f},{ink.r,ink.g,ink.b,255});
        const bool service=item->kind==Item::Kind::wash||item->kind==Item::Kind::repair||item->kind==Item::Kind::restore||
            item->kind==Item::Kind::strip||item->kind==Item::Kind::put_back||s_.removing||item->kind==Item::Kind::own_look;
        to_.rect({x,y,w,44.f},accent);
        to_.text(s_.removing?"REMOVE":service?"PAY":total?"BUY AND FIT":"FIT",x+w*0.5f,y+13.f,{Face::condensed,18.f,0.8f},ink,Align::centre);
        y+=44.f;
        to_.text(capitals(item->name),x+20.f,y+27.f,name_text,white,Align::left,w-40.f);
        y+=76.f;
        if(table){
            const float before=x+w-330.f,after=x+w-140.f,end=x+w-20.f;
            to_.rect({x,y,w,34.f},{255,255,255,38});
            to_.text("NOW",before,y+10.f,tiny_text,soft,Align::right);
            to_.text("AFTER",after,y+10.f,tiny_text,soft,Align::right);
            y+=34.f;
            auto rows=figures();
            rows.insert(rows.begin(),Figure{"PERFORMANCE POINTS",now->points,with->points,"",false});
            for(const auto& f:rows){
                to_.text(f.label,x+20.f,middle(y,line_h,15.f),label_text,soft);
                to_.text(whole(f.now)+f.unit,before,middle(y,line_h,16.f),row_text,quiet,Align::right);
                to_.text(whole(*f.with)+f.unit,after,middle(y,line_h,16.f),row_text,white,Align::right);
                change(*f.with-f.now,end,middle(y,line_h,14.f),f.less_is_gain);
                to_.rect({x,y+line_h-1.f,w,1.f},faint);
                y+=line_h;
            }
        }
        if(note_h>0.f){
            to_.paragraph(item->note,x+20.f,y+14.f,small_text,warning,w-40.f,22.f,2);
            y+=note_h;
        }
        y+=20.f;
        const bool bank=money::from_bank(item->price);
        const auto& g=c_.view.garage;
        const auto answer=[&](int i,bool here){
            const Box b{x,y+pitch*float(i),w,row_h};
            if(here)focus(b);else to_.rect(b,fill);
            const Colour c=here?ink:white;
            if(i){to_.text("CANCEL",b.x+20.f,middle(b.y,b.h,18.f),{Face::condensed,18.f,0.8f},c);return;}
            to_.text(!total?"YES":service?"PAY":"BUY",b.x+20.f,middle(b.y,b.h,18.f),{Face::condensed,18.f,0.8f},c);
            if(!total)return;
            const float cost=to_.text(money::text_of(total),b.x+b.w-20.f,middle(b.y,b.h,20.f),{Face::condensed,20.f,0.5f},c,Align::right);
            to_.icon(bank?"st_bank":"st_cash",{b.x+b.w-cost-60.f,b.y+(b.h-30.f)*0.5f,30.f,30.f},c);
            to_.text(std::string(bank?"BuckMe ":"Cash ")+money::text_of(bank?g.balance.bank:g.balance.cash),b.x+90.f,middle(b.y,b.h,13.5f),small_text,
                     here?Colour{24,24,33,170}:quiet);
        };
        answer(s_.refuse?0:1,false);answer(s_.refuse?1:0,true);
    }
    const Screen& s_;const Catalog& c_;const Look& look_;Canvas& to_;
};
}
void paint(const Screen& s,const Catalog& c,const Look& look,Canvas& to) {
    Screen here=s;settle(here,c);
    Painter(here,c,look,to).all();
}
}
