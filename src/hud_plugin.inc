// The dashboard on the tick (hud_logic.hpp, hud_paint.hpp), behind
// enable-experimental-hud. Included by plugin.cpp after see_car and the shop's.
// Everything is read; nothing is written to the car.

// The key that changes the dashboard: a letter or figure named in hud-key.txt,
// else N, which neither the title nor Larp uses.
int parse_hud_key(const std::string& text) {
    if(!text.empty()){
        const char c=char(std::toupper(static_cast<unsigned char>(text.front())));
        if((c>='A'&&c<='Z')||(c>='0'&&c<='9'))return c;
    }
    return 'N';
}
// What was chosen and how far each car has gone, from the last sitting.
void load_hud() {
    state.hud_loaded=true;
    std::ifstream key(state.dir/"hud-key.txt");std::string name;std::getline(key,name);
    state.hud_key=parse_hud_key(name);
    std::ifstream settings(state.dir/"hud-v1.txt");
    for(std::string line;std::getline(settings,line);){
        if(line=="mode=full")state.hud.mode=motorsport::hud::Mode::full;
        else if(line=="mode=minimal")state.hud.mode=motorsport::hud::Mode::minimal;
        else if(line=="mode=telemetry")state.hud.mode=motorsport::hud::Mode::telemetry;
        else if(line=="mode=off")state.hud.mode=motorsport::hud::Mode::off;
        else if(line=="units=kmh")state.hud.metric=true;
    }
    std::ifstream in(state.dir/"odometer-v1.txt");
    std::ostringstream text;text<<in.rdbuf();
    state.hud.travelled=motorsport::hud::read_travelled(text.str());
    state.perf_clear_traffic=false;
    std::ifstream perf(state.dir/"perf.txt");
    for(std::string line;std::getline(perf,line);){
        if(line=="clear_traffic=1"||line=="clear_traffic=true")state.perf_clear_traffic=true;
        else if(line.substr(0,19)=="telemetry_udp_port="){
            int port{};
            if(motorsport::wheel::parse_int(line.substr(19),0,65535,port))state.telemetry_udp_port=uint16_t(port);
        }
    }
}
void save_hud_settings() {
    (void)motorsport::diagnostic_io::replace(state.dir/"hud-v1.txt",std::string("mode=")+motorsport::hud::mode_name(state.hud.mode)+
        "\nunits="+(state.hud.metric?"kmh":"mph")+"\n");
}
void save_odometers(Clock::time_point now) {
    if(!state.hud.travelled_changed||now-state.hud_saved<10s)return;
    state.hud_saved=now;
    if(motorsport::diagnostic_io::replace(state.dir/"odometer-v1.txt",motorsport::hud::write_travelled(state.hud.travelled)))
        state.hud.travelled_changed=false;
}
bool asked(uint64_t native,vise::NativeCall& c) {
    return state.host.invoke_native(native,c)==VISE_OK&&c.ctx.return_count>0;
}
// A scene the dashboard has no place in.
bool hud_out_of_place() {
    namespace N=vise::natives;
    vise::NativeCall scene,fade,change,who;
    if(asked(N::ANIMSCENE::_IS_CUTSCENE_PLAYING,scene)&&scene.return_bool())return true;
    if(asked(N::CAMERA::IS_SCREEN_FADED_OUT,fade)&&fade.return_bool())return true;
    if(asked(N::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS,change)&&change.return_bool())return true;
    if(!asked(N::PLAYER::PLAYER_PED_ID,who))return false;
    // The phone comes up where the dashboard sits.
    vise::NativeCall phone;
    return phone.push_handle(who.return_handle())&&asked(N::PED::IS_PED_RUNNING_MOBILE_PHONE_TASK,phone)&&phone.return_bool();
}
// Where the car's gearbox, engine and tank are: found once for each car and
// looked for again every second, in case the title has moved them.
void find_hud_car(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend,Clock::time_point now) {
    auto& car=state.hud_car;
    // The garage's key is left to the plugin's own path to work out, since a
    // car seen for the first time is written to the garage there.
    const uint64_t key=state.keyed_vehicle==driver.vehicle&&state.keyed_model==driver.model?state.car_key:0;
    const bool same=car.vehicle==driver.vehicle;
    if(same&&now-car.found<1s){car.key=key;return;}
    HudCar fresh{};fresh.vehicle=driver.vehicle;fresh.model=driver.model;fresh.found=now;
    fresh.key=key;
    fresh.target=backend.observe_manual_target(driver.vehicle);
    if(const auto tank=backend.observe_fuel(driver.vehicle))fresh.tank=*tank;
    vise::NativeCall nitrous;
    fresh.nitrous=nitrous.push_handle(driver.vehicle)&&asked(vise::natives::VEHICLE::_HAS_NITROUS,nitrous)&&nitrous.return_bool();
    for(int i=0;i<4;++i){
        // The title numbers the front wheels 0 and 1, the rear ones 4 and 5.
        vise::NativeCall burst;
        fresh.burst[size_t(i)]=burst.push_handle(driver.vehicle)&&burst.push_i32(i<2?i:i+2)&&burst.push_bool(false)&&
            asked(vise::natives::VEHICLE::IS_VEHICLE_TYRE_BURST,burst)&&burst.return_bool();
    }
    car=fresh;
}
motorsport::hud::Sample read_hud(const motorsport::VehicleReading& driver,float seconds) {
    namespace N=vise::natives;
    namespace H=motorsport::hud;
    const auto& car=state.hud_car;
    const auto copy=[](uintptr_t at,auto& out){return motorsport::TopSpeedBackend::copy(at,&out,sizeof(out));};
    H::Sample s{};
    s.model=car.key;s.speed=driver.speed_mps;s.ahead=driver.speed_mps;
    {
        vise::NativeCall way;
        if(way.push_handle(driver.vehicle)&&way.push_bool(true)&&state.host.invoke_native(N::ENTITY::GET_ENTITY_SPEED_VECTOR,way)==VISE_OK&&way.ctx.return_count>=2)
            s.ahead=way.return_vec3().y;
        vise::NativeCall turn;
        if(turn.push_handle(driver.vehicle)&&turn.push_i32(2)&&state.host.invoke_native(N::ENTITY::GET_ENTITY_ROTATION,turn)==VISE_OK&&turn.ctx.return_count>=2){
            const float heading=turn.return_vec3().z*3.14159265f/180.f;
            if(state.hud_heading_car==driver.vehicle&&seconds>0.001f)
                s.turning=std::remainder(heading-state.hud_heading,6.2831853f)/seconds;
            state.hud_heading_car=driver.vehicle;state.hud_heading=heading;
        }
    }
    if(car.target){
        const auto& t=*car.target;
        constexpr float to_rpm=9.5492965855f;
        float revs{},limit{};
        // The engine object's speed and limit, rad/s (engine_hook.cpp).
        if(t.engine&&copy(t.engine+0x34,revs)&&copy(t.engine+0x70,limit)&&std::isfinite(revs+limit)&&revs>=0.f&&revs<5000.f&&limit>0.f&&limit<5000.f){
            s.rpm=revs*to_rpm;s.redline=limit*to_rpm;
        }
        int engaged{},first{},reverse{},count{};
        if(t.gearbox&&copy(t.gearbox+0xc4,engaged)&&copy(t.gearbox+0xe8,first)&&copy(t.gearbox+0xe4,reverse)&&copy(t.gearbox+0xd4,count)&&
           count>1&&count<=16&&engaged>=0&&engaged<count){
            s.gears=true;s.engaged=engaged;s.first=first;s.reverse=reverse;
        }
        if(car.nitrous&&t.engine>motorsport::nitrous::engine_in_component){
            const uintptr_t tank=t.engine-motorsport::nitrous::engine_in_component;
            float level{},size{};uint8_t firing{};
            if(copy(tank+motorsport::nitrous::level_offset,level)&&copy(tank+motorsport::nitrous::capacity_offset,size)&&
               copy(tank+motorsport::nitrous::active_offset,firing)&&std::isfinite(level+size)&&size>0.f&&size<1000.f){
                s.nitrous=std::clamp(level,0.f,size);s.nitrous_size=size;s.nitrous_firing=firing!=0;
            }
        }
    }
    if(float litres{},size{};car.tank&&motorsport::DrivingAids::fuel_level(car.tank,litres,size)){s.fuel=litres;s.tank=size;}
    const auto pressed=[](uint32_t action){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);
        return state.host.invoke_native(vise::natives::PAD::GET_CONTROL_NORMAL,c)==VISE_OK&&c.ctx.return_count?c.return_f32():0.f;
    };
    s.throttle=pressed(motorsport::shopui::action_hash("INPUT_VEH_ACCELERATE"));
    s.brake=pressed(motorsport::shopui::action_hash("INPUT_VEH_BRAKE"));
    // A wheel's pedals are written past the game's controls, which stay at rest.
    if(state.wheel_controls.driving){
        s.throttle=std::abs(state.wheel_controls.throttle);s.brake=state.wheel_controls.brake;
        s.clutch=state.wheel_controls.clutch;
        if(state.wheel){
            const auto ws=state.wheel->state();
            s.steer_deg=ws.reading.steer*float(ws.profile.range)*0.5f;
        }
    }
    const auto of_car=[&driver](uint64_t native,vise::NativeCall& c){return c.push_handle(driver.vehicle)&&asked(native,c);};
    vise::NativeCall brake,running,health;
    s.handbrake=of_car(N::VEHICLE::_IS_VEHICLE_HANDBRAKE_ON,brake)&&brake.return_bool();
    if(of_car(N::VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING,running))s.engine_running=running.return_bool();
    if(of_car(N::VEHICLE::GET_VEHICLE_ENGINE_HEALTH,health))s.engine_health=health.return_f32();
    if(state.engine&&car.key){
        if(const auto& forced=state.engine->forced();forced.boost>0.f){s.boost=motorsport::EngineHook::boost_pressure();s.boost_full=forced.boost;}
    }
    const auto record=motorsport::in_use(car_record(car.key));
    for(int i=0;i<4;++i){
        auto& tyre=s.tyres[size_t(i)];
        tyre.grade=i<2?record.tyres.front:record.tyres.rear;
        tyre.burst=car.burst[size_t(i)];
    }
    // Stage 5: per-corner native tyre thermal (+0xBD8) and road surface material (read-only).
    {
        std::array<motorsport::wheel::TyreWheelInput,4> corners{};
        int valid_corners=0;
        const uint64_t tick_ms=GetTickCount64();
        if(state.wheel_physics.read_corners(tick_ms,500,corners,valid_corners)){
            auto road=motorsport::wheel::Surface::unknown;
            for(int i=0;i<4;++i){
                if(!corners[size_t(i)].valid)continue;
                s.tyres[size_t(i)].temp=corners[size_t(i)].temp;
                s.tyres[size_t(i)].surface=static_cast<uint8_t>(corners[size_t(i)].surface);
                s.tyres[size_t(i)].load=corners[size_t(i)].load;
                s.tyres[size_t(i)].slip_lat=corners[size_t(i)].slip_lat;
                s.tyres[size_t(i)].slip_long=corners[size_t(i)].slip_long;
                if(corners[size_t(i)].contact)road=motorsport::wheel::combine_surface(road,corners[size_t(i)].surface);
            }
            s.road_surface=static_cast<uint8_t>(road);
        }else if(const auto* live=state.contacts.current(driver.vehicle,driver.model,tick_ms)){
            auto road=motorsport::wheel::Surface::unknown;
            for(int i=0;i<std::min(live->count,4);++i){
                const auto& w=live->wheels[size_t(i)];
                if(!w.material.empty()){
                    const auto surf=motorsport::wheel::classify_surface(w.material);
                    s.tyres[size_t(i)].surface=static_cast<uint8_t>(surf);
                    road=motorsport::wheel::combine_surface(road,surf);
                }
            }
            s.road_surface=static_cast<uint8_t>(road);
        }
    }
    s.tcs=record.aids.tcs;s.oversteer=record.aids.oversteer;s.understeer=record.aids.understeer;
    if(state.aids&&state.aids->view().model==car.key){
        for(int i=0;i<4;++i)s.tyres[size_t(i)].worn=i<2?state.aids->view().front_wear:state.aids->view().rear_wear;
        uint64_t cut{},braked{};
        motorsport::DrivingAids::activity(cut,braked);
        s.traction_acting=cut!=state.hud_cuts;s.stability_acting=braked!=state.hud_brakings;
        state.hud_cuts=cut;state.hud_brakings=braked;
    }
    if(state.manual){
        const auto hud=state.manual->hud();
        s.manual=hud.active;s.arming=hud.arming;s.stalled=hud.stalled;s.reason=hud.reason;
        s.neutral=hud.neutral;s.refusals=hud.refusals;s.missing=hud.missing;s.forward_gears=hud.gears;
        s.key=motorsport::manual_key_name();
    }
    // Our own cameras know which view they are; else ask the title's.
    if(state.drive_camera.showing())s.first_person=state.drive_keys.mode==motorsport::drive::Mode::cockpit;
    else {
        vise::NativeCall view;
        s.first_person=asked(N::CAMERA::IS_FIRST_PERSON_CAMERA_ACTIVE,view)&&view.return_bool();
    }
    return s;
}
void hide_hud() {
    if(!state.hud_shown)return;
    state.hud_shown=false;
    if(!(state.shop&&state.shop->open()))state.stage.hide();
}
// The kit goes back once neither the shop nor the dashboard wants it.
void release_stage() {
    if(!state.shop&&!state.hud_on&&(state.stage.hooked()||state.stage.picture()))state.stage.release();
}
void report_hud(Clock::time_point now,const motorsport::hud::View& view,size_t sent) {
    if(now-state.hud_reported<1s)return;
    state.hud_reported=now;
    // What a drawing tick cost since the last report: the usual one and the worst.
    const uint64_t usual=state.hud_draws?state.hud_sum_us/state.hud_draws:0,worst=state.hud_worst_us,draws=state.hud_draws;
    state.hud_sum_us=state.hud_worst_us=state.hud_draws=0;
    const auto number=[](const std::optional<float>& v){return v?std::to_string(int(*v)):std::string("none");};
    std::string text="token="+state.token+"\nshown="+std::to_string(state.hud_shown)+"\nmode="+motorsport::hud::mode_name(state.hud.mode)+
        "\nlayout="+motorsport::hud::mode_name(view.layout)+"\nsprites="+std::to_string(sent)+"\nmax_us="+std::to_string(state.hud_max_us)+
        "\nusual_us="+std::to_string(usual)+"\nworst_us="+std::to_string(worst)+"\ndraws="+std::to_string(draws)+
        "\nmodel="+std::to_string(view.car.model)+"\nspeed="+std::to_string(view.speed)+"\nrpm="+number(view.car.rpm)+"\nredline="+number(view.car.redline)+
        "\ngear="+(view.gear?std::string(1,view.gear):std::string("none"))+"\nfuel="+std::to_string(view.car.fuel)+"/"+std::to_string(view.car.tank)+
        "\nnitrous="+std::to_string(view.car.nitrous)+"/"+std::to_string(view.car.nitrous_size)+"\nfirst_person="+std::to_string(view.car.first_person)+
        "\nmanual="+std::to_string(view.car.manual)+"\nengine_health="+std::to_string(view.car.engine_health)+"\nengine_running="+std::to_string(view.car.engine_running)+
        "\nthrottle="+std::to_string(view.car.throttle)+"\nbrake="+std::to_string(view.car.brake)+"\nodometer_km="+std::to_string(view.odometer_km)+
        "\nroad_surface="+motorsport::wheel::surface_name(static_cast<motorsport::wheel::Surface>(view.car.road_surface))+
        "\ntyre_temps="+std::to_string(view.car.tyres[0].temp)+","+std::to_string(view.car.tyres[1].temp)+","+
        std::to_string(view.car.tyres[2].temp)+","+std::to_string(view.car.tyres[3].temp)+"\nwhy="+state.stage.why()+"\n";
    if(const auto* live=state.contacts.current(state.hud_car.vehicle,state.hud_car.model,GetTickCount64())){
        double total=0;int valid=0;
        for(int i=0;i<live->count;++i){
            const auto load=live->wheels[size_t(i)].load;
            if(load&&*load>=0.f){total+=*load;++valid;}
        }
        if(valid==live->count)text+="total_wheel_load_n="+std::to_string(total)+"\n";
    }
    (void)motorsport::diagnostic_io::replace(state.dir/"hud-status.txt",std::move(text));
}
// Every tick, after the camera's.
void hud_frame(Clock::time_point now) {
    namespace io=motorsport::diagnostic_io;
    state.hud_on=io::present(L"enable-diagnostics")&&io::present(L"enable-experimental-hud")&&!io::present(L"top-speed-cancel")&&!io::failed();
    if(!state.hud_on){state.perf_traffic.release(state.host);hide_hud();release_stage();return;}
    if(!state.hud_loaded)load_hud();
    const float seconds=state.hud_ticked==Clock::time_point{}?0.f:std::chrono::duration<float>(now-state.hud_ticked).count();
    state.hud_ticked=now;
    // The shop and the mod's pages have the screen to themselves.
    const bool busy=(state.shop&&state.shop->open())||state.garage_menu.open()||state.game_shop;
    if(motorsport::game_in_front()&&!busy){
        const bool dash=state.pad.dashboard||state.wheel_ui.dashboard;
        const bool units=state.pad.units||state.wheel_ui.units;
        if(state.hud.key((GetAsyncKeyState(state.hud_key)&0x8000)!=0||dash||units,
                         (GetAsyncKeyState(VK_SHIFT)&0x8000)!=0||units))save_hud_settings();
    }else state.hud.deaf();
    save_odometers(now);
    if(busy||!state.map_validated||!state.manual){state.perf_traffic.release(state.host);hide_hud();return;}
    const auto begin=Clock::now();
    motorsport::VehicleResolver resolver(state.host);
    const auto driver=resolver.read_driver_vehicle(false);
    auto* backend=driver?state.manual->ready_backend():nullptr;
    if(!backend){state.perf_traffic.release(state.host);hide_hud();state.hud_car={};return;}
    if(state.perf_clear_traffic&&!state.wheel_paused&&motorsport::game_in_front()&&motorsport::TrafficOff::available(state.host))
        (void)state.perf_traffic.hold(state.host);
    else state.perf_traffic.release(state.host);
    find_hud_car(*driver,*backend,now);
    if(!state.stage.ready()){
        if(const auto at=backend->observe_parts(driver->vehicle))(void)state.stage.prepare(state.host,at->image,GetTickCount64());
        if(!state.stage.ready()){report_hud(now,{},0);return;}
    }
    if(now-state.hud_checked>=250ms){state.hud_checked=now;state.hud_away=hud_out_of_place();}
    // The figures are kept up while nothing is drawn, so nothing jumps after.
    const auto sample=read_hud(*driver,seconds);
    auto view=state.hud.step(sample,seconds);
    // Stage 6: repeatable acceleration (0-60/100, 1/4 mi, rolling) and braking traps.
    const auto perf_done=state.perf_timer.step(sample.model,sample.speed,sample.throttle,sample.brake,state.hud.metric,seconds);
    const auto ps=state.perf_timer.snapshot();
    view.quarter_s=ps.quarter_s;view.quarter_trap=ps.quarter_trap_mps;
    view.brake_dist_m=ps.brake_dist_m;view.brake_s=ps.brake_s;view.rolling_s=ps.rolling_s;
    if(perf_done){
        const std::string row=(state.perf_rows++==0?motorsport::perf::Timer::csv_header():std::string{})+
            motorsport::perf::Timer::csv_row(GetTickCount64(),*perf_done);
        (void)motorsport::diagnostic_io::append(state.dir/("perf-runs-"+state.token+".csv"),row);
        std::ostringstream pst;pst.imbue(std::locale::classic());
        pst<<"token="<<state.token<<"\nruns="<<state.perf_rows<<"\nmodel="<<std::hex<<perf_done->model<<std::dec
           <<"\nlast_event="<<motorsport::perf::event_name(perf_done->kind)<<"\nlast_time_s="<<perf_done->time_s
           <<"\nlast_dist_m="<<perf_done->distance_m<<"\nlast_trap_mps="<<perf_done->trap_mps
           <<"\nbest_sprint_s="<<ps.best.sprint_s<<"\nbest_high_s="<<ps.best.high_sprint_s
           <<"\nbest_quarter_s="<<ps.best.quarter_s<<"\nbest_quarter_trap_mps="<<ps.best.quarter_trap_mps
           <<"\nbest_rolling_s="<<ps.best.rolling_s<<"\nbest_brake_dist_m="<<ps.best.brake_dist_m<<'\n';
        (void)motorsport::diagnostic_io::replace(state.dir/"perf-status.txt",pst.str());
    }
    // Stage 12: optional SimHub / Codemasters UDP telemetry (off unless port configured).
    {
        uint16_t udp_port=state.telemetry_udp_port;
        if(!udp_port&&state.wheel)udp_port=state.wheel->state().profile.telemetry_udp_port;
        if(udp_port&&!state.wheel_paused){
            motorsport::telemetry_udp::Snapshot snap{};
            snap.time_sec=view.time;
            snap.speed_mps=sample.speed;
            snap.throttle=sample.throttle;
            snap.brake=sample.brake;
            snap.steer=state.wheel_controls.driving?-state.wheel_controls.steer:0.f;
            snap.clutch=state.wheel_controls.driving?state.wheel_controls.clutch:0.f;
            if(sample.gears){
                if(sample.manual&&sample.neutral)snap.gear=0;
                else if(sample.engaged==sample.reverse)snap.gear=-1;
                else if(sample.engaged>=sample.first)snap.gear=sample.engaged-sample.first+1;
            }
            snap.lat_g=view.across;
            snap.long_g=view.along;
            snap.rpm=view.rpm;
            snap.max_rpm=view.redline;
            snap.max_gears=sample.forward_gears>0?sample.forward_gears:6;
            snap.tcs_active=view.traction_lit;
            snap.abs_active=view.stability_lit;
            snap.fuel_litres=sample.fuel;
            snap.tank_litres=sample.tank;
            std::array<motorsport::wheel::TyreWheelInput,4> corners{};
            int vc=0;
            if(state.wheel_physics.read_corners(GetTickCount64(),500,corners,vc)){
                for(int i=0;i<4;++i){
                    if(!corners[size_t(i)].valid)continue;
                    snap.susp_pos[size_t(i)]=corners[size_t(i)].comp;
                    snap.susp_vel[size_t(i)]=corners[size_t(i)].comp_vel;
                    snap.wheel_speed[size_t(i)]=corners[size_t(i)].wheel_speed;
                    snap.tyre_temp[size_t(i)]=std::max(corners[size_t(i)].temp,0.f);
                }
            }
            state.telemetry_udp.send(udp_port,snap);
        }else if(!udp_port){
            state.telemetry_udp.close();
        }
    }
    // Stage 11: opt-in exhaust overrun/shift/2-step pops & mechanical over-rev wear (EV-excluded).
    if(state.wheel&&!state.wheel_paused){
        const auto prof=state.wheel->state().profile;
        const bool is_ice=sample.tank>0.f&&sample.gears&&sample.forward_gears>1&&sample.redline&&*sample.redline>500.f;
        if(prof.exhaust_pops>0&&is_ice&&state.hud_car.target){
            motorsport::drivetrain::ExhaustInput ein{};
            ein.now_ms=GetTickCount64();
            ein.is_ice=is_ice;
            ein.engine_running=sample.engine_running;
            ein.rpm=sample.rpm.value_or(0.f);
            ein.redline=sample.redline.value_or(0.f);
            ein.throttle=sample.throttle;
            ein.speed_mps=sample.speed;
            ein.gear=sample.engaged>=sample.first?sample.engaged-sample.first+1:0;
            ein.two_step_active=prof.two_step_rpm>0&&sample.manual&&sample.speed<=0.8f&&sample.throttle>0.25f&&sample.clutch>=0.85f;
            ein.mode=prof.exhaust_pops;
            if(const auto ev=state.exhaust_pops.step(ein)){
                (void)motorsport::drivetrain::trigger_native_exhaust_event(
                    state.hud_car.target->image,uint32_t(driver->vehicle.lo),ev->hash,ev->intensity);
            }
        }
        if(prof.overrev_wear>0&&is_ice&&sample.engine_running&&sample.rpm&&sample.redline){
            const float loss=motorsport::drivetrain::overrev_health_loss(
                *sample.rpm,*sample.redline,is_ice,sample.engine_running,seconds,prof.overrev_wear);
            if(loss>0.f){
                vise::NativeCall g;
                if(g.push_handle(driver->vehicle)&&asked(vise::natives::VEHICLE::GET_VEHICLE_ENGINE_HEALTH,g)){
                    const float cur=g.return_f32();
                    // Engine health in GTA is 0..1000 (or 0..1 normalized); scale safely and never drop below smoking floor.
                    const float scale=cur>2.f?1.f:0.001f;
                    const float floor_v=cur>2.f?180.f:0.18f;
                    const float next=std::max(floor_v,cur-loss*scale);
                    if(next<cur){
                        vise::NativeCall s_call;
                        if(s_call.push_handle(driver->vehicle)&&s_call.push_f32(next))
                            (void)state.host.invoke_native(vise::natives::VEHICLE::SET_VEHICLE_ENGINE_HEALTH,s_call);
                    }
                }
            }
        }
    }
    if(state.hud_away){hide_hud();return;}
    if(now-state.hud_measured>=1s){
        state.hud_measured=now;
        int32_t w[2]{},h[2]{};
        vise::NativeCall c;c.push_u64(reinterpret_cast<uintptr_t>(w));c.push_u64(reinterpret_cast<uintptr_t>(h));
        if(state.host.invoke_native(vise::natives::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION,c)==VISE_OK&&w[0]>=320&&h[0]>=200&&w[0]<=16384&&h[0]<=16384){
            state.hud_width=std::max(1080.f*float(w[0])/float(h[0]),1440.f);state.hud_scale=float(h[0])/1080.f;
        }
    }
    motorsport::ui::Canvas canvas(state.stage.atlas(),state.hud_width,state.hud_scale);
    motorsport::hud::paint(view,canvas);
    // The layer the title's own pictures use.
    const size_t sent=state.stage.show(state.host,canvas,4);
    state.hud_shown=true;
    const uint64_t took=elapsed_us(begin);
    state.hud_max_us=std::max(state.hud_max_us,took);state.hud_worst_us=std::max(state.hud_worst_us,took);
    state.hud_sum_us+=took;++state.hud_draws;
    report_hud(now,view,sent);
}
