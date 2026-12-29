#pragma once
// Per-wheel contact surface classification and procedural texture parameters.
// Specific native material names remain preserved in diagnostics; this maps them
// to broad driving surface groups for force feedback and TrueForce haptics.
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace motorsport::wheel {

enum class Surface : uint8_t {
    unknown = 0,
    asphalt = 1,
    kerb = 2,
    gravel = 3,
    dirt = 4,
    grass = 5,
    sand = 6,
    snow_ice = 7,
};

inline constexpr const char* surface_name(Surface s) noexcept {
    switch(s){
        case Surface::asphalt: return "asphalt";
        case Surface::kerb: return "kerb";
        case Surface::gravel: return "gravel";
        case Surface::dirt: return "dirt";
        case Surface::grass: return "grass";
        case Surface::sand: return "sand";
        case Surface::snow_ice: return "snow_ice";
        default: return "unknown";
    }
}

inline constexpr uint8_t surface_priority(Surface s) noexcept {
    switch(s){
        case Surface::unknown: return 0;
        case Surface::asphalt: return 1;
        case Surface::grass: return 2;
        case Surface::dirt: return 3;
        case Surface::gravel: return 4;
        case Surface::sand: return 5;
        case Surface::snow_ice: return 6;
        case Surface::kerb: return 7;
    }
    return 0;
}

inline constexpr Surface combine_surface(Surface a,Surface b) noexcept {
    return surface_priority(b)>surface_priority(a)?b:a;
}

inline constexpr bool is_offroad_surface(Surface s) noexcept {
    return s==Surface::gravel||s==Surface::dirt||s==Surface::grass||s==Surface::sand||s==Surface::snow_ice;
}

// Classifies a GTA VI 1.0.2.1 material name into a broad surface group.
// Unknown/empty names stay Surface::unknown rather than guessing asphalt.
inline Surface classify_surface(std::string_view raw) noexcept {
    while(!raw.empty()&&(raw.front()==' '||raw.front()=='\t'||raw.front()=='\r'||raw.front()=='\n'))raw.remove_prefix(1);
    while(!raw.empty()&&(raw.back()==' '||raw.back()=='\t'||raw.back()=='\r'||raw.back()=='\n'))raw.remove_suffix(1);
    if(raw.empty())return Surface::unknown;
    char lower_buf[96]{};
    const size_t len=std::min(raw.size(),sizeof(lower_buf)-1);
    for(size_t i=0;i<len;++i){
        const unsigned char c=static_cast<unsigned char>(raw[i]);
        lower_buf[i]=static_cast<char>((c>='A'&&c<='Z')?(c+('a'-'A')):c);
    }
    const std::string_view n(lower_buf,len);
    const auto starts=[&](std::string_view p){return n.size()>=p.size()&&n.substr(0,p.size())==p;};
    const auto has=[&](std::string_view sub){return n.find(sub)!=std::string_view::npos;};

    constexpr std::array<std::string_view,13> non_drivable{
        "veh_","weapon_","carcass_","liq_","vfx_","script_","phys_",
        "int_","glass_","emissive_","destructible_","animal_","display_"
    };
    for(const auto p:non_drivable)if(starts(p))return Surface::asphalt;

    if(has("rumble_strip")||has("kerb")||has("curb"))return Surface::kerb;
    if(has("_ice")||has("snow")||has("slush"))return Surface::snow_ice;

    const bool terrain_like=starts("terrain_")||starts("pom_")||starts("deform_")||
        starts("submerged_")||starts("track_")||starts("stunt_")||starts("veg_")||
        n=="road_dirt_track"||n=="road_dirt_track_loose"||
        n=="road_gravel"||n=="road_gravel_loose"||
        n=="road_sand_track"||n=="road_sand_track_loose"||
        n=="path_dirt_track"||n=="path_gravel"||n=="path_sand_track"||
        n=="railroad_gravel"||n=="obj_manure"||n=="obj_coal"||n=="obj_ash"||n=="obj_waste_pile";
    if(!terrain_like)return Surface::asphalt;

    if(has("sandstone")||has("concrete")||has("tree_trunk")||has("veg_cactus")||
       has("veg_coral")||has("rock_hard")||has("rock_moss")||has("limestone")||has("coral"))
        return Surface::asphalt;
    if(has("gravel")||has("scree"))return Surface::gravel;
    if(has("mixed_sand_dirt")||has("mixed_dirt_grass"))return Surface::dirt;
    if(has("sand"))return Surface::sand;
    if(has("grass")||has("moss")||has("marsh")||starts("veg_")||has("periphyton_hard"))
        return Surface::grass;
    return Surface::dirt;
}

struct SurfaceTexture {
    float hz{};
    float amp{};
    float harmonic{};
};

inline SurfaceTexture surface_texture(Surface s,float speed_mps) noexcept {
    const float v=std::clamp(speed_mps,0.f,75.f);
    switch(s){
        case Surface::kerb:     return {std::clamp(14.f+v*1.4f,14.f,42.f),0.115f,0.45f};
        case Surface::gravel:   return {std::clamp(12.f+v*1.1f,12.f,38.f),0.075f,0.35f};
        case Surface::dirt:     return {std::clamp(9.5f+v*0.85f,9.5f,32.f),0.060f,0.20f};
        case Surface::grass:    return {std::clamp(7.5f+v*0.65f,7.5f,24.f),0.040f,0.10f};
        case Surface::sand:     return {std::clamp(6.5f+v*0.55f,6.5f,20.f),0.055f,0.15f};
        case Surface::snow_ice: return {std::clamp(8.0f+v*0.60f,8.0f,22.f),0.025f,0.05f};
        default:                return {};
    }
}

}
