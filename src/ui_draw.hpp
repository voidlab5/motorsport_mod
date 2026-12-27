#pragma once
// The shop's drawing list: every piece of a screen as one textured quad, in
// canvas pixels (1080 down, as wide as the screen's shape makes it). Pages are
// painted into it; sending it to the title's sprite call is shop_sprites.hpp's,
// and tools/render_screens.py draws the same list into a picture.
#include "swatches.hpp"
#include "ui_sheet.hpp"
#include "ui_text.hpp"
#include <cmath>
#include <optional>

namespace motorsport::ui {
struct Colour {
    uint8_t r{255},g{255},b{255},a{255};
    bool operator==(const Colour&) const noexcept=default;
    [[nodiscard]] constexpr Colour faded(float by) const noexcept {return {r,g,b,uint8_t(float(a)*by+0.5f)};}
};
// Which picture a quad is cut from.
enum class Sheet : uint8_t { ours, font, finishes };
struct Quad {
    Sheet sheet{};
    // The middle and the size; `turn` is clockwise on the screen, radians.
    float x{},y{},w{},h{},turn{};
    Colour colour{};
    // The part of the picture, 0 to 1.
    float u0{},v0{},u1{},v1{};
};
enum class Align { left, centre, right };

class Canvas {
public:
    // `screen` is how many screen pixels a canvas pixel is.
    explicit Canvas(const Atlas& atlas,float width=1920.f,float screen=1.f):atlas_(atlas),width_(width),screen_(screen) {}
    [[nodiscard]] const std::vector<Quad>& quads() const noexcept {return quads_;}
    [[nodiscard]] float width() const noexcept {return width_;}
    // Where a place measured from the right edge of a 1920 canvas is on this one.
    [[nodiscard]] float right(float x) const noexcept {return width_-1920.f+x;}

    void rect(Box b,Colour c) {shape("white",b,c);}
    void outline(Box b,float thick,Colour c) {
        rect({b.x,b.y,b.w,thick},c);rect({b.x,b.y+b.h-thick,b.w,thick},c);
        rect({b.x,b.y+thick,thick,b.h-2*thick},c);rect({b.x+b.w-thick,b.y+thick,thick,b.h-2*thick},c);
    }
    // One of our sheet's pictures, tinted.
    void shape(std::string_view name,Box b,Colour c,float turn=0.f) {
        const auto* cell=find_cell(name);
        if(!cell||!c.a||!(b.w>0.f&&b.h>0.f))return;
        // Half a texel in, so a neighbour never shows at the edge.
        const float in=cell->inset;
        push({Sheet::ours,b.x+b.w*0.5f,b.y+b.h*0.5f,b.w,b.h,turn,c,(cell->x+in)/sheet_width,(cell->y+in)/sheet_height,
              (cell->x+cell->w-in)/sheet_width,(cell->y+cell->h-in)/sheet_height});
    }
    // The title's swatch of a colour with a finish; plain without its picture. A
    // box wider than it is high shows a band of the finish.
    void swatch(Box b,uint32_t tint,uint32_t second,const swatches::Finish* finish,const swatches::Pictures* pictures) {
        const auto colour=[](uint32_t c){return Colour{uint8_t(c),uint8_t(c>>8),uint8_t(c>>16)};};
        const auto at=finish&&pictures?pictures->find(finish->picture):swatches::Pictures::const_iterator{};
        if(!finish||!pictures||at==pictures->end()){rect(b,colour(tint));return;}
        using namespace swatches;
        const auto& [first,cuts]=at->second;
        rect(b,colour(blended(tint,second,*finish,cuts.front())));
        const bool wide=b.w>1.5f*b.h;
        const int across=wide?wide_across:small_across;
        const float w=wide?wide_w:small_size,h=wide?wide_h:small_size;
        for(size_t i=1;i<cuts.size();++i){
            const int cell=first+int(i)-1;
            const float x=float(cell%across)*w,y=(wide?wide_top:0.f)+float(cell/across)*h;
            push({Sheet::finishes,b.x+b.w*0.5f,b.y+b.h*0.5f,b.w,b.h,0.f,colour(blended(tint,second,*finish,cuts[i])),
                  (x+0.5f)/sheet_w,(y+0.5f)/sheet_h,(x+w-0.5f)/sheet_w,(y+h-0.5f)/sheet_h});
        }
    }
    // An icon, in the drawing of it made for that size.
    void icon(std::string_view name,Box b,Colour c) {
        if(b.w*screen_>44.f)if(const std::string large=std::string(name)+"+";find_cell(large)){shape(large,b,c);return;}
        shape(name,b,c);
    }
    // A box leaning as the title's tabs do: its foot `lean` left of its top.
    void slanted(Box b,float lean,Colour c) {
        // On whole pixels, or the three pieces show where they meet.
        b.x=std::round(b.x);b.w=std::round(b.w);
        rect({b.x+lean,b.y,b.w-2*lean,b.h},c);
        shape("slant_left",{b.x,b.y,lean,b.h},c);
        shape("slant_right",{b.x+b.w-lean,b.y,lean,b.h},c);
    }
    void line(float x0,float y0,float x1,float y1,float thick,Colour c) {
        const float dx=x1-x0,dy=y1-y0,length=std::hypot(dx,dy);
        if(!(length>0.f))return;
        shape("white",{(x0+x1-length)*0.5f,(y0+y1-thick)*0.5f,length,thick},c,std::atan2(dy,dx));
    }
    [[nodiscard]] float measure(std::string_view text,const TextStyle& style) const {
        const auto set=set_text(atlas_,style,screen_);
        return set.font?set.width(letters(text)):0.f;
    }
    // `y` is the top of the capitals. Returns the width drawn.
    float text(std::string_view text,float x,float y,const TextStyle& style,Colour c,Align align=Align::left,float most=0.f) {
        const auto set=set_text(atlas_,style,screen_);
        if(!set.font)return 0.f;
        auto line=letters(text);
        if(most>0.f)line=cut(set,std::move(line),most);
        return write(set,line,x,y,c,align);
    }
    // Up to `lines` lines, `pitch` apart. Returns how many were written.
    size_t paragraph(std::string_view text,float x,float y,const TextStyle& style,Colour c,float most,float pitch,size_t lines) {
        const auto set=set_text(atlas_,style,screen_);
        const auto broken=wrap(set,letters(text),most,lines);
        for(size_t i=0;i<broken.size();++i)write(set,broken[i],x,y+pitch*float(i),c,Align::left);
        return broken.size();
    }
    // The size the title's own button picture has where a round one is `h` high.
    [[nodiscard]] std::optional<Box> button_size(std::string_view name,float h) const {
        const auto at=atlas_.icons.find(name),round=atlas_.icons.find("btn_a");
        if(at==atlas_.icons.end()||round==atlas_.icons.end()||!(round->second.h>0.f))return {};
        const float scale=h/round->second.h;
        return Box{0.f,0.f,at->second.w*scale,at->second.h*scale};
    }
    // False when the title's atlas has no such button.
    bool button(std::string_view name,Box b,Colour c={}) {
        const auto at=atlas_.icons.find(name);
        if(at==atlas_.icons.end())return false;
        const auto& r=at->second;
        push({Sheet::font,b.x+b.w*0.5f,b.y+b.h*0.5f,b.w,b.h,0.f,c,r.x/atlas_.width,r.y/atlas_.height,
              (r.x+r.w)/atlas_.width,(r.y+r.h)/atlas_.height});
        return true;
    }
private:
    float write(const Set& set,const std::vector<uint32_t>& line,float x,float y,Colour c,Align align) {
        const float w=set.width(line);
        float pen=align==Align::left?x:align==Align::right?x-w:x-w*0.5f;
        const Font& f=*set.font;
        // The glyph boxes carry their edge, and begin above the capitals.
        const float top=y-f.cap_top*set.scale;
        for(const uint32_t code:line){
            if(const auto* g=f.of(code);g&&code!=' '&&code!=0xa0&&g->w>0.f){
                const float gw=g->w*set.scale,gh=g->h*set.scale;
                push({Sheet::font,pen+g->offset*set.scale+gw*0.5f,top+gh*0.5f,gw,gh,0.f,c,g->x/atlas_.width,g->y/atlas_.height,
                      (g->x+g->w)/atlas_.width,(g->y+g->h)/atlas_.height});
            }
            pen+=set.advance(code)+set.spacing;
        }
        return w;
    }
    void push(const Quad& q) {
        if(!q.colour.a)return;
        if(q.turn==0.f&&(q.x+q.w*0.5f<=0.f||q.y+q.h*0.5f<=0.f||q.x-q.w*0.5f>=width_||q.y-q.h*0.5f>=1080.f))return;
        quads_.push_back(q);
    }
    const Atlas& atlas_;
    float width_,screen_;
    std::vector<Quad> quads_;
};
}
