#pragma once
// From the exhaust ends a car really has to the pipes its engine plays through:
// how many, on which side, and how far the gas travels to get there.
#include "profiles.hpp"
#include <algorithm>
#include <cmath>

namespace motorsport::audio {
// The open end of one pipe, in metres from the car's middle.
struct Outlet { float right{}, forward{}, up{}; };
inline constexpr int max_outlets = 16;
struct Outlets {
    int count{}; // 0: not known, the engine keeps its own pipes
    bool engine_known{};
    Outlet engine{};
    Outlet at[max_outlets]{};
};
// The same pipes, but for the little an exhaust swings on its hangers.
inline bool same_pipes(const Outlets& a, const Outlets& b) noexcept {
    const auto close = [](const Outlet& x, const Outlet& y) {
        return std::abs(x.right-y.right) < .25f && std::abs(x.forward-y.forward) < .25f && std::abs(x.up-y.up) < .25f;
    };
    if (a.count != b.count || a.engine_known != b.engine_known || !close(a.engine,b.engine)) return false;
    for (int i=0; i<a.count && i<max_outlets; ++i) if (!close(a.at[i],b.at[i])) return false;
    return true;
}

// The engine with this car's pipes. A V engine with ends on both sides has a
// pipe per bank. One end takes the gas of both banks together. Several ends on
// one side share a silencer. Ends that share a bank's gas are narrower each.
inline Profile with_pipes(Profile p, const Outlets& o) noexcept {
    const int count = std::clamp(o.count,0,max_outlets);
    if (!count) return p;
    bool finite = !o.engine_known || std::isfinite(o.engine.right+o.engine.forward+o.engine.up);
    for (int i=0; i<count; ++i) finite = finite && std::isfinite(o.at[i].right+o.at[i].forward+o.at[i].up);
    if (!finite) return p;

    bool pair = false;
    float header = 0;
    for (int i=0; i<p.cylinders; ++i) {
        pair = pair || p.order[i].bank == 1;
        header += p.order[i].header_m/static_cast<float>(p.cylinders);
    }
    std::array<Outlet,max_outlets> ends{};
    std::copy_n(o.at,count,ends.begin());
    std::sort(ends.begin(),ends.begin()+count,[](const Outlet& a, const Outlet& b) { return a.right < b.right; });
    constexpr float middle = .12f;
    const bool left = ends[0].right < -middle, right = ends[count-1].right > middle;

    // Which ends belong to which bank: [first, last).
    int first[2]{0,0}, last[2]{count,count};
    if (pair && count > 1) {
        int split = (count+1)/2;
        if (left && right) {
            // An end in the middle goes with the side that has fewer.
            int l = 0, r = 0;
            for (int i=0; i<count; ++i) { l += ends[i].right < -middle; r += ends[i].right > middle; }
            split = l;
            for (int spare=count-l-r; spare>0; --spare) if (split <= count-split-spare) ++split;
        }
        last[0] = first[1] = split;
        if (!(left && right)) p.crossover = std::max(p.crossover,.35f);
    }
    p.ends.known = true;
    p.ends.joined = pair && count == 1;
    p.ends.spread = !pair && left && right;
    if (p.ends.joined) p.crossover = .5f;

    const float collector = pair ? .5f*(p.collector_m[0]+p.collector_m[1]) : p.collector_m[0];
    const float tail = pair ? .5f*(p.tail_m[0]+p.tail_m[1]) : p.tail_m[0];
    for (int b=0; b<2; ++b) {
        float along = 0, across = 0;
        const int n = last[b]-first[b];
        for (int i=first[b]; i<last[b]; ++i) {
            // Pipes run along the car, then up or down, and cut corners sideways.
            along += std::abs(ends[i].forward-o.engine.forward) + std::abs(ends[i].up-o.engine.up)
                   + .5f*std::abs(ends[i].right-o.engine.right);
            across += ends[i].right;
        }
        along /= static_cast<float>(n);
        p.ends.tips[b] = n;
        p.ends.pan[b] = std::clamp(across/static_cast<float>(n)/.9f,-1.f,1.f);
        if (!o.engine_known) {
            if (p.ends.joined) p.tail_m[b] = tail;
            continue;
        }
        // What the headers, collector and silencer leave of the way is tailpipe.
        const float own = p.ends.joined || !pair ? 0.f : p.tail_m[b]-tail;
        p.tail_m[b] = std::clamp(along-header-collector-p.chamber_m+own,.35f,3.f);
    }
    return p;
}
} // namespace motorsport::audio
