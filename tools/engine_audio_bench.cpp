#include "engine_audio_input.hpp"
#include "engine_audio_audition.hpp"
#include "audio/car_engines.hpp"
#include "audio/game_voice.hpp"
#include <memory>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>

namespace fs = std::filesystem;
using namespace motorsport::audio;
using namespace motorsport::audio::bench;

namespace {
struct Options {
    unsigned engine = muscle_v8;
    bool straight{};
    float cabin{};
    Profile profile;
    std::string scenario = "reference";
    int rate = 48000;
    uint32_t seed = 42;
    fs::path out, trace;
    bool stems{}, match{};
};

// An engine by its number in the --list output, or by the car that has it.
unsigned pick(const std::string& text) {
    unsigned id{};
    if (number(text,id) && id < engine_count) return id;
    for (const auto& c : car_engines)
        if (text == c.car && c.engine != no_engine) return c.engine;
    throw std::runtime_error("no engine or car called " + text + "; see --list");
}

Options options(int argc, char** argv) {
    Options o;
    bool explicit_scenario = false;
    for (int i=1; i<argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--stems") { o.stems = true; continue; }
        if (flag == "--match") { o.match = true; continue; }
        if (flag == "--straight") { o.straight = true; continue; }
        if (++i == argc) throw std::runtime_error("missing value for " + flag);
        const std::string value = argv[i];
        if (flag == "--engine") o.engine = pick(value);
        else if (flag == "--cabin" && number(value,o.cabin)) continue;
        else if (flag == "--scenario") { o.scenario = value; explicit_scenario = true; }
        else if (flag == "--trace") o.trace = value;
        else if (flag == "--out") o.out = value;
        else if (flag == "--rate" && number(value,o.rate)) continue;
        else if (flag == "--seed" && number(value,o.seed)) continue;
        else throw std::runtime_error("invalid argument " + flag);
    }
    o.profile = Audition::profile(o.engine,o.straight);
    if (!o.trace.empty() && explicit_scenario) throw std::runtime_error("choose scenario or trace");
    if (o.scenario != "reference" && o.scenario != "steady")
        throw std::runtime_error("choose reference or steady");
    if (!o.trace.empty()) o.scenario = "trace";
    if (o.out.empty()) throw std::runtime_error("specify --out DIRECTORY");
    if (!valid(o.profile,o.rate)) throw std::runtime_error("choose rate 44100 or 48000");
    return o;
}

// Bounded, streaming 16-bit RIFF writer. Windows x64 is little endian.
class Wave {
    std::ofstream file;
    uint32_t bytes{};
    template<class T> void put(T v) { file.write(reinterpret_cast<const char*>(&v),sizeof v); }
public:
    void open(const fs::path& path, int rate, uint16_t channels) {
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open(path,std::ios::binary);
        file.write("RIFF",4);
        put(0u);
        file.write("WAVEfmt ",8);
        put(16u);
        put<uint16_t>(1);
        put(channels);
        put(rate);
        put(rate*channels*2);
        put<uint16_t>(channels*2);
        put<uint16_t>(16);
        file.write("data",4);
        put(0u);
    }
    void add(float sample) {
        if (bytes >= 0xffffffdau || !(std::abs(sample) <= 1))
            throw std::runtime_error("WAV length exceeded or sample out of range");
        put(static_cast<int16_t>(std::lround(sample*32767)));
        bytes += 2;
    }
    void close() {
        file.seekp(4);
        put(bytes+36);
        file.seekp(40);
        put(bytes);
        file.close();
    }
};

struct Output {
    Wave mix, layers[4];
    bool stems{};
    explicit Output(const Options& o) : stems(o.stems) {
        fs::create_directories(o.out);
        mix.open(o.out/"mix.wav",o.rate,2);
        if (stems) {
            layers[0].open(o.out/"exhaust.wav",o.rate,2);
            layers[1].open(o.out/"intake.wav",o.rate,1);
            layers[2].open(o.out/"block.wav",o.rate,1);
            layers[3].open(o.out/"induction.wav",o.rate,1);
        }
    }
    void write(float l, float r, float fade, Stems v) {
        mix.add(l);
        mix.add(r);
        if (!stems) return;
        // Fixed headroom on isolated, unprocessed stems. Preserve bank balance.
        const float k = .25f*fade;
        layers[0].add(k*v.left_bank);
        layers[0].add(k*v.right_bank);
        layers[1].add(k*v.intake);
        layers[2].add(k*v.block);
        layers[3].add(k*v.induction);
    }
    void close() {
        mix.close();
        if (stems) for (auto& layer : layers) layer.close();
    }
};

struct Stats {
    uint64_t frames{};
    double square{}, sum{}, peak{}, render_ms{};
    Counters counts{};
    std::vector<double> periods;
    void add(double sample) {
        if (!std::isfinite(sample)) throw std::runtime_error("invalid audio");
        peak = std::max(peak,std::abs(sample));
        square += sample*sample;
        sum += sample;
    }
    double rms() const { return std::sqrt(square/(2.*static_cast<double>(frames))); }
};
constexpr size_t block = 480;
Stats render(const Options& o, const Timeline& t, Output* output, float gain) {
    auto owned = std::make_unique<EngineVoice>();
    EngineVoice& voice = *owned;
    if (!voice.prepare(o.profile,o.rate,o.seed)) throw std::runtime_error("invalid voice");
    Stats s;
    Control controls[block];
    Stems stems[block];
    float mix[2*block];
    for (size_t j=0; j<std::max<size_t>(1,t.spans.size()); ++j) {
        voice.reset();
        const Segment* span = t.spans.empty() ? nullptr : &t.spans[j];
        const uint64_t frames = span ? ((span->back().ms-span->front().ms)*o.rate+500)/1000 :
                                o.scenario == "steady" ? o.rate : o.rate*134/10;
        size_t pos = 0;
        for (uint64_t first=0; first<frames; first+=block) {
            const size_t n = std::min<uint64_t>(block,frames-first);
            for (size_t i=0; i<n; ++i) {
                const double sec = static_cast<double>(first+i)/o.rate;
                controls[i] = span ? interpolate(*span,pos,sec*1000.) :
                              o.scenario == "steady" ? Control{Audition::held_rpm(o.profile),.55f,true}
                                                     : reference(sec);
                // The built-in drive is written for a 5,200 rpm engine.
                if (!span && o.scenario != "steady") controls[i].rpm *= o.profile.redline/5700.f;
                controls[i].cabin = o.cabin;
            }
            using Clock = std::chrono::steady_clock;
            const auto start = Clock::now();
            if (!voice.render({controls,n},{mix,n*2},{stems,n})) throw std::runtime_error("render failed");
            const double ms = std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            s.render_ms += ms;
            if (n == block) s.periods.push_back(ms);
            for (size_t i=0; i<n; ++i) {
                const uint64_t k = first+i;
                const float f = std::min(1.f,static_cast<float>(std::min(k,frames-1-k))/(.015f*static_cast<float>(o.rate)));
                const float fade = f*f*(3-2*f);
                const float l = gain*fade*mix[2*i], r = gain*fade*mix[2*i+1];
                s.add(l);
                s.add(r);
                if (output) output->write(l,r,fade,stems[i]);
            }
            s.frames += n;
        }
    }
    s.counts = voice.counters();
    std::sort(s.periods.begin(),s.periods.end());
    return s;
}

void report(const Options& o, const Timeline& t, const Stats& s, float gain) {
    std::ofstream file;
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.open(o.out/"metrics.json");
    const auto& c = s.counts;
    const auto& times = s.periods;
    file << std::setprecision(10)
         << "{\n  \"scenario\": \"" << o.scenario << "\", \"engine\": \"" << o.profile.name
         << "\", \"straight_pipe\": " << (o.straight ? "true" : "false")
         << ",\n  \"input_fnv1a64\": \"" << std::hex << t.digest << std::dec << "\", \"seed\": " << o.seed
         << ",\n  \"rate\": " << o.rate << ", \"frames\": " << s.frames
         << ", \"events\": " << c.firings << ", \"banks\": [" << c.banks[0] << ", " << c.banks[1]
         << "], \"bangs\": " << c.bangs << ", \"misfires\": " << c.misfires
         << ", \"releases\": " << c.releases << ", \"invalid_resets\": " << c.invalid
         << ",\n  \"rows\": " << t.rows << ", \"invalid_rows\": " << t.invalid
         << ", \"segments\": " << std::max<size_t>(1,t.spans.size()) << ", \"ramps\": " << t.ramps
         << ", \"gaps\": " << t.gaps << ", \"switches\": " << t.switches
         << ", \"reversals\": " << t.reversals << ", \"above_redline\": " << t.over_limit
         << ",\n  \"gain\": " << gain << ", \"peak\": " << s.peak << ", \"rms\": " << s.rms()
         << ", \"dc\": " << s.sum/(2.*static_cast<double>(s.frames))
         << ",\n  \"render_ms\": " << s.render_ms << ", \"block_frames\": " << block
         << ", \"p99_ms\": " << (times.empty() ? 0 : times[(times.size()-1)*99/100])
         << ", \"worst_ms\": " << (times.empty() ? 0 : times.back()) << "\n}\n";
    file.close();
}
// Capture the same keyboard response and gain as the live window without
// opening the sound device. A pull to the limiter, lift, then a short blip.
int capture(const char* which,const fs::path& out,unsigned switches) {
    auto player = std::make_unique<Audition>();
    player->selection = pick(which);
    player->buttons = switches;
    if (!player->start(48000)) return 1;
    fs::create_directories(out);
    Wave wave;
    wave.open(out/"player.wav",48000,2);
    float buffer[960];
    for (int tick=0; tick<800; ++tick) {
        const bool held = (tick>=200 && tick<360) || (tick>=550 && tick<585);
        player->buttons = tick>=795 ? 0u : switches | Audition::focus | (held ? Audition::gas : 0u);
        player->fill(buffer);
        for (auto sample : buffer) wave.add(sample);
        if (tick%40 == 39) std::cout << player->rpm.load() << ' ';
    }
    wave.close();
    std::cout << '\n';
    return 0;
}
double feed_now = 0;
double feed_clock() noexcept { return feed_now; }
// Play a feed recorded in the game exactly as the plugin would have, block by
// block on the game's own clock.
int replay(const fs::path& from, const fs::path& out) {
    std::ifstream in(from);
    if (!in) throw std::runtime_error("cannot open feed");
    struct Row { char kind; double at; Target target; EngineTick tick; Flame flame; Outlet end{}, engine{}; bool engine_known{}; };
    std::vector<Row> rows;
    std::string line;
    std::getline(in,line);
    while (std::getline(in,line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto f = fields(line);
        double v[9]{};
        if (f.size() != 10 || f[0].size() != 1) continue;
        const char kind = f[0][0];
        for (int i=1; i<10; ++i) // the model of a C row is hexadecimal
            if (!f[i].empty() && !(kind == 'C' && i == 4) && !number(f[i],v[i-1]))
                throw std::runtime_error("bad row: " + line);
        Row row{kind,v[0],{},{},{}};
        const auto car = static_cast<uint32_t>(v[1]);
        const auto part = [&](int i) { return static_cast<float>(v[i]); };
        if (kind == 'C') row.target = {car,static_cast<EngineId>(v[2]),part(4),part(5),static_cast<Kit>(static_cast<int>(v[6]))};
        else if (kind == 'P') row.end = {part(3),part(4),part(5)}, row.engine = {0,part(6),part(7)}, row.engine_known = !f[7].empty();
        else if (kind == 'S') row.tick = {v[0],car,part(2),part(3),part(4),part(5),part(6),v[7] != 0,v[8] != 0};
        else if (kind == 'F') row.flame = {v[0],car,static_cast<uint32_t>(v[2]),f[4].empty() ? -1.f : part(3)};
        rows.push_back(row);
    }
    if (rows.empty()) throw std::runtime_error("empty feed");
    std::stable_sort(rows.begin(),rows.end(),[](const Row& a,const Row& b) { return a.at < b.at; });
    auto feed = std::make_unique<Feed>();
    feed_now = rows.front().at;
    GameVoice voice(*feed,&feed_clock);
    voice.start(48000);
    fs::create_directories(out);
    Wave wave;
    wave.open(out/"mix.wav",48000,2);
    float buffer[960];
    size_t next = 0;
    Target target;
    double quiet = 0;
    while (next < rows.size()) {
        feed_now += .01;
        for (; next < rows.size() && rows[next].at <= feed_now; ++next) {
            const auto& row = rows[next];
            if (row.kind == 'C') feed->target.put(target = row.target);
            else if (row.kind == 'P' && target.pipes.count < max_outlets) {
                target.pipes.at[target.pipes.count++] = row.end;
                target.pipes.engine = row.engine;
                target.pipes.engine_known = row.engine_known;
                feed->target.put(target);
            }
            else if (row.kind == 'S') feed->ticks.push(row.tick);
            else if (row.kind == 'F') feed->flames.push(row.flame);
        }
        voice.fill(buffer);
        // Leave out long silences: a pause, or nobody driving.
        quiet = voice.stats().gain > 0 ? 0 : quiet+.01;
        if (quiet < 1) for (float x : buffer) wave.add(x);
    }
    wave.close();
    const auto& s = voice.stats();
    std::cout << out << "  " << s.ticks << " steps, " << s.cars << " cars, " << s.flames << " flames, " << s.bangs
              << " bangs, " << s.gaps << " gaps, longest step " << s.longest_step_ms << " ms, peak " << s.peak << '\n';
    return s.invalid ? 1 : 0;
}
} // namespace

int main(int argc, char** argv) try {
    const std::string first = argc > 1 ? argv[1] : "";
    if (first == "--list") {
        for (unsigned id=0; id<engine_count; ++id) {
            std::cout << id << "  " << engines[id].name << ':';
            for (const auto& c : car_engines)
                if (c.engine == id) std::cout << ' ' << (*c.car ? c.car : "(unnamed)");
            std::cout << '\n';
        }
        return 0;
    }
    if (first == "--feed") {
        if (argc != 4) throw std::runtime_error("--feed CSV DIRECTORY");
        return replay(argv[2],argv[3]);
    }
    if (first == "--player" || first == "--drive") {
        if (argc != 4) throw std::runtime_error(first + " ENGINE_OR_CAR DIRECTORY");
        return capture(argv[2],argv[3],first == "--drive" ? Audition::in_gear : 0u);
    }
    Options o = options(argc,argv);
    Timeline t;
    if (o.trace.empty()) {
        t.hash(o.scenario + "-v1");
        if (o.scenario == "reference") t.ramps = 8;
    } else {
        std::ifstream input(o.trace);
        if (!input) throw std::runtime_error("cannot open trace");
        t = parse(input);
    }
    float gain = 1;
    if (o.match) {
        const auto dry = render(o,t,nullptr,1);
        if (dry.rms() > 0) gain = static_cast<float>(std::min(.055/dry.rms(),.89/dry.peak));
    }
    Output output(o);
    auto s = render(o,t,&output,gain);
    output.close();
    report(o,t,s,gain);
    std::cout << o.out << "  " << s.frames << " frames, " << s.counts.firings
              << " firings, peak " << s.peak << ", RMS " << s.rms() << '\n';
    return s.counts.invalid ? 1 : 0;
} catch (const std::exception& e) {
    std::cerr << "Audio bench: " << e.what() << '\n';
    return 1;
}
