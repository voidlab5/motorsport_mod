#pragma once
// Optional SimHub / Codemasters "extradata" UDP telemetry output (Stage 12).
// Emits standard 70-float (280-byte little-endian) Codemasters packets to
// 127.0.0.1:<port> (default 20777 when enabled via telemetry_udp_port in wheel.txt).
// Preserves canonical [FL, FR, RL, RR] -> Codemasters [RL, RR, FL, FR] corner order,
// real vehicle fuel & tank capacity in litres, and separate tyre vs brake channels.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace motorsport::telemetry_udp {

inline constexpr size_t cm_float_count=70;
inline constexpr size_t cm_packet_bytes=cm_float_count*4;
inline constexpr uint16_t default_port=20777;

inline constexpr size_t cm_time=0;
inline constexpr size_t cm_x=4;
inline constexpr size_t cm_y=5;
inline constexpr size_t cm_z=6;
inline constexpr size_t cm_speed=7;
inline constexpr size_t cm_wvx=8;
inline constexpr size_t cm_wvy=9;
inline constexpr size_t cm_wvz=10;
inline constexpr size_t cm_pitch=11;
inline constexpr size_t cm_roll=12;
inline constexpr size_t cm_yaw=13;
inline constexpr size_t cm_susp_pos=17;     // RL, RR, FL, FR
inline constexpr size_t cm_susp_vel=21;     // RL, RR, FL, FR
inline constexpr size_t cm_wheel_speed=25;  // RL, RR, FL, FR
inline constexpr size_t cm_throttle=29;
inline constexpr size_t cm_steer=30;
inline constexpr size_t cm_brake=31;
inline constexpr size_t cm_clutch=32;
inline constexpr size_t cm_gear=33;
inline constexpr size_t cm_acc_lat=34;
inline constexpr size_t cm_acc_long=35;
inline constexpr size_t cm_engine_rpm=37;
inline constexpr size_t cm_tc=43;
inline constexpr size_t cm_abs=44;
inline constexpr size_t cm_fuel=45;
inline constexpr size_t cm_fuel_cap=46;
inline constexpr size_t cm_brake_temp=51;   // RL, RR, FL, FR (separate from tyre temp)
inline constexpr size_t cm_max_rpm=63;
inline constexpr size_t cm_idle_rpm=64;
inline constexpr size_t cm_max_gears=65;

struct Snapshot {
    float time_sec{};
    std::array<float,3> pos{};
    float speed_mps{};
    std::array<float,3> world_vel{};
    float pitch_deg{},roll_deg{},yaw_deg{};
    // Canonical corner order: [FL=0, FR=1, RL=2, RR=3].
    std::array<float,4> susp_pos{};
    std::array<float,4> susp_vel{};
    std::array<float,4> wheel_speed{};
    // Separate thermal channels: brake_temp goes to CM_BRAKE_TEMP; tyre_temp is
    // kept distinct so tyre flash-heat is never mislabelled as brake temperature.
    std::array<float,4> brake_temp{};
    std::array<float,4> tyre_temp{};
    float throttle{},steer{},brake{},clutch{};
    // -1 = Reverse, 0 = Neutral, 1..N = forward gear.
    int gear{};
    float lat_g{},long_g{};
    float rpm{},idle_rpm{},max_rpm{};
    int max_gears{6};
    bool tcs_active{},abs_active{};
    // Real tank readings in litres (0 when unavailable).
    float fuel_litres{},tank_litres{};
};

inline std::array<uint8_t,cm_packet_bytes> encode_codemasters(const Snapshot& s) noexcept {
    std::array<float,cm_float_count> f{};
    f[cm_time]=s.time_sec;
    f[cm_x]=s.pos[0];f[cm_y]=s.pos[1];f[cm_z]=s.pos[2];
    f[cm_speed]=s.speed_mps;
    f[cm_wvx]=s.world_vel[0];f[cm_wvy]=s.world_vel[1];f[cm_wvz]=s.world_vel[2];
    f[cm_pitch]=s.pitch_deg;f[cm_roll]=s.roll_deg;f[cm_yaw]=s.yaw_deg;

    // Remap [FL=0, FR=1, RL=2, RR=3] -> Codemasters [RL, RR, FL, FR].
    constexpr std::array<size_t,4> cm_order{2,3,0,1};
    for(size_t i=0;i<4;++i){
        const size_t c=cm_order[i];
        f[cm_susp_pos+i]=s.susp_pos[c];
        f[cm_susp_vel+i]=s.susp_vel[c];
        f[cm_wheel_speed+i]=s.wheel_speed[c];
        f[cm_brake_temp+i]=s.brake_temp[c];
    }

    f[cm_throttle]=std::clamp(s.throttle,0.f,1.f);
    f[cm_steer]=std::clamp(s.steer,-1.f,1.f);
    f[cm_brake]=std::clamp(s.brake,0.f,1.f);
    f[cm_clutch]=std::clamp(s.clutch,0.f,1.f);
    f[cm_gear]=s.gear<0?10.f:float(s.gear);
    f[cm_acc_lat]=s.lat_g;
    f[cm_acc_long]=s.long_g;

    const float max_rpm=s.max_rpm>500.f?s.max_rpm:8000.f;
    const float idle_rpm=s.idle_rpm>100.f?s.idle_rpm:max_rpm*0.12f;
    f[cm_engine_rpm]=std::max(s.rpm,0.f);
    f[cm_max_rpm]=max_rpm;
    f[cm_idle_rpm]=idle_rpm;
    f[cm_max_gears]=float(std::clamp(s.max_gears,1,10));
    f[cm_tc]=s.tcs_active?1.f:0.f;
    f[cm_abs]=s.abs_active?1.f:0.f;
    const float cap=s.tank_litres>0.f?s.tank_litres:0.f;
    f[cm_fuel_cap]=cap;
    f[cm_fuel]=cap>0.f?std::clamp(s.fuel_litres,0.f,cap):0.f;

    std::array<uint8_t,cm_packet_bytes> out{};
    for(size_t i=0;i<cm_float_count;++i){
        const float v=std::isfinite(f[i])?f[i]:0.f;
        std::memcpy(out.data()+i*4,&v,4);
    }
    return out;
}

class Sender {
public:
    Sender()=default;
    ~Sender();
    Sender(const Sender&)=delete;
    Sender& operator=(const Sender&)=delete;

    void send(uint16_t port,const Snapshot& snap) noexcept;
    void close() noexcept;
    [[nodiscard]] uint64_t packets_sent() const noexcept {return sent_;}
private:
    uintptr_t sock_{~uintptr_t(0)};
    uint16_t port_{};
    bool wsa_{};
    uint64_t sent_{};
};

}
