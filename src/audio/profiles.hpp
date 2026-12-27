#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace motorsport::audio {
inline constexpr int max_cylinders = 16, max_rpm = 18000;
inline constexpr unsigned slow_step = 16; // samples between slow updates

enum class Induction { none, turbo, charger };
struct Firing {
    int degrees, cylinder, bank;
    float header_m;
};
// Where the pipes end on a given car, see pipes.hpp. An engine nobody has fitted
// to a car has one end per bank, left and right.
struct Ends {
    bool known = false;
    bool joined = false;               // both banks leave by one pipe
    bool spread = false;               // one bank, with ends on both sides
    std::array<float, 2> pan{-1, 1};   // of each bank's ends, -1 left to 1 right
    std::array<int, 2> tips{1, 1};     // ends that share each bank's gas
};
struct Profile {
    const char* name;
    int cylinders;
    std::array<Firing, max_cylinders> order;
    float idle, redline;     // rpm
    float torque, inertia;   // N·m and kg·m²: how much each firing jolts the crank
    float wave_mps;          // speed of sound in the hot pipes
    std::array<float, 2> collector_m, tail_m;
    float chamber_m, chamber_area; // silencer length, and its area over the pipe's
    float inlet_m;           // air filter to throttle
    float runner_m;          // plenum to inlet valve
    float plenum;            // litres shared by the runners, 0 for a throttle per cylinder
    float silencer;          // 0 straight pipe, 1 as quiet as they come
    float crossover = 0;     // share of each bank's gas that leaves by the other pipe
    float exhaust_opens = 130; // crank degrees after firing
    float overlap = 0;       // 0 mild cam, 1 a cam that can barely idle
    float afterfire = 0;     // 0 none, 1 a pop on every lift
    float clatter = 0;       // diesel knock and mechanical rattle
    float intake = 1;
    Induction induction = Induction::none;
    bool flutter = false;    // no blow-off valve: boost surges back through the turbo
    float trim = .56f;
    Ends ends{};
};

enum class Banks { one, alternate, halves };
// Cylinders in firing order. `alternate` puts odd numbers left and even right,
// `halves` the first half of the numbers left. Evenly spaced unless given
// angles. A manifold's end cylinders sit further from the collector.
constexpr std::array<Firing, max_cylinders> fire(std::initializer_list<int> order, Banks banks,
        float header, float spread, std::initializer_list<int> angles = {}) {
    std::array<Firing, max_cylinders> out{};
    const int n = static_cast<int>(order.size());
    const int row = banks == Banks::one ? n : (n+1)/2;
    for (int i=0; i<n; ++i) {
        const int cylinder = order.begin()[i], at = cylinder-1;
        const int bank = banks == Banks::alternate ? at%2 : banks == Banks::halves ? at/row : 0;
        const int seat = banks == Banks::alternate ? at/2 : at%row;
        const float along = row > 1 ? static_cast<float>(seat)/static_cast<float>(row-1) : .5f;
        const float reach = along > .5f ? 2*along-1 : 1-2*along;
        out[i] = {angles.size() ? angles.begin()[i] : 720*i/n, cylinder, bank,
                  header*(1 + spread*(.65f*reach + .35f*along - .5f))};
    }
    return out;
}

// One entry for each kind of engine in the game's road vehicles. Firing orders
// and layouts are those of the real engines; pipes are estimates tuned by ear
// and measurement. car_engines.hpp says which car has which.
enum EngineId : uint8_t {
    muscle_v8, race_v8, modern_v8, blown_v8, truck_v8, turbo_v8, flat_plane_v8, turbo_flat_plane_v8,
    viper_v10, even_v10, v12, turbo_v12, w16, flat6, turbo_flat6, boxer4, air_cooled4,
    i4, revvy_i4, turbo_i4, turbo_i5, i6, turbo_i6, v6, turbo_v6, diesel_i6, diesel_v8,
    cruiser_twin, sport_twin, superbike_i4, single, turbo_triple,
    engine_count, no_engine = 255
};

inline constexpr std::array<Profile, engine_count> engines{{
    {.name="Muscle V8", .cylinders=8,
     .order=fire({1,8,4,3,6,5,7,2},Banks::alternate,.53f,.42f), .idle=760, .redline=5700,
     .torque=620, .inertia=.36f, .wave_mps=492, .collector_m={1.02f,1.09f}, .tail_m={1.7f,1.63f},
     .chamber_m=.44f, .chamber_area=3.1f, .inlet_m=.31f, .runner_m=.24f, .plenum=3.5f, .silencer=.23f, .exhaust_opens=126,
     .overlap=.71f, .afterfire=.42f, .intake=2.4f, .trim=.84f},
    {.name="Race V8, side pipes", .cylinders=8,
     .order=fire({1,5,4,2,6,3,7,8},Banks::halves,.86f,.24f), .idle=950, .redline=7000,
     .torque=590, .inertia=.24f, .wave_mps=505, .collector_m={.53f,.56f}, .tail_m={.7f,.65f},
     .chamber_m=.29f, .chamber_area=2.2f, .inlet_m=.24f, .runner_m=.29f, .plenum=0, .silencer=.04f, .exhaust_opens=107,
     .overlap=1, .afterfire=.68f, .intake=3, .trim=.69f},
    {.name="Modern V8", .cylinders=8,
     .order=fire({1,5,4,8,6,3,7,2},Banks::halves,.65f,.30f), .idle=700, .redline=7000,
     .torque=560, .inertia=.28f, .wave_mps=498, .collector_m={.88f,.92f}, .tail_m={1.22f,1.29f},
     .chamber_m=.47f, .chamber_area=3.3f, .inlet_m=.38f, .runner_m=.38f, .plenum=7, .silencer=.33f, .crossover=.32f,
     .exhaust_opens=127, .overlap=.08f, .afterfire=.5f, .intake=1.3f, .trim=1.57f},
    {.name="Supercharged V8", .cylinders=8,
     .order=fire({1,8,4,3,6,5,7,2},Banks::alternate,.66f,.36f), .idle=720, .redline=6400,
     .torque=850, .inertia=.33f, .wave_mps=508, .collector_m={.94f,1}, .tail_m={1.41f,1.49f},
     .chamber_m=.38f, .chamber_area=2.9f, .inlet_m=.36f, .runner_m=.16f, .plenum=4, .silencer=.38f, .crossover=.29f,
     .exhaust_opens=113, .overlap=.07f, .afterfire=.55f, .intake=2.3f, .induction=Induction::charger, .trim=.78f},
    {.name="Truck V8", .cylinders=8,
     .order=fire({1,8,4,3,6,5,7,2},Banks::alternate,.45f,.55f), .idle=620, .redline=5200,
     .torque=480, .inertia=.42f, .wave_mps=478, .collector_m={1.6f,1.7f}, .tail_m={2.65f,2.65f},
     .chamber_m=.63f, .chamber_area=4.2f, .inlet_m=.42f, .runner_m=.42f, .plenum=6, .silencer=.66f, .crossover=.49f,
     .exhaust_opens=127, .overlap=.09f, .intake=1, .trim=.65f},
    {.name="Twin-turbo V8", .cylinders=8,
     .order=fire({1,5,4,2,6,3,7,8},Banks::halves,.34f,.25f), .idle=650, .redline=6800,
     .torque=800, .inertia=.31f, .wave_mps=520, .collector_m={.94f,.99f}, .tail_m={1.42f,1.47f},
     .chamber_m=.41f, .chamber_area=3.2f, .inlet_m=.40f, .runner_m=.2f, .plenum=6, .silencer=.21f, .crossover=.3f,
     .exhaust_opens=125, .afterfire=.6f, .intake=.5f, .induction=Induction::turbo, .trim=1.41f},
    {.name="Flat-plane V8", .cylinders=8,
     .order=fire({1,5,3,7,4,8,2,6},Banks::halves,.58f,.12f), .idle=880, .redline=8800,
     .torque=520, .inertia=.15f, .wave_mps=515, .collector_m={.48f,.52f}, .tail_m={.94f,.99f},
     .chamber_m=.27f, .chamber_area=2.5f, .inlet_m=.27f, .runner_m=.26f, .plenum=8, .silencer=.02f, .crossover=.09f,
     .exhaust_opens=123, .overlap=.13f, .afterfire=.35f, .intake=2.9f, .trim=.6f},
    {.name="Twin-turbo flat-plane V8", .cylinders=8,
     .order=fire({1,5,3,7,4,8,2,6},Banks::halves,.48f,.14f), .idle=900, .redline=8000,
     .torque=770, .inertia=.15f, .wave_mps=528, .collector_m={.7f,.74f}, .tail_m={.53f,.58f},
     .chamber_m=.28f, .chamber_area=2.3f, .inlet_m=.27f, .runner_m=.19f, .plenum=6, .silencer=.02f, .crossover=.18f,
     .exhaust_opens=123, .overlap=.21f, .afterfire=.6f, .intake=1.4f, .induction=Induction::turbo, .trim=.52f},
    {.name="Odd-fire V10", .cylinders=10,
     .order=fire({1,10,9,4,3,6,5,8,7,2},Banks::alternate,.66f,.34f,{0,54,144,198,288,342,432,486,576,630}),
     .idle=720, .redline=6200, .torque=760, .inertia=.32f, .wave_mps=500,
     .collector_m={.71f,.76f}, .tail_m={.93f,.88f}, .chamber_m=.4f, .chamber_area=2.6f,
     .inlet_m=.36f, .runner_m=.31f, .plenum=8, .silencer=.4f, .exhaust_opens=122, .overlap=.3f, .afterfire=.45f, .intake=3, .trim=.65f},
    {.name="V10", .cylinders=10,
     .order=fire({1,6,5,10,2,7,3,8,4,9},Banks::halves,.49f,.16f), .idle=900, .redline=8600,
     .torque=580, .inertia=.16f, .wave_mps=518, .collector_m={.82f,.87f}, .tail_m={.51f,.55f},
     .chamber_m=.39f, .chamber_area=2.5f, .inlet_m=.28f, .runner_m=.25f, .plenum=9, .silencer=.23f, .crossover=.1f,
     .exhaust_opens=111, .overlap=.16f, .afterfire=.5f, .intake=3, .trim=1.05f},
    {.name="V12", .cylinders=12,
     .order=fire({1,7,4,10,2,8,6,12,3,9,5,11},Banks::halves,.67f,.18f), .idle=900, .redline=7600,
     .torque=590, .inertia=.23f, .wave_mps=512, .collector_m={.81f,.87f}, .tail_m={.78f,.72f},
     .chamber_m=.3f, .chamber_area=2.5f, .inlet_m=.30f, .runner_m=.33f, .plenum=6, .silencer=.02f, .crossover=.05f,
     .exhaust_opens=125, .overlap=.4f, .afterfire=.4f, .intake=.5f, .trim=1.25f},
    {.name="Twin-turbo V12", .cylinders=12,
     .order=fire({1,12,5,8,3,10,6,7,2,11,4,9},Banks::halves,.36f,.20f), .idle=600, .redline=6000,
     .torque=850, .inertia=.36f, .wave_mps=505, .collector_m={1.22f,1.28f}, .tail_m={1.71f,1.76f},
     .chamber_m=.55f, .chamber_area=4.0f, .inlet_m=.40f, .runner_m=.24f, .plenum=8, .silencer=.51f, .crossover=.28f,
     .exhaust_opens=130, .intake=.7f, .induction=Induction::turbo, .trim=1.06f},
    {.name="Quad-turbo W16", .cylinders=16,
     .order=fire({1,14,9,4,7,12,15,6,13,8,3,16,11,2,5,10},Banks::halves,.31f,.28f), .idle=700, .redline=6800,
     .torque=1550, .inertia=.44f, .wave_mps=522, .collector_m={.89f,.95f}, .tail_m={.93f,.98f},
     .chamber_m=.36f, .chamber_area=2.7f, .inlet_m=.32f, .runner_m=.17f, .plenum=10, .silencer=.02f, .crossover=.37f,
     .exhaust_opens=117, .afterfire=.3f, .intake=1.1f, .induction=Induction::turbo, .trim=.88f},
    {.name="Flat six", .cylinders=6,
     .order=fire({1,6,2,4,3,5},Banks::halves,.59f,.22f), .idle=820, .redline=7800,
     .torque=390, .inertia=.14f, .wave_mps=505, .collector_m={.49f,.55f}, .tail_m={.63f,.58f},
     .chamber_m=.29f, .chamber_area=2.8f, .inlet_m=.29f, .runner_m=.34f, .plenum=6, .silencer=.15f, .crossover=.27f,
     .exhaust_opens=122, .overlap=.4f, .afterfire=.25f, .clatter=.06f, .intake=2.7f, .trim=.51f},
    {.name="Turbo flat six", .cylinders=6,
     .order=fire({1,6,2,4,3,5},Banks::halves,.44f,.26f), .idle=800, .redline=7100,
     .torque=620, .inertia=.17f, .wave_mps=514, .collector_m={.63f,.68f}, .tail_m={.48f,.53f},
     .chamber_m=.34f, .chamber_area=2.9f, .inlet_m=.31f, .runner_m=.29f, .plenum=5, .silencer=.1f, .crossover=.3f,
     .exhaust_opens=123, .afterfire=.55f, .clatter=.03f, .intake=1.8f, .induction=Induction::turbo, .flutter=true, .trim=.52f},
    // Unequal manifold: one side's gas travels half a metre further, which
    // turns an even-firing engine into the boxer's off-beat rumble.
    {.name="Turbo boxer four", .cylinders=4,
     .order={{{0,1,0,.44f}, {180,3,0,.51f}, {360,2,0,.98f}, {540,4,0,1.08f}}}, .idle=780, .redline=7200,
     .torque=370, .inertia=.15f, .wave_mps=498, .collector_m={.87f,.87f}, .tail_m={1.57f,1.57f},
     .chamber_m=.51f, .chamber_area=2.9f, .inlet_m=.36f, .runner_m=.33f, .plenum=3.5f, .silencer=.49f, .exhaust_opens=128,
     .overlap=.3f, .afterfire=.6f, .clatter=.04f, .intake=.5f, .induction=Induction::turbo, .flutter=true, .trim=.41f},
    {.name="Air-cooled flat four", .cylinders=4,
     .order=fire({1,4,3,2},Banks::one,.52f,.45f), .idle=880, .redline=5200,
     .torque=170, .inertia=.11f, .wave_mps=486, .collector_m={.31f,.31f}, .tail_m={.61f,.61f},
     .chamber_m=.39f, .chamber_area=2.6f, .inlet_m=.30f, .runner_m=.36f, .plenum=.8f, .silencer=.55f, .exhaust_opens=127,
     .overlap=.65f, .afterfire=.4f, .clatter=.05f, .intake=1, .trim=.32f},
    {.name="Inline four", .cylinders=4,
     .order=fire({1,3,4,2},Banks::one,.42f,.25f), .idle=780, .redline=6300,
     .torque=200, .inertia=.13f, .wave_mps=492, .collector_m={1.21f,1.21f}, .tail_m={2.24f,2.24f},
     .chamber_m=.57f, .chamber_area=3.8f, .inlet_m=.40f, .runner_m=.42f, .plenum=3, .silencer=.48f, .exhaust_opens=138, .intake=3, .trim=.56f},
    {.name="High-revving inline four", .cylinders=4,
     .order=fire({1,3,4,2},Banks::one,.61f,.14f), .idle=900, .redline=8200,
     .torque=185, .inertia=.085f, .wave_mps=512, .collector_m={1.08f,1.08f}, .tail_m={.68f,.68f},
     .chamber_m=.39f, .chamber_area=2.7f, .inlet_m=.23f, .runner_m=.25f, .plenum=0, .silencer=.25f, .exhaust_opens=117,
     .overlap=.49f, .afterfire=.42f, .intake=1.5f, .trim=.77f},
    {.name="Turbo inline four", .cylinders=4,
     .order=fire({1,3,4,2},Banks::one,.31f,.22f), .idle=800, .redline=7100,
     .torque=390, .inertia=.13f, .wave_mps=516, .collector_m={.43f,.43f}, .tail_m={1.54f,1.54f},
     .chamber_m=.4f, .chamber_area=2.8f, .inlet_m=.34f, .runner_m=.27f, .plenum=3.5f, .silencer=.07f, .exhaust_opens=124,
     .overlap=0, .afterfire=.8f, .intake=.6f, .induction=Induction::turbo, .trim=.66f},
    {.name="Turbo inline five", .cylinders=5,
     .order=fire({1,2,4,5,3},Banks::one,.45f,.30f), .idle=780, .redline=7100,
     .torque=480, .inertia=.16f, .wave_mps=514, .collector_m={.77f,.77f}, .tail_m={1.17f,1.17f},
     .chamber_m=.4f, .chamber_area=2.8f, .inlet_m=.34f, .runner_m=.29f, .plenum=4, .silencer=.25f, .exhaust_opens=115,
     .overlap=0, .afterfire=.7f, .intake=.5f, .induction=Induction::turbo, .flutter=true, .trim=.6f},
    {.name="Inline six", .cylinders=6,
     .order=fire({1,5,3,6,2,4},Banks::one,.45f,.18f), .idle=720, .redline=7200,
     .torque=340, .inertia=.20f, .wave_mps=505, .collector_m={.78f,.78f}, .tail_m={1.73f,1.73f},
     .chamber_m=.41f, .chamber_area=3.0f, .inlet_m=.33f, .runner_m=.38f, .plenum=5, .silencer=.14f, .exhaust_opens=123,
     .overlap=.07f, .afterfire=.2f, .intake=2.4f, .trim=1.41f},
    {.name="Turbo inline six", .cylinders=6,
     .order=fire({1,5,3,6,2,4},Banks::one,.51f,.26f), .idle=740, .redline=7200,
     .torque=540, .inertia=.21f, .wave_mps=512, .collector_m={.67f,.67f}, .tail_m={1.74f,1.74f},
     .chamber_m=.45f, .chamber_area=2.8f, .inlet_m=.36f, .runner_m=.31f, .plenum=5, .silencer=.38f, .exhaust_opens=114,
     .overlap=.28f, .afterfire=.6f, .intake=.5f, .induction=Induction::turbo, .flutter=true, .trim=1.27f},
    {.name="V6", .cylinders=6,
     .order=fire({1,2,3,4,5,6},Banks::alternate,.35f,.34f), .idle=700, .redline=6700,
     .torque=350, .inertia=.18f, .wave_mps=498, .collector_m={1,1.15f}, .tail_m={1.53f,1.53f},
     .chamber_m=.43f, .chamber_area=3.4f, .inlet_m=.37f, .runner_m=.4f, .plenum=5, .silencer=.55f, .crossover=.49f,
     .exhaust_opens=131, .overlap=.16f, .afterfire=.12f, .intake=2.9f, .trim=.55f},
    {.name="Twin-turbo V6", .cylinders=6,
     .order=fire({1,4,2,5,3,6},Banks::halves,.28f,.26f), .idle=680, .redline=6800,
     .torque=590, .inertia=.20f, .wave_mps=514, .collector_m={.71f,.77f}, .tail_m={1.6f,1.67f},
     .chamber_m=.49f, .chamber_area=3.2f, .inlet_m=.36f, .runner_m=.25f, .plenum=5, .silencer=.38f, .crossover=.34f,
     .exhaust_opens=122, .afterfire=.4f, .intake=2.7f, .induction=Induction::turbo, .trim=.46f},
    {.name="Diesel inline six", .cylinders=6,
     .order=fire({1,5,3,6,2,4},Banks::one,.35f,.40f), .idle=620, .redline=2500,
     .torque=1900, .inertia=3.4f, .wave_mps=455, .collector_m={.95f,.95f}, .tail_m={2.8f,2.8f},
     .chamber_m=.59f, .chamber_area=3.6f, .inlet_m=.55f, .runner_m=.16f, .plenum=9, .silencer=.43f, .exhaust_opens=125,
     .clatter=.18f, .intake=1, .induction=Induction::turbo, .trim=.88f},
    {.name="Diesel V8", .cylinders=8,
     .order=fire({1,3,7,2,6,5,4,8},Banks::alternate,.38f,.40f), .idle=640, .redline=3500,
     .torque=1150, .inertia=1.0f, .wave_mps=470, .collector_m={.95f,1.04f}, .tail_m={2.2f,2.2f},
     .chamber_m=.58f, .chamber_area=3.4f, .inlet_m=.45f, .runner_m=.18f, .plenum=8, .silencer=.13f, .crossover=.45f,
     .exhaust_opens=127, .clatter=.18f, .intake=.5f, .induction=Induction::turbo, .trim=1.35f},
    {.name="V-twin cruiser", .cylinders=2,
     .order=fire({1,2},Banks::halves,.59f,0,{0,315}), .idle=880, .redline=5400,
     .torque=140, .inertia=.085f, .wave_mps=482, .collector_m={.36f,.42f}, .tail_m={.43f,.49f},
     .chamber_m=.32f, .chamber_area=2.4f, .inlet_m=.22f, .runner_m=.17f, .plenum=.7f, .silencer=.15f, .crossover=.1f, .exhaust_opens=125,
     .overlap=.7f, .afterfire=.4f, .clatter=.09f, .intake=3, .trim=.29f},
    {.name="Sport twin", .cylinders=2,
     .order=fire({1,2},Banks::one,.58f,.20f,{0,270}), .idle=1200, .redline=9400,
     .torque=95, .inertia=.032f, .wave_mps=508, .collector_m={.41f,.41f}, .tail_m={.44f,.44f},
     .chamber_m=.28f, .chamber_area=2.6f, .inlet_m=.20f, .runner_m=.21f, .plenum=0, .silencer=.49f, .exhaust_opens=117,
     .overlap=.24f, .afterfire=.45f, .clatter=.08f, .intake=3, .trim=.35f},
    {.name="Superbike four", .cylinders=4,
     .order=fire({1,2,4,3},Banks::one,.51f,.10f), .idle=1250, .redline=13500,
     .torque=112, .inertia=.028f, .wave_mps=525, .collector_m={.49f,.49f}, .tail_m={.46f,.46f},
     .chamber_m=.27f, .chamber_area=2.5f, .inlet_m=.18f, .runner_m=.17f, .plenum=0, .silencer=.43f, .exhaust_opens=119,
     .overlap=.42f, .afterfire=.35f, .intake=2.1f, .trim=.78f},
    {.name="Single", .cylinders=1,
     .order=fire({1},Banks::one,.64f,0), .idle=1500, .redline=9000,
     .torque=42, .inertia=.022f, .wave_mps=500, .collector_m={.22f,.22f}, .tail_m={.46f,.46f},
     .chamber_m=.32f, .chamber_area=2.6f, .inlet_m=.19f, .runner_m=.2f, .plenum=0, .silencer=.4f, .exhaust_opens=116,
     .overlap=.33f, .afterfire=.4f, .clatter=.06f, .intake=1.4f, .trim=.63f},
    {.name="Turbo triple", .cylinders=3,
     .order=fire({1,2,3},Banks::one,.34f,.20f), .idle=1150, .redline=8800,
     .torque=170, .inertia=.05f, .wave_mps=515, .collector_m={.44f,.44f}, .tail_m={.62f,.62f},
     .chamber_m=.31f, .chamber_area=2.7f, .inlet_m=.24f, .runner_m=.18f, .plenum=2.5f, .silencer=.51f, .exhaust_opens=120,
     .afterfire=.5f, .intake=.5f, .induction=Induction::turbo, .trim=1.22f},
}};
bool valid(const Profile&, int sample_rate) noexcept;
} // namespace motorsport::audio
