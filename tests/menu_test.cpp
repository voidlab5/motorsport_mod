#include "handling_menu.hpp"
#include <iostream>
#include <cstdlib>
#include <sstream>

using namespace motorsport;
using namespace std::chrono_literals;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
TuningMenuView view(float value=0.f){TuningMenuView v;ModifierObservation o{};o.identity.handle={12,34};o.identity.entity_id=0x440005;o.bits=std::bit_cast<uint32_t>(value);v.target=MenuTarget{o,1};return v;}
}
int main(){
    HandlingMenu m; auto v=view(); const auto t=TuningTrial::Time{};
    auto update=[&](MenuKey key,uint64_t rendered,bool focus=true,bool overlay=true,bool parked=true,TuningTrial::Time now=TuningTrial::Time{}){
        return m.update(now,key,focus,overlay,parked,v,rendered);
    };
    require(!update(MenuKey::accept,0).request,"hidden menu does not submit");
    update(MenuKey::open,0);require(m.panel().visible,"open panel");
    require(!update(MenuKey::accept,0).request&&!m.panel().confirming,"unrendered panel refuses confirmation");
    const auto rev=m.panel().revision;
    require(!update(MenuKey::accept,rev).request&&m.panel().confirming,"first press only confirms");
    require(!update(MenuKey::accept,rev).request,"unrendered confirmation cannot apply");
    auto r=update(MenuKey::accept,m.panel().revision);
    require(r.request&&r.request->value==-5.f&&r.request->target==*v.target,"rendered second press emits bounded request");
    update(MenuKey::accept,m.panel().revision);v.target->observation.identity.entity_id++;
    require(!update(MenuKey::accept,m.panel().revision).request,"identity change invalidates confirmation");
    update(MenuKey::accept,m.panel().revision);require(!update(MenuKey::accept,m.panel().revision,true,true,true,t+6s).request,"expired confirmation refuses");
    update(MenuKey::next,m.panel().revision);require(m.panel().selected==1,"select delta");
    v=view(-95.f);require(!update(MenuKey::accept,m.panel().revision).request&&!m.panel().confirming,"out of range option refused");
    v=view();v.state=TrialState::active;v.menu_trial=true;
    require(update(MenuKey::back,m.panel().revision).cancel,"back requests restore");
    require(!update(MenuKey::open,m.panel().revision,true,true,false).cancel&&!m.panel().visible,"F8 closure preserves driving session");
    require(!update(MenuKey::open,0,true,true,false).cancel&&m.panel().visible,"can reopen while moving");
    require(update(MenuKey::accept,m.panel().revision,true,true,false).cancel,"rendered Enter restores while moving");
    require(!update(MenuKey::none,m.panel().revision,false).cancel&&!m.panel().visible,"focus loss hides, does not abandon session");
    v.menu_trial=false;require(!update(MenuKey::none,0,false).cancel,"file trial remains independent");
    require(!update(MenuKey::open,0,true,false).request&&!m.panel().visible,"missing overlay refuses open");
    v=view();require(!update(MenuKey::open,0,true,true,false).request&&m.panel().visible,"moving vehicle can open read-only menu");
    require(!update(MenuKey::accept,m.panel().revision,true,true,false).request&&!m.panel().confirming,"moving vehicle refuses Apply");
    v.state=TrialState::restored;v.can_rearm=true;update(MenuKey::none,0);
    require(!update(MenuKey::accept,m.panel().revision,true,true,false).rearm,"rearm requires parked driver");
    require(update(MenuKey::accept,m.panel().revision).rearm,"explicit rearm command");
    v=view();v.preset_delta=-20.f;update(MenuKey::none,0);
    auto load=update(MenuKey::load,m.panel().revision);
    require(!load.request&&!load.save&&m.panel().selected==2&&!m.panel().confirming,"load selects but never applies");
    const auto save=update(MenuKey::save,m.panel().revision);
    require(save.save&&save.save->delta==-20&&!save.request,"save contains only delta and verified target");
    require(!update(MenuKey::save,0).save,"stale save rejected");
    require(!update(MenuKey::save,m.panel().revision,true,true,false).save,"moving save rejected");
    {
        Presets p{{0x1234,-5.f},{0xfedcba,-20.f}};std::stringstream encoded;
        require(write_presets(encoded,p)&&read_presets(encoded)==p,"preset round trip");
        for(auto invalid:{"bad\n123 -5\n","motorsport-presets-v1\n123 -99\n","motorsport-presets-v1\n123 nan\n",
                          "motorsport-presets-v1\n123 -5\n123 -10\n","motorsport-presets-v1\n0 -5\n",
                          "motorsport-presets-v1\n123 -5 trailing\n"}){
            std::istringstream malformed(invalid);require(!read_presets(malformed),"invalid preset rejected");
        }
    }
    std::cout<<"Menu tests passed: rendered confirmations, driving persistence, moving Restore, parked rearm/Apply, prescriptive preset selection, serialization and error handling.\n";
}
