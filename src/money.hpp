#pragma once
// What things cost: the reference's prices (ref-prices.txt, tools/ref_shop.py), the car's
// value for the reference's shares of it (car-values.txt, tools/shop_dump.py), and how a
// charge is split between the player's cash and bank. Plain data and rules;
// the title's money is read and taken in gt_auto_control. See docs/REFERENCE_SHOP.md.
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport::money {
inline constexpr size_t max_price_file=16384,max_value_file=65536;
// The reference game charges aero parts as a percent of the car's price, with a lowest charge.
struct Share {int percent{},lowest{};};
struct Prices {
    // The mod's part (and "horn"), in credits.
    std::map<std::string,int,std::less<>> parts;
    int wash{},paint_body{},paint_wheels{},wheels{};
    Share front{},rear{},side{},wing{};
};
struct CarValues {
    int fallback{};
    std::map<uint64_t,int> values;
    [[nodiscard]] int of(uint64_t model) const noexcept {
        const auto at=values.find(model);
        return at!=values.end()?at->second:fallback;
    }
    // 0 for a car the title has no price for.
    [[nodiscard]] int known(uint64_t model) const noexcept {
        const auto at=values.find(model);
        return at!=values.end()?at->second:0;
    }
};
namespace detail {
inline std::string_view line_of(std::string_view& text) noexcept {
    const auto end=text.find('\n');
    auto line=text.substr(0,end);
    text.remove_prefix(end==std::string_view::npos?text.size():end+1);
    if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
    return line;
}
inline std::string_view word_of(std::string_view& line) noexcept {
    const auto end=line.find(' ');
    const auto out=line.substr(0,end);
    line.remove_prefix(end==std::string_view::npos?line.size():end+1);
    return out;
}
template<class Number> bool number(std::string_view text,Number& out,int base=10) noexcept {
    const auto r=std::from_chars(text.data(),text.data()+text.size(),out,base);
    return !text.empty()&&r.ec==std::errc{}&&r.ptr==text.data()+text.size();
}
inline constexpr int max_credits=100'000'000;
}
// Refused whole when any line is wrong or a fee or share is missing.
inline std::optional<Prices> read_prices(std::string_view text) {
    using namespace detail;
    if(text.size()>max_price_file||line_of(text)!="motorsport-ref-prices-v1")return {};
    Prices out;unsigned fees=0,shares=0;
    while(!text.empty()){
        auto line=line_of(text);
        if(line.empty()||line.front()=='#')continue;
        const auto key=word_of(line);
        const auto first=word_of(line);
        int value{};
        if(!number(first,value)||value<0||value>max_credits)return {};
        int* fee=key=="wash"?&out.wash:key=="paint-body"?&out.paint_body:key=="paint-wheels"?&out.paint_wheels:
                 key=="wheels"?&out.wheels:nullptr;
        Share* share=key=="aero-front"?&out.front:key=="aero-rear"?&out.rear:key=="aero-side"?&out.side:
                     key=="aero-wing"?&out.wing:nullptr;
        if(share){
            share->percent=value;
            if(!number(line,share->lowest)||share->lowest<0||share->lowest>max_credits||value>100)return {};
            ++shares;
        }else{
            if(!line.empty())return {};
            if(fee){*fee=value;++fees;}
            else if(key.empty()||!out.parts.emplace(std::string(key),value).second)return {};
        }
    }
    if(fees!=4||shares!=4)return {};
    return out;
}
inline std::optional<CarValues> read_car_values(std::string_view text) {
    using namespace detail;
    if(text.size()>max_value_file||line_of(text)!="motorsport-car-values-v1")return {};
    CarValues out;
    while(!text.empty()){
        auto line=line_of(text);
        if(line.empty()||line.front()=='#')continue;
        const auto key=word_of(line);
        const auto price=word_of(line);
        int value{};
        if(!number(price,value)||value<=0||value>max_credits)return {};
        if(key=="default"){out.fallback=value;continue;}
        uint64_t model{};
        if(!number(key,model,16)||!model||!out.values.emplace(model,value).second)return {};
    }
    if(!out.fallback)return {};
    return out;
}
// The reference's own steps: above 500 a share is rounded down to 500, and it is never
// below its lowest charge.
inline int share_price(Share share,int car_value) noexcept {
    int64_t price=int64_t(car_value)*share.percent/100;
    if(price>500)price=price/500*500;
    return int(std::clamp<int64_t>(price,share.lowest,detail::max_credits));
}
// A part of the mod's. The front aero kit and the rear wing are GT Auto's parts
// in the reference game, charged by the car. Nothing when the reference game has no price for it.
inline std::optional<int> part_price(const Prices& prices,std::string_view part,int car_value) noexcept {
    if(part=="aero-front")return share_price(prices.front,car_value);
    if(part=="aero-wing")return share_price(prices.wing,car_value);
    const auto at=prices.parts.find(part);
    if(at==prices.parts.end())return {};
    return at->second;
}
struct Balance {int64_t cash{},bank{};bool operator==(const Balance&) const noexcept=default;};
struct Payment {int64_t cash{},bank{};};
// Cash first, the rest from the bank. Nothing when both together fall short.
inline std::optional<Payment> split(const Balance& have,int64_t price) noexcept {
    const int64_t cash=std::max<int64_t>(have.cash,0),bank=std::max<int64_t>(have.bank,0);
    if(price<0||price>cash+bank)return {};
    Payment out{};
    out.cash=std::min(price,cash);
    out.bank=price-out.cash;
    return out;
}
// The title's own rule in its shops: 1,000 or more is paid from the bank, less
// from cash (docs/SHOP_CODE.md), and never from both.
inline constexpr int64_t bank_from=1000;
inline bool from_bank(int64_t price) noexcept {return price>=bank_from;}
inline std::optional<Payment> shop_payment(const Balance& have,int64_t price) noexcept {
    if(price<0||price>(from_bank(price)?have.bank:have.cash))return {};
    return from_bank(price)?Payment{0,price}:Payment{price,0};
}
// "$12,500".
inline std::string text_of(int64_t credits) {
    std::string digits=std::to_string(credits<0?-credits:credits);
    for(int i=int(digits.size())-3;i>0;i-=3)digits.insert(size_t(i),1,',');
    return (credits<0?"-$":"$")+digits;
}
}
