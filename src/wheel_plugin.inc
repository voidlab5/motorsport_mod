// The wheel on the tick (wheel.hpp, wheel_device.hpp, wheel_physics.hpp,
// wheel_steering.hpp): pedals and steering into the car, the shifter into the
// gearbox, physics-synchronous tyre forces back into the wheel. Included by
// plugin.cpp ahead of the dashboard. Behind enable-experimental-wheel; forces
// need enable-wheel-ffb, and TrueForce enable-wheel-trueforce with it (docs/WHEEL.md).

// The game's names for what a driver works (its own name hashes).
constexpr uint32_t input_steering=0x74d5e091,input_throttle=0xea0151dc,input_brake=0x0e83633c,input_handbrake=0x281e61a5;
// Full lock of the front wheels for the classic force model fallback; most cars are near it.
constexpr float road_lock_rad=0.72f;

bool driving_key_down() {
    for(const int key:{int('W'),int('A'),int('S'),int('D'),int(VK_SPACE)})
        if(!(state.wheel&&state.wheel->key_down(key))&&(GetAsyncKeyState(key)&0x8000)!=0)return true;
    return false;
}
bool game_paused() {
    vise::NativeCall c;
    return state.host.invoke_native(vise::natives::MISC::_GET_PAUSE_STATE_FLAGS,c)==VISE_OK&&
        c.ctx.return_count&&c.return_u32()!=0;
}
void set_input(vise::NativeHandle vehicle,uint32_t input,float value) {
    vise::NativeCall c;
    // A value lasts for the frame it is given in.
    if(c.push_handle(vehicle)&&c.push_u64(input)&&c.push_f32(value)&&c.push_i32(0))
        (void)state.host.invoke_native(vise::natives::VEHICLE::_SET_VEHICLE_CONTROL_INPUT_FLOAT,c);
}
// Whether the wheel drives this kind of thing: cars, bikes and quads.
void classify_wheeled(uint64_t model,bool& is_wheeled,bool& is_bike) {
    namespace N=vise::natives;
    const auto ask=[&](uint64_t native){
        vise::NativeCall c;
        return c.push_u64(model)&&asked(native,c)&&c.return_bool();
    };
    const bool car=ask(N::VEHICLE::IS_THIS_MODEL_A_CAR);
    const bool bike=ask(N::VEHICLE::IS_THIS_MODEL_A_BIKE);
    const bool quad=ask(N::VEHICLE::IS_THIS_MODEL_A_QUADBIKE);
    is_bike=!car&&(bike||quad);
    is_wheeled=car||bike||quad;
}
motorsport::wheel::CarMotion read_motion(vise::NativeHandle vehicle) {
    namespace N=vise::natives;
    motorsport::wheel::CarMotion m;
    vise::NativeCall way,turn,ground;
    if(way.push_handle(vehicle)&&way.push_bool(true)&&state.host.invoke_native(N::ENTITY::GET_ENTITY_SPEED_VECTOR,way)==VISE_OK&&way.ctx.return_count>=2){
        const auto v=way.return_vec3();m.right=v.x;m.forward=v.y;
    }
    if(turn.push_handle(vehicle)&&state.host.invoke_native(N::ENTITY::GET_ENTITY_ROTATION_VELOCITY,turn)==VISE_OK&&turn.ctx.return_count>=2)
        m.yaw=turn.return_vec3().z;
    if(ground.push_handle(vehicle)&&asked(N::VEHICLE::IS_VEHICLE_ON_ALL_WHEELS,ground))m.grounded=ground.return_bool();
    return m;
}
// The engine's speed for the vibration, and the gear going in for its knock.
void read_buzz(const motorsport::VehicleReading& driver,const motorsport::wheel::CarMotion& motion,motorsport::wheel::Buzz& buzz,Clock::time_point now) {
    const auto copy=[](uintptr_t at,auto& out){return motorsport::TopSpeedBackend::copy(at,&out,sizeof(out));};
    if(state.wheel_car.vehicle!=driver.vehicle||now-state.wheel_car.found>=1s){
        HudCar fresh{};fresh.vehicle=driver.vehicle;fresh.found=now;
        if(auto* backend=state.manual?state.manual->ready_backend():nullptr)fresh.target=backend->observe_manual_target(driver.vehicle);
        if(state.wheel_car.vehicle!=driver.vehicle)state.wheel_gear=-1;
        state.wheel_car=fresh;
    }
    if(state.wheel_car.target){
        const auto& t=*state.wheel_car.target;
        float revs{},limit{};
        if(t.engine&&copy(t.engine+0x34,revs)&&copy(t.engine+0x70,limit)&&std::isfinite(revs+limit)&&revs>=0.f&&revs<5000.f&&limit>0.f&&limit<5000.f){
            buzz.rpm=revs*9.5492965855f;buzz.redline=limit*9.5492965855f;
        }
        int engaged{};
        if(t.gearbox&&copy(t.gearbox+0xc4,engaged)&&engaged>=0&&engaged<16){
            if(state.wheel_gear>=0&&engaged!=state.wheel_gear)++state.wheel_shifts;
            state.wheel_gear=engaged;
        }
    }
    vise::NativeCall running;
    buzz.engine_on=running.push_handle(driver.vehicle)&&asked(vise::natives::VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING,running)&&running.return_bool();
    buzz.speed=std::hypot(motion.forward,motion.right);
    buzz.grounded=motion.grounded;
    // The rear axle's slip angle: 0 below 6 degrees, all of it by 17.
    const float across=motion.right+motion.yaw*motorsport::wheel::front_axle_m;
    const float angle=buzz.speed>3.f?std::abs(std::atan2(across,std::abs(motion.forward))):0.f;
    buzz.slip=std::clamp((angle-0.1f)/0.2f,0.f,1.f);
    buzz.shifts=state.wheel_shifts;
}
// Marker enable-wheel-steer-test: a parked check of the steering input, with no
// wheel. The car is given the number in wheel-test.txt, and the front left
// wheel's angle and how often it kept it go into the status file.
void test_steering(const motorsport::VehicleReading& driver) {
    namespace io=motorsport::diagnostic_io;
    if(!io::present(L"enable-wheel-steer-test")||driver.speed_mps>0.5f){state.wheel_test_ticks=state.wheel_test_turned=0;state.wheel_test_angle=0.f;return;}
    float value=0.f;
    std::ifstream in(state.dir/"wheel-test.txt");in.imbue(std::locale::classic());
    if(!(in>>value)||!std::isfinite(value)||std::abs(value)>1.f)return;
    if(auto* backend=state.manual?state.manual->ready_backend():nullptr)
        if(const auto wheels=backend->observe_wheels(driver.vehicle)){
            float angle{};
            if(motorsport::TopSpeedBackend::copy(wheels->first_wheel+0x12bc,&angle,sizeof(angle))&&std::isfinite(angle)){
                // Read before this tick's write: what the last one left.
                if(state.wheel_test_ticks){state.wheel_test_angle=angle;if(std::abs(angle)>0.3f*std::abs(value))++state.wheel_test_turned;}
                ++state.wheel_test_ticks;
            }
        }
    set_input(driver.vehicle,input_steering,value);
}
// `held` says why the car is not the wheel's to drive just now.
void report_wheel(Clock::time_point now,const motorsport::wheel::State& s,const char* held="no-wheel",const motorsport::contact::Snapshot* live=nullptr) {
    if(now-state.wheel_reported<500ms)return;
    state.wheel_reported=now;
    const uint64_t tick=GetTickCount64();
    const auto phys=state.wheel_physics.status(tick);
    const auto steer=state.wheel_steering.status();
    std::ostringstream out;out.imbue(std::locale::classic());
    const auto& c=state.wheel_controls;
    out<<"token="<<state.token<<"\nheld="<<held<<"\nnote="<<s.note<<"\nconnected="<<s.connected<<"\nwheel="<<(s.connected?s.profile.name:std::string("none"))
       <<"\nid="<<std::hex<<s.profile.vid<<':'<<s.profile.pid<<std::dec<<"\npedals_known="<<s.profile.pedals_known<<"\nbad_config_lines="<<s.bad_lines
       <<"\nrange="<<s.profile.range<<"\nturn="<<(state.wheel_is_bike?s.profile.bike_turn:s.profile.turn)
       <<"\nsteer_deadzone="<<s.profile.steer_deadzone<<"\nsteer_linearity="<<s.profile.steer_linearity
       <<"\nthrottle_gamma="<<s.profile.throttle_gamma<<"\nbrake_gamma="<<s.profile.brake_gamma<<"\nclutch_gamma="<<s.profile.clutch_gamma
       <<"\nlut_points="<<s.lut_points<<"\naux_connected="<<s.aux_connected
       <<"\nleds_ok="<<s.leds_ok<<"\nleds_mask="<<int(s.leds_mask)
       <<"\npaused="<<state.wheel_paused<<"\nkeys_held="<<s.keys_held<<"\nreversing="<<state.wheel_reversing
       <<"\nforces="<<s.forces<<"\ntrueforce="<<s.streaming<<"\ntorque="<<s.torque<<"\nrunaway_cuts="<<s.cuts
       <<"\nffb_model="<<(s.profile.ffb_model==motorsport::wheel::FfbModel::tyre?"tyre":"classic")
       <<"\nffb_source="<<(s.ffb_diag.used_tyre_model?"tyre":"classic")
       <<"\nffb_diag_total="<<s.ffb_diag.total<<"\nffb_diag_align="<<s.ffb_diag.align
       <<"\nffb_diag_damp="<<s.ffb_diag.damping<<"\nffb_diag_lock="<<s.ffb_diag.soft_lock
       <<"\nffb_diag_detail="<<s.ffb_diag.detail
       <<"\nphys_hook="<<phys.reason<<"\nphys_installed="<<phys.installed<<"\nphys_fault="<<phys.fault
       <<"\nphys_calls="<<phys.calls<<"\nphys_wheels="<<phys.wheels
       <<"\nphys_age_ms="<<(phys.age_ms==UINT64_MAX?-1LL:static_cast<long long>(phys.age_ms))
       <<"\nphys_surface="<<motorsport::wheel::surface_name(phys.axle.surface)
       <<"\nphys_rest_load="<<phys.rest_load<<"\nphys_force_lat="<<phys.axle.force_lat
       <<"\nphys_slip_lat="<<phys.axle.slip_lat<<"\nphys_peak_lat="<<phys.axle.peak_lat
       <<"\nsteer_hook="<<steer.reason<<"\nsteer_direct="<<steer.direct_installed<<"\nsteer_anim="<<steer.anim_installed
       <<"\nsteer_fault="<<steer.fault<<"\nsteer_overrides="<<steer.direct_overrides<<"\nanim_overrides="<<steer.anim_overrides
       <<"\naxes=";
    for(int i=0;i<8;++i)out<<(i?",":"")<<s.raw.axis[size_t(i)];
    out<<"\npov="<<s.raw.pov<<"\nlast_btn="<<state.wheel_last_btn<<"\nbuttons=";
    for(int b=0,any=0;b<128;++b)if(s.raw.buttons[size_t(b)])out<<(any++?",":"")<<b+1;
    out<<"\nwheel_steer="<<s.reading.steer<<"\nwheel_deg="<<(s.reading.steer*float(s.profile.range)*0.5f)
       <<"\nroad_steer_deg="<<state.wheel_road_deg
       <<"\ndriving="<<c.driving<<"\nsteer="<<c.steer<<"\nthrottle="<<c.throttle<<"\nbrake="<<c.brake
       <<"\nclutch="<<s.reading.clutch<<"\nh_pattern="<<c.h_pattern<<"\nlever="<<s.reading.lever
       <<"\ncar_gears="<<(state.manual?state.manual->hud().gears:0)
       <<"\ntest_ticks="<<state.wheel_test_ticks<<"\ntest_turned="<<state.wheel_test_turned<<"\ntest_angle="<<state.wheel_test_angle<<'\n';
    if(live){
        out<<"contact_count="<<live->count<<'\n';
        for(int i=0;i<live->count;++i){
            const auto& w=live->wheels[size_t(i)];
            out<<"contact_"<<i<<"="<<w.id<<','<<w.material<<',';
            if(w.load)out<<*w.load;
            out<<'\n';
        }
    }
    (void)motorsport::diagnostic_io::replace(state.dir/"wheel-status.txt",out.str());
}
void wheel_off() {
    state.wheel_keys.release_all();
    state.wheel_steering.idle();
    state.wheel_physics.idle();
    state.wheel_ui={};state.wheel_ui_ctrl.reset();state.wheel_pending_paddle=0;state.wheel_pending_paddle_at=0;
    state.wheel_paused=false;state.wheel_reversing=false;
    if(!state.wheel)return;
    state.wheel.reset();state.wheel_pilot.reset();state.wheel_controls={};state.wheel_car={};
    if(state.manual)state.manual->wheel({});
}
// Every tick, ahead of the gearbox's.
void wheel_frame(Clock::time_point now) {
    namespace io=motorsport::diagnostic_io;
    namespace W=motorsport::wheel;
    const bool on=state.map_validated&&io::present(L"enable-diagnostics")&&io::present(L"enable-experimental-wheel")&&
        !io::present(L"top-speed-cancel")&&!io::failed();
    if(!on){wheel_off();return;}
    if(!state.wheel)state.wheel.emplace(state.dir,&state.wheel_physics);
    const bool forces=io::present(L"enable-wheel-ffb");
    state.wheel->want(forces,forces&&io::present(L"enable-wheel-trueforce"));
    const auto s=state.wheel->state();
    W::Command command{};
    if(!s.connected){
        state.wheel_keys.release_all();
        state.wheel_steering.idle();
        state.wheel_physics.idle();
        state.wheel_paused=false;state.wheel_reversing=false;
        state.wheel_controls={};state.wheel->command(command);
        if(state.manual)state.manual->wheel({});
        report_wheel(now,s);return;
    }
    const bool front=motorsport::game_in_front();
    const bool shop_open=state.shop&&state.shop->open();
    const bool mod_menu=shop_open||state.garage_menu.open();
    const bool busy=mod_menu||state.game_shop;
    const bool paused=game_paused();
    state.wheel_paused=paused;
    for(int b=0;b<128;++b){
        if(s.raw.buttons[size_t(b)]&&!state.wheel_prev_buttons[size_t(b)])state.wheel_last_btn=b+1;
    }
    state.wheel_prev_buttons=s.raw.buttons;
    state.wheel_ui=state.wheel_ui_ctrl.step(s.reading,front&&(!paused||shop_open),shop_open);
    if(state.wheel_ui.open_menu)state.wheel_open_shop=true;
    const auto driver=motorsport::VehicleResolver(state.host).read_driver_vehicle(false);
    if(driver&&state.wheel_model!=driver->model){
        state.wheel_model=driver->model;
        classify_wheeled(driver->model,state.wheel_wheeled,state.wheel_is_bike);
    }
    const bool in_car=driver&&state.wheel_wheeled&&front&&!busy&&!paused;
    // Regular-game button navigation runs on the 500 Hz wheel thread (Device::run)
    // so it keeps working even when GTA VI pauses script ticks (ESC Pause Menu!).
    state.wheel_keys.release_all();
    state.wheel->bridge_keys(!busy,in_car);
    auto* backend=state.manual?state.manual->ready_backend():nullptr;
    if(driver&&state.wheel_wheeled&&backend){
        state.wheel_physics.tick(driver,backend);
        const auto wheels=backend->observe_wheels(driver->vehicle);
        const auto entity=backend->observe_entity(driver->vehicle);
        if(wheels){
            float road_rad{};
            if(motorsport::TopSpeedBackend::copy(wheels->first_wheel+0x12bc,&road_rad,sizeof(road_rad))&&std::isfinite(road_rad))
                state.wheel_road_deg=road_rad*57.2957795f;
        }
        if(wheels&&entity){
            state.wheel_steering.tick(wheels->image,*entity,wheels->component,
                                      s.profile.direct_steer,s.profile.cabin_anim);
        }else state.wheel_steering.publish(false,0.f,0.f);
    }else{
        state.wheel_road_deg=0.f;
        state.wheel_physics.tick(std::nullopt,nullptr);
        state.wheel_steering.publish(false,0.f,0.f);
    }

    const auto motion=in_car?read_motion(driver->vehicle):W::CarMotion{};
    const bool manual=state.manual&&state.manual->hud().active;
    const bool arming=state.manual&&state.manual->hud().arming;
    const bool lever_moved=state.wheel_lever!=100&&s.reading.lever!=state.wheel_lever&&s.reading.lever!=0;
    state.wheel_lever=s.reading.lever;
    const uint64_t now_ms=GetTickCount64();
    auto controls=state.wheel_pilot.step(s.reading,s.profile,front&&driving_key_down(),manual,motion.forward,now_ms);
    if(!in_car){controls.driving=false;controls.up=controls.down=controls.toggle=false;}
    // Suppress driving handbrake while R3 layer modifier is held.
    if(s.reading.rs)controls.handbrake=0.f;
    // On wheels with R3 (G923/G29/G920), Share is regular game View/Camera and
    // R3+D-pad Up toggles manual (matching controller); paddles & shifter also auto-arm manual.
    const bool toggle_manual=(s.profile.rs<0&&controls.toggle)||state.wheel_ui.toggle_manual;
    state.wheel_controls=controls;
    if(state.manual){
        // Manual button, R3+D-pad Up, H-shifter into a gear, or pulling a paddle
        // while automatic turns manual on.
        const bool paddle_pulled=in_car&&(controls.up||controls.down);
        if(in_car&&(toggle_manual||((lever_moved||paddle_pulled)&&!manual&&!arming)))state.manual_asked=true;
        if(paddle_pulled&&!manual){
            state.wheel_pending_paddle=controls.up?1:-1;
            state.wheel_pending_paddle_at=now_ms;
        }
        bool shift_up=controls.up,shift_down=controls.down;
        if(manual&&state.wheel_pending_paddle){
            if(now_ms>=state.wheel_pending_paddle_at&&now_ms-state.wheel_pending_paddle_at<=1000){
                if(!shift_up&&!shift_down){
                    shift_up=state.wheel_pending_paddle>0;
                    shift_down=state.wheel_pending_paddle<0;
                }
            }
            state.wheel_pending_paddle=0;
        }
        motorsport::WheelGears gears;
        gears.connected=true;gears.h_pattern=controls.h_pattern;gears.lever=controls.lever;
        gears.has_clutch=s.profile.clutch.axis!=W::Axis::none;gears.clutch=front&&!paused?s.reading.clutch:0.f;
        gears.gas=front&&!paused?s.reading.throttle_raw:0.f;
        gears.two_step_rpm=float(s.profile.two_step_rpm);
        gears.auto_upshift_pct=s.profile.auto_upshift_pct;
        gears.up=shift_up;gears.down=shift_down;
        state.manual->wheel(gears);
    }
    if(in_car)read_buzz(*driver,motion,command.buzz,now);
    state.wheel_reversing=false;
    if(controls.driving){
        const int active_turn=std::max(state.wheel_is_bike?s.profile.bike_turn:s.profile.turn,90);
        const float ratio=float(s.profile.range)/float(active_turn);
        const float scaled=std::clamp(s.reading.steer*ratio,-1.f,1.f);
        const float steer_cmd=W::shape_steer(scaled,s.profile.steer_deadzone,s.profile.steer_linearity)*float(s.profile.steer_sign);
        const bool in_neutral=state.manual&&state.manual->in_neutral();
        const bool manual_reversing=manual&&!in_neutral&&(
            (controls.h_pattern&&controls.lever==-1)||
            (!controls.h_pattern&&state.manual&&state.manual->in_reverse()));
        state.wheel_reversing=manual_reversing;
        const float throttle_cmd=manual_reversing?-controls.throttle:controls.throttle;
        controls.steer=steer_cmd;
        controls.throttle=throttle_cmd;
        state.wheel_controls.steer=steer_cmd;
        state.wheel_controls.throttle=throttle_cmd;
        set_input(driver->vehicle,input_steering,steer_cmd);
        set_input(driver->vehicle,input_throttle,throttle_cmd);
        set_input(driver->vehicle,input_brake,controls.brake);
        if(controls.handbrake>0.f)set_input(driver->vehicle,input_handbrake,controls.handbrake);
        const float phys_deg=s.reading.steer*float(s.profile.range)*0.5f;
        state.wheel_steering.publish(true,steer_cmd,phys_deg);

        command.active=true;
        auto car=motion;
        car.road_angle=steer_cmd*road_lock_rad;
        command.motion=car;
        command.road=W::road_force(car);
        command.engine_on=command.buzz.engine_on;
        command.stalled=state.manual?state.manual->hud().stalled:false;
        command.is_bike=state.wheel_is_bike;
        command.speed_mps=std::hypot(car.forward,car.right);
        command.buzz.throttle=std::abs(throttle_cmd);
        command.buzz.cylinders=s.profile.cylinders;
        command.buzz.refusals=state.manual?state.manual->hud().refusals:0u;
    }else{
        state.wheel_steering.publish(false,0.f,0.f);
        // The parked check needs no keyboard, so the game need not be in front.
        if(driver&&state.wheel_wheeled&&!busy&&!paused)test_steering(*driver);
    }
    state.wheel->command(command);
    // Stage 9: feed opt-in brake-TCS, compression braking, and active AWD split into single owners.
    if(state.aids){
        const float live_thr=controls.driving?std::abs(controls.throttle):0.f;
        const bool clutch_open=(state.manual&&state.manual->in_neutral())||s.reading.clutch>=0.85f;
        state.aids->set_drivetrain_extras(s.profile.brake_tcs,s.profile.engine_brake,live_thr,clutch_open);
    }
    if(state.centre){
        float f_slip=0.f,r_slip=0.f;
        std::array<W::TyreWheelInput,4> c4{};int vc=0;
        if(state.wheel_physics.read_corners(now_ms,300,c4,vc)){
            f_slip=std::max(std::abs(c4[0].slip_long),std::abs(c4[1].slip_long));
            r_slip=std::max(std::abs(c4[2].slip_long),std::abs(c4[3].slip_long));
        }
        state.centre->set_active_awd(s.profile.active_awd,f_slip,r_slip,
            controls.driving?std::abs(controls.throttle):0.f,driver?driver->speed_mps:0.f);
    }
    report_wheel(now,s,!driver?"not-driving":!state.wheel_wheeled?"not-a-road-vehicle":!front?"game-not-in-front":paused?"paused":busy?"menu-open":"nothing",
        driver?state.contacts.current(driver->vehicle,driver->model,GetTickCount64()):nullptr);
}
