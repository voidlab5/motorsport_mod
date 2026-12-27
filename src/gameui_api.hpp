#pragma once
// The mod loader's game UI table, for the two things the shop's screens need
// of it: a picture of ours loaded into the title, and the loader's atlas of the
// title's own fonts and buttons. The table is vise_core.dll's export
// vise_core_get_gameui_api(buffer, size): it copies as much as fits, writes how
// much into the first word and returns 1, or 0 while there is no table (read
// from the installed 0.9.1). Its layout is VISE's core/include/vise/game_ui.hpp
// (MIT licence), which only grows at its end; the entries used were checked
// against the installed DLL's own list.
#include "ui_text.hpp"
#include <windows.h>
#include <cstring>
#include <optional>
#include <string>

namespace motorsport::ui {
namespace loader {
struct Glyph {uint32_t code;uint16_t x,y,w,h;int16_t offset,advance;};
struct Font {const char* face;uint32_t size;int32_t line,ascent,descent,pad,cap_top,cap;uint32_t count;const Glyph* glyphs;};
struct Rect {const char* name;uint16_t x,y,w,h;};
struct Atlas {
    uint64_t key;uint32_t texture,width,height,fonts_count;const Font* fonts;
    uint32_t shapes_count;const Rect* shapes;uint32_t icons_count;const Rect* icons;
};
using PictureLoad=int32_t(*)(void*,const char* path,const char* name,uint64_t* key);
using PictureRelease=int32_t(*)(void*,uint64_t key);
using GameAtlas=int32_t(*)(void*,const Atlas**,const char** reason);
struct Table {
    uint32_t size,version,available,reserved;
    void* context;
    void* others[33];
    PictureLoad picture_load;
    PictureRelease picture_release;
    void* picture_bind;
    GameAtlas game_atlas;
};
static_assert(sizeof(Glyph)==16&&sizeof(Font)==48&&sizeof(Atlas)==64);
static_assert(offsetof(Table,picture_load)==0x120&&offsetof(Table,game_atlas)==0x138);
using Get=int(*)(void* out,uint32_t size);
inline constexpr uint32_t version=1;
inline constexpr int32_t ok=0;
// Nothing sane is larger; past this the layout is not what we think.
inline constexpr uint32_t max_fonts=64,max_glyphs=4096,max_icons=512;
}
// Null when the table can be used, else what is wrong with it.
inline const char* table_fault(const loader::Table& t) noexcept {
    if(t.size<sizeof(loader::Table))return "the loader's table is too short";
    if(t.version!=loader::version)return "the loader's table is another version";
    if(!t.available||!t.context)return "the loader does not know this game build";
    if(!t.picture_load||!t.picture_release||!t.game_atlas)return "the loader's table has gaps";
    return nullptr;
}
// The loader's atlas in our terms; nothing when its figures make no sense.
inline std::optional<Atlas> take_atlas(const loader::Atlas& from) {
    Atlas out{};
    out.key=from.key;out.texture=from.texture;out.width=float(from.width);out.height=float(from.height);
    if(!from.key||!from.width||!from.height||!from.fonts||!from.fonts_count||from.fonts_count>loader::max_fonts||
       from.icons_count>loader::max_icons||(from.icons_count&&!from.icons))return {};
    const auto inside=[&](unsigned x,unsigned y,unsigned w,unsigned h){return x+w<=from.width&&y+h<=from.height;};
    for(uint32_t i=0;i<from.fonts_count;++i){
        const auto& f=from.fonts[i];
        if(!f.face||!f.size||!f.glyphs||!f.count||f.count>loader::max_glyphs)return {};
        const std::string_view face=f.face;
        Font font{};
        if(face=="plain"||face=="regular")font.face=Face::plain;
        else if(face=="bold")font.face=Face::bold;
        else if(face=="condensed")font.face=Face::condensed;
        else if(face=="heavy")font.face=Face::heavy;
        else continue;
        font.size=float(f.size);font.cap_top=float(f.cap_top);font.cap=float(f.cap);
        for(uint32_t g=0;g<f.count;++g){
            const auto& at=f.glyphs[g];
            if(!inside(at.x,at.y,at.w,at.h))return {};
            font.glyphs.push_back({at.code,float(at.x),float(at.y),float(at.w),float(at.h),float(at.offset),float(at.advance)});
        }
        std::sort(font.glyphs.begin(),font.glyphs.end(),[](const Glyph& a,const Glyph& b){return a.code<b.code;});
        out.fonts.push_back(std::move(font));
    }
    for(uint32_t i=0;i<from.icons_count;++i){
        const auto& r=from.icons[i];
        if(!r.name||!inside(r.x,r.y,r.w,r.h))return {};
        out.icons.emplace(r.name,Box{float(r.x),float(r.y),float(r.w),float(r.h)});
    }
    if(out.fonts.empty())return {};
    return out;
}
// Every call is for the script thread, on the tick.
class GameUi {
public:
    // Asks the loader for its table. False with why() while it has none.
    bool bind() noexcept {
        if(bound_)return true;
        const HMODULE core=GetModuleHandleW(L"vise_core.dll");
        const auto get=core?reinterpret_cast<loader::Get>(reinterpret_cast<void*>(GetProcAddress(core,"vise_core_get_gameui_api"))):nullptr;
        if(!get){why_="the loader has no game UI table";return false;}
        loader::Table t{};
        if(!get(&t,sizeof(t))){why_="the loader's table is not ready";return false;}
        if(const char* fault=table_fault(t)){why_=fault;return false;}
        table_=t;bound_=true;why_="";
        return true;
    }
    // A picture under the scripts folder, by the name it is to have; 0 on failure.
    uint64_t load(const char* path,const char* name) noexcept {
        uint64_t key=0;
        if(!bound_)return 0;
        if(const auto r=table_.picture_load(table_.context,path,name,&key);r!=loader::ok||!key){
            why_="the picture did not load ("+std::to_string(r)+")";return 0;
        }
        return key;
    }
    bool release(uint64_t key) noexcept {return bound_&&key&&table_.picture_release(table_.context,key)==loader::ok;}
    // The title's fonts, once the loader has drawn them: it works on them from
    // the first call, so keep asking, about once a second.
    std::optional<Atlas> atlas() {
        if(!bound_)return {};
        const loader::Atlas* at=nullptr;const char* reason=nullptr;
        const auto r=table_.game_atlas(table_.context,&at,&reason);
        if(!at){why_=reason?reason:"no fonts ("+std::to_string(r)+")";return {};}
        auto out=take_atlas(*at);
        why_=out?"":"the loader's fonts are not laid out as expected";
        return out;
    }
    [[nodiscard]] const std::string& why() const noexcept {return why_;}
private:
    loader::Table table_{};
    bool bound_{};
    std::string why_;
};
}
