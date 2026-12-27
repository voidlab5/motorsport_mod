#pragma once
#include "audio/engine_voice.hpp"
#include "stall.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <istream>
#include <stdexcept>
#include <string>
#include <vector>

namespace motorsport::audio::bench {
// The bench interpolates the low-rate trace. It never feeds CSV into the game.
struct Point { uint64_t ms; Control value; };
using Segment = std::vector<Point>;
struct Timeline {
    std::vector<Segment> spans;
    size_t rows{}, invalid{}, gaps{}, switches{}, reversals{}, over_limit{}, ramps{};
    uint64_t digest = 14695981039346656037ull;
    void hash(const std::string& line) {
        for (unsigned char ch : line) { digest ^= ch; digest *= 1099511628211ull; }
    }
};

inline Control reference(double t) {
    auto ramp = [](double x, double a, double b) { return static_cast<float>(std::lerp(a,b,x)); };
    if (t < 2) return {750,0,true};
    if (t < 5) return {ramp((t-2)/3,750,5200),.95f,true,false,
                       ramp((t-2)/3,0,1),ramp((t-2)/3,0,.92),true};
    if (t < 5.4) return {ramp((t-5)/.4,5200,3200),.73f,true,t < 5.16,.83f,.52f,true};
    if (t < 7.4) return {ramp((t-5.4)/2,3200,4800),1,true,false,.96f,.9f,true};
    if (t < 10.4) {
        const float pressure = static_cast<float>(std::exp(-5*(t-7.4)));
        return {ramp((t-7.4)/3,4800,900),0,true,false,pressure,.9f*pressure,true};
    }
    if (t < 10.75) return {ramp((t-10.4)/.35,900,3520),.62f,true};
    if (t < 11.4) return {ramp((t-10.75)/.65,3520,430),0,true};
    if (t < 12.4) return {};
    if (t < 12.57) return {ramp((t-12.4)/.17,220,1250),.24f,true};
    return {ramp((t-12.57)/.83,1250,750),0,true};
}

inline std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> result;
    size_t i = 0;
    for (;;) {
        std::string field;
        if (i < line.size() && line[i] == '"') {
            ++i;
            for (;;) {
                if (i == line.size()) return {};
                if (line[i++] != '"') field += line[i-1];
                else if (i < line.size() && line[i] == '"') { ++i; field += '"'; }
                else break;
            }
        } else {
            while (i < line.size() && line[i] != ',') {
                if (line[i] == '"') return {};
                field += line[i++];
            }
        }
        result.push_back(field);
        if (i == line.size()) return result;
        if (line[i++] != ',') return {};
    }
}

template<class T> bool number(const std::string& s, T& value) {
    auto end = s.data() + s.size();
    auto r = std::from_chars(s.data(), end, value);
    return r.ec == std::errc{} && r.ptr == end && std::isfinite(value);
}

inline Timeline parse(std::istream& source) {
    Timeline t;
    std::string line, last_id;
    auto read = [&] {
        if (!std::getline(source,line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        t.hash(line + "\n");
        return true;
    };
    if (!read()) throw std::runtime_error("empty trace");
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0,3);
    const auto header = fields(line);
    auto col = [&](std::string key) {
        auto it = std::find(header.begin(),header.end(),key);
        if (it == header.end() || std::find(it+1,header.end(),key) != header.end())
            throw std::runtime_error("missing or duplicate column " + key);
        return static_cast<size_t>(it - header.begin());
    };
    const bool clutch = std::find(header.begin(),header.end(),"vehicle_lo") != header.end();
    const auto id = col(clutch ? "vehicle_lo" : "model"), hi = clutch ? col("vehicle_hi") : id;
    const auto tick = col("tick_ms"), rpm = col("engine_rpm"), throttle = col("throttle");
    const auto red = col("redline_rpm"), direction = col(clutch ? "gear_ratio" : "gear");
    const auto cut = clutch ? col("cut") : id, valid_row = clutch ? col("valid") : id;
    bool split = true;
    while (read()) {
        ++t.rows;
        auto f = fields(line);
        Point p{};
        float pedal{}, gear{}, limit{};
        if (f.size() != header.size() || f[id].empty() || f[hi].empty() ||
            !number(f[tick],p.ms) || !number(f[rpm],p.value.rpm) ||
            !number(f[red],limit) || limit <= 0 || !number(f[throttle],pedal) ||
            std::abs(pedal) > 1.1f || !number(f[direction],gear) ||
            (clutch ? (gear == 0 || f[valid_row] != "1" || (f[cut] != "0" && f[cut] != "1"))
                    : (gear < 0 || gear > 16 || std::floor(gear) != gear)) ||
            p.value.rpm < 0 || p.value.rpm > max_rpm) {
            ++t.invalid;
            split = true;
            continue;
        }
        p.value.running = p.value.rpm > 0;
        p.value.demand = gas_pedal(pedal,clutch ? gear < 0 : gear == 0);
        p.value.cut = clutch && f[cut] == "1";
        if (p.value.rpm > limit) ++t.over_limit;
        const std::string identity = f[id] + "/" + f[hi];
        if (!split) {
            const auto& prev = t.spans.back().back();
            if (identity != last_id) { ++t.switches; split = true; }
            else if (p.ms <= prev.ms) { ++t.reversals; split = true; }
            else if (p.ms - prev.ms > 250) { ++t.gaps; split = true; }
            else if (prev.value.rpm != p.value.rpm) ++t.ramps;
        }
        if (split) t.spans.emplace_back();
        t.spans.back().push_back(p);
        last_id = identity;
        split = false;
    }
    if (source.bad()) throw std::runtime_error("trace read error");
    std::erase_if(t.spans, [](const Segment& span){ return span.size() < 2; });
    if (t.spans.empty()) throw std::runtime_error("no continuous trace intervals");
    return t;
}

inline Control interpolate(const Segment& span, size_t& pos, double ms) {
    const auto origin = span.front().ms;
    while (pos+1 < span.size() && static_cast<double>(span[pos+1].ms-origin) <= ms) ++pos;
    Control c = span[pos].value;
    if (pos+1 < span.size()) {
        const auto& a = span[pos];
        const auto& b = span[pos+1];
        float f = static_cast<float>((ms-static_cast<double>(a.ms-origin))/static_cast<double>(b.ms-a.ms));
        c.rpm = std::lerp(a.value.rpm,b.value.rpm,f);
        c.demand = std::lerp(a.value.demand,b.value.demand,f);
    }
    return c;
}
} // namespace motorsport::audio::bench
