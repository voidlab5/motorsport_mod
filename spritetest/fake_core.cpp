// A stand-in for the loader's DLL: its game UI table with a font of plain boxes,
// laid out by the offsets read from the real one, not by our own header.
#include <cstdint>
#include <cstring>

namespace {
#pragma pack(push,1)
struct Glyph {uint32_t code;uint16_t x,y,w,h;int16_t offset,advance;} glyphs[95];
#pragma pack(pop)
alignas(8) uint8_t font[48],atlas[64],icon[16],table[0x2e8];
int asked=0,context=0;
template<class T> void put(uint8_t* at,size_t offset,T value) {std::memcpy(at+offset,&value,sizeof(value));}
int32_t load(void*,const char* path,const char* name,uint64_t* key) {
    if(std::strcmp(path,"motorsport/motorsport_ui.png")||std::strcmp(name,"motorsport_ui"))return 5;
    *key=0x5555;return 0;
}
int32_t release(void*,uint64_t key) {return key==0x5555?0:5;}
int32_t fonts(void*,const void** out,const char** reason) {
    *out=nullptr;*reason="building";
    if(asked++)*out=atlas;
    return 0;
}
}
extern "C" __declspec(dllexport) int vise_core_get_gameui_api(void* out,uint32_t size) {
    for(uint32_t i=0;i<95;++i)glyphs[i]={i+32,0,0,16,37,0,16};
    put(font,0x00,static_cast<const char*>("plain"));put(font,0x08,uint32_t(30));put(font,0x0c,int32_t(37));put(font,0x10,int32_t(29));
    put(font,0x14,int32_t(8));put(font,0x18,int32_t(2));put(font,0x1c,int32_t(10));put(font,0x20,int32_t(21));put(font,0x24,uint32_t(95));
    put(font,0x28,static_cast<const void*>(glyphs));
    put(icon,0x00,static_cast<const char*>("btn_a"));put(icon,0x08,uint16_t(100));put(icon,0x0a,uint16_t(100));put(icon,0x0c,uint16_t(64));put(icon,0x0e,uint16_t(64));
    put(atlas,0x00,uint64_t(0x6666));put(atlas,0x08,uint32_t(1));put(atlas,0x0c,uint32_t(2048));put(atlas,0x10,uint32_t(1024));put(atlas,0x14,uint32_t(1));
    put(atlas,0x18,static_cast<const void*>(font));put(atlas,0x30,uint32_t(1));put(atlas,0x38,static_cast<const void*>(icon));
    put(table,0x00,uint32_t(0x2e8));put(table,0x04,uint32_t(1));put(table,0x08,uint32_t(1));put(table,0x10,static_cast<void*>(&context));
    put(table,0x120,&load);put(table,0x128,&release);put(table,0x138,&fonts);
    if(!out||size<4)return 0;
    const uint32_t most=size<sizeof(table)?size:uint32_t(sizeof(table));
    std::memcpy(out,table,most);std::memcpy(out,&most,4);
    return 1;
}
