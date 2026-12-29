// The new shop end to end without the game: a stand-in title with the three
// sprite functions, a stand-in loader table, and a host that notes every call.
#include "gt_auto_control.hpp"
#include "input_hold.hpp"
#include "shop_sample.hpp"
#include "shop_ui.hpp"
#include <windows.h>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>

using namespace motorsport;
using namespace motorsport::shopui;
using shopsample::sample;
namespace {
void require(bool ok,const std::string& why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool near_to(float a,float b,float by=0.02f){return std::abs(a-b)<=by;}

// ---- the title: its list, and what it does with a sprite call
constexpr uint32_t add_rva=0x029e31f0,draw_rva=0x001e9ff0,one_rva=0x029e3220;
constexpr uint64_t sheet_key=0x5555,font_key=0x6666;
uint8_t* title=nullptr;
alignas(16) uint8_t game_list[0x7d08];
std::vector<uint64_t> drawn;
uint8_t* fake_add(uint8_t* list) {
    uint32_t& count=*reinterpret_cast<uint32_t*>(list+0x7d00);
    return count>=400?nullptr:list+0x50*count++;
}
void fake_one(uint8_t* entry,uint32_t,uint32_t) {uint64_t key;std::memcpy(&key,entry,8);drawn.push_back(key);}
using One=void(*)(uint8_t*,uint32_t,uint32_t);
void fake_draw(uint8_t* list,uint32_t a,uint32_t b) {
    for(uint32_t i=0;i<*reinterpret_cast<uint32_t*>(list+0x7d00);++i)reinterpret_cast<One>(title+one_rva)(list+0x50*i,a,b);
}
void put(uint32_t rva,const std::vector<uint8_t>& code) {
    VirtualAlloc(title+(rva&~0xfffu),((rva&0xfff)+code.size()+0xfff)&~size_t(0xfff),MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    std::memcpy(title+rva,code.data(),code.size());
}
void call_to(std::vector<uint8_t>& code,const void* function,bool jump) {
    code.insert(code.end(),{0x48,0xb8});
    const auto address=reinterpret_cast<uint64_t>(function);
    for(int i=0;i<8;++i)code.push_back(uint8_t(address>>(8*i)));
    code.insert(code.end(),{0xff,uint8_t(jump?0xe0:0xd0)});
}
void build_title() {
    title=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x0a000000,MEM_RESERVE,PAGE_NOACCESS));
    require(title!=nullptr,"room for the stand-in title");
    std::vector<uint8_t> add{0x8b,0x91,0x00,0x7d,0x00,0x00,0x48,0x81,0xfa,0x8f,0x01,0x00,0x00};
    call_to(add,reinterpret_cast<const void*>(&fake_add),true);put(add_rva,add);
    std::vector<uint8_t> draw{0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x20};
    call_to(draw,reinterpret_cast<const void*>(&fake_draw),false);
    draw.insert(draw.end(),{0x48,0x83,0xc4,0x20,0x5b,0x5f,0x5e,0x41,0x5e,0x41,0x5f,0xc3});put(draw_rva,draw);
    std::vector<uint8_t> one{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x48,0x83,0xec,0x28};
    call_to(one,reinterpret_cast<const void*>(&fake_one),false);
    one.insert(one.end(),{0x48,0x83,0xc4,0x28,0x41,0x5c,0x41,0x5d,0x41,0x5e,0x41,0x5f,0xc3});put(one_rva,one);
}
size_t frame_of(uint64_t key) {
    drawn.clear();
    reinterpret_cast<One>(title+draw_rva)(game_list,0,0);
    size_t n=0;for(const uint64_t k:drawn)n+=k==key;return n;
}

// ---- the host
std::map<uint64_t,int> calls;
std::set<uint32_t> buttons,blocked;
std::set<int> keys;
std::map<uint32_t,float> axes;
bool any_key(){return !keys.empty();}
bool key_down(int vk){return keys.count(vk)!=0;}
struct Cam {bool made{},active{},rendering{};vise::Vec3 at{},turn{};float fov{};} cam;
float hood=0.f;
int64_t wallet=7620,bank=90383;
vise_status_t VISE_CALL host_capability(void*,vise_str_view_t,int32_t* out){*out=1;return VISE_OK;}
void VISE_CALL host_log(void*,vise_log_level_t,vise_str_view_t){}
constexpr uint64_t sprite_hash=0x9F47B86CD5A28148ull,cash_hash=0xca5;
vise_status_t VISE_CALL host_resolve(void*,vise_str_view_t name,uint64_t* out) {
    const std::string n(name.data,name.len);
    if(n=="GRAPHICS::_DRAW_SCRIPT_SPRITE_WITH_UV")*out=sprite_hash;
    else if(n=="VISE::_ADD_CASH")*out=cash_hash;
    else return VISE_ERR_NOT_SUPPORTED;
    return VISE_OK;
}
vise::Vec3 vec_of(const vise_native_ctx_v1& c,int at) {
    const auto f=[](uint64_t v){return std::bit_cast<float>(uint32_t(v));};
    return {f(c.args[at]),f(c.args[at]>>32),f(c.args[at+1])};
}
vise_status_t VISE_CALL host_invoke(void*,uint64_t hash,vise_native_ctx_v1* c) {
    namespace N=vise::natives;
    ++calls[hash];c->return_count=0;
    const auto give=[c](uint64_t v){c->returns[0]=v;c->return_count=1;};
    const auto real=[c](int at){return std::bit_cast<float>(uint32_t(c->args[at]));};
    if(hash==sprite_hash){
        require(c->arg_count==15,"a sprite call's fifteen arguments");
        if(uint8_t* entry=reinterpret_cast<uint8_t*(*)(uint8_t*)>(title+add_rva)(game_list))std::memcpy(entry,&c->args[0],8);
    }else if(hash==N::PAD::IS_CONTROL_PRESSED)give(buttons.count(uint32_t(c->args[1]))&&!blocked.count(uint32_t(c->args[1])));
    else if(hash==N::PAD::GET_CONTROL_NORMAL)give(std::bit_cast<uint32_t>(axes.count(uint32_t(c->args[1]))?axes[uint32_t(c->args[1])]:0.f));
    else if(hash==N::PAD::DISABLE_CONTROL_ACTION)blocked.insert(uint32_t(c->args[1]));
    else if(hash==N::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION){
        *reinterpret_cast<int32_t*>(c->args[0])=2560;*reinterpret_cast<int32_t*>(c->args[1])=1440;
    }else if(hash==N::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS){
        // The car stands at 100, 200, 10 and faces along +y.
        const auto o=vec_of(*c,2);
        c->returns[0]=uint64_t(std::bit_cast<uint32_t>(100.f+o.x))|(uint64_t(std::bit_cast<uint32_t>(200.f+o.y))<<32);
        c->returns[1]=std::bit_cast<uint32_t>(10.f+o.z);c->return_count=2;
    }else if(hash==N::CAMERA::CREATE_CAMERA_WITH_PARAMS){
        require(c->arg_count==8&&!cam.made,"one camera, its eight arguments");
        cam.made=true;cam.at=vec_of(*c,1);cam.turn=vec_of(*c,3);cam.fov=real(5);give(77);
    }else if(hash==N::CAMERA::SET_CAM_COORD){require(c->args[0]==77,"our camera");cam.at=vec_of(*c,1);}
    else if(hash==N::CAMERA::SET_CAM_ROT)cam.turn=vec_of(*c,1);
    else if(hash==N::CAMERA::SET_CAM_FOV)cam.fov=real(1);
    else if(hash==N::CAMERA::SET_CAM_ACTIVE)cam.active=c->args[1]!=0;
    else if(hash==N::CAMERA::RENDER_SCRIPT_CAMS)cam.rendering=c->args[0]!=0;
    else if(hash==N::CAMERA::DESTROY_CAM){require(!cam.rendering&&!cam.active,"not in use when it goes");cam=Cam{};}
    else if(hash==N::VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO){require(c->args[2]==4,"the hood");give(std::bit_cast<uint32_t>(hood));}
    else if(hash==N::VEHICLE::SET_VEHICLE_DOOR_OPEN)hood=1.f;
    else if(hash==N::VEHICLE::SET_VEHICLE_DOOR_SHUT)hood=0.f;
    else if(hash==cash_hash){int64_t& purse=uint32_t(c->args[0])==gtauto::wallet_path?wallet:bank;purse+=int64_t(c->args[1]);give(uint64_t(purse));}
    return VISE_OK;
}
vise::Host host() {
    static vise_host_api_v1 api{};
    api.size=sizeof(api);api.abi_major=1;api.abi_minor=1;
    api.log=host_log;api.query_capability=host_capability;api.invoke_native=host_invoke;api.resolve_native_name=host_resolve;
    return vise::Host(&api);
}
constexpr vise::NativeHandle the_car{11,12};
uint64_t now=10000;
std::optional<Command> tick(ShopUi& ui,bool front=true,bool stay=true) {now+=20;blocked.clear();return ui.frame({now,front,stay,the_car});}
// One press: down for a tick, then up.
std::optional<Command> press(ShopUi& ui,int vk) {
    keys={vk};auto out=tick(ui);keys.clear();
    if(!out)out=tick(ui);
    return out;
}
uint32_t of(Action a,int family=0) {for(const auto& b:bindings)if(b.action==a)return b.pad[size_t(family)];return 0;}

void names() {
    require(action_hash("INPUT_GAME_MENU_UP")==0x911cb09e&&action_hash("INPUT_FRONTEND_ACCEPT")==0xc7b5340a&&action_hash("INPUT_LOOK_LR")==0xa987235f,
            "actions are hashed as the title hashes them");
    for(const auto& b:bindings)for(const uint32_t hash:b.pad)for(const uint32_t off:blocked_actions)require(hash!=off,"nothing read is switched off");
    for(const uint32_t off:blocked_actions)require(off!=look_across&&off!=look_down,"nor the stick");
    for(const uint32_t view:view_button)for(const uint32_t off:blocked_actions)require(view!=off,"nor View");
    for(const uint32_t off:chord_blocked)for(const uint32_t view:view_button)require(view!=off,"View stays readable with the right stick held");
    for(const uint32_t off:chord_blocked)for(const uint32_t stick:stick_held)require(stick!=off,"and the stick stays held");
    for(const uint32_t off:chord_blocked)for(const auto& b:bindings)for(const uint32_t hash:b.pad)require(hash!=off,"and so do the buttons");
    std::set<int> held(held_keys.begin(),held_keys.end());
    for(const auto& b:bindings)for(const int vk:b.keys)require(!vk||held.count(vk),"every key of the shop's is kept from the title");
    require(7+menu_keys.size()+held_keys.size()<=InputHold{}.keys.size(),"and the host takes them all");
    ShopHold hold;InputHold one,two,three;
    const auto down=[](int vk){return vk==0x08&&keys.count(0x08);};
    keys={0x08};hold.update(one,true,held_keys,down);hold.update(two,false,held_keys,down);
    keys.clear();hold.update(three,false,held_keys,down);
    require(one.count==held_keys.size()&&two.count==held_keys.size()&&!three.count,"the key that closed the shop is kept until let go");
    const auto cars=read_car_names("81bdc927ee9c8d03 Vapid|'70 Ganado\nzz Bad|x\n12 |Azure\n13 none\n");
    require(cars.size()==2&&cars.at(0x81bdc927ee9c8d03ull)==std::pair{std::string("Vapid"),std::string("'70 Ganado")}&&cars.at(0x12).first.empty(),"the cars' names");
}
void reading() {
    Reader r;
    const auto button=[](uint32_t hash){return buttons.count(hash)!=0;};
    buttons={of(Action::select,2)};
    auto got=r.read(key_down,button,false,1000);
    require(got.action==Action::select&&got.pad,"a button from any family");
    // Larp turns Space into a button of its own: only the key counts.
    keys={0x20};got=r.read(key_down,button,true,1010);
    require(got.action==Action::remove&&!got.pad,"the key, not what the title makes of it");
    keys.clear();got=r.read(key_down,button,false,1200);
    require(got.action==Action::none&&got.any,"nor the button that outlasts it");
    got=r.read(key_down,button,false,1400);require(got.action==Action::select,"until a while later");
    buttons.clear();
}
void views() {
    const View a=view_of(Camera::side),b=view_of(Camera::rear);
    require(near_to(between(a,b,0.f).right,a.right)&&near_to(between(a,b,1.f).forward,b.forward),"from one view to the other");
    for(int from=0;from<10;++from)for(int to=0;to<10;++to){
        const View x=view_of(Camera(from)),y=view_of(Camera(to));
        if(Camera(from)==Camera::inside||Camera(to)==Camera::inside)continue;
        for(float t=0.f;t<=1.f;t+=0.1f){const View v=between(x,y,t);require(std::hypot(v.right,v.forward)>1.8f,"round the car, never through it");}
    }
    const View round=turned(view_of(Camera::front),90.f,0.f);
    require(near_to(round.right,-4.6f)&&near_to(round.forward,0.f)&&near_to(turn_between(round.yaw,270.f),0.f),"a quarter turn round the car");
    require(near_to(turned(view_of(Camera::inside),40.f,0.f).right,0.1f),"in the seat only the look turns");
}
void money_paths() {
    gtauto::Cash cash;require(cash.bind(host()),"the loader's cash command");
    wallet=7620;bank=90383;
    auto paid=cash.pay(host(),20000,true);
    require(paid&&paid->bank==20000&&wallet==7620&&bank==70383,"20,000 from the bank alone");
    cash.refund(host(),*paid);require(bank==90383&&wallet==7620,"and back to the bank");
    paid=cash.pay(host(),250,true);require(paid&&wallet==7370&&bank==90383,"250 from cash");
    cash.refund(host(),*paid);require(wallet==7620,"and back");
    wallet=100;require(!cash.pay(host(),250,true)&&wallet==100&&bank==90383,"never the other purse");
    paid=cash.pay(host(),250);require(paid&&paid->cash==100&&paid->bank==150,"GT Auto's own pages still split");
    wallet=7620;bank=90383;
}
void session() {
    ShopUi ui(host(),{key_down,any_key});
    std::vector<uint8_t> before(title+draw_rva,title+draw_rva+16),before_add(title+add_rva,title+add_rva+16);
    require(!ui.prepare(reinterpret_cast<uintptr_t>(title),now)&&!ui.start(),"without the loader's table nothing opens");
    require(LoadLibraryW(L"vise_core.dll")!=nullptr,"the stand-in loader (built from spritetest/fake_core.cpp)");
    now+=1001;require(!ui.prepare(reinterpret_cast<uintptr_t>(title),now),"the fonts are being made");
    require(!ui.prepare(reinterpret_cast<uintptr_t>(title),now+10),"not asked again at once");
    now+=1001;require(ui.prepare(reinterpret_cast<uintptr_t>(title),now)&&ui.ready(),"then it can draw: "+ui.status());
    require(std::memcmp(title+draw_rva,before.data(),16)!=0,"the title's draw is hooked");
    require(frame_of(font_key)==0&&!calls[vise::natives::PAD::DISABLE_CONTROL_ACTION],"closed, it draws and blocks nothing");

    require(ui.start()&&ui.open(),"open");
    require(!tick(ui)&&frame_of(font_key)==0&&!cam.made,"nothing shows before the car is known");
    ui.see(sample());tick(ui);
    require(frame_of(font_key)>100&&frame_of(sheet_key)>30,"the page is drawn, letters and boxes");
    require(*reinterpret_cast<uint32_t*>(game_list+0x7d00)==0,"without a place of the title's own list");
    require(blocked.size()==blocked_actions.size(),"the title's actions are switched off each tick");
    require(cam.made&&cam.active&&cam.rendering&&near_to(cam.at.x,96.9f)&&near_to(cam.at.y,204.f)&&near_to(cam.at.z,11.3f),"the camera stands off the left front");
    // It looks back at the car: down the right and to the rear.
    require(near_to(cam.turn.x,-10.f*radians)&&near_to(cam.turn.z,-140.f*radians),"and looks at it");

    // Performance, Turbo, by keys.
    require(ui.status().find("tab=PERFORMANCE")!=std::string::npos,"the first tab");
    press(ui,0x28);press(ui,0x0d);
    require(ui.status().find("section=Turbo")!=std::string::npos&&ui.part()==find_part("supercharger"),"into the turbo kits, on the one fitted: "+ui.status());
    for(int i=0;i<40;++i)tick(ui);
    require(hood==1.f&&near_to(cam.at.z,12.2f)&&near_to(cam.fov,47.f),"the hood opens and the camera is over the engine");
    press(ui,0x26);press(ui,0x26);press(ui,0x26);
    require(ui.part()==find_part("turbo-high")&&!ui.tried(),"a part of ours is compared, not tried on");
    require(!press(ui,0x0d),"a price is asked about");
    const auto buy=press(ui,0x0d);
    require(buy&&std::get<GarageChange>(*buy).value==int(*find_part("turbo-high")),"and paid on the second press");
    require(!press(ui,0x58)&&!press(ui,0x0d)&&!press(ui,0x0d),"nothing more until what came of it is seen");
    auto after=sample();
    after.garage.car.owned|=part_bit(*find_part("turbo-high"));
    after.garage.car.fitted=(after.garage.car.fitted&~part_bit(*find_part("supercharger")))|part_bit(*find_part("turbo-high"));
    ui.see(after);tick(ui);
    const auto off=press(ui,0x20);
    require(off&&std::get<GarageChange>(*off).value==int(*find_part("turbo-high")),"Space takes it off");
    ui.see(sample());
    // The pad, and a stick held over.
    now+=400;buttons={of(Action::back)};tick(ui);buttons.clear();tick(ui);
    require(ui.status().find("page=0")!=std::string::npos&&ui.status().find("pad=1")!=std::string::npos,"B goes back, and the hints are the pad's");
    for(int i=0;i<40;++i)tick(ui);
    require(hood==0.f,"the hood it opened is shut again");
    const float still=cam.at.x;
    axes[look_across]=1.f;for(int i=0;i<20;++i)tick(ui);axes.clear();
    require(!near_to(cam.at.x,still,0.3f),"the right stick goes round the car");

    // Away from the window the page stays and takes nothing.
    keys={0x0d};tick(ui,false);keys.clear();
    require(ui.open()&&ui.status().find("page=0")!=std::string::npos,"another window's keys are not ours");

    // A parked check presses keys without the window.
    ui.press(Action::tab_right);tick(ui,false);
    require(ui.status().find("tab=WHEELS")!=std::string::npos,"a check's key");
    ui.press(Action::tab_left);tick(ui);

    // A look is tried on.
    press(ui,'E');press(ui,0x28);press(ui,0x0d);press(ui,0x28);press(ui,0x0d);press(ui,0x28);
    require(ui.tried()&&ui.tried()->first==shopsample::rims,"the rim under the row: "+ui.status());

    // Settings: a system is read while its page is up.
    press(ui,0x08);press(ui,0x08);press(ui,'E');
    require(!ui.system(),"not on the tab");
    press(ui,0x0d);require(ui.system()==System::tyres,"the tyres' page is up: "+ui.status());
    const auto grade=press(ui,0x25);
    require(grade&&std::holds_alternative<SetupChange>(*grade),"Left changes the grade");
    ui.see(sample());

    // The car leaves: everything goes back.
    tick(ui,true,false);
    require(!ui.open()&&!cam.made&&hood==0.f&&frame_of(font_key)==0,"closed, with the title's camera and hood back");
    // The button that closed it is kept from the game until it is let go.
    require(ui.start(),"open again");ui.see(sample());tick(ui);
    now+=400;buttons={of(Action::back)};tick(ui);require(!ui.open(),"B on a tab leaves");
    tick(ui);require(!blocked.empty(),"held on, it does nothing in the game");
    buttons.clear();tick(ui);tick(ui);require(blocked.empty(),"then the game has its controls");
    // The hood was open before: it is the player's.
    hood=1.f;ui.start();ui.see(sample());tick(ui);press(ui,0x0d);for(int i=0;i<40;++i)tick(ui);
    ui.close();require(hood==1.f,"a hood found open stays open");hood=0.f;

    // The chord opens a closed shop, whose switches are no longer on.
    blocked.clear();
    buttons={stick_held[0]};require(!ui.chord(),"the right stick alone");
    buttons={stick_held[0],view_button[0]};
    require(ui.chord()&&!ui.chord(),"View while the right stick is held, once");buttons.clear();require(!ui.chord(),"let go");
    buttons={of(Action::camera),view_button[0]};require(!ui.chord(),"a blink on the stick is not a hold");buttons.clear();
    buttons={view_button[0],of(Action::tab_left),of(Action::tab_right,1)};
    require(!ui.chord(),"LB, RB and View are the launcher's");buttons.clear();

    ui.start();ui.see(sample());tick(ui);
    ui.shutdown();
    require(!ui.open()&&!cam.made,"gone while open");
    require(!std::memcmp(title+draw_rva,before.data(),16)&&!std::memcmp(title+add_rva,before_add.data(),16),"the title's code as it was");
    require(frame_of(sheet_key)==0,"and nothing of ours drawn");
}
}
int main() {
    build_title();
    names();reading();views();money_paths();session();
    std::cout<<"shop ui tests passed\n";
}
