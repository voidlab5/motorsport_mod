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
        else if(line=="mode=off")state.hud.mode=motorsport::hud::Mode::off;
        else if(line=="units=kmh")state.hud.metric=true;
    }
    std::ifstream in(state.dir/"odometer-v1.txt");
    std::ostringstream text;text<<in.rdbuf();
    state.hud.travelled=motorsport::hud::read_travelled(text.str());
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
    HudCar fresh{};fresh.vehicle=driver.vehicle;fresh.found=now;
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
        s.throttle=std::max(state.wheel_controls.throttle,0.f);s.brake=state.wheel_controls.brake;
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
        "\nthrottle="+std::to_string(view.car.throttle)+"\nbrake="+std::to_string(view.car.brake)+"\nodometer_km="+std::to_string(view.odometer_km)+"\nwhy="+state.stage.why()+"\n";
    (void)motorsport::diagnostic_io::replace(state.dir/"hud-status.txt",std::move(text));
}
// Every tick, after the camera's.
void hud_frame(Clock::time_point now) {
    namespace io=motorsport::diagnostic_io;
    state.hud_on=io::present(L"enable-diagnostics")&&io::present(L"enable-experimental-hud")&&!io::present(L"top-speed-cancel")&&!io::failed();
    if(!state.hud_on){hide_hud();release_stage();return;}
    if(!state.hud_loaded)load_hud();
    const float seconds=state.hud_ticked==Clock::time_point{}?0.f:std::chrono::duration<float>(now-state.hud_ticked).count();
    state.hud_ticked=now;
    // The shop and the mod's pages have the screen to themselves.
    const bool busy=(state.shop&&state.shop->open())||state.garage_menu.open()||state.game_shop;
    if(motorsport::game_in_front()&&!busy){
        if(state.hud.key((GetAsyncKeyState(state.hud_key)&0x8000)!=0||state.pad.dashboard||state.pad.units,
                         (GetAsyncKeyState(VK_SHIFT)&0x8000)!=0||state.pad.units))save_hud_settings();
    }else state.hud.deaf();
    save_odometers(now);
    if(busy||!state.map_validated||!state.manual){hide_hud();return;}
    const auto begin=Clock::now();
    motorsport::VehicleResolver resolver(state.host);
    const auto driver=resolver.read_driver_vehicle(false);
    auto* backend=driver?state.manual->ready_backend():nullptr;
    if(!backend){hide_hud();state.hud_car={};return;}
    find_hud_car(*driver,*backend,now);
    if(!state.stage.ready()){
        if(const auto at=backend->observe_parts(driver->vehicle))(void)state.stage.prepare(state.host,at->image,GetTickCount64());
        if(!state.stage.ready()){report_hud(now,{},0);return;}
    }
    if(now-state.hud_checked>=250ms){state.hud_checked=now;state.hud_away=hud_out_of_place();}
    // The figures are kept up while nothing is drawn, so nothing jumps after.
    const auto view=state.hud.step(read_hud(*driver,seconds),seconds);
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
