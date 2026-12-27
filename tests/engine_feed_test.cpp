#include "audio/car_engines.hpp"
#include "audio/game_voice.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace motorsport::audio;
namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

double fake_now = 100;
double fake_clock() noexcept { return fake_now; }

// A game showing `hz` pictures a second, taking `steps` steps for each and
// handing them over together, and a sound thread taking blocks of `block` s.
struct Drive {
    Feed feed;
    GameVoice voice{feed,&fake_clock};
    double next_step = fake_now, hz = 60, block = .01;
    int steps = 1;
    uint32_t car = 1;
    float rpm = 3000, throttle = .6f, loudest = 0, climb = 0; // climb: rpm a second
    bool stepping = true, cut = false, chatter = false; // chatter: throttle shut every other step
    std::vector<float> out = std::vector<float>(960);
    Drive() { CHECK(voice.start(48000)); aim(1,muscle_v8); }
    void aim(uint32_t number, EngineId engine) { car = number; feed.target.put({number,engine,650,5250,Kit::none}); }
    void run(double seconds) {
        loudest = 0;
        for (const double end = fake_now+seconds; fake_now < end; fake_now += block) {
            for (; next_step <= fake_now; next_step += 1/hz)
                for (int i=0; i<steps; ++i) {
                    rpm += climb/static_cast<float>(hz*steps);
                    if (chatter) throttle = static_cast<float>(i%2);
                    if (stepping) feed.ticks.push({next_step+i*1e-5,car,rpm,throttle,0,0,-1,true,cut});
                }
            voice.fill({out.data(),static_cast<size_t>(std::lround(block*96000))});
            for (float x : out) loudest = std::max(loudest,std::abs(x));
        }
    }
    const GameVoiceStats& stats() const { return voice.stats(); }
};

void rings() {
    Ring<int,8> ring;
    for (int i=0; i<11; ++i) CHECK(ring.push(i) == (i < 8));
    CHECK(ring.dropped() == 3);
    int x = -1;
    for (int i=0; i<8; ++i) CHECK(ring.pop(x) && x == i);
    CHECK(!ring.pop(x));
    // Two threads: what arrives is whole and in order.
    Ring<EngineTick,64> shared;
    constexpr int total = 200000;
    std::thread writer([&] {
        for (int i=1; i<=total; ++i) {
            const float f = static_cast<float>(i);
            while (!shared.push({static_cast<double>(i),static_cast<uint32_t>(i),f,f,f,f,f,true,false})) std::this_thread::yield();
        }
    });
    EngineTick t;
    bool whole = true;
    for (int seen=0; seen<total;) {
        if (!shared.pop(t)) { std::this_thread::yield(); continue; }
        ++seen;
        whole = whole && t.car == static_cast<uint32_t>(seen) && t.at == seen && t.rpm == static_cast<float>(seen) && t.boost == t.rpm;
    }
    writer.join();
    CHECK(whole);
}

void follows() {
    for (double hz : {30.,60.,240.}) {
        Drive d;
        d.hz = hz;
        d.run(1);
        CHECK(d.stats().gain == 1 && d.loudest > .1f && d.stats().cars == 1);
        CHECK(std::abs(d.stats().rpm-3000) < 1 && std::abs(d.stats().throttle-.6f) < .001f);
        // The revs arrive about as late as the voice says it runs behind.
        // It keeps just over one step behind, whatever the game's rate.
        d.run(6);
        CHECK(d.voice.delay() > 1/hz && d.voice.delay() < std::max(1/hz+.016,.023));
        // So a steady climb is heard as one, not as a staircase.
        float last = d.stats().rpm, least = 1e9f, most = 0;
        for (int i=0; i<60; ++i) {
            d.climb = 3000;
            d.run(.01);
            if (i > 15) { least = std::min(least,d.stats().rpm-last); most = std::max(most,d.stats().rpm-last); }
            last = d.stats().rpm;
        }
        CHECK(least > 27 && most < 33);
        d.climb = 0; d.rpm = 4000;
        d.run(.01);
        CHECK(d.stats().rpm != 4000);
        d.run(.10);
        CHECK(d.stats().rpm == 4000);
        CHECK(d.stats().gaps == 0 && d.stats().late == 0 && d.stats().clock_jumps == 0 && d.stats().invalid == 0);
        d.cut = true;
        d.run(.3);
        CHECK(d.stats().gain == 1);
    }
}

// The game takes four steps in a row for one picture, all but at the same time
// (seen 2026-12-24: 30.5 ms a picture, 10 us between its steps). They are heard
// spread over the picture they were for.
void pictures() {
    for (int steps : {2,4,5}) {
        Drive d;
        d.hz = 33;
        d.steps = steps;
        d.run(2);
        CHECK(d.voice.delay() > 1/d.hz && d.voice.delay() < 1/d.hz+.016);
        d.block = .002;
        d.climb = 3000;
        d.run(.2);
        float last = d.stats().rpm, least = 1e9f, most = 0;
        for (int i=0; i<200; ++i) {
            d.run(.001);
            least = std::min(least,d.stats().rpm-last);
            most = std::max(most,d.stats().rpm-last);
            last = d.stats().rpm;
        }
        CHECK(least > 5 && most < 7); // 6 in 2 ms
        CHECK(d.stats().late == 0 && d.stats().gaps == 0 && d.stats().clock_jumps == 0);
    }
    // At the limiter the game shuts and opens the throttle from step to step.
    Drive d;
    d.hz = 33;
    d.steps = 4;
    d.chatter = true;
    d.run(1);
    d.block = .001;
    int turns = 0;
    bool open = false;
    for (int i=0; i<1000; ++i) {
        d.run(.0005);
        const float t = d.stats().throttle;
        if (open ? t < .3f : t > .7f) { open = !open; ++turns; }
    }
    CHECK(turns > 125 && turns < 139); // 66 times a second shut and open
}

// Every flame at the player's car is one bang, at its moment and no other.
void flames() {
    Drive d;
    d.throttle = 0;
    d.run(1);
    CHECK(d.voice.counters().bangs == 0);
    for (int i=1; i<=20; ++i) {
        d.feed.flames.push({fake_now,1,0xd09ae492,i%2 ? .8f : -1.f});
        d.run(.01);
        CHECK(d.voice.counters().bangs == static_cast<uint64_t>(i-1));
        d.run(.07);
        CHECK(d.voice.counters().bangs == static_cast<uint64_t>(i));
    }
    CHECK(bang_of({0,1,0x4f40f76c,-1}) < bang_of({0,1,0x5bbb19e3,-1}));
    CHECK(bang_of({0,1,0xd09ae492,.3f}) < bang_of({0,1,0xd09ae492,.9f}) && bang_of({0,1,0xd09ae492,99}) < 2);
    CHECK(bang_of({0,1,1,std::numeric_limits<float>::quiet_NaN()}) == .9f);
    CHECK(d.stats().bangs == 20 && d.stats().flames == 20 && d.stats().stale_flames == 0);
    d.feed.flames.push({fake_now,7,1,1});      // some other car
    d.feed.flames.push({fake_now-2,1,1,1});    // long ago
    d.run(.2);
    CHECK(d.voice.counters().bangs == 20 && d.stats().stale_flames == 2);
    // The synth adds none of its own on a lift.
    d.throttle = 1; d.rpm = 5000; d.run(1);
    d.throttle = 0; d.run(1);
    CHECK(d.voice.counters().bangs == 20);
}

void stops() {
    Drive d;
    d.run(1);
    d.stepping = false;
    d.run(.2);
    CHECK(d.stats().gain == 0);
    d.run(.5);
    CHECK(d.loudest == 0);
    d.stepping = true;
    d.run(.3);
    CHECK(d.stats().gain == 1 && d.loudest > .1f && d.stats().gaps == 1);
    // The sound thread itself held up for a second.
    fake_now += 1;
    d.run(.5);
    CHECK(d.stats().clock_jumps == 1 && d.stats().gain == 1);
}

void cars() {
    Drive d;
    d.run(.5);
    d.aim(2,turbo_i6);
    d.rpm = 1000;
    d.run(.5);
    CHECK(d.stats().cars == 2 && d.stats().engine == turbo_i6 && d.stats().gain == 1);
    d.aim(3,no_engine); // an electric car
    d.run(.5);
    CHECK(d.stats().gain == 0 && d.stats().engine == no_engine);
    d.run(.2);
    CHECK(d.loudest == 0);
    // Figures that make no sense leave the engine its own rev range.
    d.feed.target.put({4,single,std::numeric_limits<float>::quiet_NaN(),-1,Kit::turbo});
    d.car = 4;
    d.run(.5);
    CHECK(d.stats().gain == 1 && d.stats().engine == single);
    d.rpm = std::numeric_limits<float>::quiet_NaN();
    d.run(.5);
    CHECK(d.stats().gain == 0 && d.stats().invalid > 0 && std::isfinite(d.loudest));
}

// The car's pipes reach its engine, and the level control only turns it down.
void pipes() {
    Drive d;
    d.run(.3);
    CHECK(d.stats().pipes == 0 && d.stats().car == 1);
    Target t{2,muscle_v8,650,5250,Kit::none};
    t.pipes.count = 2;
    t.pipes.at[0] = {-.86f,-.98f,-.27f};
    t.pipes.at[1] = {.83f,-.96f,-.29f};
    t.pipes.engine = {0,1.55f,.2f};
    t.pipes.engine_known = true;
    TargetBox box;
    Target back;
    CHECK(box.get(back) && back.car == 0 && back.engine == no_engine);
    box.put(t);
    CHECK(box.get(back) && back.car == 2 && back.engine == muscle_v8 && back.redline == 5250 && same_pipes(back.pipes,t.pipes) &&
          back.pipes.at[1].right == .83f);
    d.feed.target.put(t);
    d.car = 2;
    d.run(.5);
    CHECK(d.stats().pipes == 2 && d.stats().car == 2 && d.stats().gain == 1);
    d.voice.level = 0;
    d.run(.1);
    d.run(.3);
    CHECK(d.loudest == 0 && d.stats().gain == 1);
    d.feed.flames.push({fake_now,2,1,1});
    d.run(.2);
    CHECK(d.voice.counters().bangs == 1); // it goes on underneath
    d.voice.level = .5f;
    d.run(.5);
    const float half = d.loudest;
    d.voice.level = 1;
    d.run(.5);
    CHECK(half > .03f && d.loudest > 1.5f*half);
    CHECK(gain_of(0) == 0 && gain_of(-5) == 0 && gain_of(100) == 1 && gain_of(900) == 1);
    CHECK(std::abs(gain_of(50)-.1f) < 1e-6f && std::abs(20*std::log10(gain_of(70)/gain_of(60))-4) < 1e-4f);
}

void records() {
    std::ostringstream out;
    out << feed_header;
    write_row(out,EngineTick{1.5,3,2000,.5f,.25f,.75f,-1,true,true});
    write_row(out,Flame{1.75,3,99,.5f});
    Outlets ends;
    ends.count = 2;
    ends.at[1] = {.5f,-2,-.25f};
    ends.engine = {0,1.5f,.25f};
    ends.engine_known = true;
    write_rows(out,1.5,3,ends);
    CHECK(stamp(263000.0000421) == "263000.000042");
    std::istringstream in(out.str());
    std::string line;
    int rows = 0;
    while (std::getline(in,line)) { CHECK(std::count(line.begin(),line.end(),',') == 9); ++rows; }
    CHECK(out.str().find("P,1.500000,3,1,0.5,-2,-0.25,1.5,0.25,\n") != std::string::npos);
    CHECK(rows == 5 && out.str().find("S,1.500000,3,2000,0.5,0.25,0.75,-1,1,1\n") != std::string::npos);
}
}
int main() try {
    rings();
    follows();
    pictures();
    flames();
    stops();
    cars();
    pipes();
    records();
    std::cout << "Engine feed, timing and flame tests passed\n";
} catch (const std::exception& e) {
    std::cerr << "Engine feed test failed: " << e.what() << '\n';
    return 1;
}
