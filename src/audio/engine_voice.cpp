#include "engine_voice.hpp"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <emmintrin.h>
#include <numbers>

namespace motorsport::audio {
namespace {
constexpr float tau = 2 * std::numbers::pi_v<float>;
constexpr float steepness = .11f;   // how far a full wave leans into a shock
constexpr float brightness = .35f;  // extra highs let go by an open pipe end
constexpr float turbulence = .58f;  // hiss of the blowdown jet
constexpr float presence = 1.2f;    // untilted signal against its bass and mids
constexpr float loudness = 6.2f;    // how hard the output leans on its soft knee
constexpr float riding = 1.95f;     // how much of the level change is evened out
constexpr float idling = .25f;      // extra charge that keeps a slow engine turning
constexpr float glazing = .30f;     // highs kept out by the cabin's glass
constexpr float shaking = .30f;     // lows felt through the exhaust's mounts
constexpr float casting = .42f;     // engine block against the exhaust
constexpr float ringing = .52f;     // level of the surroundings' echo
constexpr float rattle = 3.5f;      // strength of diesel knock
constexpr float width = .19f;       // how far apart the pipes on either side sound
float follow(float& value, float target, float k) noexcept {
    value += (target - value) * k;
    return value;
}
// The same for four values side by side.
__m128 follow(float* values, __m128 target, __m128 k) noexcept {
    __m128 value = _mm_loadu_ps(values);
    value = _mm_add_ps(value,_mm_mul_ps(_mm_sub_ps(target,value),k));
    _mm_storeu_ps(values,value);
    return value;
}
__m128 all(float x) noexcept { return _mm_set1_ps(x); }
bool finite(float x) noexcept { return std::abs(x) <= FLT_MAX; }
// Fading pipes and filters pass through numbers so small that the processor
// handles them a hundred times slower. Count those as zero while rendering.
struct FlushTiny {
    unsigned before = _mm_getcsr();
    FlushTiny() noexcept { _mm_setcsr(before | 0x8040u); }
    ~FlushTiny() { _mm_setcsr(before); }
    FlushTiny(const FlushTiny&) = delete;
    FlushTiny& operator=(const FlushTiny&) = delete;
};
float unit(float x) noexcept { return std::clamp(x,0.f,1.f); }
}

bool valid(const Profile& p, int rate) noexcept {
    const auto in = [](float x, float low, float high) { return x >= low && x <= high; };
    if ((rate != 44100 && rate != 48000) || p.cylinders < 1 || p.cylinders > max_cylinders ||
        !in(p.wave_mps,320,650) || !in(p.trim,.1f,4) || !in(p.inlet_m,.1f,1.2f) ||
        !in(p.runner_m,.1f,.7f) || !(p.plenum == 0 || in(p.plenum,.5f,20)) ||
        !in(p.chamber_m,.1f,3) || !in(p.chamber_area,1,6) || !in(p.exhaust_opens,105,165) ||
        !in(p.redline,1500,max_rpm) || !in(p.idle,400,.5f*p.redline) ||
        !in(p.torque,5,3000) || !in(p.inertia,.004f,20) || !in(p.silencer,0,1) ||
        !in(p.crossover,0,.5f) || !in(p.overlap,0,1) || !in(p.afterfire,0,1) ||
        !in(p.clatter,0,1) || !in(p.intake,0,4) || p.order[0].degrees != 0 ||
        p.induction < Induction::none || p.induction > Induction::charger) return false;
    for (int b = 0; b < 2; ++b)
        if (!in(p.collector_m[b],.1f,3) || !in(p.tail_m[b],.1f,3) || !in(p.ends.pan[b],-1,1) ||
            p.ends.tips[b] < 1 || p.ends.tips[b] > 16) return false;
    unsigned seen = 0;
    for (int i = 0; i < p.cylinders; ++i) {
        const auto& f = p.order[i];
        if (f.cylinder < 1 || f.cylinder > p.cylinders || f.bank < 0 || f.bank > 1 ||
            (seen & (1u << f.cylinder)) || !in(f.header_m,.1f,1.3f) ||
            f.degrees < 0 || f.degrees > 717 ||
            (i && f.degrees - p.order[i-1].degrees < 3)) return false;
        seen |= 1u << f.cylinder;
    }
    return true;
}

bool EngineVoice::prepare(const Profile& p, int rate, uint32_t seed) noexcept {
    rate_ = 0;
    if (!valid(p, rate)) return false;
    rate_ = rate;
    p_ = p;
    seed_ = seed ? seed : 0x31abc981u;
    const float fs = static_cast<float>(rate);
    auto pole = [fs](float hz) { return 1.f - std::exp(-tau * hz / fs); };
    const float quiet = p.silencer;
    k_ = {.demand=pole(12), .wall=pole(13500), .air=pole(4400), .turbine=pole(3000),
          .can=pole(std::lerp(12500.f,2700.f,quiet)),
          .radiation=pole(58), .fast=pole(680), .slow=pole(85), .body=pole(320),
          .heat=1.f-std::exp(-tau*.32f*slow_step/fs), .spin=pole(40), .release=pole(1.35f),
          .dc=pole(21), .hall=pole(2900), .glass=pole(2600),
          .wander=1.f-std::exp(-tau*.4f*slow_step/fs), .sway=pole(1.6f), .floor=pole(150)};
    second_ = 1.f/fs;
    // A silencer's chamber reflects more the wider it is than its pipes.
    const float area = 1.f + 1.7f*(p.chamber_area-1.f)*std::sqrt(std::sqrt(quiet));
    expansion_ = (area-1.f)/(area+1.f);
    can_loss_ = std::lerp(.975f,.91f,quiet);
    bank_size_[0] = bank_size_[1] = 0;
    for (int i = 0; i < p.cylinders; ++i) {
        header_[i] = fs * p.order[i].header_m / p.wave_mps;
        ++bank_size_[p.order[i].bank];
        starts_[i] = static_cast<float>(p.order[i].degrees);
        due_[i] = p.order[i].degrees*(rate/6.0);
        sides_[i] = p.order[i].bank;
    }
    for (int b = 0; b < 2; ++b) {
        collector_[b] = fs * p.collector_m[b] / p.wave_mps;
        tail_[b] = fs * p.tail_m[b] / p.wave_mps;
        // Equal pressure, conserved total volume velocity at the junction.
        ratio_[b] = 1.2f+.21f*static_cast<float>(bank_size_[b]);
        share_[b] = 2.f/(static_cast<float>(bank_size_[b])+ratio_[b]);
        // Two ends for one pipe's gas have more room between them, but each is
        // narrower: less rasp, and a brighter note.
        const float tips = static_cast<float>(p.ends.tips[b]), room = 1.f+.5f*(tips-1.f);
        choke_[b] = 1.f/room;
        mouth_[b] = pole(std::lerp(2700.f,1700.f,quiet)*std::sqrt(tips/room));
        side_[b] = p.ends.known || bank_size_[1] ? -p.ends.pan[b] : 0.f;
    }
    chamber_ = fs*p.chamber_m/p.wave_mps;
    inlet_ = Delay(fs * p.inlet_m / 345.f);
    runner_ = Delay(fs * p.runner_m / 345.f);
    // A 40 mm runner's flow raises the plenum's pressure by c*A/V a second.
    filling_ = p.plenum > 0 ? 345.f*1.26e-3f/(p.plenum*1e-3f*fs) : 0.f;
    auto lift = [](float angle, float start, float duration) {
        const float u = unit((angle-start)/duration);
        return .5f - .5f*std::cos(tau*u);
    };
    float leverage = 0;
    for (int i=0; i<=720; ++i) {
        const float a = static_cast<float>(i), theta = tau*a/360;
        const float velocity = std::sin(theta) + .147f*std::sin(2*theta);
        const float out = lift(a,p.exhaust_opens,381.f-p.exhaust_opens);
        strokes_[i] = {-velocity*out, out, velocity*lift(a,347.f,229.f),
                       a < 155 ? velocity/(1.f+.00059f*a*a) : 0.f};
        leverage += strokes_[i].lever;
    }
    // Full-load combustion averages the engine's torque; what is left over each
    // instant speeds up or slows down the flywheel. Scaled down, because burn also
    // sets loudness, which falls off far less than torque does at idle.
    const float mean = leverage*static_cast<float>(p.cylinders)/720.f;
    sway_gain_ = .18f*p.torque*1.12f/(mean*p.inertia*fs);
    constexpr float paths[] = {2.1f, 4.7f, 9.3f, 13.9f}, walls[] = {11.3f, 14.9f, 18.7f, 23.1f};
    for (int i=0; i<4; ++i) {
        taps_[i] = static_cast<int>(paths[i]*fs/343.f);
        halls_[i] = static_cast<int>(walls[i]*fs/343.f);
    }
    // Two-pole modes, normalised to unity gain at their peak.
    auto mode = [fs](float hz, float q, float gain) {
        const float r = std::exp(-tau*hz/(2*q*fs)), c = std::cos(tau*hz/fs);
        return Mode{2*r*c, -r*r, gain*(1-r)*std::sqrt(1-2*r*std::cos(2*tau*hz/fs)+r*r)};
    };
    // Floor boom, then standing waves across, along and up a saloon's cabin.
    modes_[0] = mode(48,1.4f,.75f);
    modes_[1] = mode(124,2.4f,.70f);
    modes_[2] = mode(238,3.0f,.95f);
    modes_[3] = mode(436,3.4f,.80f);
    modes_[4] = mode(690,4.0f,.60f);
    knock_[0] = mode(1240,5.f,1.f);
    knock_[1] = mode(2870,7.f,.62f);
    counts_ = {};
    reset();
    return true;
}

void EngineVoice::reset() noexcept {
    s_ = {};
    s_.rng = seed_;
    degrees_ = 0;
}

float EngineVoice::noise() noexcept {
    auto& r = s_.rng;
    r ^= r << 13;
    r ^= r >> 17;
    r ^= r << 5;
    return static_cast<float>(r >> 8) / 8388608.f - 1.f;
}

namespace {
__m128 pair(const float* two) noexcept { return _mm_loadl_pi(_mm_setzero_ps(),reinterpret_cast<const __m64*>(two)); }
void keep(float* two, __m128 v) noexcept { _mm_storel_pi(reinterpret_cast<__m64*>(two),v); }
}
template<unsigned Size>
void EngineVoice::Tube<Size>::read(unsigned now, const Delay& d, float damping, float loss) noexcept {
    constexpr unsigned mask = Size-1;
    const __m128 a = pair(wave[(now-d.whole)&mask]), b = pair(wave[(now-d.whole-1)&mask]);
    const __m128 x = _mm_mul_ps(all(loss),_mm_add_ps(a,_mm_mul_ps(all(d.part),_mm_sub_ps(b,a))));
    const __m128 ends = pair(&to_exit);
    keep(&to_exit,_mm_add_ps(ends,_mm_mul_ps(_mm_sub_ps(x,ends),all(damping))));
}
// Gas runs faster in a crest than in a trough, so a strong wave leans forward
// on its way down the pipe and arrives as a shock.
template<unsigned Size>
void EngineVoice::Tube<Size>::read_steep(unsigned now, const Delay& d, float damping, float loss) noexcept {
    constexpr unsigned mask = Size-1;
    const float *a = wave[(now-d.whole)&mask], *b = wave[(now-d.whole-1)&mask];
    float front = a[0] + d.part*(b[0]-a[0]);
    for (int pass=0; pass<2; ++pass) {
        const Delay at(d.samples*(1.f-std::clamp(steepness*front,-.16f,.16f)));
        const float near = wave[(now-at.whole)&mask][0], far = wave[(now-at.whole-1)&mask][0];
        front = near + at.part*(far-near);
    }
    follow(to_exit, loss*front, damping);
    follow(to_source, loss*(a[1] + d.part*(b[1]-a[1])), damping);
}
template<unsigned Size>
void EngineVoice::Tube<Size>::send(unsigned now, float downstream, float upstream) noexcept {
    float* at = wave[now&(Size-1)];
    at[0] = downstream;
    at[1] = upstream;
}

void EngineVoice::explode(int bank, float size, float late) noexcept {
    // Pockets of mixture light one after another along the pipe.
    const float hz = static_cast<float>(rate_);
    int pockets = 1 + static_cast<int>(size*2.4f + 2.6f*chance());
    float at = late;
    for (auto& b : s_.blasts) {
        if (b.level != 0) continue;
        const float u = chance();
        b.level = size*(at == late ? 1.f : .3f+.6f*u);
        const float length = (.00055f + .0021f*size*(.4f+u))*hz;
        b.age = 0;
        b.step = 1.f/length;
        b.fall = 1;
        b.decay = std::exp(-b.step);
        b.hiss = b.level*(.16f+.55f*u*u);
        b.hiss_decay = std::exp(-1.f/((.0016f+.0034f*u)*hz));
        b.wait = static_cast<int>(at*hz);
        b.bank = bank;
        ++s_.blasting;
        at += .0011f + .0085f*chance();
        if (--pockets <= 0) break;
    }
    s_.excite = std::min(1.f,s_.excite+.3f);
}

// Valve overlap leaves some of the last cycle in the cylinder. After a strong
// burn that is dead gas and smothers the next one; after a weak burn it is
// spare mixture and feeds it. Near the limit the engine lopes between the two.
float EngineVoice::combust(Cylinder& c, float dilution) noexcept {
    const float kept = (.08f + .27f*dilution)*(1.f + .30f*noise());
    const float burned = 1.f/(1.f + std::exp((kept*c.spent-.30f)/.018f));
    const float fuel = 1.f + 1.3f*kept*(1.f-c.spent);
    c.spent = burned;
    if (burned < .5f) ++counts_.misfires;
    return burned*fuel;
}

void EngineVoice::fire(int index, const Control& c, float drop) noexcept {
    auto& cylinder = s_.cylinders[index];
    const int bank = p_.order[index].bank;
    const float rough = 1.f-s_.pedal;
    const float slow = unit((2.3f*p_.idle-c.rpm)/p_.idle);
    float energy = c.cut ? 0.f : idling*.14f + idling*slow + .96f*s_.pedal;
    if (energy > 0 && p_.overlap > 0) {
        const float dilution = p_.overlap*unit((2.5f*p_.idle-c.rpm)/(1.2f*p_.idle))*rough*rough;
        energy *= combust(cylinder,dilution);
    }
    cylinder.opens = p_.exhaust_opens + (1.3f + 3.1f*rough)*noise();
    cylinder.charge = cylinder.burn = energy*(1.f + (.07f + .22f*rough*rough)*noise());
    if (p_.clatter > 0) s_.knocking = p_.clatter*(energy > 0 ? .55f+.3f*s_.pedal : .12f)*(1.f+.3f*noise());
    ++counts_.firings;
    ++counts_.banks[bank];
    if (p_.afterfire <= 0 || s_.refractory) return;
    // Fuel left on the port walls lights in the hot pipe on the overrun. One
    // bang stirs up the next. A cut under power sends whole charges through.
    const float revs = std::min(1.f,c.rpm/p_.redline);
    const bool overrun = c.demand < .1f && c.rpm > 1.9f*p_.idle;
    float odds = 0, scale = .55f+.75f*s_.fuel;
    if (overrun) {
        odds = s_.fuel*((.04f+.24f*revs)*(.35f+2.1f*s_.excite) + (drop > 2e-5f ? .3f : 0.f));
    } else if (c.cut && c.demand > .5f) {
        odds = .16f*s_.fuel*revs;
        scale = 1.05f;
    }
    // More cylinders give more chances a second, not more bangs.
    odds *= 1.45f*p_.afterfire*std::min(1.f,8.f/static_cast<float>(p_.cylinders));
    if (chance() >= odds) return;
    const float v = chance();
    explode(bank,(.28f+1.15f*v*v)*scale*(.55f+.75f*p_.afterfire));
    ++counts_.bangs;
    s_.refractory = static_cast<int>(static_cast<float>(rate_)*(.007f+.022f*chance()));
}

void EngineVoice::slow_controls(const Control& c) noexcept {
    s_.speed = std::min(c.rpm/p_.redline,1.f);
    const float heat = follow(s_.heat,s_.pedal*s_.speed,k_.heat);
    // No pipe holds one temperature: let the two sides breathe apart.
    const float w = follow(s_.wander[1],follow(s_.wander[0],2.6f*noise(),k_.wander),k_.wander);
    s_.drift = std::clamp(.012f*w,-.012f,.012f);
    s_.stretch = 1.046f - .105f*heat;
    s_.opening = 1.f/(3.f + 5.f*s_.speed);
    for (int i=0; i<p_.cylinders; ++i)
        s_.cylinders[i].delay = Delay(header_[i]*s_.stretch*(1.f+(sides_[i] ? -s_.drift : s_.drift)));
    for (int b=0; b<2; ++b) {
        const float stretch = s_.stretch*(1.f+(b ? -s_.drift : s_.drift));
        s_.banks[b].to_collector = Delay(collector_[b]*stretch);
        s_.banks[b].to_chamber = Delay(chamber_*(p_.ends.joined ? s_.stretch : stretch));
    }
}

float EngineVoice::induction(const Control& c, float pedal) noexcept {
    const float dt = second_;
    if (p_.induction == Induction::charger) {
        const float pull = s_.speed*(.35f+.65f*s_.speed);
        const float crank = degrees_*(tau/360);
        const float one = std::sin(12*crank), quarter = std::cos(12*crank);
        const float two = 2*one*quarter, three = one*(3-4*one*one);
        return s_.spin*(.010f+.075f*pedal)*pull*
               (one + (.2f+.35f*pedal)*two + .16f*pedal*three) +
               .030f*pedal*pull*s_.wind;
    }
    if (p_.induction != Induction::turbo || !c.boost_known || !c.running) {
        s_.armed = false;
        s_.sustained = 0;
        s_.release = s_.vent = s_.surge = 0;
        return 0;
    }
    if (c.demand > .65f && c.bar > .25f && (!c.cut || c.limiting)) {
        if (s_.sustained < rate_/8) ++s_.sustained;
        if (s_.sustained == rate_/8) {
            s_.armed = true;
            s_.pressure = std::min(c.bar, 1.f);
        }
    } else {
        s_.sustained = 0;
        if (c.cut || c.bar < .05f || c.demand < .12f) {
            if (s_.armed && c.demand < .12f && !c.cut) {
                (p_.flutter ? s_.surge : s_.release) = s_.pressure;
                s_.flow = .5f;
                s_.head = .66f;
                ++counts_.releases;
            }
            s_.armed = false;
        }
    }
    const float shaft = c.spool*c.spool;
    s_.whistle += (560.0 + 2750.0*c.spool)*second_;
    if (s_.whistle >= 1) s_.whistle -= 1;
    float out = shaft*(.0048f*std::sin(tau*static_cast<float>(s_.whistle)) + .006f*s_.wind);
    follow(s_.release, 0, k_.release);
    follow(s_.vent, s_.release, k_.spin);
    out += .62f*s_.vent*(s_.wind+.35f*noise());
    if (s_.surge > 0) {
        // Moore and Greitzer's compressor against a shut throttle: flow stalls,
        // runs backwards through the wheel, recovers, and stalls again.
        constexpr float half = .25f, rise = .18f, shut = .3f, stiff = 1.7f;
        const float x = s_.flow/half - 1.f;
        const float made = shut + rise*(1.f + 1.5f*x - .5f*x*x*x);
        const float leak = (.05f+.5f*pedal)*std::sqrt(std::max(0.f,s_.head));
        const float t = tau*(13.f+22.f*c.spool)*dt;
        const float before = s_.head;
        s_.flow = std::clamp(s_.flow + stiff*(made-s_.head)*t,-1.f,1.f);
        s_.head = std::clamp(s_.head + (s_.flow-leak)/stiff*t,0.f,1.5f);
        const float back = std::max(0.f,-s_.flow);
        follow(s_.gust,back,back > s_.gust ? k_.fast*.25f : k_.slow*.5f);
        out += s_.surge*(1.5f*s_.gust*(s_.wind+.25f*noise()) + 22.f*std::max(0.f,before-s_.head));
        s_.surge -= s_.surge*(2.2f+18.f*pedal)*dt;
        if (s_.surge < .01f || c.spool < .04f) s_.surge = 0;
    }
    return out;
}

Stems EngineVoice::sample(const Control& c) noexcept {
    const float hz = static_cast<float>(rate_), dt = second_;
    const bool running = c.running && c.rpm > 0;
    const float prev = s_.pedal;
    const float pedal = follow(s_.pedal, running ? c.demand : 0.f, k_.demand);
    const float firing = follow(s_.combustion,running && !c.cut ? 1.f : 0.f,k_.spin);
    const float spin = follow(s_.spin, running ? 1.f : 0.f, k_.spin);
    const float hiss = noise();
    const float wind = follow(s_.wind, hiss, k_.air);
    const unsigned now = s_.now++;
    if (now % slow_step == 0) slow_controls(c);
    const float speed = s_.speed;
    // Limit wall motion to 3 m/s, including when swapping a preset.
    const float request = std::clamp(c.tail_offset_m,-3.f,3.f);
    s_.extension += std::clamp(request-s_.extension,-3.f*dt,3.f*dt);

    const float wet = running && (!c.cut || c.limiting) ? pedal : 0.f;
    s_.fuel += (wet-s_.fuel)*(wet > s_.fuel ? 6.f : 1.5f)/hz;
    s_.excite -= s_.excite*5.5f/hz;
    if (s_.refractory > 0) --s_.refractory;
    // A backfire someone else has seen comes out of every pipe. Two pipes never
    // agree to the millisecond: the side that fires next goes first.
    if (c.bang > 0) {
        const float size = std::min(c.bang,2.f)*(.45f+.5f*chance());
        const int first = sides_[s_.next];
        if (bank_size_[1] && !p_.ends.joined) {
            explode(first,.8f*size);
            explode(1-first,.8f*size*(.8f+.3f*chance()),.0015f+.0060f*chance());
        } else explode(first,size);
        ++counts_.bangs;
    }
    float blast[2]{};
    if (s_.blasting) for (auto& b : s_.blasts) {
        if (b.level == 0) continue;
        if (b.wait > 0) { --b.wait; continue; }
        if (b.age == 0) s_.thump_v += .0105f*b.level;
        blast[b.bank] += b.level*(1.f-b.age)*b.fall + b.hiss*hiss;
        b.age += b.step;
        b.fall *= b.decay;
        b.hiss *= b.hiss_decay;
        if (b.age > 9.f && b.hiss < 1e-4f) { b.level = 0; --s_.blasting; }
    }
    // The pressure you feel: a heavily damped 72 Hz mode struck by each front.
    const float w = tau*72.f*dt;
    s_.thump_v -= w*(s_.thump + .55f*s_.thump_v);
    s_.thump += w*s_.thump_v;

    const double cycle = 120.0 * rate_;
    if (running) {
        // Each push on the crank shows up as a small change of speed.
        const double end = s_.phase + static_cast<double>(c.rpm)*(1.0+s_.sway);
        const double angle = s_.next == 0 && s_.phase > 0 ? cycle :
                             due_[s_.next];
        if (angle < end) {
            fire(s_.next,c,prev-pedal);
            if (++s_.next == p_.cylinders) s_.next = 0;
        }
        s_.phase = end >= cycle ? end-cycle : end;
    }
    degrees_ = std::min(719.9999f,static_cast<float>(s_.phase * 720.0 / cycle));

    float incoming[2]{}, force = 0, breath = 0, bells = 0;
    // The throttle: one plate ahead of the plenum, or one in every runner.
    const float gate = p_.clatter > .15f && p_.plenum > 0 && p_.redline < 4000 ? 1.f : .05f + .95f*pedal*(2.f-pedal);
    const bool shared = p_.plenum > 0;
    const float draw = running ? (.35f+.65f*speed)*(.3f+.7f*firing)*(shared ? 1.f : gate) : 0.f;
    const float flow = running ? (.055f + .47f*speed)*(.41f+.59f*firing) : 0.f;
    const float opening = s_.opening;
    const float drain = (480.f + 410.f*pedal + .045f*c.rpm)*dt;
    for (int i=0; i<p_.cylinders; ++i) {
        auto& cyl = s_.cylinders[i];
        auto& tube = cyl.primary;
        tube.read(now,cyl.delay,k_.wall,.955f);
        incoming[sides_[i]] += tube.to_exit;
        float a = degrees_ - starts_[i];
        if (a<0) a+=720;
        const int n = std::min(719,static_cast<int>(a));
        const __m128 here = _mm_loadu_ps(&strokes_[n].pump), next = _mm_loadu_ps(&strokes_[n+1].pump);
        Stroke at;
        _mm_storeu_ps(&at.pump,_mm_add_ps(here,_mm_mul_ps(all(a-static_cast<float>(n)),_mm_sub_ps(next,here))));
        float jet = 0;
        if (a > cyl.opens && a < 381.f && running) {
            // Blowdown starts on first lift. The following exhaust stroke
            // continues pumping against the reflected pressure. Turbulence
            // rises faster than the flow that makes it.
            const float mouth = std::min(1.f,(a-cyl.opens)*opening)*unit((377.f-a)*.035f);
            const float drive = cyl.charge*mouth;
            const float pump = at.pump*flow;
            cyl.charge -= drive*drain;
            jet = drive + pump + hiss*(turbulence*drive*std::sqrt(drive) + .05f*std::abs(pump));
        }
        cyl.port = follow(cyl.pulse,jet,k_.wall) + tube.to_source*(.90f-.80f*at.lift);
        // The piston pulls on its own runner. A closed valve turns the wave
        // round, and it meets the next opening if the runner's length suits.
        auto& runner = cyl.runner;
        runner.read(now,runner_,k_.wall,.97f);
        const float pull = at.suction*draw;
        const float back = shared ? s_.plenum-runner.to_exit
                                  : -.86f*runner.to_exit;
        breath += runner.to_exit-back;
        if (!shared) bells += runner.to_exit*(.35f+.65f*gate);
        runner.send(now,runner.to_source*(.94f-.70f*std::min(1.f,1.4f*std::abs(pull)))-pull,back);
        force += cyl.burn*at.lever;
    }
    if (!running) force = 0;
    follow(s_.mean_force,force,k_.sway);
    if (running) {
        const float omega = std::max(c.rpm,300.f)*(tau/60.f);
        s_.sway += (force-s_.mean_force)*sway_gain_/omega - s_.sway*k_.sway;
        // A soft spring to the commanded crank keeps the wobble from adding up.
        const float turn = 6.f*std::max(c.rpm,300.f);
        s_.stray += s_.sway*turn/hz;
        s_.sway = std::clamp(s_.sway - s_.stray*60.f/(turn*hz),-.06f,.06f);
    } else s_.sway = s_.stray = 0;

    Stems out;
    float banks[2]{}, entering[2]{}, crossing[2]{};
    const bool pair = bank_size_[1] != 0;
    const float samples_per_m = hz/p_.wave_mps;
    for (int b=0; b<=static_cast<int>(pair); ++b) {
        auto& line = s_.banks[b];
        // Banks that share one pipe share its temperature too.
        const float stretch = s_.stretch*(1.f+(p_.ends.joined ? 0.f : b ? -s_.drift : s_.drift));
        line.collector.read_steep(now,line.to_collector,k_.wall,.970f);
        line.chamber.read(now,line.to_chamber,k_.can,can_loss_);
        const float tail = std::clamp(tail_[b]+samples_per_m*s_.extension,
                                      .1f*samples_per_m,3.f*samples_per_m);
        line.tail.read_steep(now,Delay(tail*stretch),k_.wall,.950f);
        const float junction = share_[b]*(incoming[b]+ratio_[b]*line.collector.to_source);
        line.return_wave = junction;
        entering[b] = junction-line.collector.to_source;
        // A turbine takes the edge off each pulse.
        if (p_.induction == Induction::turbo)
            entering[b] = .72f*follow(line.turbine,entering[b],k_.turbine) + .16f*entering[b];
        crossing[b] = line.collector.to_exit;
    }
    if (pair && p_.crossover > 0) {
        const float swap = p_.crossover*(crossing[1]-crossing[0]);
        crossing[0] += swap;
        crossing[1] -= swap;
    }
    for (int b=0; b<=static_cast<int>(pair); ++b) {
        auto& line = s_.banks[b];
        auto& can = line.chamber;
        auto& tip = line.tail;
        // Scatter at both area changes of an expansion silencer.
        const float entry = can.to_source + expansion_*(can.to_source - crossing[b]);
        const float exit = tip.to_source + expansion_*(can.to_exit - tip.to_source);
        line.collector.send(now,entering[b]+1.55f*blast[b],entry);
        can.send(now,crossing[b] + entry - can.to_source, exit);
        const float reflected = -.89f*follow(line.outlet,tip.to_exit,mouth_[b]);
        tip.send(now,can.to_exit + exit - tip.to_source,reflected);
        // An open end keeps the lows and lets the highs go.
        const float radiated = tip.to_exit-follow(line.radiation,tip.to_exit,k_.radiation);
        const float escaped = radiated + brightness*(radiated-follow(line.throat,radiated,mouth_[b]));
        // The mouth chokes on strong outflow sooner than on suction.
        const float push = 1.5f*escaped;
        const float cone = push/(1.f+(push > 0 ? .62f : .40f)*choke_[b]*std::abs(push));
        const float shell = crossing[b] - follow(line.chest,crossing[b],k_.body);
        // Pulsing gas shakes the whole system: pipes, hangers and floor.
        const float floor = follow(line.floor[1],follow(line.floor[0],crossing[b],k_.floor),k_.floor);
        banks[b] = cone + (.24f-.12f*p_.silencer)*shell + shaking*floor;
    }
    for (int i=0; i<p_.cylinders; ++i) {
        auto& cyl = s_.cylinders[i];
        cyl.primary.send(now,cyl.port,s_.banks[sides_[i]].return_wave-cyl.primary.to_exit);
    }
    out.left_bank = banks[0];
    out.right_bank = banks[1];
    // Plenum pressure settles between the runners and what the throttle lets
    // by; its bell mouth sends a negative reflection back in.
    if (shared) {
        auto& inlet = s_.intake;
        inlet.read(now,inlet_,k_.air,.96f);
        const float ahead = inlet.to_source;
        s_.plenum += filling_*(breath + 2.4f*gate*(2*ahead-s_.plenum)) - s_.plenum*2e-4f;
        inlet.send(now,gate*(s_.plenum-ahead)+(1-gate)*ahead,-.80f*inlet.to_exit);
        bells = inlet.to_exit;
    }
    const float rush = (.006f*speed+.10f*std::abs(bells))*gate*spin*hiss;
    const float open = bells-follow(s_.bell,bells,k_.radiation);
    out.intake = p_.intake*.16f*follow(s_.intake_lp,open+rush,k_.can);

    const float fast = follow(s_.case_fast,force,k_.fast);
    const float low = follow(s_.case_slow,force,k_.slow);
    const float torque = follow(s_.thud,pedal*firing,k_.slow);
    out.block = casting*(1.03f*follow(s_.slap,fast-low,k_.fast) + .072f*torque)
              + .009f*spin*wind*speed + s_.thump;
    if (p_.clatter > 0) {
        for (int m=0; m<2; ++m) {
            auto& r = s_.knock[m];
            const float y = s_.knocking*rattle*knock_[m].gain + knock_[m].a1*r.y1 + knock_[m].a2*r.y2;
            r.y2 = r.y1;
            r.y1 = y;
            out.block += y;
        }
        s_.knocking *= .72f;
    }
    out.induction = induction(c,pedal);
    return out;
}

// Both channels at once, in the two low lanes.
void EngineVoice::output(float left, float right, float* out) noexcept {
    const auto add = [](__m128 a, __m128 b) { return _mm_add_ps(a,b); };
    const auto sub = [](__m128 a, __m128 b) { return _mm_sub_ps(a,b); };
    const auto mul = [](__m128 a, __m128 b) { return _mm_mul_ps(a,b); };
    const auto pick = [](__m128 yes, __m128 a, __m128 b) {
        return _mm_or_ps(_mm_and_ps(yes,a),_mm_andnot_ps(yes,b));
    };
    const __m128 sign = all(-0.f), one = all(1);
    __m128 x = _mm_setr_ps(left,right,0,0);
    x = sub(x,follow(s_.dc,x,all(k_.dc)));
    if (s_.cabin > 0) {
        __m128 inside = x;
        for (int m=0; m<5; ++m) {
            auto& past = s_.modes[m];
            const __m128 y1 = _mm_loadu_ps(past[0]), y2 = _mm_loadu_ps(past[1]);
            const __m128 y = add(add(mul(all(modes_[m].gain),x),mul(all(modes_[m].a1),y1)),
                                 mul(all(modes_[m].a2),y2));
            _mm_storeu_ps(past[1],y1);
            _mm_storeu_ps(past[0],y);
            inside = add(inside,y);
        }
        inside = sub(inside,mul(all(glazing),sub(x,follow(s_.glass,x,all(k_.glass)))));
        x = add(x,mul(all(s_.cabin),sub(mul(all(.72f),inside),x)));
    }
    const __m128 bass = follow(s_.bass,x,all(k_.slow)), mid = follow(s_.mid,x,all(k_.body));
    const __m128 shaped = add(add(mul(all(presence),x),mul(all(.6f),mid)),mul(all(1.1f),bass));
    // Ride the level the way ears and microphones do, then lean on a soft knee.
    __m128 ride = _mm_loadu_ps(s_.rider);
    const __m128 size = _mm_andnot_ps(sign,shaped);
    const __m128 pace = pick(_mm_cmpgt_ps(size,ride),all(480.f),all(9.f));
    ride = add(ride,mul(mul(sub(size,ride),pace),all(second_)));
    _mm_storeu_ps(s_.rider,ride);
    const __m128 held = _mm_div_ps(mul(all(loudness),shaped),add(one,mul(all(riding),ride)));
    x = _mm_div_ps(held,_mm_sqrt_ps(add(one,mul(held,held))));
    constexpr float limit = .8912509f;
    const __m128 knee = all(.65f), rest = all(limit-.65f);
    const __m128 excess = sub(_mm_andnot_ps(sign,x),knee);
    const __m128 bent = add(knee,_mm_div_ps(mul(rest,excess),add(excess,rest)));
    x = pick(_mm_cmple_ps(excess,_mm_setzero_ps()),x,_mm_or_ps(bent,_mm_and_ps(sign,x)));
    keep(out,x);
}

bool EngineVoice::render(std::span<const Control> in, std::span<float> stereo,
                         std::span<Stems> stems) noexcept {
    if (!rate_ || stereo.size() != in.size()*2 || (!stems.empty() && stems.size() != in.size())) {
        std::fill(stereo.begin(), stereo.end(), 0.f);
        std::fill(stems.begin(), stems.end(), Stems{});
        return false;
    }
    const FlushTiny guard;
    for (size_t i = 0; i < in.size(); ++i) {
        Control c = in[i];
        bool ok = c.rpm >= 0 && c.rpm <= max_rpm && finite(c.demand) &&
                  finite(c.tail_offset_m) && finite(c.cabin) && finite(c.room) && finite(c.bang) &&
                  (!c.boost_known || (finite(c.spool) && finite(c.bar)));
        Stems v{};
        float ears[2]{};
        const bool off = !c.running || c.rpm == 0;
        if (ok && !(off && asleep())) {
            c.demand = unit(c.demand);
            c.spool = unit(c.spool);
            v = sample(c);
            follow(s_.cabin,unit(c.cabin),k_.demand);
            if (s_.cabin < 1e-5f) s_.cabin = 0;
            const float echo = ringing*follow(s_.echo,std::clamp(c.room,0.f,2.f),k_.demand);
            // A slightly off-centre listener keeps the uneven bank rhythm
            // audible on mono speakers as well as over headphones.
            const bool pair = bank_size_[1] != 0;
            const float balance = pair ? .16f : 0.f;
            const float mid = v.intake + v.block + v.induction +
                              (1+balance)*v.left_bank + (1-balance)*v.right_bank;
            const unsigned now = s_.now-1; // the sample just made
            float side = width*(side_[0]*v.left_bank + side_[1]*v.right_bank);
            if (p_.ends.spread) {
                // The same gas, a hand's breadth further to one end than the other.
                s_.fork[now&15] = v.left_bank;
                side += width*(v.left_bank - s_.fork[(now-5)&15]);
            }
            auto tap = [&](int n) { return s_.room[(now-taps_[n])&2047]; };
            const float near = .34f*tap(0) - .20f*tap(2);
            const float far = .29f*tap(1) + .16f*tap(3);
            auto wall = [&](int k) { return s_.hall[(now-halls_[k])&4095][k]; };
            const __m128 ring = follow(s_.hall_lp,_mm_setr_ps(wall(0),wall(1),wall(2),wall(3)),all(k_.hall));
            const float* echoes = s_.hall_lp;
            const float total = echoes[0]+echoes[1]+echoes[2]+echoes[3];
            _mm_storeu_ps(s_.hall[now&4095],_mm_add_ps(all(.30f*mid),
                         _mm_mul_ps(all(.50f),_mm_sub_ps(ring,all(.5f*total)))));
            s_.room[now&2047] = mid;
            output((mid+side+echo*(near+echoes[0]-echoes[2]))*p_.trim,
                   (mid-side+echo*(far+echoes[1]-echoes[3]))*p_.trim, ears);
            ok = finite(ears[0]) && finite(ears[1]);
            const bool faint = std::max(std::abs(ears[0]),std::abs(ears[1])) < 1e-7f;
            s_.silence = off && faint ? s_.silence+1 : 0;
        }
        if (!ok) {
            ++counts_.invalid;
            reset();
            v = {};
            ears[0] = ears[1] = 0;
        }
        if (!stems.empty()) stems[i] = v;
        stereo[2*i] = ears[0];
        stereo[2*i+1] = ears[1];
    }
    return true;
}
} // namespace motorsport::audio
