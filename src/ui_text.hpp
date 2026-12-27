#pragma once
// Text for the shop's screens: a picture of glyphs with a box for each (the
// loader's atlas of the title's own fonts), and measuring, cutting and wrapping
// with it. Sizes are in canvas pixels, 1080 down. Plain data, no title calls.
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace motorsport::ui {
struct Box {float x{},y{},w{},h{};};
// The title's four: rows and descriptions, bold words, titles and tabs, hints.
enum class Face { plain, bold, condensed, heavy };
struct Glyph {
    uint32_t code{};
    float x{},y{},w{},h{},offset{},advance{};
};
struct Font {
    Face face{};
    // The pixel size the glyphs were drawn at, and where in their boxes the
    // capitals begin and how tall they are.
    float size{},cap_top{},cap{};
    // Sorted by code.
    std::vector<Glyph> glyphs;
    [[nodiscard]] const Glyph* find(uint32_t code) const noexcept {
        const auto at=std::lower_bound(glyphs.begin(),glyphs.end(),code,[](const Glyph& g,uint32_t c){return g.code<c;});
        return at!=glyphs.end()&&at->code==code?&*at:nullptr;
    }
    // A letter the font lacks is drawn as a question mark.
    [[nodiscard]] const Glyph* of(uint32_t code) const noexcept {
        const auto* g=find(code);
        return g?g:find('?');
    }
};
struct Atlas {
    // The picture's key and its texture's name hash, for the sprite call.
    uint64_t key{};
    uint32_t texture{};
    float width{},height{};
    std::vector<Font> fonts;
    // The title's button pictures, by the loader's names (btn_a, btn_lb, ...).
    std::map<std::string,Box,std::less<>> icons;
    [[nodiscard]] bool ready() const noexcept {return !fonts.empty()&&width>0.f&&height>0.f;}
};
// The smallest drawing of a face at least as big as asked, else its biggest; a
// face the atlas lacks is drawn plain. `pixels` is on the screen, not the canvas.
inline const Font* pick_font(const Atlas& atlas,Face face,float pixels) noexcept {
    for(const Face want:{face,Face::plain}){
        const Font *best=nullptr,*biggest=nullptr;
        for(const auto& f:atlas.fonts){
            if(f.face!=want||!(f.size>0.f))continue;
            if(f.size>=pixels*0.95f&&(!best||f.size<best->size))best=&f;
            if(!biggest||f.size>biggest->size)biggest=&f;
        }
        if(best)return best;
        if(biggest)return biggest;
    }
    return nullptr;
}
// A byte that is not UTF-8 becomes a question mark.
inline std::vector<uint32_t> letters(std::string_view text) {
    std::vector<uint32_t> out;
    for(size_t i=0;i<text.size();){
        const auto first=uint8_t(text[i]);
        const int more=first<0x80?0:first>=0xf0&&first<0xf8?3:first>=0xe0&&first<0xf0?2:first>=0xc2&&first<0xe0?1:-1;
        uint32_t code=more<0?'?':more==0?first:first&(0x3fu>>more);
        ++i;
        for(int k=0;k<more;++k){
            if(i>=text.size()||(uint8_t(text[i])&0xc0)!=0x80){code='?';break;}
            code=(code<<6)|(uint8_t(text[i++])&0x3f);
        }
        out.push_back(code);
    }
    return out;
}
struct TextStyle {
    Face face{Face::plain};
    // How tall the capitals are, canvas pixels: what is measured on the title's
    // own screens.
    float cap{17.f};
    // Extra room between letters.
    float spacing{};
};
// A font with the scale that gives the capitals their height.
struct Set {
    const Font* font{};
    float scale{},spacing{};
    [[nodiscard]] float advance(uint32_t code) const noexcept {
        const auto* g=font->of(code);
        return (g?g->advance:font->size*0.5f)*scale;
    }
    [[nodiscard]] float width(const std::vector<uint32_t>& text) const noexcept {
        float w=0.f;
        for(const uint32_t c:text)w+=advance(c);
        return text.empty()?0.f:w+spacing*float(text.size()-1);
    }
};
// `screen` is screen pixels to a canvas pixel. An unusable atlas gives no font.
inline Set set_text(const Atlas& atlas,const TextStyle& style,float screen=1.f) noexcept {
    const Font* f=pick_font(atlas,style.face,style.cap/0.7f*screen);
    if(!f)return {};
    const float cap=f->cap>0.f?f->cap:f->size*0.7f;
    return {f,style.cap/cap,style.spacing};
}
// Shortened with dots where it is wider than `most`.
inline std::vector<uint32_t> cut(const Set& set,std::vector<uint32_t> text,float most) {
    if(!set.font||set.width(text)<=most)return text;
    const std::vector<uint32_t> dots=set.font->find(0x2026)?std::vector<uint32_t>{0x2026}:std::vector<uint32_t>{'.','.','.'};
    const float room=most-set.width(dots)-set.spacing;
    float w=0.f;size_t keep=0;
    while(keep<text.size()){
        const float next=set.advance(text[keep])+set.spacing;
        if(w+next>room)break;
        w+=next;++keep;
    }
    while(keep&&text[keep-1]==' ')--keep;
    text.resize(keep);
    text.insert(text.end(),dots.begin(),dots.end());
    return text;
}
// Lines no wider than `most`, broken at spaces; the last of `lines` is cut.
inline std::vector<std::vector<uint32_t>> wrap(const Set& set,const std::vector<uint32_t>& text,float most,size_t lines) {
    std::vector<std::vector<uint32_t>> out;
    if(!set.font||!lines)return out;
    size_t at=0;
    while(at<text.size()&&out.size()<lines){
        while(at<text.size()&&text[at]==' ')++at;
        if(at>=text.size())break;
        if(out.size()+1==lines){out.push_back(cut(set,{text.begin()+std::ptrdiff_t(at),text.end()},most));break;}
        size_t end=at,good=at;float w=0.f;
        for(;end<text.size();++end){
            if(text[end]==' ')good=end;
            w+=set.advance(text[end])+(end>at?set.spacing:0.f);
            if(w>most)break;
        }
        // A word longer than the line is cut where the line ends.
        if(end==text.size())good=end;
        else if(good==at)good=std::max(end,at+1);
        out.push_back({text.begin()+std::ptrdiff_t(at),text.begin()+std::ptrdiff_t(good)});
        at=good;
    }
    return out;
}
}
