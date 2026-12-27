#include "host_overlay_client.hpp"
#include <algorithm>
#include <iostream>
#include <cstdlib>
#include <string_view>
#include <vector>
using namespace motorsport;
namespace {
struct Mock {
    uint64_t owner{},next{},ticket{},recorded{};
    unsigned claims{},submits{},hides{},releases{};
    bool reject{};
    std::string payload;
    bool held_all{};
    std::vector<uint8_t> held;
} mock;
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
uint64_t claim(){++mock.claims;if(mock.owner)return 0;return mock.owner=7;}
uint64_t submit(uint64_t owner,const uint8_t* bytes,uint32_t len){
    ++mock.submits;if(owner!=mock.owner||mock.reject)return 0;
    mock.payload.assign(reinterpret_cast<const char*>(bytes),len);mock.recorded=0;return mock.ticket=++mock.next;
}
uint64_t hide(uint64_t owner){++mock.hides;if(owner!=mock.owner)return 0;mock.ticket=mock.recorded=0;return 1;}
uint64_t recorded(uint64_t owner,uint64_t ticket){return owner==mock.owner&&ticket==mock.ticket&&ticket==mock.recorded;}
uint64_t release(uint64_t owner){++mock.releases;if(owner!=mock.owner)return 0;mock.owner=0;return 1;}
uint64_t input(uint64_t owner,uint32_t all,const uint8_t* keys,uint32_t count){
    if(owner!=mock.owner)return 0;mock.held_all=all!=0;mock.held.assign(keys,keys+count);return 1;
}
bool holds(const InputHold& h,int vk){return std::find(h.keys.begin(),h.keys.begin()+h.count,vk)!=h.keys.begin()+h.count;}
void hold_checks(){
    MenuHold menu;
    auto h=menu.update(false,false,false);require(!h.all&&!h.count,"no menu, nothing held");
    h=menu.update(true,false,false);
    require(h.all&&h.count==menu_keys.size(),"a standing car: everything is the menu's");
    for(const int vk:{0x26,0x28,0x25,0x27,0x0D,0x08,0x1B})require(holds(h,vk),"arrows, Enter, Backspace and Escape");
    require(!holds(h,'W')&&!holds(h,' '),"driving keys are not the menu's");
    h=menu.update(true,true,false);require(!h.all&&holds(h,0x1B),"a moving car can still be driven");
    h=menu.update(true,false,true);require(h.all,"stopped again");
    h=menu.update(false,false,true);require(h.all&&holds(h,0x08),"the key that closed the menu is kept while down");
    h=menu.update(false,false,false);require(!h.all&&!h.count,"let go");
    h=menu.update(false,false,true);require(!h.all&&!h.count,"a key pressed with no menu is the title's");
    h.add(0);h.add(256);require(!h.count,"not a virtual key");
    for(int i=0;i<40;++i)h.add('A');require(h.count==h.keys.size()&&h.count<=32,"no more keys than the host takes");
}
}
int main(){
    hold_checks();
    {
        const HostOverlayApi without{claim,submit,hide,recorded,release};HostOverlayClient old(without);
        require(old.open(),"a host without the hold");InputHold h{};h.all=true;old.hold_input(h);require(!mock.held_all,"is not asked");old.close();
        HostOverlayApi with=without;with.input=input;HostOverlayClient holder(with);require(holder.open(),"claim");
        h.add(0x26);holder.hold_input(h);require(mock.held_all&&mock.held==std::vector<uint8_t>{0x26},"the hold reaches the host");
        holder.close();mock={};
    }
    HostOverlayClient missing({});require(!missing.open(),"missing API fails closed");
    const HostOverlayApi api{claim,submit,hide,recorded,release};HostOverlayClient client(api),other(api);
    require(client.open()&&!other.open(),"exclusive claim");
    {   // Every settings page is drawn when it alone is up.
        const std::initializer_list<bool* (*)(MenuPanel&)> pages{
            +[](MenuPanel& m){return &m.gears.visible;},+[](MenuPanel& m){return &m.diff.visible;},
            +[](MenuPanel& m){return &m.tyres.visible;},+[](MenuPanel& m){return &m.brakes.visible;},
            +[](MenuPanel& m){return &m.suspension.visible;},+[](MenuPanel& m){return &m.engine.visible;},
            +[](MenuPanel& m){return &m.weight.visible;},+[](MenuPanel& m){return &m.aero.visible;},
            +[](MenuPanel& m){return &m.centre.visible;},
            +[](MenuPanel& m){return &m.garage.visible;}};
        for(const auto page:pages){
            MenuPanel one{};*page(one)=true;
            const auto before=mock.submits;
            require(client.update(one,true,true,50).ticket!=0&&mock.submits==before+1&&mock.payload.starts_with("HMOTORSPORT / "),
                    "a page on its own is submitted");
            client.update(MenuPanel{},true,true,50);
        }
    }
    client.close();mock={};require(client.open(),"claim again");
    MenuPanel p{};auto f=client.update(p,true,true,100);require(f.ready&&!f.recorded&&f.revision==no_overlay_revision,"hidden can open; cannot confirm");
    p.visible=true;p.revision=1;f=client.update(p,true,true,200);require(f.ready&&!f.recorded&&f.ticket!=0&&f.revision==no_overlay_revision,"new ticket grace only");
    require(mock.payload.starts_with("HMOTORSPORT / HANDLING\n")&&mock.payload.find("SF") == std::string::npos,"native wire format");
    const auto first=f.ticket;const auto count=mock.submits;
    require(client.update(p,true,true,220).ticket==first&&mock.submits==count,"unchanged snapshot not resubmitted");
    mock.recorded=first;f=client.update(p,true,true,230);require(f.ready&&f.recorded&&f.revision==1,"exact host receipt acknowledged");
    p.confirming=true;++p.revision;f=client.update(p,true,true,240);const auto second=f.ticket;
    require(second!=first&&!f.recorded&&f.revision==no_overlay_revision,"confirmation invalidates prior receipt");
    mock.recorded=first;require(!client.update(p,true,true,250).recorded,"stale receipt rejected");
    mock.recorded=second;require(client.update(p,true,true,260).revision==2,"new confirmation receipt");
    mock.recorded=0;require(!client.update(p,true,true,270).ready,"lost receipt after first success fails closed immediately");
    require(!client.update(p,false,true,300).ready&&mock.hides==1,"focus loss hides");
    p.confirming=false;++p.revision;f=client.update(p,true,true,400);require(!f.recorded&&f.ready,"reopen fresh generation");
    require(!client.update(p,true,true,1150).ready,"first recording timeout");
    require(!client.update(p,true,false,1200).ready&&mock.hides==2,"stale snapshot hides");
    mock.reject=true;require(!client.update(p,true,true,1300).ready,"rejected payload fails closed");
    mock.reject=false;p.visible=false;require(client.update(p,true,true,1400).ready,"hidden retains claim");
    client.close();require(mock.releases==1&&mock.owner==0,"release once");
    require(other.open(),"released claim reusable");other.close();
    // Every emitted text row meets the host's limits.
    p.visible=true;p.tuning.target=MenuTarget{ModifierObservation{},123};p.tuning.live=-5.f;p.tuning.remaining_seconds=600;p.tuning.preset_delta=-5.f;
    p.tuning.menu_trial=true;p.tuning.can_rearm=true;
    for(auto state:{TrialState::idle,TrialState::active,TrialState::restore_pending,TrialState::restored,TrialState::refused,TrialState::conflict}){
    p.tuning.state=state;
    const auto wire=encode_host_panel(p);size_t start=0,rows=0;
    for(size_t end=0;end<=wire.size();++end)if(end==wire.size()||wire[end]=='\n'){
        require(end>start+1&&end-start<=61,"wire row length");
        require(std::string_view("HSTDW").find(wire[start])!=std::string_view::npos,"wire row marker");
        ++rows;start=end+1;
    }
    require(rows<=14&&wire.size()<=2048,"wire panel limits");
    }
    p.visible=false;p.manual={true,true,false,2,1,1,0,4100,5250,ManualResult::boundary};
    const auto hud=encode_host_panel(p);require(hud.find("Gear 2")!=std::string::npos&&hud.find("Gear limit reached")!=std::string::npos,"manual HUD and refusal");
    p.manual.stalled=true;const auto dead=encode_host_panel(p);require(dead.find("Stalled: hold clutch and gas, keep gas as you let go")!=std::string::npos,"manual HUD says stalled");p.manual.stalled=false;
    HostOverlayClient hud_client(api);require(hud_client.open(),"HUD slot");
    auto hf=hud_client.update(p,true,true,2000);require(hf.ready&&hf.ticket&&hf.revision==no_overlay_revision,"manual HUD is not a tuning confirmation");
    mock.recorded=hf.ticket;hf=hud_client.update(p,true,true,2010);require(hf.recorded&&hf.revision==no_overlay_revision,"HUD receipt cannot confirm menu action");
    p.manual.active=false;require(hud_client.update(p,true,true,2020).ticket==0,"automatic mode hides HUD");hud_client.close();
    std::cout<<"Host overlay client tests passed: missing API, ownership, deduplication, exact receipts, lost/expired receipt, focus, stale snapshot, malformed/rejected submission and release.\n";
}

