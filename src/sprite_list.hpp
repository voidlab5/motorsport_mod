#pragma once
// Our own sprite list, for pages that need more than the 400 sprites a frame the
// title's holds. The script thread fills a list with the title's own sprite call,
// pointed at our memory; the render thread draws the newest finished one after
// the title's. Three buffers, so neither thread waits for the other.
#include <atomic>
#include <cstdint>

namespace motorsport::sprites {
inline constexpr uint32_t entry_bytes=0x50,capacity=2000;
// What the title's sprite call fills in; nothing here reads it.
struct alignas(16) Entry {uint8_t bytes[entry_bytes];};

class List {
public:
    // The script thread: begin, add each sprite, publish.
    void begin() noexcept {buffers_[back_].count=0;}
    Entry* add() noexcept {
        Buffer& b=buffers_[back_];
        if(b.count>=capacity){dropped_.fetch_add(1,std::memory_order_relaxed);return nullptr;}
        return &b.entries[b.count++];
    }
    uint32_t publish(uint64_t now_ms) noexcept {
        Buffer& b=buffers_[back_];
        b.published_ms=now_ms;
        const uint32_t count=b.count;
        back_=ready_.exchange(back_|fresh,std::memory_order_acq_rel)&index;
        return count;
    }
    // The render thread: each sprite of the newest published list. A list older
    // than keep_ms is not drawn, so sprites never outlive whoever made them.
    template<class One> uint32_t draw(uint64_t now_ms,uint64_t keep_ms,One&& one) {
        if(ready_.load(std::memory_order_acquire)&fresh)
            front_=ready_.exchange(front_,std::memory_order_acq_rel)&index;
        Buffer& f=buffers_[front_];
        if(!f.count||now_ms>f.published_ms+keep_ms)return 0;
        for(uint32_t i=0;i<f.count;++i)one(&f.entries[i]);
        return f.count;
    }
    uint32_t dropped() const noexcept {return dropped_.load(std::memory_order_relaxed);}
private:
    static constexpr uint32_t index=3,fresh=4;
    struct Buffer {Entry entries[capacity];uint32_t count{};uint64_t published_ms{};};
    Buffer buffers_[3]{};
    uint32_t back_{0},front_{1};
    std::atomic<uint32_t> ready_{2};
    std::atomic<uint32_t> dropped_{0};
};
}
