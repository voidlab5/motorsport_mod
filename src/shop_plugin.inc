// The new shop on the tick (shop_ui.hpp), behind enable-experimental-shop-ui.
// Included by plugin.cpp after see_car and the settings views, which it uses.

// Every slot the pages show, and those GT Auto's own pages do.
const std::set<uint32_t>& shop_slots() {
    static const std::set<uint32_t> slots=[]{
        auto out=motorsport::shopui::placed_slots();
        out.merge(motorsport::gtauto::part_slots());
        out.merge(motorsport::shopui::restore_slots());
        return out;
    }();
    return slots;
}
bool any_key_down() {
    // Past the mouse's buttons.
    for(int vk=0x08;vk<0xff;++vk)if(GetAsyncKeyState(vk)&0x8000)return true;
    return false;
}
// The title's parts for the car, read once for each kit on a thread of their
// own: there are tens of thousands to look through. Reads its memory only.
void read_shop_parts(uintptr_t image,uint32_t kit) {
    using Parts=std::vector<motorsport::shop::Part>;
    if(state.shop_reading.valid()){
        if(state.shop_reading.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        auto data=state.shop_reading.get();
        state.shop_parts=std::make_shared<const Parts>(std::move(data.parts));
        state.shop_extras=std::make_shared<const motorsport::shop::Extras>(std::move(data.extras));
        state.shop_parts_kit=state.shop_reading_kit;state.shop_parts_read=Clock::now();
        // The names' text loads a little after it is asked for.
        const bool named=std::any_of(state.shop_parts->begin(),state.shop_parts->end(),[](const auto& p){return !p.name.empty();});
        if(named||state.shop_parts->empty())state.shop_parts_tries=4;
    }
    if(!kit||!image)return;
    const bool other=state.shop_parts_kit!=kit;
    if(other)state.shop_parts_tries=0;
    else if(state.shop_parts_tries>=4||Clock::now()-state.shop_parts_read<1s)return;
    ++state.shop_parts_tries;
    if(other){state.shop_parts.reset();state.shop_extras.reset();}
    if(!state.names_asked)state.names_asked=motorsport::gtauto::load_text(state.host,motorsport::shop::part_names_block);
    state.shop_reading_kit=kit;
    state.shop_reading=std::async(std::launch::async,[image,kit]{
        motorsport::shop::ShopData out{motorsport::shop::kit_parts(title_read(),image,kit,shop_slots()),
                                       motorsport::shop::read_extras(title_read(),image,kit)};
        motorsport::shop::prune_discounts(out);
        return out;});
}
// A changed setting, into the sheet in use.
void apply_setting(const motorsport::shopui::SetupChange& change) {
    using namespace motorsport;
    auto& cars=state.garage;
    const bool changed=std::visit([&cars](const auto& c){
        using T=std::decay_t<decltype(c)>;
        if constexpr(std::is_same_v<T,TyreChange>)return set_tyre_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,AeroChange>)return set_aero_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,SuspensionChange>)
            return set_suspension_setting(cars,c.model,c.setup,suspension_kit(car_record(c.model),state.suspension_figures));
        else if constexpr(std::is_same_v<T,DiffChange>)return set_diff_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,CentreChange>)return set_centre_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,GearChange>)return set_gear_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,BrakeChange>)return set_brake_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,EngineChange>)return set_engine_setting(cars,c.model,c.setup);
        else if constexpr(std::is_same_v<T,WeightChange>)return set_weight_setting(cars,c.model,c.setup);
        else return set_aid_setting(cars,c.model,c.setup);
    },change);
    if(changed)save_garage();
}
void apply_shop(const motorsport::shopui::Command& command) {
    using namespace motorsport;
    if(const auto* change=std::get_if<GarageChange>(&command))apply_garage(*change,true);
    else if(const auto* look=std::get_if<shopui::LookChange>(&command)){
        if(apply_look(look->model,look->slot,look->item,look->price,true,look->with_slot,look->with_item,look->with_price)&&look->restore_item)
            (void)apply_restore(look->model,look->restore_slot,look->restore_item,look->restore);
    }else if(const auto* back=std::get_if<shopui::PutBack>(&command))put_looks_back(back->model,back->price);
    else if(const auto* fix=std::get_if<shopui::RestoreChange>(&command))(void)apply_restore(fix->model,fix->slot,fix->item,fix->price);
    else if(const auto* off=std::get_if<shopui::StripChange>(&command))apply_strip(off->model,off->items,off->price);
    else if(const auto* setting=std::get_if<shopui::SetupChange>(&command))apply_setting(*setting);
    else if(std::holds_alternative<shopui::ToggleManual>(command))state.manual_asked=true;
}
// Where the car is; nothing when the title will not say.
std::optional<vise::Vec3> car_position(vise::NativeHandle car) {
    vise::NativeCall c;c.push_handle(car);c.push_vec3({0.f,0.f,0.f});
    if(!car.valid()||state.host.invoke_native(vise::natives::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,c)!=VISE_OK||c.ctx.return_count<2)return {};
    return c.return_vec3();
}
bool native_true(uint64_t native,vise::NativeCall& c) {
    return state.host.invoke_native(native,c)==VISE_OK&&c.ctx.return_count&&c.return_bool();
}
// Why the shop the car is in will not have it, as far as it can be told: the
// police, a trailer, or the wrong kind of shop. Trackers are not read.
std::string shop_refuses(const motorsport::shop::Place14& place) {
    vise::NativeCall bike;bike.push_u64(state.real_model);
    const bool is_bike=native_true(vise::natives::VEHICLE::IS_THIS_MODEL_A_BIKE,bike);
    if(place.bikes&&!is_bike)return "This shop only works on motorcycles";
    if(!place.bikes&&is_bike)return "This shop only works on cars";
    vise::NativeCall who;
    if(state.host.invoke_native(vise::natives::PLAYER::GET_PLAYER_INDEX,who)==VISE_OK&&who.ctx.return_count){
        vise::NativeCall wanted;wanted.push_i32(who.return_i32());
        if(state.host.invoke_native(vise::natives::PLAYER::GET_PLAYER_WANTED_LEVEL,wanted)==VISE_OK&&wanted.ctx.return_count&&wanted.return_i32()>0)
            return "No service while you are wanted";
    }
    vise::NativeCall towed;towed.push_handle(state.shop_vehicle);
    if(native_true(vise::natives::VEHICLE::IS_VEHICLE_ATTACHED_TO_TRAILER,towed))return "No service with a trailer on";
    return {};
}
// Which of the title's discounts are on for this player, here.
std::set<uint32_t> shop_discounts_now() {
    std::set<uint32_t> out;
    if(!state.shop_extras||state.shop_extras->discounts.empty())return out;
    vise::NativeCall ped;
    if(state.host.invoke_native(vise::natives::PLAYER::PLAYER_PED_ID,ped)!=VISE_OK||!ped.ctx.return_count)return out;
    vise::NativeCall bag;bag.push_handle(ped.return_handle());
    if(state.host.invoke_native(vise::natives::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,bag)!=VISE_OK||!bag.ctx.return_count)return out;
    const int inventory=bag.return_i32();
    for(const auto& [rule,factor]:state.shop_extras->discounts){
        const bool vinyl=rule==motorsport::shop::livery_discount&&state.shop_place&&state.shop_place->kind==40;
        vise::NativeCall c;c.push_u32(rule);c.push_u32(vinyl?motorsport::shop::livery_discount_shop:0u);c.push_i32(inventory);
        if(native_true(vise::natives::ITEMDATABASE::_ITEMDATABASE_DOES_PRICE_MODIFIER_APPLY,c))out.insert(rule);
    }
    return out;
}
// Twice a second while the shop is on: whether the car is in one of the title's
// mod shops, and the layer asked for (shop-draw-order.txt, for tuning it).
void watch_game_shop(Clock::time_point now) {
    if(now-state.game_shop_read<500ms)return;
    state.game_shop_read=now;
    std::ifstream in(state.dir/"shop-draw-order.txt");int layer{};
    // The layer over all of the title's own pictures, its shop's hints too.
    state.shop_layer=(in>>layer)&&layer>=0&&layer<=11?layer:10;
    const auto at=car_position(state.shop_seen_vehicle);
    const auto* place=at?motorsport::shop::shop_at(at->x,at->y):nullptr;
    // The script runs other shops too, so the car must stand in a mod shop.
    const bool here=place&&state.shop_image&&motorsport::shop::shop_running(title_read(),state.shop_image);
    if(here)state.shop_place=place;
    else {state.game_shop_shown=false;state.shop_card.reset();}
    state.game_shop=here;
}
// The title's shop is told to leave, as its own exit key would.
void leave_game_shop() {
    static constexpr uint32_t cancel[]{motorsport::shopui::action_hash("INPUT_GAME_MENU_CANCEL"),motorsport::shopui::action_hash("INPUT_FRONTEND_CANCEL")};
    for(const uint32_t action:cancel){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);c.push_f32(1.f);
        (void)state.host.invoke_native(vise::natives::PAD::SET_CONTROL_VALUE_NEXT_FRAME,c);
    }
}
// Once a second while a page is up: which shop this is, what it gives off, what
// is worn, and what the part being looked at has moved.
// The rows of the title's card for the car, asked the way its script asks.
motorsport::facts::CarFacts read_car_facts() {
    namespace V=vise::natives::VEHICLE;
    namespace F=motorsport::facts;
    F::CarFacts out;
    const auto car=state.shop_vehicle;
    if(!car.valid()||!state.real_model)return out;
    const auto ask=[car](uint64_t native,vise::NativeCall& c,std::initializer_list<uint32_t> more={}){
        if(!c.push_handle(car))return false;
        for(const uint32_t at:more)if(!c.push_u32(at))return false;
        return state.host.invoke_native(native,c)==VISE_OK&&c.ctx.return_count>0;};
    const auto of_model=[](uint64_t native,vise::NativeCall& c){
        return c.push_u64(state.real_model)&&state.host.invoke_native(native,c)==VISE_OK&&c.ctx.return_count>0;};
    vise::NativeCall kind,year,segment,seats,health,deformation,burst,windows,decals,lost;
    if(of_model(V::GET_VEHICLE_CLASS_FROM_NAME,kind)){
        const int at=kind.return_i32();state.car_class=at;
        // The classes, in the title's order, by its names for them.
        static constexpr const char* names[]{"Compact","Sedan","SUV","Coupe","Muscle","Sport Classic","Sport","Super"};
        if(at>=0&&at<int(std::size(names)))out.type=names[at];
    }
    out.era=F::era(of_model(V::_GET_VEHICLE_YEAR_FROM_MODEL,year)?year.return_i32():0,
                   of_model(V::_GET_VEHICLE_MARKET_SEGMENT_FROM_MODEL,segment)?segment.return_u32():0u);
    if(ask(V::_GET_NUM_AVAILABLE_VEHICLE_SEATS,seats,{1u})){const int n=seats.return_i32();if(n>0&&n<=64)out.seats=n;}
    F::Hurt hurt{};
    if(!ask(V::_GET_VEHICLE_PERCENT_HEALTH,health,{0u}))return out;
    const float left=health.return_f32();
    if(!std::isfinite(left)||left<0.f||left>1.5f)return out;
    hurt.health=left;
    if(ask(V::_GET_VEHICLE_PERMANENT_DEFORMATION,deformation)){const float d=deformation.return_f32();if(std::isfinite(d)&&d<10.f)hurt.deformation=d;}
    hurt.tyre_burst=ask(V::_IS_VEHICLE_ANY_TYRE_BURST,burst)&&burst.return_bool();
    hurt.window_broken=ask(V::_ARE_ALL_VEHICLE_WINDOWS_UNBROKEN,windows)&&!windows.return_bool();
    hurt.decals=ask(V::_DOES_VEHICLE_HAVE_DAMAGE_DECALS,decals)&&decals.return_bool();
    int how=0;
    if(lost.push_handle(car)&&lost.push_u64(reinterpret_cast<uint64_t>(&how))&&state.host.invoke_native(V::IS_VEHICLE_WHEEL_DESTROYED,lost)==VISE_OK&&
       lost.ctx.return_count&&lost.return_bool())hurt.wheel_lost=how!=2&&how!=3&&how!=6&&how!=8;
    out.condition=F::condition(F::upkeep(state.on_car),hurt);
    return out;
}
void ask_about_shop() {
    const auto now=Clock::now();
    if(now-state.shop_asked<1s)return;
    state.shop_asked=now;
    const auto at=car_position(state.shop_vehicle);
    state.shop_place=at?motorsport::shop::shop_at(at->x,at->y):nullptr;
    state.car_facts=read_car_facts();
    state.shop_discounts=shop_discounts_now();
    if(state.game_shop&&!state.shop_card)state.shop_card=motorsport::shop::card_values(title_read(),state.shop_image);
    std::map<uint32_t,uint32_t> on(state.on_car.begin(),state.on_car.end());
    state.shop_worn.clear();
    if(state.shop_image&&!state.preview)for(const auto& restore:motorsport::shop::restores)
        if(motorsport::shop::restorable(title_read(),state.shop_image,restore.slot,on))state.shop_worn.insert(restore.slot);
}
motorsport::shopui::ShopView::Tried shop_tried_now() {
    motorsport::shopui::ShopView::Tried out;
    if(!state.preview||Clock::now()-state.looks_called<800ms)return out;
    const auto have=settled_parts();
    if(!have)return out;
    static const auto shown=motorsport::shopui::placed_slots();
    out.item=state.preview->item;
    for(const auto& [slot,was]:motorsport::gtauto::displaced(state.preview->was,*have,state.preview->slot))
        if(shown.count(slot)&&!(state.preview->with&&slot==state.preview->with_slot))(was?out.removes:out.adds).push_back(slot);
    return out;
}
// What the pages are told, once the tick has read it.
void show_shop() {
    using motorsport::System;
    if(!state.shop||!state.shop->open()||!state.garage_view.available)return;
    motorsport::shopui::ShopView view{};
    view.garage=state.garage_view;
    ask_about_shop();
    view.shop="Tuning Shop";view.car=state.shop_car_name;view.maker=state.shop_maker;
    if(const auto* place=state.shop_place){
        view.shop=place->name;view.specialty=place->specialty;view.kind=place->kind;
        view.refused=shop_refuses(*place);
        if(!view.refused.empty())view.garage.message=view.refused;
    }
    view.facts=state.car_facts;
    view.discounts=state.shop_discounts;view.worn_slots=state.shop_worn;view.tried=shop_tried_now();
    // The title's own five bars, as its card had them for the car.
    if(state.shop_card){
        motorsport::shopui::Bars bars{};
        for(size_t i=0;i<bars.bar.size();++i)bars.bar[i]=float((*state.shop_card)[i])*0.1f;
        view.bars=bars;
    }
    view.bike=view.garage.no_parts;
    view.parts=state.shop_parts_kit==state.car_kit?state.shop_parts:nullptr;
    view.extras=state.shop_parts_kit==state.car_kit?state.shop_extras:nullptr;
    // The kit is known only while GT Auto is on; without it the looks are not sold.
    if(!state.auto_on){view.parts.reset();view.extras.reset();}
    // A colour only being looked at is not what the car came with.
    for(const auto& part:state.preview?state.preview->was:state.on_car)view.on_car.insert(part.second);
    view.repair=title_repair().value_or(0);view.worn=int(state.worn.size());
    if(state.shop->has_finishes())view.finishes=state.shop_finishes;
    view.figures=state.figures;
    view.manual_available=state.manual&&system_on(view.garage.systems,System::gears);
    if(state.manual){const auto hud=state.manual->hud();view.manual_on=hud.active||hud.arming;view.manual_key=motorsport::manual_key_name();}
    auto& s=view.setup;
    if(state.manual)s.gears=gear_view();
    if(state.diff)s.diff=diff_view();
    if(state.tyres)s.tyres=tyre_view();
    if(state.brakes)s.brakes=brake_view();
    if(state.suspension)s.suspension=suspension_view();
    if(state.engine)s.engine=engine_view();
    if(state.weight)s.weight=weight_view();
    if(state.aero)s.aero=aero_view();
    if(state.centre)s.centre=centre_view();
    if(state.aids)s.aids=aid_view();
    state.shop->see(std::move(view));
}
// The car's name for the card, from the title's own label for its model.
void name_shop_car() {
    if(state.real_model==state.shop_named)return;
    state.shop_named=state.real_model;state.shop_car_name.clear();state.shop_maker.clear();
    for(const auto& [model,name]:state.car_names)if(model==state.real_model){state.shop_maker=name.first;state.shop_car_name=name.second;}
    if(state.shop_car_name.empty())state.shop_car_name="Your car";
}
// Before the tick's own pace: keys, drawing and the camera want every tick.
void shop_frame(Clock::time_point now) {
    if(!state.shop)return;
    const uint64_t ms=GetTickCount64();
    const bool in_front=motorsport::game_in_front();
    if(state.shop_on)watch_game_shop(now);
    // In the title's shop the pages stay while it moves the car about.
    const bool standing=state.shop_on&&now-state.shop_seen_at<1s&&(state.shop_seen_car||(state.game_shop&&state.shop_seen_vehicle.valid()));
    if(state.shop_on&&state.shop->ready()){
        // Ours takes the title's place: once a visit, until left.
        if(state.game_shop&&!state.game_shop_shown&&standing&&!state.shop->open()&&!state.garage_menu.open()&&state.shop->start()){
            state.game_shop_shown=true;state.last_sample={};state.last_demand={};
        }
        // With the title's shop gone, so is ours.
        if(state.game_shop_shown&&!state.game_shop&&state.shop->open())state.shop->close();
        const bool key=in_front&&motorsport::setup_key_down();
        const bool pressed=key&&!state.shop_key_down;
        state.shop_key_down=key;
        const bool wheel_open=std::exchange(state.wheel_open_shop,false);
        const bool chord=in_front&&state.shop->chord();
        // The pad's way in only opens: inside, the right stick has its own job.
        if(pressed||wheel_open||(chord&&!state.shop->open())){
            if(state.shop->open())state.shop->close();
            else if(standing&&!state.garage_menu.open()){(void)state.shop->start();state.last_sample={};state.last_demand={};}
        }
    }
    state.shop->stage(state.game_shop,state.shop_layer);
    motorsport::shopui::Action wheel_action=motorsport::shopui::Action::none;
    switch(state.wheel_ui.shop_action){
        case 1: wheel_action=motorsport::shopui::Action::back;break;
        case 2: wheel_action=motorsport::shopui::Action::up;break;
        case 3: wheel_action=motorsport::shopui::Action::down;break;
        case 4: wheel_action=motorsport::shopui::Action::left;break;
        case 5: wheel_action=motorsport::shopui::Action::right;break;
        case 6: wheel_action=motorsport::shopui::Action::select;break;
        case 7: wheel_action=motorsport::shopui::Action::remove;break;
        case 8: wheel_action=motorsport::shopui::Action::extra;break;
        case 9: wheel_action=motorsport::shopui::Action::tab_left;break;
        case 10: wheel_action=motorsport::shopui::Action::tab_right;break;
        case 11: wheel_action=motorsport::shopui::Action::page_left;break;
        case 12: wheel_action=motorsport::shopui::Action::page_right;break;
        case 13: wheel_action=motorsport::shopui::Action::camera;break;
        default: break;
    }
    const auto command=state.shop->frame({ms,in_front,standing,state.shop_seen_vehicle,wheel_action});
    // Leaving ours leaves the title's: asked a few frames running, after our
    // own keys are let go.
    if(state.shop->left()&&state.game_shop)state.exit_frames=12;
    if(state.exit_frames>0&&!state.shop->open()){--state.exit_frames;if(state.exit_frames<6)leave_game_shop();}
    motorsport::set_shop_open(state.shop->open());
    if(command){
        apply_shop(*command);
        // What came of it is read on the next tick, not the next tenth of a second.
        state.last_sample={};state.last_demand={};state.items_read={};state.balance_read={};
    }
}
// shop-ui-status.txt, once a second while it is on.
void report_shop_ui(Clock::time_point now) {
    if(!state.shop||now-state.shop_ui_reported<(state.shop_test?200ms:1000ms))return;
    state.shop_ui_reported=now;
    std::string text="token="+state.token+"\nserial="+std::to_string(state.test_serial)+"\nshop="+(state.shop_place?state.shop_place->name:"")+"\ngame_shop="+std::to_string(state.game_shop)+"\nlayer="+std::to_string(state.shop_layer)+
        "\nclass="+std::to_string(state.car_class)+" "+state.car_facts.type+" seats="+std::to_string(state.car_facts.seats)+" era="+state.car_facts.era+" body="+state.car_facts.condition+
        "\ndrive_camera="+(state.drive_keys.on?std::string(motorsport::drive::mode_name(state.drive_keys.mode)):std::string("off"))+
        " showing="+std::to_string(state.drive_camera.showing())+" head="+(state.drive_head?std::to_string(state.drive_head->x)+","+std::to_string(state.drive_head->y)+","+std::to_string(state.drive_head->z):std::string("none"))+
        " turn="+std::to_string(state.drive_camera.turn().x)+" "+std::to_string(state.drive_camera.turn().z)+
        " map_deg="+(state.map_set?std::to_string(*state.map_set):std::string("none"))+
        "\ncard="+(state.shop_card?std::to_string((*state.shop_card)[0])+" "+std::to_string((*state.shop_card)[1]):std::string())+
        "\ndiscounts="+std::to_string(state.shop_discounts.size())+"\nworn="+std::to_string(state.shop_worn.size())+"\non="+std::to_string(state.shop_on)+"\nparts="+std::to_string(state.shop_parts?state.shop_parts->size():0)+
        "\nkit="+std::to_string(state.shop_parts_kit)+"\nmessage="+state.shop_message+"\n"+state.shop->status();
    (void)motorsport::diagnostic_io::replace(state.dir/"shop-ui-status.txt",std::move(text));
}
