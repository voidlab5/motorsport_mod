#include "experimental_tuning.hpp"
#include "diagnostic_io.hpp"
#include <windows.h>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <system_error>

namespace motorsport {
namespace {
using namespace std::chrono_literals;
constexpr auto enable_name="enable-experimental-top-speed";
constexpr auto cancel_name="top-speed-cancel";
constexpr auto request_name="top-speed-request.txt";
constexpr auto validation_request_name="validation-request.txt";
constexpr auto validation_marker="enable-automated-validation";
constexpr auto grip_marker="enable-experimental-reduced-grip";
constexpr auto control_marker="enable-control-diagnostics";
struct Request {
    std::string token;
    vise::NativeHandle handle;
    uint64_t model{};
    uint32_t baseline_bits{};
    float requested{};
    uint32_t duration_ms{};
};
struct ValidationRequest {
    std::string token;
    vise::NativeHandle handle;
    uint64_t model{};
    uint32_t speed_bits{},grip_bits{};
};
template<class T> bool integer(std::string_view s,T& value,int base) noexcept {
    if (base==16 && (s.starts_with("0x")||s.starts_with("0X"))) s.remove_prefix(2);
    if (s.empty()) return false;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),value,base);
    return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
std::optional<Request> read_request(const std::filesystem::path& path) {
    std::error_code ec;
    const auto bytes=std::filesystem::file_size(path,ec);
    if (ec||!bytes||bytes>512) return {};
    std::ifstream in(path,std::ios::binary);
    std::string command,lo,hi,model,bits,value,duration,extra;
    Request r;
    if (!(in>>command>>r.token>>lo>>hi>>model>>bits>>value>>duration) || command!="trial" || (in>>extra) ||
        !integer(lo,r.handle.lo,16)||!integer(hi,r.handle.hi,16)||!integer(model,r.model,16)||
        !integer(bits,r.baseline_bits,16)||!integer(duration,r.duration_ms,10)) return {};
    const auto parsed=std::from_chars(value.data(),value.data()+value.size(),r.requested);
    if (parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||!std::isfinite(r.requested)) return {};
    return r;
}
std::optional<ValidationRequest> read_validation_request(const std::filesystem::path& path) {
    std::error_code ec;
    const auto size=std::filesystem::file_size(path,ec);
    if(ec||!size||size>512)return {};
    std::ifstream in(path,std::ios::binary);
    ValidationRequest r;
    std::string command,lo,hi,model,speed,grip,extra;
    if(!(in>>command>>r.token>>lo>>hi>>model>>speed>>grip)||command!="validate"||(in>>extra)||
       !integer(lo,r.handle.lo,16)||!integer(hi,r.handle.hi,16)||!integer(model,r.model,16)||
       !integer(speed,r.speed_bits,16)||!integer(grip,r.grip_bits,16))return {};
    return r;
}
bool regular(const std::filesystem::path& path) noexcept {
    return diagnostic_io::present(path.filename().native());
}
}
ExperimentalTuning::ExperimentalTuning(vise::Host host,std::filesystem::path dir,std::string token)
    :host_(host),dir_(std::move(dir)),token_(std::move(token)),backend_(host),grip_backend_(host,backend_) {load_presets();}
void ExperimentalTuning::clear_ready() noexcept { ready_.reset();grip_ready_.reset();stable_=0;grip_stable_=0;model_=0;last_ready_={}; }
bool ExperimentalTuning::validation_enabled() const {
    return !force_cancel_&&!status_failed_&&!validation_status_failed_&&!control_log_failed_&&regular(dir_/"enable-diagnostics")&&
           regular(dir_/enable_name)&&regular(dir_/validation_marker)&&regular(dir_/grip_marker)&&
           regular(dir_/control_marker)&&!regular(dir_/cancel_name)&&!regular(dir_/request_name);
}
bool ExperimentalTuning::menu_enabled() const {
    return !force_cancel_&&!status_failed_&&regular(dir_/"enable-diagnostics")&&regular(dir_/enable_name)&&
           regular(dir_/"enable-handling-menu")&&!regular(dir_/cancel_name)&&!regular(dir_/request_name)&&
           !regular(dir_/validation_request_name)&&!validation_.locked();
}
bool ExperimentalTuning::menu_target_matches(TuningTrial::Time now,const std::optional<VehicleReading>& driver,const MenuTarget& target) const {
    const auto v=menu_view(now);
    return v.state==TrialState::idle&&v.target&&*v.target==target&&driver&&
           driver->vehicle==target.observation.identity.handle&&driver->model==target.model&&
           std::isfinite(driver->speed_mps)&&driver->speed_mps>=0.f&&driver->speed_mps<=0.5f&&menu_enabled();
}
void ExperimentalTuning::load_presets() noexcept {
    try {
        const auto path=dir_/"presets-v1.txt";
        std::error_code ec;
        if(!std::filesystem::exists(path,ec)&&!ec){presets_.clear();presets_ok_=true;return;}
        const auto size=std::filesystem::file_size(path,ec);
        if(ec||size>8192){presets_ok_=false;return;}
        std::ifstream in(path,std::ios::binary);
        auto parsed=read_presets(in);
        presets_ok_=parsed.has_value();
        if(parsed)presets_=std::move(*parsed);
    }catch(...){presets_ok_=false;}
}
void ExperimentalTuning::save_menu_preset(TuningTrial::Time now,const std::optional<VehicleReading>& driver,const PresetRequest& req) noexcept {
    try {
        if(!menu_target_matches(now,driver,req.target)||!req.target.model||!valid_delta(req.delta))return;
        load_presets(); // Do not overwrite a damaged or externally modified preset file.
        if(!presets_ok_)return;
        auto next=presets_;
        next[req.target.model]=req.delta;
        const auto path=dir_/"presets-v1.txt",tmp=dir_/"presets-v1.tmp";
        if(next.size()>max_presets){presets_ok_=false;return;}
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        out.imbue(std::locale::classic());
        const bool ok=write_presets(out,next);out.flush();out.close();
        if(!ok||!out||!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){presets_ok_=false;return;}
        presets_=std::move(next);
    }catch(...){presets_ok_=false;}
}
TuningMenuView ExperimentalTuning::menu_view(TuningTrial::Time now) const noexcept {
    TuningMenuView v{};v.state=trial_.state();v.menu_trial=menu_trial_;v.requested=trial_.requested();
    v.set_verified=trial_.set_verified();v.restore_verified=trial_.restore_verified();
    v.live=trial_.live_value();v.remaining_seconds=trial_.remaining_seconds(now);
    v.presets_ok=presets_ok_;v.validation_busy=validation_busy_;
    v.can_rearm=menu_trial_&&!force_cancel_&&!status_failed_&&
        (v.restore_verified||(v.state==TrialState::refused&&!trial_.set_attempted()));
    if(!validation_busy_&&v.state==TrialState::idle&&ready_&&stable_>=3&&!force_cancel_&&!status_failed_&&
       now>=last_ready_&&now-last_ready_<=750ms) v.target=MenuTarget{*ready_,model_};
    if(v.state!=TrialState::idle) v.target=MenuTarget{trial_.baseline(),model_};
    if(v.target&&presets_ok_){const auto it=presets_.find(v.target->model);if(it!=presets_.end())v.preset_delta=it->second;}
    return v;
}
void ExperimentalTuning::start_menu_trial(TuningTrial::Time now,const std::optional<VehicleReading>& driver,const MenuRequest& req) noexcept {
    try {
        if(!menu_target_matches(now,driver,req.target))return;
        bool allowed=false;
        for(const auto delta:HandlingMenu::deltas) if(req.value==req.target.observation.value()+delta) allowed=true;
        if(!allowed)return;
        menu_trial_=true;menu_used_=true;restore_requested_=false;
        (void)trial_.start_session(now,backend_,req.target.observation,req.value);
        publish_transition();
    } catch(...) {force_cancel_=true;}
}
void ExperimentalTuning::rearm_menu(TuningTrial::Time now,const std::optional<VehicleReading>& driver) noexcept {
    try {
        if(!menu_trial_||!menu_enabled()||!driver||!std::isfinite(driver->speed_mps)||
           driver->speed_mps<0.f||driver->speed_mps>0.5f||!trial_.rearm_session())return;
        clear_ready();menu_trial_=false;restore_requested_=false;reported_=TrialState::idle;
        next_probe_=now;update_status("waiting","fresh-baseline-required");
    }catch(...){force_cancel_=true;}
}
void ExperimentalTuning::update_status(const char* label,const char* reason) noexcept {
    try {
        const auto path=dir_/"top-speed-status.txt";
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<"schema=motorsport.experimental-top-speed.v1\n"
            <<"state="<<label<<"\nreason="<<reason<<"\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<'\n'
            <<"callback_thread="<<callback_thread_<<"\ncallback_thread_changes="<<callback_thread_changes_
            <<"\nstable_observations="<<stable_<<"\nset_attempted="<<trial_.set_attempted()<<"\nset_verified="<<trial_.set_verified()
            <<"\nrequest_source="<<(menu_trial_?"menu":"file")
            <<"\nfile_trial_available="<<(!menu_used_&&!validation_busy_&&trial_.state()==TrialState::idle&&ready_&&stable_>=3)
            <<"\nrestore_attempted="<<trial_.restore_attempted()<<"\nrestore_verified="<<trial_.restore_verified()<<'\n';
        const auto* o=trial_.state()==TrialState::idle?(ready_?&*ready_:nullptr):&trial_.baseline();
        if (o) {
            out<<std::hex<<"vehicle_lo="<<o->identity.handle.lo<<"\nvehicle_hi="<<o->identity.handle.hi
                <<"\nmodel="<<model_<<"\nbaseline_bits="<<o->bits<<std::dec<<"\nbaseline_value="<<std::setprecision(9)<<o->value()<<'\n';
        }
        if (trial_.state()!=TrialState::idle) out<<"requested="<<trial_.requested()<<'\n';
        if(const auto live=trial_.live_value())out<<"live_value="<<*live<<'\n';
        out<<"remaining_seconds="<<trial_.remaining_seconds(TuningTrial::Clock::now())<<'\n';
        if (!out||!diagnostic_io::replace(path,out.str())) {
            if (!status_failed_) host_.log(VISE_LOG_WARN,"motorsport: experimental status unavailable; trial will cancel or refuse");
            status_failed_=true;force_cancel_=true;
        }
    } catch (...) { status_failed_=true;force_cancel_=true; }
}
void ExperimentalTuning::publish_transition() noexcept {
    const auto s=trial_.state();
    if (s==reported_) return;
    reported_=s;
    host_.log(s==TrialState::active||s==TrialState::restored?VISE_LOG_INFO:VISE_LOG_WARN,trial_state_name(s));
    update_status(trial_state_name(s),trial_.reason());
}
void ExperimentalTuning::sample_controls(TuningTrial::Time now,const std::optional<VehicleReading>& driver) noexcept {
    if(now<next_control_||control_log_failed_)return;
    next_control_=now+500ms;
    try {
        if(!regular(dir_/control_marker)||!backend_.ready())return;
        std::ostringstream csv;csv.imbue(std::locale::classic());
        if(!control_csv_started_){
            csv<<"tick_ms,vehicle_lo,vehicle_hi,model,speed_mps,control_verified,power_raw,power_override_active,reduced_grip,wheel_traction_raw,gear_count,gear_max,gear_min,gear_state_a_raw,gear_state_b_raw,wheel_count,tyre_preset_raw,smooth_steering,engine_rpm,idle_rpm,redline_rpm,reverse_gear_index,first_gear_index,drive_state_raw,clutch_current_raw,clutch_target_raw,shift_timer_raw,gear_ratios\n";
            control_csv_started_=true;
        }
        const auto control=driver?backend_.observe_control(driver->vehicle):std::nullopt;
        const auto traction=driver?backend_.observe_wheel_traction(driver->vehicle):std::nullopt;
        const auto drivetrain=control?backend_.observe_drivetrain(*control):DrivetrainObservation{};
        if(driver){
            csv<<GetTickCount64()<<','<<std::hex<<driver->vehicle.lo<<','<<driver->vehicle.hi<<','<<driver->model<<std::dec
                        <<','<<std::setprecision(9)<<driver->speed_mps<<','<<bool(control)<<',';
            if(control&&std::isfinite(control->power_raw()))csv<<control->power_raw();
            csv<<',';if(control)csv<<static_cast<unsigned>(control->power_active);
            csv<<',';if(control)csv<<control->grip.value();
            csv<<',';if(traction)csv<<*traction;
            if(drivetrain.gear){
                const auto& g=*drivetrain.gear;
                csv<<','<<g.count<<','<<g.maximum<<','<<g.minimum<<','<<g.state_a<<','<<g.state_b;
            }else csv<<",,,,,";
            if(drivetrain.wheels)
                csv<<','<<drivetrain.wheels->count<<','<<drivetrain.wheels->tyre_preset_raw;
            else csv<<",,";
            csv<<',';if(drivetrain.smooth_steering)csv<<*drivetrain.smooth_steering;
            if(drivetrain.engine){
                const auto& e=*drivetrain.engine;
                csv<<','<<EngineObservation::rpm(e.current_rad_s)<<','<<EngineObservation::rpm(e.idle_rad_s)<<','<<EngineObservation::rpm(e.redline_rad_s);
            }else csv<<",,,";
            if(drivetrain.transmission){
                const auto& t=*drivetrain.transmission;
                csv<<','<<t.reverse<<','<<t.first<<','<<t.drive_state<<','<<t.clutch_current
                            <<','<<t.clutch_target<<','<<t.shift_timer<<',';
                for(int32_t i=0;i<t.count;++i){if(i)csv<<';';csv<<t.ratios[static_cast<size_t>(i)];}
            }else csv<<",,,,,,,";
            csv<<'\n';
        }
        if(!csv||!diagnostic_io::append(dir_/("control-telemetry-"+token_+".csv"),csv.str())){control_log_failed_=true;return;}
        const auto path=dir_/"control-status.txt";
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out<<"schema=motorsport.control-diagnostics.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_
           <<"\ncontrol_verified="<<bool(control)<<"\ntraction_available="<<bool(traction)<<'\n';
        if(driver)out<<std::hex<<"vehicle_lo="<<driver->vehicle.lo<<"\nvehicle_hi="<<driver->vehicle.hi<<"\nmodel="<<driver->model<<std::dec<<"\nspeed_mps="<<driver->speed_mps<<'\n';
        if(control){
            out<<"power_raw="<<control->power_raw()<<"\npower_override_active="<<static_cast<unsigned>(control->power_active)
               <<"\nreduced_grip="<<control->grip.value()<<"\ncontrol_flags="<<std::hex<<control->flags<<"\npower_block=";
            for(auto byte:control->power_block)out<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(byte);
            out<<std::dec<<'\n';
        }
        if(traction)out<<"wheel_traction_raw="<<*traction<<'\n';
        out<<"gear_available="<<bool(drivetrain.gear)<<"\nwheels_available="<<bool(drivetrain.wheels)
           <<"\nsmooth_steering_available="<<bool(drivetrain.smooth_steering)<<'\n';
        if(drivetrain.gear){
            const auto& g=*drivetrain.gear;
            out<<"gear_count="<<g.count<<"\ngear_max="<<g.maximum<<"\ngear_min="<<g.minimum
               <<"\ngear_state_a_raw="<<g.state_a<<"\ngear_state_b_raw="<<g.state_b<<'\n';
        }
        if(drivetrain.wheels)out<<"wheel_count="<<drivetrain.wheels->count<<"\ntyre_preset_raw="<<drivetrain.wheels->tyre_preset_raw<<'\n';
        if(drivetrain.smooth_steering)out<<"smooth_steering="<<*drivetrain.smooth_steering<<'\n';
        out<<"engine_available="<<bool(drivetrain.engine)<<"\ntransmission_available="<<bool(drivetrain.transmission)<<'\n';
        if(drivetrain.engine){
            const auto& e=*drivetrain.engine;
            out<<"engine_rpm="<<EngineObservation::rpm(e.current_rad_s)<<"\nidle_rpm="<<EngineObservation::rpm(e.idle_rad_s)
               <<"\nredline_rpm="<<EngineObservation::rpm(e.redline_rad_s)<<'\n';
        }
        if(drivetrain.gear)out<<"engaged_gear_index="<<drivetrain.gear->state_a<<"\nwanted_gear_index="<<drivetrain.gear->state_b<<'\n';
        if(drivetrain.transmission){
            const auto& t=*drivetrain.transmission;
            out<<"reverse_gear_index="<<t.reverse<<"\nfirst_gear_index="<<t.first<<"\ndrive_state_raw="<<t.drive_state
               <<"\nclutch_current_raw="<<t.clutch_current<<"\nclutch_target_raw="<<t.clutch_target<<"\nshift_timer_raw="<<t.shift_timer<<"\ngear_ratios=";
            for(int32_t i=0;i<t.count;++i){if(i)out<<';';out<<t.ratios[static_cast<size_t>(i)];}out<<'\n';
        }
        if(!out||!diagnostic_io::replace(path,out.str()))control_log_failed_=true;
    }catch(...){control_log_failed_=true;}
}
void ExperimentalTuning::update_validation_status(const char* label,const char* reason) noexcept {
    try {
        const auto path=dir_/"validation-status.txt";
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.parked-validation.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_
           <<"\nstate="<<label<<"\nreason="<<reason<<"\nphase="<<validation_phase_name(validation_.phase())
           <<"\nspeed_stable="<<stable_<<"\ngrip_stable="<<grip_stable_<<'\n';
        const bool used=validation_.phase()!=ValidationPhase::idle;
        const auto* speed=used?&validation_.speed_baseline():(ready_?&*ready_:nullptr);
        const auto* grip=used?&validation_.grip_baseline():(grip_ready_?&*grip_ready_:nullptr);
        if(speed&&grip){
            out<<std::hex<<"vehicle_lo="<<speed->identity.handle.lo<<"\nvehicle_hi="<<speed->identity.handle.hi
               <<"\nmodel="<<(used?validation_model_:model_)<<"\nspeed_bits="<<speed->bits<<"\ngrip_bits="<<grip->bits
               <<std::dec<<"\nspeed_baseline="<<speed->value()<<"\ngrip_baseline="<<grip->value()<<'\n';
        }
        const auto describe=[&](const char* prefix,const TuningTrial& t){
            out<<prefix<<"_state="<<trial_state_name(t.state())<<'\n'<<prefix<<"_reason="<<t.reason()<<'\n'
               <<prefix<<"_set_attempted="<<t.set_attempted()<<'\n'<<prefix<<"_set_verified="<<t.set_verified()<<'\n'
               <<prefix<<"_restore_attempted="<<t.restore_attempted()<<'\n'<<prefix<<"_restore_verified="<<t.restore_verified()<<'\n';
            if(const auto live=t.live_value())out<<prefix<<"_live="<<*live<<'\n';
        };
        describe("speed",validation_.top());describe("grip",validation_.grip());
        if(!out||!diagnostic_io::replace(path,out.str()))validation_status_failed_=true;
    }catch(...){validation_status_failed_=true;}
}
void ExperimentalTuning::tick(TuningTrial::Time now,const std::optional<VehicleReading>& driver) noexcept {
    try {
        // on_tick serializes this object under the plugin mutex. VISE's ABI
        // guarantees an active script context, not a fixed Windows thread ID.
        // REA observed the same handle/component on four worker threads.
        // Every backend observation additionally requires a successful live
        // EXISTS native call before touching the resolved component.
        const auto thread=GetCurrentThreadId();
        if (callback_thread_&&callback_thread_!=thread) ++callback_thread_changes_;
        callback_thread_=thread;
        if (!host_.has_capability("script_tick")||!host_.has_natives()) {
            trial_.invalidate_live();
            if(validation_.pending()){
                force_cancel_=true;update_validation_status("restore-pending","live-script-context-unavailable");
            }
            if (trial_.pending()) {
                force_cancel_=true;
                if (now>=next_status_) {next_status_=now+1s;update_status("restore-pending","live-script-context-unavailable");}
            } else if (trial_.state()==TrialState::idle) {
                clear_ready();
                if (now>=next_status_) {next_status_=now+1s;update_status("waiting","live-script-context-unavailable");}
            }
            return;
        }
        const bool enabled=regular(dir_/enable_name)&&regular(dir_/"enable-diagnostics");
        const bool validation_marker_present=regular(dir_/validation_marker)&&(regular(dir_/"enable-background-diagnostics")||regular(dir_/validation_request_name)||validation_.pending());
        const bool validation_requested=regular(dir_/validation_request_name);
        validation_busy_=validation_.locked()||validation_requested;
        if(regular(dir_/"enable-background-diagnostics")||validation_.pending()||validation_requested)sample_controls(now,driver);
        if(validation_.pending()){
            const auto prior=validation_.phase();
            const auto request=read_validation_request(dir_/validation_request_name);
            const auto& base=validation_.speed_baseline();
            const bool authorized=request&&request->token==token_&&request->handle==base.identity.handle&&
                request->model==validation_model_&&request->speed_bits==base.bits&&request->grip_bits==validation_.grip_baseline().bits;
            const bool stationary=driver&&driver->vehicle==base.identity.handle&&driver->model==validation_model_&&
                std::isfinite(driver->speed_mps)&&driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            validation_.tick(now,backend_,grip_backend_,!validation_enabled()||!authorized||!stationary);
            if(prior!=validation_.phase()||now>=next_validation_status_){
                next_validation_status_=now+500ms;
                update_validation_status(validation_phase_name(validation_.phase()),validation_.reason());
            }
            if(!validation_.pending())clear_ready();
            return;
        }
        const bool cancel=force_cancel_||restore_requested_||!enabled||regular(dir_/cancel_name)||
            (menu_trial_?!regular(dir_/"enable-handling-menu"):!regular(dir_/request_name));
        if (trial_.pending()) {
            // A migrated OS worker may restore only through the same verified
            // VISE script context and fresh entity/pool identity checks.
            const auto& id=trial_.baseline().identity;
            if (driver && driver->vehicle==id.handle && driver->model==model_) {
                trial_.tick(now,backend_,cancel);
            } else {
                // Re-resolve the original handle even if the player exited.
                // The backend verifies full entity/pool identity on restore.
                restore_requested_=true;trial_.tick(now,backend_,true);
            }
            publish_transition();
            if (now>=next_status_) {next_status_=now+1s;update_status(trial_state_name(trial_.state()),trial_.reason());}
            return;
        }
        if (trial_.state()!=TrialState::idle) return;
        if (!enabled||status_failed_||force_cancel_||regular(dir_/cancel_name)) {
            clear_ready();
            if(validation_marker_present&&validation_.phase()==ValidationPhase::idle&&now>=next_validation_status_){
                next_validation_status_=now+500ms;update_validation_status("waiting","opt-in-or-context-unavailable");
            }
            if(now>=next_status_){next_status_=now+1s;update_status("disabled","experimental-opt-in-absent-or-cancelled");}
            return;
        }
        if (!driver||driver->speed_mps>0.5f||driver->speed_mps<0.0f) {
            clear_ready();
            if(validation_marker_present&&validation_.phase()==ValidationPhase::idle&&now>=next_validation_status_){
                next_validation_status_=now+500ms;update_validation_status("waiting","park-as-driver");
            }
            if(now>=next_status_){next_status_=now+1s;update_status("waiting","park-as-driver");}
            return;
        }
        if (now<next_probe_) return;
        next_probe_=now+500ms;
        if (!backend_.ready()) {
            if (initialization_attempts_>=3) {update_status("blocked",backend_.initialization_reason());next_probe_=now+5s;return;}
            ++initialization_attempts_;
            if (!backend_.initialize()) {clear_ready();update_status("waiting",backend_.initialization_reason());next_probe_=now+5s;return;}
        }
        if(validation_marker_present&&validation_.phase()==ValidationPhase::idle&&validation_enabled()){
            const auto g=grip_backend_.observe(driver->vehicle);
            if(g&&g->value()==0.f){
                if(grip_ready_&&grip_ready_->identity==g->identity&&grip_ready_->bits==g->bits){
                    if(grip_stable_<3)++grip_stable_;
                }else{grip_ready_=g;grip_stable_=1;}
            }else{grip_ready_.reset();grip_stable_=0;}
        }
        const auto observation=backend_.observe(driver->vehicle);
        if (!observation||!std::isfinite(observation->value())||observation->value() < -99.0f||observation->value()>100.0f) {
            clear_ready();update_status("waiting","original-modifier-unavailable");return;
        }
        if (ready_&&ready_->identity==observation->identity&&ready_->bits==observation->bits&&model_==driver->model) {
            if (stable_<3) ++stable_;
        } else {
            ready_=observation;model_=driver->model;stable_=1;
        }
        if (stable_<3) {update_status("waiting","validating-stable-identity-and-script-context");return;}
        last_ready_=now;
        update_status("ready","explicit-request-required");
        if(validation_marker_present&&validation_.phase()==ValidationPhase::idle){
            if(!validation_enabled()||grip_stable_<3||!grip_ready_||grip_ready_->identity.handle!=driver->vehicle){
                update_validation_status("waiting","control-baseline-or-opt-in-unavailable");
            }else{
                update_validation_status("ready","explicit-validation-request-required");
                if(validation_requested&&!validation_status_failed_){
                    const auto request=read_validation_request(dir_/validation_request_name);
                    if(request&&request->token==token_&&request->handle==driver->vehicle&&request->model==model_&&
                       request->speed_bits==ready_->bits&&request->grip_bits==grip_ready_->bits){
                        validation_model_=model_;menu_used_=true;
                        (void)validation_.start(now,backend_,grip_backend_,*ready_,*grip_ready_);
                        update_validation_status(validation_phase_name(validation_.phase()),validation_.reason());
                        update_status("blocked","automated-validation-requested");
                        clear_ready();
                        return;
                    }
                    update_validation_status("refused","validation-request-identity-or-format-mismatch");
                }
            }
        }
        // Automation and the human/file paths share exclusive ownership.
        if(validation_busy_)return;
        if (menu_used_||status_failed_||force_cancel_||!regular(dir_/request_name)) return;
        const auto request=read_request(dir_/request_name);
        if (!request||request->token!=token_||request->handle!=driver->vehicle||request->model!=model_||request->baseline_bits!=ready_->bits) return;
        // The current request is authorization for this session, handle, model,
        // baseline and bounded interval only. No implicit rearming.
        (void)trial_.start(now,backend_,*ready_,request->requested,std::chrono::milliseconds(request->duration_ms));
        publish_transition();
    } catch (...) {
        // Never stop restoration ticks due to configuration/logging failures.
        force_cancel_=true;
        host_.log(VISE_LOG_WARN,"motorsport: experimental exception; cancel/refuse requested");
    }
}
void ExperimentalTuning::standby() noexcept {
    if(pending())return;
    clear_ready();
    if(trial_.state()==TrialState::idle)update_status("standby","open-F8-or-enable-background-diagnostics");
    if(validation_.phase()==ValidationPhase::idle)update_validation_status("standby","enable-background-diagnostics-for-fresh-baseline");
    try {
        std::ostringstream s;s<<"schema=motorsport.control-diagnostics.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_
           <<"\ncontrol_verified=0\ntraction_available=0\ngear_available=0\nengine_available=0\ntransmission_available=0\nreason=standby\n";
        (void)diagnostic_io::replace(dir_/"control-status.txt",s.str());
    }catch(...){}
}
void ExperimentalTuning::shutdown_notice() noexcept {
    // VISE shutdown is not promised to execute on the active script thread.
    // Do not invoke the game from here. Operator must cancel before unload.
    if (trial_.pending()) {
        host_.log(VISE_LOG_WARN,"motorsport: shutdown while modifier restoration is unresolved; no unsafe shutdown-thread write attempted");
        update_status("unresolved-shutdown","game-thread-restoration-not-confirmed");
    }
    if(validation_.pending()){
        host_.log(VISE_LOG_WARN,"motorsport: shutdown while automated validation restoration is unresolved");
        update_validation_status("unresolved-shutdown","game-thread-restoration-not-confirmed");
    }
}
}



