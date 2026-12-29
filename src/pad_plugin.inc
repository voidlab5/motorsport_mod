// The controller on the tick (pad_drive.hpp), behind enable-experimental-pad.
// Included by plugin.cpp after shop_plugin.inc, ahead of the cameras and the
// dashboard, which read what it asks of them.

bool pad_held(std::span<const uint32_t> actions) {
    for(const uint32_t action:actions){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);
        if(state.host.invoke_native(vise::natives::PAD::IS_CONTROL_PRESSED,c)==VISE_OK&&c.ctx.return_count&&c.return_bool())return true;
    }
    return false;
}
float pad_amount(uint32_t action) {
    vise::NativeCall c;c.push_i32(0);c.push_u32(action);
    if(state.host.invoke_native(vise::natives::PAD::GET_CONTROL_NORMAL,c)!=VISE_OK||!c.ctx.return_count)return 0.f;
    const float value=c.return_f32();
    return std::isfinite(value)?std::clamp(value,-1.f,1.f):0.f;
}
void pad_block(std::span<const uint32_t> actions) {
    for(const uint32_t action:actions){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);c.push_bool(false);
        (void)state.host.invoke_native(vise::natives::PAD::DISABLE_CONTROL_ACTION,c);
    }
}
// A key, or a mouse button: the launcher makes pad buttons of both.
bool key_or_mouse_down() {
    for(const int vk:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_XBUTTON1,VK_XBUTTON2})
        if(GetAsyncKeyState(vk)&0x8000)return true;
    return any_key_down();
}
// Every tick, ahead of the gearbox's.
void pad_frame(Clock::time_point now) {
    namespace io=motorsport::diagnostic_io;
    state.pad={};
    state.pad_on=state.map_validated&&io::present(L"enable-diagnostics")&&io::present(L"enable-experimental-pad")&&
        !io::present(L"top-speed-cancel")&&!io::failed();
    if(!state.pad_on||!motorsport::game_in_front()){
        state.pad_reader.deaf();state.pad_keys=0;
        if(state.manual)state.manual->pad(false,0.f);
        return;
    }
    const bool busy=(state.shop&&state.shop->open())||state.game_shop||state.garage_menu.open();
    const bool driving=state.shop_seen_vehicle.valid()&&now-state.shop_seen_at<1s;
    namespace P=motorsport::pad;
    const float gas=pad_amount(P::action_hash("INPUT_VEH_ACCELERATE")),brake=pad_amount(P::action_hash("INPUT_VEH_BRAKE"));
    motorsport::pad::Buttons is;
    is.lb=pad_held(P::read_lb);is.rs=pad_held(P::read_rs);is.b=pad_held(P::read_b);is.x=pad_held(P::read_x);
    is.up=pad_held(P::read_up);is.down=pad_held(P::read_down);is.left=pad_held(P::read_left);is.right=pad_held(P::read_right);
    is.moving=gas>0.1f||brake>0.1f||std::abs(pad_amount(P::action_hash("INPUT_VEH_MOVE_LR")))>0.3f;
    const bool manual=state.manual&&state.manual->hud().active;
    state.pad=state.pad_reader.read(is,driving&&!busy,key_or_mouse_down(),manual,GetTickCount64());
    if(state.pad.block_gearbox)pad_block(P::gearbox_off);
    if(state.pad.block_layer)pad_block(P::layer_off);
    // Kept until the gearbox is next read, a tenth of a second at most.
    if(state.pad.manual_keys)state.pad_keys=state.pad.manual_keys;
    if(state.manual)state.manual->pad(state.pad.clutch,driving&&!busy?std::max(gas,0.f):0.f);
}
