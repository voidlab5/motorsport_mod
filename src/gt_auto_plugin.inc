// Money and GT Auto on the tick. Included by plugin.cpp after car_record, whose
// state it uses.

// In shop_plugin.inc.
const std::set<uint32_t>& shop_slots();
void read_shop_parts(uintptr_t image,uint32_t kit);

// Whether a charge can be made at all.
bool money_in_use() noexcept {return state.money_on&&state.prices&&state.cash.ready();}
void say(std::string text) {state.shop_message=std::move(text);state.shop_said=Clock::now();}
auto title_read() {
    return [](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
}
int value_of_car() noexcept {return state.car_values.of(state.real_model);}
// Asked once a model.
bool drives_a_car() noexcept {
    if(state.real_model!=state.kind_model){
        state.kind_model=state.real_model;state.kind_car=motorsport::gtauto::is_car(state.host,state.real_model);
    }
    return state.kind_car;
}
// Takes the price, or says why not. True when nothing is owed. The new shop
// pays by the title's rule, from the bank or from cash.
bool charge(int price,bool shop_rule=false) {
    state.last_paid={};
    if(price<=0)return true;
    const auto have=state.cash.balance(state.host);
    if(!have){say("The game's money cannot be read");return false;}
    if(!(shop_rule?motorsport::money::shop_payment(*have,price):motorsport::money::split(*have,price))){
        say("Not enough money: "+motorsport::money::text_of(price));return false;
    }
    const auto paid=state.cash.pay(state.host,price,shop_rule);
    if(!paid){say("The payment did not go through");return false;}
    state.last_paid=*paid;
    state.balance=state.cash.balance(state.host);
    say("Paid "+motorsport::money::text_of(price));
    return true;
}
void write_preview() {
    std::string text;
    if(state.preview){
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"motorsport-preview-v2\n"<<std::hex<<state.preview->model<<' '<<state.preview->slot<<' '<<state.preview->before<<' '
           <<state.preview->item<<'\n';
        for(const auto& [slot,item]:state.preview->was)out<<slot<<' '<<item<<'\n';
        text=out.str();
    }else text="motorsport-preview-v2\n";
    (void)motorsport::diagnostic_io::replace(state.dir/"gtauto-preview.txt",text);
}
void read_preview(const std::string& text) {
    std::istringstream in(text);in.imbue(std::locale::classic());
    std::string header;State::Preview kept{};
    if(!(in>>header&&header=="motorsport-preview-v2"&&(in>>std::hex>>kept.model>>kept.slot>>kept.before>>kept.item)&&
         kept.model&&kept.item))return;
    std::pair<uint32_t,uint32_t> part{};
    while(in>>part.first>>part.second)kept.was.push_back(part);
    std::sort(kept.was.begin(),kept.was.end());
    if(!kept.was.empty())state.preview=std::move(kept);
}
// The car's parts as they are, once the title has no change left to make.
std::optional<motorsport::gtauto::Fitted> settled_parts() {
    motorsport::parts::CarParts car{};
    if(!state.shop_component||!motorsport::parts::read_car(title_read(),state.shop_component,car)||car.records.empty()||
       car.adding||car.removing)return {};
    return motorsport::gtauto::all_items(title_read(),car);
}
// A part being looked at goes back to what was there, and so does whatever it
// pushed out; the tick does it.
void end_preview(vise::NativeHandle vehicle) {
    if(!state.preview)return;
    state.put_back=State::PutBack{vehicle,state.preview->was};
    state.fitted_items[state.preview->slot]=state.preview->before;
    state.preview.reset();write_preview();
}
// Keeps with a bought look what it pushed out, so the car's own can come back.
void keep_displaced(const motorsport::gtauto::Fitted& now) {
    if(!state.bought)return;
    const auto bought=std::move(*state.bought);state.bought.reset();
    auto lost=motorsport::gtauto::displaced(bought.before,now,bought.slot);
    // A paint type bought with a colour is a look of its own, not something the
    // colour pushed out.
    if(bought.with_slot)std::erase_if(lost,[&bought](const auto& part){return part.first==bought.with_slot;});
    if(motorsport::edit_car(state.garage,bought.model,[&](motorsport::CarRecord& r){motorsport::keep_moved(r,bought.slot,lost);}))save_garage();
}
// Fits a part to a car that has `now` on it, with what the title changes along
// with it.
bool fit_look(vise::NativeHandle vehicle,uint32_t slot,uint32_t item,const motorsport::gtauto::Fitted& now) {
    const auto along=motorsport::gtauto::along_with(slot,now);
    for(const uint32_t part:along.remove)(void)motorsport::parts::remove_part(state.host,vehicle,part);
    for(const uint32_t part:along.fit)(void)motorsport::parts::fit_part(state.host,vehicle,part);
    return motorsport::parts::fit_part(state.host,vehicle,item);
}
// The worn parts on the car, which a repair takes off. A part's own group is
// asked of the title once.
std::vector<uint32_t> worn_parts(uintptr_t image,const motorsport::gtauto::Fitted& now) {
    std::vector<uint32_t> out;
    for(const auto& [slot,item]:now){
        auto known=state.worn_known.find({slot,item});
        if(known==state.worn_known.end()){
            const auto listed=motorsport::shop::kind_items(title_read(),image,motorsport::shop::worn_kind,slot);
            const bool worn=std::find(listed.begin(),listed.end(),item)!=listed.end()||motorsport::gtauto::tagged_worn(state.host,item);
            known=state.worn_known.emplace(std::pair{slot,item},worn).first;
        }
        if(known->second)out.push_back(item);
    }
    return out;
}
// The title's price for the damage last read; nothing without it.
std::optional<int> title_repair() {
    if(!state.damage)return {};
    return motorsport::gtauto::repair_price(*state.damage,state.car_values.known(state.real_model),int(state.worn.size()));
}
// What a slot held before the mod first changed it: a part the mod fitted to go
// with one of ours is not the car's own.
uint32_t own_of(uint64_t model,uint32_t current) {
    for(const auto& [key,record]:state.pairs)
        if(key.first==model&&record.added&&record.added==current)return record.original;
    return current;
}
// What the last charge took goes back to where it came from.
void refund() {
    state.cash.refund(state.host,state.last_paid);state.last_paid={};
    state.balance=state.cash.balance(state.host);
}
bool apply_look(uint64_t model,uint32_t slot,uint32_t item,int asked,bool shop_rule,uint32_t with_slot=0,uint32_t with=0,int with_price=0);
// GT Auto's Enter: washing, repairing, or a choice from a list.
void apply_auto(const motorsport::GarageChange& change,bool shop_rule=false) {
    namespace gtauto=motorsport::gtauto;namespace parts=motorsport::parts;
    using Kind=motorsport::GarageChange::Kind;
    if(!state.auto_on||state.shop_vehicle_key!=change.model||!state.shop_vehicle.valid()||!parts::part_natives_available(state.host))return;
    if(change.kind==Kind::wash||change.kind==Kind::repair){
        const auto condition=gtauto::condition(state.host,state.shop_vehicle);
        if(!condition){say("The car's condition cannot be read");return;}
        const bool wash=change.kind==Kind::wash;
        int damage=(gtauto::body_hurt(*condition)?gtauto::repair_bodywork:0)+(gtauto::engine_hurt(*condition)?gtauto::repair_engine:0);
        bool hurt=damage>0;
        std::vector<uint32_t> worn;
        if(!wash&&shop_rule){
            // Parts being tried or put back would bring a worn one back.
            const auto now=settled_parts();
            if(!now||state.preview||state.put_back||state.bought){say("The car is still changing; try again");return;}
            state.damage=gtauto::damage(state.host,state.shop_vehicle);
            state.worn=worn_parts(state.shop_image,*now);
            const auto price=title_repair();
            if(!price){say("The car's condition cannot be read");return;}
            worn=state.worn;damage=*price;hurt=hurt||damage>0||!worn.empty();
        }
        if(wash&&!gtauto::is_dirty(*condition)){say("The car is clean");return;}
        if(!wash&&!hurt){say("Nothing is damaged");return;}
        const int price=!money_in_use()?0:wash?state.prices->wash:damage;
        if(!charge(price,shop_rule))return;
        if(!(wash?gtauto::wash(state.host,state.shop_vehicle):gtauto::repair(state.host,state.shop_vehicle))){
            refund();say("The game would not do it");return;
        }
        for(const uint32_t part:worn)(void)parts::remove_part(state.host,state.shop_vehicle,part);
        if(!worn.empty())state.looks_called=Clock::now();
        if(!wash&&shop_rule&&!price)say("Repaired");
        if(price&&motorsport::edit_car(state.garage,change.model,[&](motorsport::CarRecord& r){
                (void)motorsport::record_charge(r,wash?"wash":"repair",price);}))save_garage();
        state.condition_read={};
        return;
    }
    if(change.kind!=Kind::look||!state.offer||change.value<0||size_t(change.value)>=state.offer->shelves.size())return;
    const auto& shelf=state.offer->shelves[size_t(change.value)];
    const auto& category=gtauto::categories[shelf.category];
    if(change.row<0||size_t(change.row)>shelf.choices.size())return;
    apply_look(change.model,category.slot,change.row?shelf.choices[size_t(change.row-1)].item:0u,
               state.prices?gtauto::price_of(*state.prices,category.kind,value_of_car()):0,shop_rule);
}
// One of the title's parts on the car for its looks, `asked` its price when it
// has not been paid for; item 0 is what the car came with, which the new shop
// charges for as the title's own row does. `with` is a paint type that goes on
// with a colour, `with_price` its share of `asked`. False when nothing came of it.
bool apply_look(uint64_t model,uint32_t slot,uint32_t item,int asked,bool shop_rule,uint32_t with_slot,uint32_t with,int with_price) {
    namespace gtauto=motorsport::gtauto;namespace parts=motorsport::parts;
    if(!state.auto_on||!slot||state.shop_vehicle_key!=model||!state.shop_vehicle.valid()||!parts::part_natives_available(state.host))return false;
    const char* busy="The car is still changing; try again";
    // An earlier purchase is read first, so that all it moved can go back.
    if(state.bought){
        const auto have=settled_parts();
        if(!have){say(busy);return false;}
        keep_displaced(*have);
    }
    const auto record=car_record(model);
    const auto look=record.looks.find(slot);
    const uint32_t shown=state.fitted_items.count(slot)?state.fitted_items.at(slot):0u;
    // What is on the car apart from anything only being looked at.
    const uint32_t current=state.preview&&state.preview->slot==slot?state.preview->before:shown;
    // Every part as the car had it, apart from anything only being looked at.
    const auto base=state.put_back?std::optional{state.put_back->want}:
        state.preview?std::optional{state.preview->was}:settled_parts();
    // The car's own, asked for by its row or by picking the part it came with.
    if(!item||(look!=record.looks.end()&&item==look->second.own)){
        if(look==record.looks.end()){end_preview(state.shop_vehicle);return false;}
        if(!base){say(busy);return false;}
        const int price=shop_rule&&money_in_use()?asked:0;
        if(!charge(price,shop_rule))return false;
        auto own_parts=look->second.was;
        own_parts.push_back({slot,look->second.own});
        std::sort(own_parts.begin(),own_parts.end());
        state.put_back=State::PutBack{state.shop_vehicle,gtauto::as_before(*base,own_parts)};
        state.preview.reset();write_preview();
        state.looks_tried.erase(slot);
        if(motorsport::edit_car(state.garage,model,[slot,price](motorsport::CarRecord& r){
                r.looks.erase(slot);if(price)(void)motorsport::record_charge(r,"stock",price);}))save_garage();
        return true;
    }
    if(look!=record.looks.end()&&look->second.item==item&&!with)return false;
    const uint32_t own=look!=record.looks.end()?look->second.own:own_of(model,current);
    const bool free=!money_in_use()||item==own||motorsport::has_paid(record,motorsport::item_key(item));
    // A colour with a type is charged as one, as the page asked.
    const int price=with?(money_in_use()?asked:0):free?0:asked;
    if(!record.looks.count(slot)&&record.looks.size()>=motorsport::max_looks){say("This car's list of looks is full");return false;}
    if(!base){say(busy);return false;}
    if(!charge(price,shop_rule)){end_preview(state.shop_vehicle);return false;}
    // With another part being looked at, the car goes back first and the tick
    // fits this one after.
    // What the car had in the type's slot, to go back to later.
    uint32_t with_own=0;
    if(with){
        const auto kept=record.looks.find(with_slot);
        if(kept!=record.looks.end())with_own=kept->second.own;
        else for(const auto& [at,held]:*base)if(at==with_slot){with_own=own_of(model,held);break;}
    }
    if(state.put_back){state.put_back->then=item;state.put_back->then_slot=slot;state.put_back->then_with=with;}
    else if(state.preview&&state.preview->item!=item){state.put_back=State::PutBack{state.shop_vehicle,*base,item,slot};state.put_back->then_with=with;}
    else if(!fit_look(state.shop_vehicle,slot,item,*base)||(with&&!parts::fit_part(state.host,state.shop_vehicle,with))){
        refund();say("The game would not fit it");return false;
    }
    state.preview.reset();write_preview();
    state.fitted_items[slot]=item;state.looks_tried[slot]=item;
    state.looks_called=Clock::now();
    if(with){state.fitted_items[with_slot]=with;state.looks_tried[with_slot]=with;}
    if(motorsport::edit_car(state.garage,model,[&](motorsport::CarRecord& r){
            auto& kept=r.looks[slot];
            kept.item=item;kept.own=own;
            const int type_part=with?std::min(with_price,price):0;
            if(!motorsport::has_paid(r,motorsport::item_key(item)))
                (void)motorsport::record_charge(r,motorsport::item_key(item),price-type_part);
            if(with){
                auto& type=r.looks[with_slot];
                type.item=with;type.own=with_own;
                if(!motorsport::has_paid(r,motorsport::item_key(with)))
                    (void)motorsport::record_charge(r,motorsport::item_key(with),type_part);
            }}))save_garage();
    state.bought=State::Bought{model,slot,*base,with?with_slot:0};
    return true;
}
// A restore is made: what was worn there is not to come back with anything put
// back to how it was.
void keep_restored(uint32_t slot,uint32_t item) {
    const auto set=[slot,item](motorsport::gtauto::Fitted& parts){
        std::erase_if(parts,[slot](const auto& p){return p.first==slot;});
        parts.push_back({slot,item});std::sort(parts.begin(),parts.end());
    };
    if(state.put_back)set(state.put_back->want);
    if(state.bought)set(state.bought->before);
}
// The title's restore part fitted, `price` paid for it.
bool apply_restore(uint64_t model,uint32_t slot,uint32_t item,int price) {
    namespace parts=motorsport::parts;
    if(!state.auto_on||!item||state.shop_vehicle_key!=model||!state.shop_vehicle.valid()||!parts::part_natives_available(state.host))return false;
    const int owed=money_in_use()?price:0;
    if(!charge(owed,true))return false;
    if(!parts::fit_part(state.host,state.shop_vehicle,item)){refund();say("The game would not restore it");return false;}
    keep_restored(slot,item);
    state.looks_called=Clock::now();state.items_read={};
    if(owed&&motorsport::edit_car(state.garage,model,[owed](motorsport::CarRecord& r){(void)motorsport::record_charge(r,"restore",owed);}))save_garage();
    return true;
}
// Liveries, stickers or sprayed paint taken off, with the looks of ours in the
// slots they were in, which the tick would otherwise put straight back.
void apply_strip(uint64_t model,const std::vector<uint32_t>& items,int price) {
    namespace parts=motorsport::parts;
    if(!state.auto_on||items.empty()||state.shop_vehicle_key!=model||!state.shop_vehicle.valid()||!parts::part_natives_available(state.host))return;
    if(state.preview||state.put_back||state.bought||!settled_parts()){say("The car is still changing; try again");return;}
    const int owed=money_in_use()?price:0;
    if(!charge(owed,true))return;
    std::set<uint32_t> slots;
    for(const auto& [slot,item]:state.on_car)if(std::find(items.begin(),items.end(),item)!=items.end())slots.insert(slot);
    for(const uint32_t item:items)(void)parts::remove_part(state.host,state.shop_vehicle,item);
    for(const uint32_t slot:slots){state.fitted_items.erase(slot);state.looks_tried.erase(slot);}
    state.looks_called=Clock::now();state.items_read={};
    if(motorsport::edit_car(state.garage,model,[&](motorsport::CarRecord& r){
            for(const uint32_t slot:slots)r.looks.erase(slot);
            if(owed)(void)motorsport::record_charge(r,"strip",owed);}))save_garage();
}
// Every look bought comes off at once and what the car came with goes back on.
// What was paid for stays paid for.
void put_looks_back(uint64_t model,int price=0) {
    namespace gtauto=motorsport::gtauto;
    if(!state.auto_on||state.shop_vehicle_key!=model||!state.shop_vehicle.valid()||
       !motorsport::parts::part_natives_available(state.host))return;
    if(state.bought){
        const auto have=settled_parts();
        if(!have){say("The car is still changing; try again");return;}
        keep_displaced(*have);
    }
    const auto record=car_record(model);
    if(record.looks.empty())return;
    auto want=state.put_back?std::optional{state.put_back->want}:state.preview?std::optional{state.preview->was}:settled_parts();
    if(!want){say("The car is still changing; try again");return;}
    const int owed=money_in_use()?price:0;
    if(!charge(owed,true))return;
    if(owed&&motorsport::edit_car(state.garage,model,[owed](motorsport::CarRecord& r){(void)motorsport::record_charge(r,"stock",owed);}))save_garage();
    // A slot two of them moved goes back to what the first one found there, so
    // the looks' own slots are set after what they pushed out.
    gtauto::Fitted own;
    for(const auto& [slot,look]:record.looks)own.push_back({slot,look.own});
    std::sort(own.begin(),own.end());
    for(const auto& [slot,look]:record.looks)gtauto::keep_first(own,look.was);
    state.put_back=State::PutBack{state.shop_vehicle,gtauto::as_before(*want,own)};
    state.preview.reset();write_preview();
    state.looks_tried.clear();
    if(motorsport::edit_car(state.garage,model,[](motorsport::CarRecord& r){r.looks.clear();}))save_garage();
    say("The car's own looks are back");
}
// Each tick there is a car: the money and lists the pages show, the part being
// looked at, and the chosen looks put back on a car that lacks them.
void shop_tick(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend,Clock::time_point now,bool shown) {
    namespace gtauto=motorsport::gtauto;namespace parts=motorsport::parts;
    state.shop_vehicle=driver.vehicle;state.shop_vehicle_key=driver.model;
    if(!state.shop_message.empty()&&now-state.shop_said>std::chrono::seconds(4))state.shop_message.clear();
    const bool new_shop=state.shop&&state.shop->open();
    const bool open=state.garage_menu.open()||state.shop_test||new_shop;
    if(open&&money_in_use()&&(!state.balance||now-state.balance_read>=std::chrono::seconds(2))){
        state.balance=state.cash.balance(state.host);state.balance_read=now;
    }
    if(!state.auto_on){state.offer.reset();return;}
    const auto at=backend.observe_parts(driver.vehicle);
    if(!at)return;
    state.shop_component=at->component;state.shop_image=at->image;
    const auto read=title_read();
    const bool other=driver.vehicle.lo!=state.looks_vehicle.lo||driver.vehicle.hi!=state.looks_vehicle.hi;
    if(other){
        state.looks_vehicle=driver.vehicle;state.looks_tried.clear();state.condition_read={};state.items_read={};
        state.put_back.reset();state.bought.reset();
        // A part looked at on a car now left behind stays on that car alone.
        if(state.preview&&state.preview->model!=driver.model){state.preview.reset();write_preview();}
    }
    parts::CarParts car{};
    if(now-state.items_read>=std::chrono::milliseconds(500)){
        if(!parts::read_car(read,at->component,car))return;
        state.items_read=now;state.car_kit=car.kit;
        state.fitted_items=gtauto::slot_items(read,car,shop_slots());
        state.on_car=gtauto::all_items(read,car);
    }
    const bool parked=driver.speed_mps>=0.f&&driver.speed_mps<=0.5f;
    const bool may_call=now-state.looks_called>=std::chrono::milliseconds(400);
    // Putting parts back comes before anything else that changes them.
    if(state.put_back){
        if(!parked||!may_call||!parts::part_natives_available(state.host))return;
        const auto have=settled_parts();
        if(!have)return;
        const auto need=gtauto::undo(state.put_back->want,*have);
        if(need.done()){
            if(state.put_back->then){
                (void)fit_look(driver.vehicle,state.put_back->then_slot,state.put_back->then,*have);
                if(state.put_back->then_with)(void)parts::fit_part(state.host,driver.vehicle,state.put_back->then_with);
                state.looks_called=now;
            }
            state.put_back.reset();
        }else if(++state.put_back->tries>4){say("A part could not be put back");state.put_back.reset();}
        else{
            for(const uint32_t item:need.fit)(void)parts::fit_part(state.host,driver.vehicle,item);
            for(const uint32_t item:need.remove)(void)parts::remove_part(state.host,driver.vehicle,item);
            state.looks_called=now;
        }
        state.items_read={};
        return;
    }
    // What a purchase moved, once the title has had time to.
    if(state.bought&&parked&&now-state.looks_called>=std::chrono::milliseconds(1500))
        if(const auto have=settled_parts())keep_displaced(*have);
    if(open){
        if(now-state.condition_read>=std::chrono::seconds(1)){
            state.condition=gtauto::condition(state.host,driver.vehicle);state.condition_read=now;
            if(new_shop){
                state.damage=gtauto::damage(state.host,driver.vehicle);
                state.worn=worn_parts(at->image,state.on_car);
            }
        }
        if(new_shop)read_shop_parts(at->image,state.car_kit);
        const bool stale=!state.offer||state.offer->model!=driver.model||state.offer->kit!=state.car_kit;
        const bool retry=state.offer&&state.offer->unnamed&&state.offer_tries<4&&now-state.offer_built>=std::chrono::seconds(1);
        if(state.car_kit&&!new_shop&&(stale||retry)){
            if(!state.names_asked)state.names_asked=gtauto::load_text(state.host,motorsport::shop::part_names_block);
            state.offer_tries=stale?0:state.offer_tries+1;state.offer_built=now;
            state.offer=std::make_shared<const gtauto::Offer>(gtauto::make_offer(driver.model,state.car_kit,
                motorsport::shop::kit_parts(read,at->image,state.car_kit,gtauto::part_slots())));
        }
    }
    // The part highlighted on a list is fitted to be seen, once the row rests.
    const auto row=state.shop_test&&state.test_peek.first?std::optional{std::pair{state.test_peek.first-1,state.test_peek.second}}:
        state.garage_menu.preview();
    uint32_t wanted=0,slot=0;
    if(row&&parked&&(shown||state.shop_test)&&state.offer&&row->first<state.offer->shelves.size()){
        const auto& shelf=state.offer->shelves[row->first];
        if(row->second&&row->second<=shelf.choices.size()){
            wanted=shelf.choices[row->second-1].item;slot=gtauto::categories[shelf.category].slot;
        }
    }
    uint32_t with=0,with_slot=0;
    if(new_shop&&parked)if(const auto tried=state.shop->tried()){
        slot=tried->first;wanted=tried->second;std::tie(with_slot,with)=state.shop->tried_with();
    }
    if(wanted!=state.preview_wanted||with!=state.preview_with){state.preview_wanted=wanted;state.preview_with=with;state.preview_since=now;}
    if(!parts::part_natives_available(state.host))return;
    if(state.preview&&(!wanted||state.preview->slot!=slot||(state.preview->with&&state.preview->with!=with))&&parked){
        end_preview(driver.vehicle);
        return;
    }
    if(wanted&&may_call&&!state.bought&&now-state.preview_since>=std::chrono::milliseconds(new_shop?150:350)&&
       !(state.preview&&state.preview->item==wanted&&state.preview->with==with)){
        const uint32_t shown_item=state.fitted_items.count(slot)?state.fitted_items.at(slot):0u;
        const uint32_t before=state.preview?state.preview->before:shown_item;
        if(shown_item!=wanted||with){
            const auto have=settled_parts();
            if(!have)return;
            // What the last one tried pushed out of other slots goes back first.
            if(state.preview&&!gtauto::displaced(state.preview->was,*have,slot).empty()){
                end_preview(driver.vehicle);return;
            }
            auto was=state.preview?state.preview->was:*have;
            uint32_t with_before=0;
            for(const auto& [where,held]:was)if(with&&where==with_slot){with_before=held;break;}
            state.preview=State::Preview{driver.model,slot,before,wanted,std::move(was),with?with_slot:0,with_before,with};write_preview();
            state.looks_called=now;(void)fit_look(driver.vehicle,slot,wanted,*have);
            if(with){(void)parts::fit_part(state.host,driver.vehicle,with);state.fitted_items[with_slot]=with;}
        }
        return;
    }
    // The chosen looks, on any car of this kind, one part a call.
    if(!parked||!may_call||state.preview||state.bought)return;
    const auto record=car_record(driver.model);
    for(const auto& [at_slot,look]:record.looks){
        const uint32_t has=state.fitted_items.count(at_slot)?state.fitted_items.at(at_slot):0u;
        if(has==look.item||(state.looks_tried.count(at_slot)&&state.looks_tried.at(at_slot)==look.item))continue;
        state.looks_tried[at_slot]=look.item;state.looks_called=now;
        (void)fit_look(driver.vehicle,at_slot,look.item,state.on_car);
        return;
    }
}
// gtauto-status.txt, once a second while the garage is open.
void report_shop(Clock::time_point now) {
    if(!(state.garage_menu.open()||state.shop_test)||now-state.shop_reported<std::chrono::seconds(1))return;
    state.shop_reported=now;
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"token="<<state.token<<"\nserial="<<state.test_serial<<"\nmoney="<<money_in_use()<<"\nmoney_marker="<<state.money_on<<"\nprices="<<bool(state.prices)
       <<"\ncash_command="<<state.cash.ready()<<"\nauto="<<state.auto_on<<"\ncar_value="<<value_of_car();
    if(state.balance)out<<"\ncash="<<state.balance->cash<<"\nbank="<<state.balance->bank;
    if(state.condition)out<<"\ndirt="<<state.condition->dirt<<"\nengine="<<state.condition->engine<<"\nbody="<<state.condition->body;
    out<<"\nmessage="<<state.shop_message<<"\nkit="<<std::hex<<state.car_kit<<std::dec;
    if(state.offer){
        out<<"\nunnamed="<<state.offer->unnamed;
        for(size_t i=0;i<state.offer->shelves.size();++i){
            const auto& shelf=state.offer->shelves[i];
            out<<"\nshelf="<<i<<';'<<motorsport::gtauto::categories[shelf.category].name<<';'<<shelf.choices.size();
            if(!shelf.choices.empty())out<<';'<<shelf.choices.front().name;
        }
    }
    out<<std::hex;
    for(const auto& [slot,item]:state.fitted_items)out<<"\non="<<slot<<';'<<item;
    if(state.preview)out<<"\npreview="<<state.preview->slot<<';'<<state.preview->before<<';'<<state.preview->item;
    out<<'\n';
    (void)motorsport::diagnostic_io::replace(state.dir/"gtauto-status.txt",out.str());
}
