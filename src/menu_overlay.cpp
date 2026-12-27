#include "menu_overlay.hpp"
#include "clutch_pedal.hpp"
#include "shop_input.hpp"
#include <string>
#include "host_overlay_client.hpp"
#include <windows.h>
#include <process.h>
#include <atomic>
#include <mutex>
#include <fstream>

namespace {
using namespace motorsport;
std::atomic<bool> stop_requested{},car_moving{},shop_open{};
std::atomic<int> clutch_key{},sound_key{};
std::mutex panel_mutex,input_mutex;
MenuPanel snapshot{};
uint64_t snapshot_ms{};
OverlayFrame frame{};
uint64_t frame_ms{};
MenuKey queued_key=MenuKey::none;
uint64_t key_ms{},key_revision=no_overlay_revision,manual_key_ms{};
unsigned manual_keys{};
GraphPointer pointer_sample{};
uint64_t pointer_ms{};
HANDLE worker{};
std::filesystem::path status_path;

void report(bool claimed,bool fg,bool desired,const OverlayFrame& f,uint64_t f8,const char* reason) noexcept {
    try {
        auto tmp=status_path;tmp+=L".tmp";
        std::ofstream out(tmp,std::ios::trunc);
        out<<"pid="<<GetCurrentProcessId()<<"\nrenderer=host-output-compositor-v1\nclaimed="<<claimed
           <<"\nforeground="<<fg<<"\npanel_requested="<<desired<<"\npanel_recorded="<<f.recorded
           <<"\nf8_edges="<<f8<<"\nticket="<<f.ticket<<"\nrendered_revision="<<f.revision<<"\nreason="<<reason<<'\n';
        out.close();if(out)MoveFileExW(tmp.c_str(),status_path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }catch(...){}
}
HWND game_foreground() noexcept {
    const HWND w=GetForegroundWindow();DWORD pid{};
    if(w)GetWindowThreadProcessId(w,&pid);
    if(pid!=GetCurrentProcessId()||!IsWindowVisible(w)||GetWindow(w,GW_OWNER)||
       (GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_NOACTIVATE))return nullptr;
    RECT r{};return GetClientRect(w,&r)&&r.right>=320&&r.bottom>=180?w:nullptr;
}
bool key(int vk) noexcept {return (GetAsyncKeyState(vk)&0x8000)!=0;}
std::atomic<ToggleKey> manual_toggle{ToggleKey{0x71,"F2"}};
// The ; and ' keys, right of L. The radio mod uses Page Up/Down.
constexpr int shift_up_key=VK_OEM_1,shift_down_key=VK_OEM_7;
std::atomic<ToggleKey> setup_toggle{ToggleKey{0x73,"F4"}};
// Left and Right repeat while held, after a short wait.
constexpr uint64_t repeat_wait_ms=400,repeat_every_ms=90;
uint32_t buttons() noexcept {
    return (key(VK_F8)?1u:0u)|(key(VK_UP)?2u:0u)|(key(VK_DOWN)?4u:0u)|
           (key(VK_RETURN)?8u:0u)|((key(VK_BACK)||key(VK_ESCAPE))?16u:0u)|
           (key(VK_HOME)?32u:0u)|(key(VK_END)?64u:0u)|(key(manual_toggle.load().code)?128u:0u)|(key(shift_up_key)?256u:0u)|(key(shift_down_key)?512u:0u)|
           // Alt with the setup key is left alone: Alt+F4 closes the game.
           (key(setup_toggle.load().code)&&!key(VK_MENU)?1024u:0u)|(key(VK_LEFT)?2048u:0u)|(key(VK_RIGHT)?4096u:0u)|
           (key(VK_DELETE)?8192u:0u)|(key(VK_INSERT)?16384u:0u);
}
void reset_input() noexcept {
    std::lock_guard lock(input_mutex);frame={};frame_ms=0;queued_key=MenuKey::none;key_ms=0;key_revision=no_overlay_revision;manual_keys=0;manual_key_ms=0;pointer_sample={};pointer_ms=0;
}
template<class T> T lookup(HMODULE host,const char* name) noexcept {
    // Windows guarantees a valid code address for a resolved function export.
    const auto address=GetProcAddress(host,name);
    static_assert(sizeof(T)==sizeof(address));
    return std::bit_cast<T>(address);
}
HostOverlayApi get_host_api() noexcept {
    const HMODULE host=GetModuleHandleW(nullptr);
    if(!host)return {};
    HostOverlayApi api{lookup<HostOverlayApi::Claim>(host,"larp_mod_overlay_claim_v1"),
            lookup<HostOverlayApi::Submit>(host,"larp_mod_overlay_submit_v1"),
            lookup<HostOverlayApi::Owner>(host,"larp_mod_overlay_hide_v1"),
            lookup<HostOverlayApi::Recorded>(host,"larp_mod_overlay_recorded_v1"),
            lookup<HostOverlayApi::Owner>(host,"larp_mod_overlay_release_v1")};
    api.image=lookup<HostOverlayApi::Image>(host,"larp_mod_overlay_image_v1");
    api.layout=lookup<HostOverlayApi::Layout>(host,"larp_mod_overlay_layout_v1");
    api.pointer=lookup<HostOverlayApi::Pointer>(host,"larp_mod_overlay_pointer_v1");
    api.input=lookup<HostOverlayApi::Input>(host,"larp_mod_overlay_input_v1");
    return api;
}
// The mod's keys for driving and for opening its menus are never the title's.
// The menus' own keys are kept from it while one is up.
InputHold input_hold(MenuHold& menu,ShopHold& shop,bool menu_up,bool in_front) noexcept {
    const int setup=setup_toggle.load().code,open=VK_F8;
    bool down=key(setup)||key(open);
    for(const auto vk:menu_keys)down=down||key(vk);
    auto hold=menu.update(menu_up,car_moving.load(),down);
    for(const int vk:{setup,open,manual_toggle.load().code,shift_up_key,shift_down_key,clutch_key.load(),sound_key.load()})hold.add(vk);
    shop.update(hold,in_front&&shop_open.load(),shopui::held_keys,[](int vk){return key(vk);});
    return hold;
}
// The graph's picture and the mouse on it, on the render thread.
struct Graph {
    Picture picture;
    GraphData drawn{};
    float scale{1.f},drawn_scale{};
    uint64_t version{};
    bool wanted{},was_down{};
    void draw(const HostOverlayClient& client,const MenuPanel& p) {
        if(!p.gears.visible||!client.graphics()){picture={};drawn={};drawn_scale=0.f;return;}
        if(const auto at=client.place();at&&at->scale_milli)scale=at->scale_milli/1000.f;
        const auto data=graph_data(p.gears);
        if(data==drawn&&scale==drawn_scale)return;
        picture=draw_graph(data,scale);drawn=data;drawn_scale=scale;++version;
    }
    // Asks the host for the mouse while the graph is up, and notes where it is.
    void point(const HostOverlayClient& client,bool up,HWND window,uint64_t now) noexcept {
        if(!up||picture.width<=0){
            if(wanted){client.want_pointer(false);wanted=false;}
            was_down=false;return;
        }
        client.want_pointer(true);wanted=true;
        const auto at=client.place();
        POINT cursor{};RECT area{};
        if(!at||!window||!GetCursorPos(&cursor)||!ScreenToClient(window,&cursor)||!GetClientRect(window,&area)||area.right<=0||area.bottom<=0)return;
        const float x=(cursor.x*static_cast<float>(at->output_width)/area.right-at->x)*picture.width/at->width;
        const float y=(cursor.y*static_cast<float>(at->output_height)/area.bottom-at->y)*picture.height/at->height;
        const bool down=key(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON);
        std::lock_guard lock(input_mutex);
        if(down&&!was_down){pointer_sample.pressed=true;pointer_sample.press_x=x;pointer_sample.press_y=y;}
        was_down=down;
        pointer_sample.width=picture.width;pointer_sample.height=picture.height;
        pointer_sample.x=x;pointer_sample.y=y;pointer_sample.down=down;pointer_ms=now;
    }
};
// Which of the gearbox's keys went down: 1 manual on or off, 2 up, 4 down.
unsigned manual_command(uint32_t edges) noexcept {return (edges&128u)?1u:(edges&256u)?2u:(edges&512u)?4u:0u;}
// Without the host's overlay exports (a Larp without the patch, or another
// runtime) no panel can be drawn, but the gearbox's keys are still ours to
// read. The pages that need the panel are never asked for here, and nothing
// keeps a key from the title.
unsigned key_loop(const char* why) noexcept {
    uint32_t previous{};bool focused=false;uint64_t next_report{};
    while(!stop_requested.load()){
        const uint64_t now=GetTickCount64();const bool fg=game_foreground()!=nullptr;
        const auto current=fg?buttons():0;
        const uint32_t edges=fg&&focused?(current&~previous):0;
        previous=current;focused=fg;
        {
            std::lock_guard lock(input_mutex);
            frame_ms=now;
            if(!fg){manual_keys=0;manual_key_ms=0;}
            else if(const auto command=manual_command(edges)){manual_keys=command;manual_key_ms=now;}
        }
        if(now>=next_report){next_report=now+1000;report(false,fg,false,{},0,why);}
        Sleep(16);
    }
    reset_input();report(false,false,false,{},0,"stopped");return 0;
}
unsigned __stdcall render_loop(void*) noexcept {
    const auto api=get_host_api();
    HostOverlayClient client(api);
    if(!api.complete())return key_loop("keys-only: missing-host-overlay-v1");
    if(!client.open())return key_loop("keys-only: host-slot-unavailable");
    uint32_t previous{};bool focused=false;uint64_t f8_count{},next_report{},repeat_at{};
    Graph graph;MenuHold menu_hold;ShopHold shop_hold;
    try {
        while(!stop_requested.load()){
            const uint64_t now=GetTickCount64();const bool fg=game_foreground()!=nullptr;
            MenuPanel p{};uint64_t stamp{};{std::lock_guard lock(panel_mutex);p=snapshot;stamp=snapshot_ms;}
            const bool fresh_panel=stamp&&now>=stamp&&now-stamp<=1000;
            graph.draw(client,p);
            const auto f=client.update(p,fg,fresh_panel,now,&graph.picture,graph.version);
            graph.point(client,fg&&fresh_panel&&p.gears.visible&&f.ready,game_foreground(),now);
            const auto current=fg?buttons():0;
            uint32_t edges=fg&&focused?(current&~previous):0;
            const bool setup_page=setup_page_visible(p);
            // Only a menu that is on screen takes the input.
            client.hold_input(input_hold(menu_hold,shop_hold,fg&&fresh_panel&&f.ready&&(p.visible||setup_page),fg));
            if(!setup_page||!(current&6144u)||(edges&6144u))repeat_at=now+repeat_wait_ms;
            else if(now>=repeat_at){edges|=current&6144u;repeat_at=now+repeat_every_ms;}
            previous=current;focused=fg;
            {
                std::lock_guard lock(input_mutex);
                frame=f;frame_ms=now;
                if(!fg||!f.ready){queued_key=MenuKey::none;key_ms=0;key_revision=no_overlay_revision;manual_keys=0;manual_key_ms=0;}
                else {
                    MenuKey next=MenuKey::none;
                    if(edges&1u){next=MenuKey::open;++f8_count;}
                    else if(edges&1024u)next=MenuKey::gears;
                    else if(edges&16u)next=MenuKey::back;
                    else if(edges&2u)next=MenuKey::previous;
                    else if(edges&4u)next=MenuKey::next;
                    else if((edges&8u)&&f.recorded)next=MenuKey::accept;
                    else if((edges&32u)&&f.recorded)next=MenuKey::save;
                    else if((edges&64u)&&f.recorded)next=MenuKey::load;
                    else if((edges&2048u)&&setup_page)next=MenuKey::left;
                    else if((edges&4096u)&&setup_page)next=MenuKey::right;
                    else if((edges&8192u)&&setup_page)next=MenuKey::reset_row;
                    else if((edges&16384u)&&setup_page)next=MenuKey::reset_all;
                    if(next!=MenuKey::none){queued_key=next;key_ms=now;key_revision=f.revision;}
                    if(!p.visible&&manual_command(edges)){manual_keys=manual_command(edges);manual_key_ms=now;}
                }
            }
            if(now>=next_report){
                next_report=now+1000;
                report(true,fg,p.visible,f,f8_count,f.recorded?"recorded":!fg?"game-not-foreground":f.ready?"ready-or-awaiting-record":"no-fresh-record");
            }
            Sleep(16);
        }
    }catch(...){client.close();reset_input();report(false,false,false,{},f8_count,"client-exception");return 1;}
    client.close();reset_input();report(false,false,false,{},f8_count,"stopped");return 0;
}
}
namespace motorsport {
bool start_menu_overlay(const std::filesystem::path& dir) noexcept {
    if(worker)return true;
    try {std::ifstream in(dir/"manual-key.txt");std::string name;std::getline(in,name);manual_toggle=parse_manual_key(name);}catch(...){}
    try {std::ifstream in(dir/"setup-key.txt");std::string name;std::getline(in,name);setup_toggle=parse_setup_key(name);}catch(...){}
    stop_requested=false;reset_input();
    try{status_path=dir/"menu-status.txt";worker=reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,render_loop,nullptr,0,nullptr));return worker!=nullptr;}catch(...){return false;}
}
void stop_menu_overlay() noexcept {
    stop_requested=true;if(worker){WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=nullptr;}clear_menu_panel();
}
MenuInput poll_menu_input() noexcept {
    const auto now=GetTickCount64();const bool fg=game_foreground()!=nullptr;
    std::lock_guard lock(input_mutex);
    // Require a live worker in addition to the host's recent receipt, and
    // disallow Enter if a newer panel replaced the key-edge receipt.
    // The gearbox's keys need only a live worker; a menu key also needs a panel
    // the host has drawn.
    const bool alive=fg&&frame_ms&&now>=frame_ms&&now-frame_ms<100;
    const bool fresh=alive&&frame.ready;
    MenuInput ret{MenuKey::none,fg,fresh,fresh?frame.revision:no_overlay_revision};
    if(fresh&&key_ms&&now>=key_ms&&now-key_ms<500&&
       ((queued_key!=MenuKey::accept&&queued_key!=MenuKey::save&&queued_key!=MenuKey::load)||
        (frame.recorded&&key_revision==frame.revision)))ret.key=queued_key;
    if(alive&&manual_key_ms&&now>=manual_key_ms&&now-manual_key_ms<500)ret.manual_keys=manual_keys;
    queued_key=MenuKey::none;key_ms=0;key_revision=no_overlay_revision;manual_keys=0;manual_key_ms=0;return ret;
}
GraphPointer poll_graph_pointer() noexcept {
    const auto now=GetTickCount64();const bool fg=game_foreground()!=nullptr;
    std::lock_guard lock(input_mutex);
    if(!fg||!pointer_ms||now<pointer_ms||now-pointer_ms>150){pointer_sample={};pointer_ms=0;return {};}
    const auto sample=pointer_sample;pointer_sample.pressed=false;
    return sample;
}
const char* manual_key_name() noexcept {return manual_toggle.load().name;}
void publish_menu_panel(const MenuPanel& p) noexcept {std::lock_guard lock(panel_mutex);snapshot=p;snapshot_ms=GetTickCount64();}
void clear_menu_panel() noexcept {{std::lock_guard lock(panel_mutex);snapshot={};snapshot_ms=0;}reset_input();}
void set_menu_car_moving(bool moving) noexcept {car_moving=moving;}
void set_menu_clutch_key(int vk) noexcept {clutch_key=vk;}
void set_menu_sound_key(int vk) noexcept {sound_key=vk;}
void set_shop_open(bool open) noexcept {shop_open=open;}
bool game_in_front() noexcept {return game_foreground()!=nullptr;}
bool setup_key_down() noexcept {return key(setup_toggle.load().code)&&!key(VK_MENU);}
}

