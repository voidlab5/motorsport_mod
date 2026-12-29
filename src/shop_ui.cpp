#include "shop_ui.hpp"
#include <utility>

namespace motorsport::shopui {
bool ShopUi::prepare(uintptr_t image,uint64_t now) {return stage().prepare(host_,image,now);}
bool ShopUi::start() noexcept {
    if(open_||!ready())return false;
    open_=blocking_=true;asked_=0;last_tick_=0;
    // Where the player was stays, but never a question or an open page.
    screen_.page=Page::tab;screen_.confirm=false;
    catalog_.reset();canvas_.reset();
    measure();
    return true;
}
void ShopUi::close() noexcept {
    if(!open_)return;
    open_=false;
    stage().hide();
    camera_.close(host_,car_);
    catalog_.reset();canvas_.reset();sprites_shown_=0;
}
bool ShopUi::button(uint32_t hash) const noexcept {
    vise::NativeCall c;c.push_i32(0);c.push_u32(hash);
    return host_.invoke_native(vise::natives::PAD::IS_CONTROL_PRESSED,c)==VISE_OK&&c.ctx.return_count&&c.return_bool();
}
float ShopUi::axis(uint32_t hash) const noexcept {
    vise::NativeCall c;c.push_i32(0);c.push_u32(hash);
    return host_.invoke_native(vise::natives::PAD::GET_CONTROL_NORMAL,c)==VISE_OK&&c.ctx.return_count?c.return_f32():0.f;
}
void ShopUi::block() const noexcept {
    for(const uint32_t action:blocked_actions){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);c.push_bool(false);
        (void)host_.invoke_native(vise::natives::PAD::DISABLE_CONTROL_ACTION,c);
    }
}
void ShopUi::measure() noexcept {
    int32_t w[2]{},h[2]{};
    vise::NativeCall c;c.push_u64(reinterpret_cast<uintptr_t>(w));c.push_u64(reinterpret_cast<uintptr_t>(h));
    if(host_.invoke_native(vise::natives::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION,c)!=VISE_OK||w[0]<320||h[0]<200||w[0]>16384||h[0]>16384)return;
    // The pages need the width of a 16:10 screen at least.
    width_=std::max(1080.f*float(w[0])/float(h[0]),1728.f);scale_=float(h[0])/1080.f;
}
bool ShopUi::chord() noexcept {
    const bool stick=button(stick_held[0])||button(stick_held[1]);
    if(stick)for(const uint32_t action:chord_blocked){
        vise::NativeCall c;c.push_i32(0);c.push_u32(action);c.push_bool(false);
        (void)host_.invoke_native(vise::natives::PAD::DISABLE_CONTROL_ACTION,c);
    }
    const bool down=stick&&(button(view_button[0])||button(view_button[1]));
    const bool fresh=down&&!chord_down_;
    chord_down_=down;
    return fresh;
}
void ShopUi::see(ShopView view) {
    if(!open_)return;
    asked_=0;
    view.paint_type=screen_.type;
    catalog_=make_catalog(std::move(view));
    settle(screen_,*catalog_);
    canvas_.reset();
}
std::optional<Command> ShopUi::frame(const Tick& t) {
    if(!open_&&!blocking_)return {};
    auto held=reader_.read(keys_.down,[this](uint32_t hash){return button(hash);},keys_.any(),t.now);
    if(t.wheel_action!=Action::none){
        held.any=true;
        if(held.action==Action::none){held.action=t.wheel_action;held.pad=true;}
    }
    if(!open_){
        // The button that closed it must not also act on the game.
        if(held.any&&t.in_front)block();else blocking_=false;
        return {};
    }
    car_=t.car;
    if(!t.may_stay){close();return {};}
    block();
    const float seconds=last_tick_?std::min(float(t.now-last_tick_)*0.001f,0.1f):0.f;
    last_tick_=t.now;
    std::optional<Command> out;
    const Action pressed=std::exchange(pressed_,Action::none);
    if(!catalog_)repeat_.swallow(held.action);
    else if(t.in_front||pressed!=Action::none){
        const Action polled=repeat_.poll(held.action,t.now),action=pressed!=Action::none?pressed:polled;
        // Until what came of the last command is seen, another could act on
        // what is no longer so. It is not waited for for ever.
        const bool waiting=asked_&&t.now-asked_<answer_ms;
        if(action!=Action::none&&!waiting){
            const bool pad=held.pad;
            const Screen before=screen_;
            out=step(screen_,action,*catalog_);
            // Another paint type changes what the colour pages sell.
            if(screen_.type!=before.type){
                auto view=catalog_->view;view.paint_type=screen_.type;
                catalog_=make_catalog(std::move(view));settle(screen_,*catalog_);
            }
            if(pad!=pad_||!(screen_==before)){pad_=pad;canvas_.reset();}
            if(out&&std::holds_alternative<CloseShop>(*out)){close();left_=true;return {};}
            if(out&&std::holds_alternative<NextCamera>(*out)){camera_.next(t.now);out.reset();}
            if(out)asked_=t.now;
        }
        camera_.orbit(axis(look_across),axis(look_down),seconds);
    }else repeat_.swallow(held.action);
    if(catalog_){
        camera_.want(camera_of(screen_,*catalog_),t.now);
        camera_.frame(host_,t.car,t.now);
        draw();
    }
    return out;
}
void ShopUi::draw() {
    if(!canvas_){
        canvas_.emplace(stage().atlas(),width_,scale_);
        // Away from the title's own shop there is nothing under it to hide.
        paint(screen_,*catalog_,{pad_,cover_},*canvas_);
    }
    sprites_shown_=stage().show(host_,*canvas_,layer_);
}
std::optional<std::pair<uint32_t,uint32_t>> ShopUi::tried() const noexcept {
    if(!open_||!catalog_)return {};
    const auto* item=highlighted(screen_,*catalog_);
    if(!item||item->kind!=Item::Kind::look||item->have==Have::fitted||item->have==Have::came_with)return {};
    return std::pair{item->slot,item->item};
}
std::pair<uint32_t,uint32_t> ShopUi::tried_with() const noexcept {
    if(!tried())return {};
    const auto* item=highlighted(screen_,*catalog_);
    return {item->extra_slot,item->extra_item};
}
std::optional<size_t> ShopUi::part() const noexcept {
    if(!open_||!catalog_)return {};
    const auto* item=highlighted(screen_,*catalog_);
    if(!item||item->kind!=Item::Kind::part||!item->blocked.empty())return {};
    return item->part;
}
std::optional<System> ShopUi::system() const noexcept {
    if(!open_||!catalog_||screen_.page!=Page::setup)return {};
    const auto* section=section_of(screen_,*catalog_);
    if(!section||!section->setup)return {};
    return info(*section->setup).system;
}
void ShopUi::shutdown() noexcept {
    close();blocking_=false;
    // A shared kit may still be drawing the dashboard.
    if(!shared_)own_.release();
}
std::string ShopUi::status() const {
    std::string out="ready="+std::to_string(ready())+"\nopen="+std::to_string(open_)+"\nwhy="+stage().why()+"\nfonts="+std::to_string(stage().atlas().fonts.size())+
        "\nbuttons="+std::to_string(stage().atlas().icons.size())+"\npicture="+std::to_string(stage().picture())+"\nfinishes="+std::to_string(stage().finishes())+"\nhooks="+std::to_string(stage().hooked())+
        "\nsprites="+std::to_string(sprites_shown_)+"\ncamera="+std::to_string(camera_.showing())+"\npad="+std::to_string(pad_)+
        "\ntab="+tab_names[size_t(screen_.tab)]+"\npage="+std::to_string(int(screen_.page));
    if(catalog_){
        if(const auto* s=section_of(screen_,*catalog_))out+="\nsection="+s->title;
        if(const auto* i=highlighted(screen_,*catalog_))out+="\nitem="+i->name+"\nprice="+std::to_string(i->price)+"\nstate="+status_of(*i,catalog_->view).text;
        out+="\nsections="+std::to_string(catalog_->sections.size());
    }
    return out+"\n";
}
}
