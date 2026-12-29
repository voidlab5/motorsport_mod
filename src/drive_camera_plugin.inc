// The driving cameras (drive_camera.hpp), behind enable-experimental-cameras.
// The car's size, and the driver's head in it, read once for each.
bool car_size(uint64_t model,motorsport::drive::Size& out) {
    struct alignas(16) Corner {float x{},y{},z{},w{};};
    Corner low{},high{};
    vise::NativeCall c;
    if(!model||!c.push_u64(model)||!c.push_u64(reinterpret_cast<uint64_t>(&low))||!c.push_u64(reinterpret_cast<uint64_t>(&high))||
       state.host.invoke_native(vise::natives::MISC::GET_MODEL_DIMENSIONS,c)!=VISE_OK)return false;
    out={low.x,low.y,low.z,high.x,high.y,high.z};
    return motorsport::drive::sensible(out);
}
std::optional<vise::Vec3> driver_face(vise::NativeHandle car,const motorsport::drive::Size& size) {
    namespace E=vise::natives::ENTITY;
    vise::NativeCall who;
    if(state.host.invoke_native(vise::natives::PLAYER::PLAYER_PED_ID,who)!=VISE_OK||who.ctx.return_count<2)return {};
    const auto ped=who.return_handle();
    if(!ped.valid())return {};
    // The title has no name for the head bone to ask by, so every bone is read.
    std::vector<vise::Vec3> bones;
    for(int i=0;i<400;++i){
        vise::NativeCall at;
        if(!at.push_handle(ped)||!at.push_i32(i)||state.host.invoke_native(E::GET_WORLD_POSITION_OF_ENTITY_BONE,at)!=VISE_OK||at.ctx.return_count<2)continue;
        vise::NativeCall local;
        if(!local.push_handle(car)||!local.push_vec3(at.return_vec3())||
           state.host.invoke_native(E::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS,local)!=VISE_OK||local.ctx.return_count<2)continue;
        bones.push_back(local.return_vec3());
    }
    return motorsport::drive::face_of(bones,size);
}
// The dashboard's needles move only while the title's own camera, under ours, is
// in first person. Only what this switched on is switched off again.
void first_person_under(bool wanted) {
    namespace C=vise::natives::CAMERA;
    if(!wanted&&!state.drive_first_person)return;
    vise::NativeCall ask;
    if(state.host.invoke_native(C::IS_FIRST_PERSON_CAMERA_ACTIVE,ask)!=VISE_OK||!ask.ctx.return_count)return;
    if(ask.return_bool()==wanted){
        if(!wanted)state.drive_first_person=false;
        return;
    }
    vise::NativeCall set;
    if(set.push_bool(wanted)&&state.host.invoke_native(C::_SET_VIEW_MODE_FIRST_PERSON,set)==VISE_OK)state.drive_first_person=wanted;
}
// The title's map turns with its own camera, which stands still under one of
// ours, so the map would too. Its map object keeps a heading it can be locked
// to, in whole degrees, -360 for none. Where that is (title 1.0.2.1), only when
// the two functions around it are the ones expected.
int16_t* map_lock() {
    if(!state.map_image)return nullptr;
    // "mov rax,[rip+...]; ret", the map object's getter, and the unlock's
    // "mov word [rcx+450h],-360; ret".
    constexpr uint8_t getter[]{0x48,0x8b,0x05,0xf9,0x18,0xd7,0x05,0xc3},unlock[]{0x66,0xc7,0x81,0x50,0x04,0x00,0x00,0x98,0xfe,0xc3};
    constexpr uintptr_t getter_rva=0x178a960,unlock_rva=0x22ddd00;
    uint8_t found[sizeof(unlock)]{};
    using Memory=motorsport::TopSpeedBackend;
    if(!Memory::copy(state.map_image+getter_rva,found,sizeof(getter))||std::memcmp(found,getter,sizeof(getter))||
       !Memory::copy(state.map_image+unlock_rva,found,sizeof(unlock))||std::memcmp(found,unlock,sizeof(unlock)))return nullptr;
    uintptr_t object{};
    if(!Memory::copy(state.map_image+getter_rva+7+0x05d718f9,&object,sizeof(object))||!object)return nullptr;
    return reinterpret_cast<int16_t*>(object+0x450);
}
bool write_heading(int16_t* at,int16_t value) noexcept {
    __try {*at=value;return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Forward is up while a camera of ours shows; then the map is the title's again.
// A heading the title locked itself is left alone.
void turn_map(bool wanted) {
    int16_t held{};
    if(!wanted){
        if(!state.map_set)return;
        if(const auto at=map_lock();at&&motorsport::TopSpeedBackend::copy(reinterpret_cast<uintptr_t>(at),&held,sizeof(held))&&held==*state.map_set){
            vise::NativeCall c;(void)state.host.invoke_native(vise::natives::MAP::UNLOCK_MINIMAP_ANGLE,c);
        }
        state.map_set.reset();
        return;
    }
    const auto car=state.shop_seen_vehicle;
    if(!state.map_image&&state.shop_image)state.map_image=state.shop_image;
    if(!state.map_image&&state.manual)if(auto* backend=state.manual->ready_backend())
        if(const auto parts=backend->observe_parts(car))state.map_image=parts->image;
    const auto at=map_lock();
    if(!at||!motorsport::TopSpeedBackend::copy(reinterpret_cast<uintptr_t>(at),&held,sizeof(held))||(held!=-360&&held!=state.map_set.value_or(-360)))return;
    vise::NativeCall ask;
    if(!ask.push_handle(car)||!ask.push_i32(2)||state.host.invoke_native(vise::natives::ENTITY::GET_ENTITY_ROTATION,ask)!=VISE_OK||ask.ctx.return_count<2)return;
    // GET_ENTITY_ROTATION returns radians on title 1.0.2.1; convert to whole degrees (-180..180).
    const auto heading=motorsport::drive::map_heading_rad(ask.return_vec3().z);
    if(write_heading(at,heading))state.map_set=heading;
}
void load_seats() {
    state.drive_seats_loaded=true;
    std::ifstream in(state.dir/"seats-v1.txt");
    std::ostringstream text;text<<in.rdbuf();
    state.drive_seats=motorsport::drive::read_seat_book(text.str());
}
void save_seats(Clock::time_point now,bool force=false) {
    if(!state.drive_seats_dirty)return;
    if(!force&&now-state.drive_seats_saved<1s)return;
    state.drive_seats_saved=now;
    if(motorsport::diagnostic_io::replace(state.dir/"seats-v1.txt",motorsport::drive::write_seat_book(state.drive_seats)))
        state.drive_seats_dirty=false;
}
void adjust_cockpit_seat(uint64_t model,float seconds) {
    if(!model||!motorsport::game_in_front())return;
    const auto held=[](int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;};
    const float dt=std::clamp(seconds,0.005f,0.05f);
    const float move=0.25f*dt;     // 0.25 m/s while held
    const float tilt=0.45f*dt;     // 0.45 rad/s while held
    const float zoom=28.f*dt;      // 28 deg/s while held
    if(held(VK_NUMPAD5)){
        if(state.drive_seats.erase(model)){state.drive_seats_dirty=true;state.hud.say("SEAT RESET",1.4f);}
        return;
    }
    auto cur=state.drive_seats.count(model)?state.drive_seats[model]:motorsport::drive::SeatAdjust{};
    bool changed=false;
    if(held(VK_NUMPAD8)){cur.forward+=move;changed=true;}
    if(held(VK_NUMPAD2)){cur.forward-=move;changed=true;}
    if(held(VK_NUMPAD6)){cur.right+=move;changed=true;}
    if(held(VK_NUMPAD4)){cur.right-=move;changed=true;}
    if(held(VK_NUMPAD9)){cur.up+=move;changed=true;}
    if(held(VK_NUMPAD3)){cur.up-=move;changed=true;}
    if(held(VK_NUMPAD7)){cur.dip-=tilt;changed=true;}
    if(held(VK_NUMPAD1)){cur.dip+=tilt;changed=true;}
    if(held(VK_ADD)){cur.fov+=zoom;changed=true;}
    if(held(VK_SUBTRACT)){cur.fov-=zoom;changed=true;}
    if(changed){
        state.drive_seats[model]=motorsport::drive::clamp_seat(cur);
        state.drive_seats_dirty=true;
    }
}
// Every tick, after the shop's.
void steer_camera(Clock::time_point now) {
    namespace D=motorsport::drive;
    namespace io=motorsport::diagnostic_io;
    if(!state.drive_seats_loaded)load_seats();
    save_seats(now);
    const bool enabled=io::present(L"enable-experimental-cameras")&&!io::present(L"top-speed-cancel")&&!io::failed();
    // The shop and the mod's pages have their own camera and keys.
    const bool busy=(state.shop&&state.shop->open())||state.game_shop||state.garage_menu.open();
    const bool driving=state.shop_seen_vehicle.valid()&&now-state.shop_seen_at<1s;
    if(!enabled||busy||!driving){
        state.drive_keys.deaf();
        if(state.drive_camera.showing())state.drive_camera.close(state.host);
        if(!driving)state.drive_head_car={};
        return;
    }
    if(motorsport::game_in_front()){
        state.drive_keys.keys((GetAsyncKeyState('C')&0x8000)!=0,(GetAsyncKeyState(VK_DOWN)&0x8000)!=0);
        state.drive_keys.pad(state.pad.camera||state.wheel_ui.camera);
    }else state.drive_keys.deaf();
    if(!state.drive_keys.on){
        if(state.drive_camera.showing())state.drive_camera.close(state.host);
        return;
    }
    if(state.real_model!=state.drive_model){
        state.drive_model=0;state.drive_head_car={};
        if(!car_size(state.real_model,state.drive_size))return;
        state.drive_model=state.real_model;
    }
    const auto car=state.shop_seen_vehicle;
    // Once for each car; again a second later while the driver is not yet seated.
    if(state.drive_keys.mode==D::Mode::cockpit&&!(state.drive_head_car==car)&&now-state.drive_head_tried>=1s){
        state.drive_head_tried=now;
        state.drive_head=driver_face(car,state.drive_size);
        if(state.drive_head)state.drive_head_car=car;
    }
    const auto head=state.drive_head_car==car?state.drive_head:std::nullopt;
    // The camera gives with the car in a turn.
    const float seconds=std::chrono::duration<float>(now-state.drive_moved).count();
    state.drive_moved=now;
    const auto mode=state.drive_keys.mode;
    const auto motion=state.drive_camera.motion(state.host,car,seconds);
    D::Seat seat=D::seat_of(mode,state.drive_size,head);
    float look_scale=1.f;
    if(mode==D::Mode::cockpit){
        adjust_cockpit_seat(state.real_model,seconds);
        const auto it=state.drive_seats.find(state.real_model);
        const D::SeatAdjust adj=it!=state.drive_seats.end()?it->second:D::SeatAdjust{};
        look_scale=adj.look_ahead;
        vise::NativeCall lb;lb.push_i32(0);lb.push_u32(motorsport::shopui::action_hash("INPUT_LOOK_BEHIND"));
        const bool look_back=state.host.invoke_native(vise::natives::PAD::IS_CONTROL_PRESSED,lb)==VISE_OK&&lb.ctx.return_count&&lb.return_bool();
        seat=D::apply_seat_adjust(seat,adj,look_back);
    }
    const float steer_right=state.wheel_controls.driving?-state.wheel_controls.steer:0.f;
    const auto sway=state.drive_lean.step(D::sway_with_steer(mode,motion,steer_right,look_scale),seconds);
    (void)state.drive_camera.frame(state.host,car,D::swayed(seat,sway));
}
void drive_camera_frame(Clock::time_point now) {
    steer_camera(now);
    first_person_under(state.drive_camera.showing()&&state.drive_keys.mode==motorsport::drive::Mode::cockpit);
    turn_map(state.drive_camera.showing());
}
