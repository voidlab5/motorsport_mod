#include "../tools/engine_audio_input.hpp"
#include "../tools/engine_audio_audition.hpp"
#include "audio/car_engines.hpp"
#include "audio/pipes.hpp"
#include <iostream>
#include <emmintrin.h>
#include <limits>
#include <memory>
#include <set>
#include <sstream>

using namespace motorsport::audio;
namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

// A voice is too big for a stack that also holds others.
std::unique_ptr<EngineVoice> voice_of(const Profile& p, int rate = 48000, uint32_t seed = 42) {
    auto voice = std::make_unique<EngineVoice>();
    CHECK(voice->prepare(p,rate,seed));
    return voice;
}
float loudest(std::span<const float> x) {
    float peak = 0;
    for (float v : x) peak = std::max(peak,std::abs(v));
    return peak;
}
// Too heavy a flywheel to feel a single firing: the crank is then exact.
Profile steady(Profile p) { p.inertia = 20; p.torque = 5; return p; }

std::vector<float> run(const Profile& profile, int rate, size_t block, uint32_t seed = 42) {
    auto voice = voice_of(profile,rate,seed);
    std::vector<Control> control(rate);
    std::vector<float> out(rate*2);
    const float rpm = .5f*profile.redline;
    for (int i=0; i<rate; ++i)
        control[i] = {rpm, i < rate/2 ? .98f : .03f,true,i >= rate/4 && i < rate/3,1,.95f,true};
    for (size_t i=0; i<control.size(); i+=block) {
        size_t n = std::min(block, control.size()-i);
        CHECK(voice->render({control.data()+i,n},{out.data()+2*i,n*2}));
    }
    const auto c = voice->counters();
    const double expected = rpm/120.*profile.cylinders;
    CHECK(c.invalid == 0 && std::abs(static_cast<double>(c.firings)-expected) <= 2);
    CHECK(c.banks[0]+c.banks[1] == c.firings);
    CHECK(c.releases == (profile.induction == Induction::turbo ? 1 : 0));
    CHECK(loudest(out) <= .891251f && loudest(out) > .1f);
    // Engine off: no more firings. The echo dies away, 60 dB down in half a
    // second and gone in two and a half.
    std::fill(control.begin(),control.end(),Control{rpm,1,false});
    std::vector<float> tail(out.size());
    for (int second=0; second<3; ++second) {
        CHECK(voice->render(control,tail));
        if (second == 0) CHECK(loudest(std::span(tail).subspan(tail.size()/2)) < 1e-2f);
    }
    CHECK(voice->counters().firings == c.firings);
    CHECK(loudest(std::span(tail).subspan(tail.size()/2)) < 1e-6f);
    // It sleeps through the silence and starts again at once.
    CHECK(voice->asleep());
    std::fill(control.begin(),control.end(),Control{rpm,1,true});
    CHECK(voice->render(control,tail) && !voice->asleep() && loudest(tail) > .1f);
    return out;
}

void timing() {
    for (int rate : {44100,48000}) {
        for (EngineId id : {muscle_v8,turbo_i6}) {
            const auto& p = engines[id];
            auto base = run(p,rate,64);
            for (size_t size : {1,257,512}) CHECK(run(p,rate,size) == base);
            CHECK(run(p,rate,64,43) != base);
        }
        // Verify the exact chronology, including a non-integer period.
        auto voice = voice_of(steady(engines[muscle_v8]),rate,4);
        constexpr int sequence[] = {0,1,1,0,1,0,0,1};
        Control c{3173,.65f,true};
        float frame[2];
        uint64_t count = 0;
        for (int i=0; i<rate*2; ++i) {
            const auto prior = voice->counters();
            CHECK(voice->render({&c,1},frame));
            const auto now = voice->counters();
            // At most a hair early or late: the crank still has a tiny wobble.
            const double due = static_cast<double>(i+1)*3173/(15.*rate);
            if (now.firings != prior.firings) {
                CHECK(now.firings == prior.firings+1);
                CHECK(now.banks[sequence[count%8]] == prior.banks[sequence[count%8]]+1);
                ++count;
            }
            CHECK(std::abs(static_cast<double>(count)-due-.5) < .56);
        }
    }
}

// Every engine and every car's choice of one.
void table() {
    for (const auto& p : engines) {
        run(p,48000,480);
        CHECK(p.trim > 0 && *p.name);
        // Banks and cylinders all fire once per two turns.
        int last = -1;
        for (int i=0; i<p.cylinders; ++i) { CHECK(p.order[i].degrees > last); last = p.order[i].degrees; }
    }
    std::set<uint64_t> models;
    std::set<int> used;
    for (const auto& c : car_engines) {
        CHECK(models.insert(c.model).second);
        CHECK(c.engine < engine_count || c.engine == no_engine);
        CHECK(engine_of(c.model) == c.engine);
        used.insert(c.engine);
    }
    for (int id=0; id<engine_count; ++id) CHECK(used.count(id));
    CHECK(engine_of(0x48ae8b3ad2bcf538ull) == muscle_v8 && engine_of(0x17e47fd641c94862ull) == boxer4);
    CHECK(engine_of(1) == no_engine);
    // The odd-fire V10 alternates 54 and 90 degree gaps; the V-twin 315 and 405.
    CHECK(engines[viper_v10].order[1].degrees == 54 && engines[viper_v10].order[2].degrees == 144);
    CHECK(engines[cruiser_twin].order[1].degrees == 315);
}

// The crank wobbles with each firing but stays with the commanded one, a light
// engine more than a heavy one. A big cam misses at idle, never on power.
void crank() {
    auto swing = [](Profile p, float rpm, float demand) {
        auto voice = voice_of(p);
        Control c{rpm,demand,true};
        float frame[2], last = 0;
        double turned = 0, asked = 0, low = 9, high = 0;
        for (int i=0; i<48000*3; ++i) {
            CHECK(voice->render({&c,1},frame));
            double step = voice->crank()-last;
            if (step < 0) step += 720;
            last = voice->crank();
            turned += step;
            asked += rpm*6/48000.;
            CHECK(std::abs(turned-asked) < 60);
            if (i > 48000) { low = std::min(low,step); high = std::max(high,step); }
        }
        return (high-low)/(rpm*6/48000.);
    };
    const auto& p = engines[i4];
    auto heavy = p;
    heavy.inertia *= 4;
    CHECK(swing(p,p.idle,0) > 2*swing(heavy,p.idle,0));
    CHECK(swing(p,p.idle,0) > 2*swing(p,.8f*p.redline,0));
    auto missed = [](const Profile& e, float rpm, float demand) {
        auto voice = voice_of(e);
        std::vector<Control> in(48000*4,{rpm,demand,true});
        std::vector<float> out(in.size()*2);
        CHECK(voice->render(in,out));
        const auto c = voice->counters();
        return static_cast<double>(c.misfires)/static_cast<double>(c.firings);
    };
    const auto& cam = engines[race_v8];
    CHECK(missed(cam,cam.idle,0) > .1 && missed(cam,cam.idle,0) < .6);
    CHECK(missed(cam,cam.idle,1) == 0 && missed(cam,.6f*cam.redline,0) == 0);
    CHECK(missed(engines[modern_v8],engines[modern_v8].idle,0) == 0);
}

// Pops need fuel left by a pull, a shut throttle and revs.
void afterfire() {
    auto bangs = [](Profile p, float before, float after, float rpm) {
        auto voice = voice_of(p);
        std::vector<Control> in(48000*3,{rpm,after,true});
        std::fill(in.begin(),in.begin()+48000,Control{rpm,before,true});
        std::vector<float> out(in.size()*2);
        CHECK(voice->render(in,out) && loudest(out) <= .891251f);
        return voice->counters().bangs;
    };
    auto p = engines[turbo_i4];
    const float revs = .7f*p.redline;
    CHECK(bangs(p,1,0,revs) >= 5);
    CHECK(bangs(p,1,1,revs) == 0 && bangs(p,0,0,revs) == 0 && bangs(p,1,0,p.idle) == 0);
    // A backfire handed in from outside is one bang out of every pipe there is.
    auto handed = [](const Profile& e) {
        auto voice = voice_of(e);
        std::vector<Control> in(48000,{3000,0,true});
        std::vector<float> out(in.size()*2), quiet(out.size());
        std::vector<Stems> stems(in.size()), without(in.size());
        auto still = voice_of(e);
        CHECK(still->render(in,quiet,without));
        in[24000].bang = 1;
        CHECK(voice->render(in,out,stems) && voice->counters().bangs == 1);
        std::array<double,2> added{};
        for (size_t i=24000; i<28800; ++i) {
            added[0] += std::abs(stems[i].left_bank-without[i].left_bank);
            added[1] += std::abs(stems[i].right_bank-without[i].right_bank);
        }
        return added;
    };
    auto plain = engines[muscle_v8];
    plain.afterfire = plain.overlap = plain.crossover = 0;
    const auto both = handed(plain);
    CHECK(both[0] > 10 && both[1] > 10 && both[0] < 5*both[1] && both[1] < 5*both[0]);
    plain = engines[turbo_i4];
    plain.afterfire = 0;
    const auto one = handed(plain);
    CHECK(one[0] > 10 && one[1] == 0);
    p.afterfire = 0;
    CHECK(bangs(p,1,0,revs) == 0 && bangs(engines[truck_v8],1,0,3600) == 0);
}

Outlets ends_at(std::initializer_list<Outlet> at, Outlet engine = {0,1.55f,.2f}) {
    Outlets o;
    for (const auto& e : at) o.at[o.count++] = e;
    o.engine = engine;
    o.engine_known = true;
    return o;
}
// The car's own pipes. The places are the muscle car's, read in the game: two
// ends on its sides, or its factory ones at the back.
void pipes() {
    const Outlets sides = ends_at({{-.86f,-.98f,-.27f},{.83f,-.96f,-.29f}});
    const Outlets back = ends_at({{.44f,-2.55f,-.2f},{-.43f,-2.55f,-.2f}});
    const Profile& v8 = engines[muscle_v8];
    const Profile a = with_pipes(v8,sides), b = with_pipes(v8,back);
    for (const Profile& p : {a,b}) {
        CHECK(p.ends.known && !p.ends.joined && !p.ends.spread && p.crossover == v8.crossover);
        CHECK(p.ends.tips[0] == 1 && p.ends.tips[1] == 1);
        CHECK(p.ends.pan[0] < -.4f && p.ends.pan[1] > .4f); // odd cylinders on the left
    }
    // Ends at the back are 1.6 m further from the engine.
    for (int i=0; i<2; ++i) CHECK(b.tail_m[i]-a.tail_m[i] > 1 && b.tail_m[i]-a.tail_m[i] < 1.6f);
    // Header, collector, silencer and tail add up to the way there.
    CHECK(std::abs(.53f+1.055f+.44f+.5f*(b.tail_m[0]+b.tail_m[1]) - (4.1f+.4f+.22f)) < .15f);

    const Profile one = with_pipes(v8,ends_at({{.6f,-2.5f,-.3f}}));
    CHECK(one.ends.joined && one.crossover == .5f && one.tail_m[0] == one.tail_m[1]);
    const Profile four = with_pipes(v8,ends_at({{-.6f,-2.5f,0},{-.5f,-2.5f,0},{.5f,-2.5f,0},{.6f,-2.5f,0}}));
    CHECK(four.ends.tips[0] == 2 && four.ends.tips[1] == 2 && !four.ends.joined);
    const Profile three = with_pipes(v8,ends_at({{-.6f,-2.5f,0},{0,-2.5f,0},{.6f,-2.5f,0}}));
    CHECK(three.ends.tips[0]+three.ends.tips[1] == 3 && three.ends.pan[0] < 0 && three.ends.pan[1] > 0);
    const Profile twin = with_pipes(v8,ends_at({{.5f,-2.5f,0},{.6f,-2.5f,0}}));
    CHECK(twin.ends.pan[0] > .4f && twin.ends.pan[1] > .4f && twin.crossover >= .35f && !twin.ends.joined);
    const Profile fork = with_pipes(engines[i4],back), tip = with_pipes(engines[i4],ends_at({{.5f,-2,0}}));
    CHECK(fork.ends.spread && fork.ends.tips[0] == 2 && std::abs(fork.ends.pan[0]) < .02f);
    CHECK(!tip.ends.spread && tip.ends.tips[0] == 1 && tip.ends.pan[0] > .4f && !tip.ends.joined);

    // Without pipes, or with nonsense for them, the engine keeps its own.
    CHECK(!with_pipes(v8,{}).ends.known);
    CHECK(!with_pipes(v8,ends_at({{std::numeric_limits<float>::quiet_NaN(),0,0}})).ends.known);
    Outlets lost = back;
    lost.engine_known = false;
    CHECK(with_pipes(v8,lost).tail_m == v8.tail_m && with_pipes(v8,lost).ends.known);
    CHECK(same_pipes(sides,sides) && !same_pipes(sides,back));
    Outlets swung = sides;
    swung.at[0].right += .06f;
    CHECK(same_pipes(sides,swung));
    swung.count = 1;
    CHECK(!same_pipes(sides,swung));

    // Whatever a car has, every engine can play it: far behind, in front, above.
    for (const auto& e : engines) for (int n=1; n<=max_outlets; ++n) for (float y : {-9.f,-1.f,1.5f,4.f}) {
        Outlets o = ends_at({});
        for (; o.count<n; ++o.count) o.at[o.count] = {.4f*static_cast<float>(o.count%5)-.8f,y,2.f*static_cast<float>(o.count%2)};
        const Profile p = with_pipes(e,o);
        CHECK(valid(p,44100) && p.ends.known);
        bool two = false;
        for (int i=0; i<p.cylinders; ++i) two = two || p.order[i].bank == 1;
        CHECK(two && n > 1 ? p.ends.tips[0]+p.ends.tips[1] == n : p.ends.tips[0] == n && p.ends.tips[1] == n);
    }

    // What comes out of each.
    struct Heard { double left = 0, right = 0, apart = 0, bank[2]{}; };
    const auto hear = [](const Profile& p, float bang, float rpm = 3000, size_t samples = 24000) {
        auto voice = voice_of(p);
        std::vector<Control> in(48000,{rpm,bang > 0 ? 0.f : .9f,true});
        for (auto& c : in) c.room = 0;
        std::vector<float> out(in.size()*2);
        std::vector<Stems> stems(in.size());
        in[24000].bang = bang;
        CHECK(voice->render(in,out,stems) && voice->counters().invalid == 0);
        CHECK(voice->counters().bangs == (bang > 0 ? 1u : 0u)); // one flame, one bang, however many pipes
        Heard h;
        for (size_t i=24000; i<24000+samples; ++i) {
            h.left += out[2*i]*out[2*i];
            h.right += out[2*i+1]*out[2*i+1];
            h.apart += (out[2*i]-out[2*i+1])*(out[2*i]-out[2*i+1]);
            h.bank[0] += stems[i].left_bank*stems[i].left_bank;
            h.bank[1] += stems[i].right_bank*stems[i].right_bank;
        }
        return h;
    };
    const auto quiet = [&](Profile p) { p.afterfire = 0; return p; };
    // Two pipes bang from both. One pipe is one source, wherever the gas came from.
    const auto silent = hear(quiet(a),0,900,1920), pop = hear(quiet(a),1.2f,900,1920);
    CHECK(pop.bank[0] > 2*silent.bank[0] && pop.bank[1] > 2*silent.bank[1]);
    const auto single_pipe = hear(quiet(one),1.2f);
    CHECK(std::abs(single_pipe.bank[0]-single_pipe.bank[1]) < 1e-3*single_pipe.bank[0]);
    CHECK(single_pipe.right > 1.05*single_pipe.left);
    CHECK(hear(quiet(tip),0).right > 1.05*hear(quiet(tip),0).left);
    // Ends on both sides of one bank are heard wide, one in the middle is not.
    const auto centre = hear(quiet(with_pipes(engines[i4],ends_at({{0,-2,0}}))),0), wide = hear(quiet(fork),0);
    CHECK(centre.apart < 1e-9*centre.left && wide.apart > 1e-4*wide.left);
}

void faults() {
    auto owned = std::make_unique<EngineVoice>();
    EngineVoice& voice = *owned;
    const Profile& v8 = engines[muscle_v8];
    auto bad = v8;
    bad.order[2].cylinder = 1;
    CHECK(!voice.prepare(bad,48000,1));
    bad = v8;
    bad.order[2].degrees = 91;
    CHECK(!valid(bad,48000));
    bad = v8;
    bad.tail_m[0] = 4;
    CHECK(!valid(bad,48000) && !valid(v8,8000));
    float buf[2]{1,1};
    Control c{4200,.8f,true};
    CHECK(!voice.render({&c,1},buf) && buf[0] == 0);
    Profile turbo = v8;
    turbo.induction = Induction::turbo;
    turbo.flutter = false;
    CHECK(voice.prepare(turbo,48000,22));
    c.rpm = 0;
    CHECK(voice.render({&c,1},buf) && voice.counters().firings == 0);
    c.rpm = std::numeric_limits<float>::quiet_NaN();
    CHECK(voice.render({&c,1},buf) && voice.counters().invalid == 1 && buf[0] == 0);
    c = {4800,1,true,false,.8f,.9f,true};
    for (int i=0; i<7000; ++i) CHECK(voice.render({&c,1},buf));
    c.boost_known = false;
    c.demand = 0;
    Stems v{};
    CHECK(voice.render({&c,1},buf,{&v,1}) && voice.counters().releases == 0 && v.induction == 0);
    for (int i=0; i<7000; ++i) {
        c = {4800,1,true,false,.8f,.9f,true};
        CHECK(voice.render({&c,1},buf));
    }
    // Rendering changes how the processor treats tiny numbers; it must put
    // the caller's setting back.
    const unsigned mode = _mm_getcsr();
    _mm_setcsr(mode & ~0x8040u);
    CHECK(voice.render({&c,1},buf) && !(_mm_getcsr() & 0x8040u));
    _mm_setcsr(mode);
    c.cut = true;
    c.demand = 0;
    for (int i=0; i<2000; ++i) CHECK(voice.render({&c,1},buf));
    CHECK(voice.counters().releases == 0);
}

void acoustics() {
    // At fixed crank speed each change must be audible in the signal while
    // the total number of firing events stays the same.
    const Profile& v8 = engines[muscle_v8];
    const auto base = run(v8,48000,128);
    auto differs = [&](Profile p) {
        const auto other = run(p,48000,128);
        double energy = 0;
        for (size_t i=0; i<base.size(); ++i) {
            double change = other[i]-base[i];
            energy += change*change;
        }
        CHECK(energy > 1.);
    };
    auto p = v8;
    p.chamber_area = 1.f;
    differs(p);
    p = v8;
    p.chamber_m = .94f;
    differs(p);
    p = v8;
    p.order[1].header_m = 1.21f;
    differs(p);
    p = v8;
    p.tail_m = {.41f,.53f};
    differs(p);
    p = v8;
    p.exhaust_opens = 110.f;
    differs(p);
    p = v8;
    p.runner_m = .6f;
    differs(p);
    p = v8;
    p.plenum = 0;
    differs(p);

    // Sitting in the car and echo off the surroundings both change the sound.
    auto listen = [&](float cabin, float room) {
        auto voice = voice_of(v8);
        std::vector<Control> in(48000,{3000,.8f,true});
        for (auto& c : in) { c.cabin = cabin; c.room = room; }
        std::vector<float> out(in.size()*2);
        CHECK(voice->render(in,out));
        return out;
    };
    const auto street = listen(0,1);
    CHECK(listen(1,1) != street && listen(0,0) != street && listen(0,2) != street);

    auto owned = voice_of(engines[turbo_i6],48000,3);
    EngineVoice& voice = *owned;
    std::vector<Control> in(48000,{6800,1,true,false,.92f,.85f,true});
    for (size_t i=0; i<in.size(); ++i) {
        if (i<36000) in[i].cut = in[i].limiting = (i%4000 < 3000);
        else in[i].demand = 0;
        in[i].tail_offset_m = i<24000 ? -1.f : 1.3f;
    }
    std::vector<float> out(in.size()*2);
    CHECK(voice.render(in,out));
    CHECK(voice.counters().invalid == 0 && voice.counters().releases == 1);
    for (auto v: out) CHECK(std::abs(v) <= .891251f);
}

void audition() {
    using bench::Audition;
    auto owned = std::make_unique<Audition>();
    Audition& source = *owned;
    float buffer[960]{}; // 10 ms at 48 kHz
    auto fill = [&](int times) {
        for (int i=0; i<times; ++i) {
            source.fill(buffer);
            CHECK(loudest(buffer) <= .891251f);
        }
    };
    auto silent = [&] { return loudest(buffer) == 0; };
    CHECK(!source.start(96000));
    for (int rate : {48000,44100}) {
        CHECK(source.start(rate));
        fill(1);
        CHECK(silent());
        source.buttons = Audition::focus | Audition::gas;
        for (int p=0; p<Audition::count; ++p) {
            source.selection = p;
            fill(20);
            CHECK(!silent() && static_cast<float>(source.rpm) > engines[p].idle);
        }
        // Free revs reach the limiter in a second; a car in gear takes longer.
        source.selection = turbo_i6;
        const auto climb = [&](unsigned extra) {
            source.buttons = Audition::focus | extra;
            fill(400);
            source.buttons = Audition::focus | Audition::gas | extra;
            fill(60);
            return source.rpm.load();
        };
        CHECK(climb(Audition::in_gear) < climb(0));
        fill(100);
        CHECK(static_cast<float>(source.rpm) > .93f*engines[turbo_i6].redline &&
              static_cast<float>(source.rpm) < 1.03f*engines[turbo_i6].redline);
        auto top = source.rpm.load();
        source.buttons |= Audition::cut;
        fill(20);
        CHECK(source.rpm < top);
        const auto held = static_cast<unsigned>(Audition::held_rpm(engines[turbo_i6]));
        source.buttons = Audition::focus | Audition::hold;
        fill(100);
        CHECK(source.rpm == held);
        source.extension_dm = -9;
        fill(100);
        CHECK(source.rpm == held && !silent());
        source.buttons |= Audition::straight | Audition::cabin;
        fill(100);
        CHECK(source.rpm == held && !silent());
        source.blur();
        CHECK(source.buttons == (Audition::straight | Audition::cabin));
        fill(6);
        CHECK(silent());
        source.buttons = Audition::focus | Audition::stopped;
        fill(300);
        CHECK(loudest(buffer) < 1e-6f);
        source.buttons = 0;
        source.extension_dm = 0;
    }
}

void replay() {
    std::istringstream input(
        "model,gear,throttle,engine_rpm,tick_ms,redline_rpm,shifting\n"
        "a,1,-1,1000,0,5000,0\na,1,1,6000,100,5000,1\n"
        "a,0,-1,3000,400,5000,0\na,0,0,1000,500,5000,0\n"
        "b,0,0,0,600,5000,0\nb,0,0,0,550,5000,0\nb,0,0,nan,650,5000,0\n"
        "b,0,0,1000,700,5000,0\nb,0,0,1200,800,5000,0\n");
    auto t = bench::parse(input);
    CHECK(t.gaps == 1 && t.invalid == 1 && t.switches == 1 && t.reversals == 1);
    CHECK(t.spans.size() == 3 && t.over_limit == 1 && t.spans[0][0].value.demand == 0);
    CHECK(t.spans[1][0].value.demand == 1 && !t.spans[0][1].value.cut);
    size_t pos = 0;
    CHECK(bench::interpolate(t.spans[0],pos,50).rpm == 3500);
    std::istringstream quoted(
        "vehicle_lo,vehicle_hi,valid,gear_ratio,throttle,engine_rpm,tick_ms,redline_rpm,cut\r\n"
        "\"x,y\",hi,1,-2,-.8,1200,0,5000,0\r\n\"x,y\",hi,1,-2,-.3,800,250,5000,1\r\n");
    auto other = bench::parse(quoted);
    CHECK(other.spans[0][0].value.demand == .8f && other.spans[0][1].value.cut);
    CHECK(!bench::interpolate(other.spans[0],pos,249).cut);
}
}
int main() try {
    timing();
    table();
    crank();
    afterfire();
    pipes();
    faults();
    acoustics();
    audition();
    replay();
    std::cout << "Engine audio timing, DSP and trace tests passed\n";
} catch (const std::exception& e) {
    std::cerr << "Audio test failed: " << e.what() << '\n';
    return 1;
}
