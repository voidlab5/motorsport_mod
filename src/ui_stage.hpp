#pragma once
// What the shop's pages and the dashboard both draw with: the loader's table and
// fonts, our picture, and the hooks on the title's sprite list. The title has one
// list, so there is one of these; whoever draws last is what shows.
#include "gameui_api.hpp"
#include "shop_sprites.hpp"
#include "swatches.hpp"

namespace motorsport::ui {
class Stage {
public:
    // The picture, the fonts and the hooks, a step at a time: call now and then
    // while something wants to draw. True once it can.
    bool prepare(const vise::Host& host,uintptr_t image,uint64_t now) {
        if(ready())return true;
        if(now<next_try_)return false;
        next_try_=now+1000;
        if(!game_.bind()){why_=game_.why();return false;}
        if(!picture_&&!(picture_=game_.load(sheet_file,sheet_name))){why_=game_.why();return false;}
        // Made on this PC (tools/shop_swatches.py); without it colours are plain.
        if(!finishes_asked_){finishes_asked_=true;finishes_=game_.load(swatches::file,swatches::name);}
        if(!atlas_.ready()){
            auto atlas=game_.atlas();
            if(!atlas){why_="fonts: "+game_.why();return false;}
            atlas_=std::move(*atlas);
        }
        if(!sprites_.install(host,image)){why_=sprites_.why();return false;}
        why_.clear();
        return true;
    }
    [[nodiscard]] bool ready() const noexcept {return sprites_.installed()&&picture_&&atlas_.ready();}
    // Replaces what is on screen, in one of the title's layers. Returns how many
    // sprites were sent.
    size_t show(const vise::Host& host,const Canvas& canvas,int layer) {
        sprites_.layer(layer);
        return sprites_.show(host,canvas,picture_,finishes_,atlas_);
    }
    void hide() noexcept {sprites_.hide();}
    // Gives the title back its code and our pictures: before the mod goes.
    void release() noexcept {
        sprites_.release();
        if(picture_){
            // A frame already handed over may still use it.
            Sleep(200);
            (void)game_.release(picture_);picture_=0;
            if(finishes_)(void)game_.release(finishes_);
            finishes_=0;finishes_asked_=false;
        }
        atlas_={};next_try_=0;
    }
    [[nodiscard]] const Atlas& atlas() const noexcept {return atlas_;}
    [[nodiscard]] bool picture() const noexcept {return picture_!=0;}
    [[nodiscard]] bool finishes() const noexcept {return finishes_!=0;}
    [[nodiscard]] bool hooked() const noexcept {return sprites_.installed();}
    [[nodiscard]] const std::string& why() const noexcept {return why_;}
private:
    GameUi game_;
    SpriteScreen sprites_;
    Atlas atlas_;
    uint64_t picture_{},finishes_{},next_try_{};
    bool finishes_asked_{};
    std::string why_;
};
}
