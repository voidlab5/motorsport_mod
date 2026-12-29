#pragma once
// Custom Force Feedback Lookup Table (.lut) parser and signed linear interpolator
// (Stage 7). Compatible with Assetto Corsa / WheelCheck / ikt .lut files
// (`in|out` pairs in 0.0..1.0) to linearize gear/belt wheel deadzones.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace motorsport::wheel {

class FfbLut {
public:
    static constexpr size_t max_points=512;

    bool parse(std::string_view text) {
        points_.clear();
        std::vector<std::pair<float,float>> raw;
        std::istringstream in{std::string(text)};
        std::string token;
        while(in>>token){
            const auto bar=token.find('|');
            if(bar==std::string::npos)continue;
            const std::string sa=token.substr(0,bar);
            const std::string sb=token.substr(bar+1);
            if(sa.empty()||sb.empty())continue;
            char* ea=nullptr;char* eb=nullptr;
            const float a=std::strtof(sa.c_str(),&ea);
            const float b=std::strtof(sb.c_str(),&eb);
            if(!ea||*ea||!eb||*eb||!std::isfinite(a)||!std::isfinite(b))continue;
            raw.emplace_back(std::clamp(a,0.f,1.f),std::clamp(b,0.f,1.f));
        }
        if(raw.size()<2)return false;
        std::sort(raw.begin(),raw.end(),[](const auto& l,const auto& r){return l.first<r.first;});
        std::vector<std::pair<float,float>> dedup;
        dedup.reserve(raw.size());
        for(const auto& [x,y]:raw){
            if(!dedup.empty()&&std::abs(dedup.back().first-x)<1e-6f)dedup.back().second=y;
            else dedup.emplace_back(x,y);
        }
        if(dedup.size()<2)return false;
        if(std::abs(dedup.front().second)>0.02f||std::abs(dedup.back().second-1.f)>0.02f)return false;
        if(dedup.size()>max_points){
            points_.reserve(max_points);
            const size_t last=dedup.size()-1;
            for(size_t i=0;i<max_points;++i){
                const size_t idx=(i*last+(max_points-1)/2)/(max_points-1);
                points_.push_back(dedup[idx]);
            }
        }else points_=std::move(dedup);
        return true;
    }

    void clear() noexcept {points_.clear();}
    [[nodiscard]] bool active() const noexcept {return points_.size()>=2;}
    [[nodiscard]] size_t size() const noexcept {return points_.size();}

    [[nodiscard]] float apply_signed(float x) const noexcept {
        if(!std::isfinite(x))return 0.f;
        const float clamped=std::clamp(x,-1.f,1.f);
        if(!active())return clamped;
        const float mag=lookup(std::abs(clamped));
        return std::clamp(std::copysign(mag,clamped),-1.f,1.f);
    }

private:
    [[nodiscard]] float lookup(float x) const noexcept {
        if(x<=points_.front().first)return points_.front().second;
        if(x>=points_.back().first)return points_.back().second;
        const auto it=std::lower_bound(points_.begin(),points_.end(),x,
            [](const std::pair<float,float>& p,float v){return p.first<v;});
        if(it==points_.begin())return it->second;
        const auto& [x0,y0]=*(it-1);
        const auto& [x1,y1]=*it;
        const float dx=x1-x0;
        if(dx<=1e-7f)return y1;
        const float t=std::clamp((x-x0)/dx,0.f,1.f);
        return y0+(y1-y0)*t;
    }

    std::vector<std::pair<float,float>> points_;
};

}
