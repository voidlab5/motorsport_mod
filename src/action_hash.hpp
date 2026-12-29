#pragma once
// The title's name for an action, hashed as it does (lower case, joaat).
#include <cstdint>

namespace motorsport::shopui {
constexpr uint32_t action_hash(const char* name) noexcept {
    uint32_t h=0;
    for(;*name;++name){
        h+=uint8_t(*name>='A'&&*name<='Z'?*name+32:*name);h+=h<<10;h^=h>>6;
    }
    h+=h<<3;h^=h>>11;h+=h<<15;
    return h;
}
}
