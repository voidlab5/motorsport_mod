#pragma once
// Logitech's TrueForce stream: 64-byte reports on the wheel's third interface
// (usage FFFD:FD01). The format and the start-up sequence were worked out by
// others from captures of Logitech's software, and are written here from their
// description, not from their code: docs/TRUEFORCE_PROTOCOL.md in
// github.com/mescon/logitech-trueforce-linux-driver (read 2026-12-27).
// Its maintainer reports a test tone working on a G923 PS (046d:c266). Nothing
// here has been sent to a wheel yet.
//
// While the stream runs, the wheel takes its force from the torque field and
// ignores ordinary force feedback, so the force goes in every packet.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace motorsport::wheel::tf {
using Packet=std::array<uint8_t,64>;
inline constexpr int window_slots=13,fresh_per_packet=4,packets_per_second=1000;
inline constexpr uint16_t centre=0x8000;
// Offset binary: 0 full left, 0x8000 rest, 0xFFFF full right.
inline uint16_t wire(float v) noexcept {
    if(!std::isfinite(v))return centre;
    return uint16_t(int(std::clamp(v,-1.f,1.f)*32767.f)+int(centre));
}
inline Packet packet(uint8_t type,uint8_t seq) noexcept {
    Packet p{};p[0]=0x01;p[4]=type;p[5]=seq;return p;
}
inline void put16(Packet& p,size_t at,uint16_t v) noexcept {p[at]=uint8_t(v&0xff);p[at+1]=uint8_t(v>>8);}
inline void put_float(Packet& p,size_t at,float v) noexcept {std::memcpy(p.data()+at,&v,4);}
// The window of samples, oldest first, moved on by the fresh ones.
using Window=std::array<uint16_t,window_slots>;
inline Window quiet() noexcept {Window w;w.fill(centre);return w;}
inline void advance(Window& w,const float* samples,int fresh) noexcept {
    fresh=std::clamp(fresh,0,window_slots);
    std::move(w.begin()+fresh,w.end(),w.begin());
    for(int i=0;i<fresh;++i)w[size_t(window_slots-fresh+i)]=wire(samples[i]);
}
inline Packet stream(uint8_t seq,uint16_t torque,const Window& w,int fresh) noexcept {
    Packet p=packet(0x01,seq);
    put16(p,6,torque);put16(p,8,torque);
    p[10]=uint8_t(std::clamp(fresh,0,window_slots));
    if(!p[10])return p;
    p[11]=0x0d;
    for(int i=0;i<window_slots;++i){put16(p,size_t(12+i*4),w[size_t(i)]);put16(p,size_t(14+i*4),w[size_t(i)]);}
    return p;
}
inline Packet neutral(uint8_t seq) noexcept {
    Packet p=packet(0x01,seq);put16(p,6,centre);put16(p,8,centre);return p;
}
// Sent in this order to end a stream: clear, then arm.
inline Packet stop(uint8_t seq) noexcept {return packet(0x04,seq);}
inline Packet arm(uint8_t seq) noexcept {return packet(0x03,seq);}
// The 68 packets that open a session. The whole list is sent twice, numbered
// from 1 each time.
inline std::vector<Packet> opening(float range_degrees) {
    std::vector<Packet> list;list.reserve(68);
    const auto number=[&list]{return uint8_t(list.size()+1);};
    const auto query=[&](int index){auto p=packet(0x05,number());p[6]=uint8_t(index);list.push_back(p);};
    query(0x00);query(0x30);
    for(int i=0x01;i<=0x1d;++i)query(i);
    for(int i=0x2b;i<=0x3c;++i)if(i!=0x30)query(i);
    const auto rest=[&]{list.push_back(neutral(number()));};
    const auto set=[&](uint8_t a,uint8_t b,uint8_t c){auto p=packet(0x06,number());p[6]=a;p[7]=b;p[8]=c;list.push_back(p);};
    rest();
    {auto p=packet(0x0e,number());put_float(p,6,range_degrees);list.push_back(p);}
    rest();
    list.push_back(packet(0x07,number()));
    rest();set(1,1,0);
    rest();set(1,2,0);
    rest();set(1,3,0);
    rest();
    {auto p=packet(0x09,number());p[6]=2;p[7]=2;put_float(p,8,1.f);put_float(p,12,350.f);list.push_back(p);}
    rest();set(1,4,1);
    rest();set(1,5,1);
    rest();set(1,6,1);
    list.push_back(packet(0x04,number()));
    list.push_back(packet(0x03,number()));
    return list;
}
}
