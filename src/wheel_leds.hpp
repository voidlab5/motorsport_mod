#pragma once
// Logitech G25/G27/G29/G923 PlayStation RPM shift-light LED mapper and HID
// output report formatter (0xF8 0x12 <5-bit mask> on usage 0001:0004).
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace motorsport::wheel {

inline constexpr bool supports_logitech_leds(uint16_t vid,uint16_t pid) noexcept {
    return vid==0x046du&&(pid==0xc266u||pid==0xc267u||pid==0xc24fu||pid==0xc29bu||pid==0xc299u);
}

// Maps engine RPM/redline to the 5 mirrored LED pairs (bit 0 = outer greens,
// bits 0..1 = greens, bits 0..3 = +ambers, bits 0..4 = +reds), with a 75 ms
// shift flash once RPM reaches >= 96% of redline.
inline uint8_t rpm_led_mask(float rpm,float redline,bool engine_on,uint64_t now_ms) noexcept {
    if(!engine_on||!std::isfinite(rpm)||!std::isfinite(redline)||redline<=100.f||rpm<=0.f)return 0u;
    const float frac=rpm/redline;
    if(frac<0.62f)return 0x00u;
    if(frac<0.70f)return 0x01u;
    if(frac<0.78f)return 0x03u;
    if(frac<0.85f)return 0x07u;
    if(frac<0.92f)return 0x0fu;
    if(frac<0.96f)return 0x1fu;
    return ((now_ms/75u)&1u)?0x1fu:0x00u;
}

// Formats a classic Logitech HID LED report: Report ID 0x00 + 0xF8 0x12 <mask>,
// zero-padded to the interface's OutputReportByteLength (17 on G923 PS, 8 on G29/G27).
inline size_t build_logitech_led_report(uint8_t* out,size_t len,uint8_t mask) noexcept {
    if(!out||len<8)return 0;
    std::memset(out,0,len);
    out[0]=0x00u;
    out[1]=0xf8u;
    out[2]=0x12u;
    out[3]=uint8_t(mask&0x1fu);
    return len;
}

}
