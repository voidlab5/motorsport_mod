// The wheel on the tick (wheel.hpp, wheel_device.hpp): pedals and steering into
// the car, the shifter into the gearbox, the car back into the wheel. Included
// by plugin.cpp ahead of the dashboard. Behind enable-experimental-wheel; forces
// need enable-wheel-ffb, and TrueForce enable-wheel-trueforce with it
// (docs/WHEEL.md).

// The game's names for what a driver works (its own name hashes).
constexpr uint32_t input_steering=0x74d5e091,input_throttle=0xea0151dc,input_brake=0x0e83633c,input_handbrake=0x281e61a5;
// Full lock of the front wheels for the force model; most cars are near it.
constexpr float road_lock_rad=0.72f;

bool driving_key_down() {
    for(const int key:{int('W'),int('A'),int('S'),int('D'),int(VK_SPACE)})
        if((GetAsyncKeyState(key)&0x8000)!=0)return true;
    return false;
}
void set_input(vise::NativeHandle vehicle,uint32_t input,float value) {
    vise::NativeCall c;
    // A value lasts for the frame it is given in.
    if(c.push_handle(vehicle)&&c.push_u64(input)&&c.push_f32(value)&&c.push_i32(0))
        (void)state.host.invoke_native(vise::natives::VEHICLE::_SET_VEHICLE_CONTROL_INPUT_FLOAT,c);
}
// Whether the wheel drives this kind of thing: cars, bikes and quads.
bool wheeled(uint64_t model) {
    namespace N=vise::natives;
    for(const uint64_t native:{N::VEHICLE::IS_THIS_MODEL_A_CAR,N::VEHICLE::IS_THIS_MODEL_A_BIKE,N::VEHICLE::IS_THIS_MODEL_A_QUADBIKE}){
        vise::NativeCall c;
        if(c.push_u64(model)&&asked(native,c)&&c.return_bool())return true;
    }
    return false;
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
void report_wheel(Clock::time_point now,const motorsport::wheel::State& s,const char* held="no-wheel") {
    if(now-state.wheel_reported<500ms)return;
    state.wheel_reported=now;
    std::ostringstream out;out.imbue(std::locale::classic());
    const auto& c=state.wheel_controls;
    out<<"token="<<state.token<<"\nheld="<<held<<"\nnote="<<s.note<<"\nconnected="<<s.connected<<"\nwheel="<<(s.connected?s.profile.name:std::string("none"))
       <<"\nid="<<std::hex<<s.profile.vid<<':'<<s.profile.pid<<std::dec<<"\npedals_known="<<s.profile.pedals_known<<"\nbad_config_lines="<<s.bad_lines
       <<"\nforces="<<s.forces<<"\ntrueforce="<<s.streaming<<"\ntorque="<<s.torque<<"\nrunaway_cuts="<<s.cuts<<"\naxes=";
    for(int i=0;i<8;++i)out<<(i?",":"")<<s.raw.axis[size_t(i)];
    out<<"\nbuttons=";
    for(int b=0,any=0;b<128;++b)if(s.raw.buttons[size_t(b)])out<<(any++?",":"")<<b+1;
    out<<"\nwheel_steer="<<s.reading.steer<<"\ndriving="<<c.driving<<"\nsteer="<<c.steer<<"\nthrottle="<<c.throttle<<"\nbrake="<<c.brake
       <<"\nclutch="<<s.reading.clutch<<"\nh_pattern="<<c.h_pattern<<"\nlever="<<s.reading.lever
       <<"\ncar_gears="<<(state.manual?state.manual->hud().gears:0)
       <<"\ntest_ticks="<<state.wheel_test_ticks<<"\ntest_turned="<<state.wheel_test_turned<<"\ntest_angle="<<state.wheel_test_angle<<'\n';
    (void)motorsport::diagnostic_io::replace(state.dir/"wheel-status.txt",out.str());
}
void wheel_off() {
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
    if(!state.wheel)state.wheel.emplace(state.dir);
    const bool forces=io::present(L"enable-wheel-ffb");
    state.wheel->want(forces,forces&&io::present(L"enable-wheel-trueforce"));
    const auto s=state.wheel->state();
    W::Command command{};
    if(!s.connected){
        state.wheel_controls={};state.wheel->command(command);
        if(state.manual)state.manual->wheel({});
        report_wheel(now,s);return;
    }
    const bool front=motorsport::game_in_front();
    const bool busy=(state.shop&&state.shop->open())||state.garage_menu.open()||state.game_shop;
    const auto driver=motorsport::VehicleResolver(state.host).read_driver_vehicle(false);
    if(driver&&state.wheel_model!=driver->model){state.wheel_model=driver->model;state.wheel_wheeled=wheeled(driver->model);}
    const bool in_car=driver&&state.wheel_wheeled&&front&&!busy;
    const auto motion=in_car?read_motion(driver->vehicle):W::CarMotion{};
    const bool manual=state.manual&&state.manual->hud().active;
    const bool lever_moved=state.wheel_lever!=100&&s.reading.lever!=state.wheel_lever&&s.reading.lever!=0;
    state.wheel_lever=s.reading.lever;
    auto controls=state.wheel_pilot.step(s.reading,s.profile,front&&driving_key_down(),manual,motion.forward,GetTickCount64());
    if(!in_car){controls.driving=false;controls.up=controls.down=controls.toggle=false;}
    state.wheel_controls=controls;
    if(state.manual){
        // The manual button, or the lever going into a gear with the gears
        // shifting themselves.
        if(in_car&&(controls.toggle||(lever_moved&&!manual&&!state.manual->hud().arming)))state.manual_asked=true;
        motorsport::WheelGears gears;
        gears.connected=true;gears.h_pattern=controls.h_pattern;gears.lever=controls.lever;
        gears.has_clutch=s.profile.clutch.axis!=W::Axis::none;gears.clutch=front?s.reading.clutch:0.f;
        gears.up=controls.up;gears.down=controls.down;
        state.manual->wheel(gears);
    }
    if(controls.driving){
        set_input(driver->vehicle,input_steering,controls.steer);
        set_input(driver->vehicle,input_throttle,controls.throttle);
        set_input(driver->vehicle,input_brake,controls.brake);
        if(controls.handbrake>0.f)set_input(driver->vehicle,input_handbrake,controls.handbrake);
        command.active=true;
        auto car=motion;
        const float ratio=float(s.profile.range)/float(std::max(s.profile.turn,1));
        car.road_angle=-std::clamp(s.reading.steer*ratio,-1.f,1.f)*road_lock_rad;
        command.road=W::road_force(car);
        read_buzz(*driver,car,command.buzz,now);
        command.buzz.throttle=std::max(controls.throttle,0.f);
        command.buzz.cylinders=s.profile.cylinders;
        command.buzz.refusals=state.manual?state.manual->hud().refusals:0u;
    }
    // The parked check needs no keyboard, so the game need not be in front.
    else if(driver&&state.wheel_wheeled&&!busy)test_steering(*driver);
    state.wheel->command(command);
    report_wheel(now,s,!driver?"not-driving":!state.wheel_wheeled?"not-a-road-vehicle":!front?"game-not-in-front":busy?"menu-open":"nothing");
}
