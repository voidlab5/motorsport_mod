#pragma once
#include <atomic>
#include <span>
#include <thread>

namespace motorsport::audio {
struct Source {
    virtual bool start(int rate) noexcept = 0;
    virtual void fill(std::span<float> stereo) noexcept = 0;
    virtual ~Source() = default;
};

// Owner must keep Source alive until stop() returns. Only one control thread.
class WasapiOutput {
public:
    WasapiOutput() = default;
    WasapiOutput(const WasapiOutput&) = delete;
    WasapiOutput& operator=(const WasapiOutput&) = delete;
    ~WasapiOutput() { stop(); }
    bool open(Source& source);
    void stop() noexcept;
    std::atomic<int> hz{};
    std::atomic<long> error{};
    std::atomic<unsigned> packets{};
private:
    long stream(Source& source) noexcept;
    void* quit_{};
    std::thread worker_;
};
} // namespace motorsport::audio
