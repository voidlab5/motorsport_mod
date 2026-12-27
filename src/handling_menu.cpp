#include "handling_menu.hpp"
#include <cmath>

namespace motorsport {
using namespace std::chrono_literals;
void HandlingMenu::invalidate_confirmation() noexcept {
    if (confirmation_) { confirmation_.reset();panel_.confirming=false;change(); }
}
MenuCommand HandlingMenu::update(TuningTrial::Time now,MenuKey key,bool foreground,bool overlay_fresh,bool parked,
                                 const TuningMenuView& view,uint64_t rendered) noexcept {
    MenuCommand out{};
    // The displayed baseline/identity and trial state are part of the frame
    // being confirmed, even when the cursor and visibility stay unchanged.
    const auto& previous=panel_.tuning;
    if(previous.target&&view.target&&previous.target->model!=view.target->model){
        panel_.selected=0;invalidate_confirmation();change();
    }
    if(previous.target!=view.target||previous.state!=view.state||previous.requested!=view.requested||
       previous.menu_trial!=view.menu_trial||previous.set_verified!=view.set_verified||previous.restore_verified!=view.restore_verified||
       previous.live!=view.live||previous.preset_delta!=view.preset_delta||previous.can_rearm!=view.can_rearm||
       previous.presets_ok!=view.presets_ok||previous.validation_busy!=view.validation_busy)change();
    panel_.tuning=view;
    const bool pending=view.state==TrialState::active||view.state==TrialState::restore_pending;
    if (!foreground||!overlay_fresh) {
        invalidate_confirmation();
        if (panel_.visible) {panel_.visible=false;change();}
        return out;
    }
    if(!parked)invalidate_confirmation();
    if (confirmation_&&(!view.target||!(confirmation_->target==*view.target)||now>=expires_||view.state!=TrialState::idle))
        invalidate_confirmation();
    if (key==MenuKey::open) {
        invalidate_confirmation();panel_.visible=!panel_.visible;change();
        return out;
    }
    if (!panel_.visible) return out;
    if(view.validation_busy){invalidate_confirmation();out.cancel_validation=key==MenuKey::back;return out;}
    if (key==MenuKey::back) {
        if (pending&&view.menu_trial) {out.cancel=true;return out;}
        if (confirmation_) invalidate_confirmation();
        else {panel_.visible=false;change();}
        return out;
    }
    if(pending&&view.menu_trial&&key==MenuKey::accept&&rendered==panel_.revision){out.cancel=true;return out;}
    if(view.can_rearm&&key==MenuKey::accept&&parked&&rendered==panel_.revision){out.rearm=true;return out;}
    if (view.state!=TrialState::idle||!view.target||!parked) return out;
    if (key==MenuKey::previous||key==MenuKey::next) {
        invalidate_confirmation();
        panel_.selected=(panel_.selected+(key==MenuKey::next?1u:2u))%static_cast<unsigned>(deltas.size());change();return out;
    }
    if((key==MenuKey::save||key==MenuKey::load)&&rendered==panel_.revision&&view.presets_ok){
        invalidate_confirmation();
        if(key==MenuKey::save)out.save=PresetRequest{*view.target,deltas[panel_.selected]};
        else if(view.preset_delta)for(unsigned i=0;i<deltas.size();++i)
            if(deltas[i]==*view.preset_delta){panel_.selected=i;change();break;}
        return out;
    }
    if (key!=MenuKey::accept||rendered!=panel_.revision) return out;
    const float value=view.target->observation.value()+deltas[panel_.selected];
    if (!std::isfinite(value)||value < -99.f||value>100.f) return out;
    if (!confirmation_) {
        confirmation_=MenuRequest{*view.target,value}; expires_=now+5s;
        panel_.confirming=true;change();return out;
    }
    out.request=confirmation_;invalidate_confirmation();return out;
}
}
