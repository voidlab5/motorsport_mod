#include "build_gate.hpp"
#include "telemetry.hpp"
#include "experimental_tuning.hpp"
#include "menu_overlay.hpp"
#include "diagnostic_io.hpp"
#include "manual_transmission.hpp"
#include "diff_probe_hook.hpp"
#include "differential_hook.hpp"
#include "tyre_hook.hpp"
#include "brake_hook.hpp"
#include "suspension_hook.hpp"
#include "aids_hook.hpp"
#include "figures_reader.hpp"
#include "gt_auto_control.hpp"
#include "garage.hpp"
#include "engine_hook.hpp"
#include "drivetrain_hook.hpp"
#include "weight_control.hpp"
#include "aero_hook.hpp"
#include "centre_control.hpp"
#include "engine_audio.hpp"
#include "parts_probe.hpp"
#include "car_list.hpp"
#include "nitrous_probe.hpp"
#include "standouts.hpp"
#include "native_parts.hpp"
#include "native_pairs.hpp"
#include "shop_ui.hpp"
#include "hud_paint.hpp"
#include "perf_timer.hpp"
#include "drive_camera.hpp"
#include "wheel_device.hpp"
#include "wheel_steering.hpp"
#include "wheel_telemetry_udp.hpp"
#include "wheel_snapshot.hpp"
#include <vise_natives.hpp>
#include "pad_drive.hpp"
#include <charconv>
#include <sstream>
#include <windows.h>
#include "wheel_keys.hpp"
#include "drivetrain_events.hpp"
#include <chrono>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <future>
#include <iomanip>
#include <locale>
#include <mutex>

namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;
// What the dashboard finds once for the car the player sits in.
struct HudCar {
    vise::NativeHandle vehicle{};
    uint64_t key{},model{};
    std::optional<motorsport::ManualTarget> target;
    uintptr_t tank{};
    bool nitrous{};
    std::array<bool,4> burst{};
    std::chrono::steady_clock::time_point found{};
};
struct State {
    // The dashboard (hud_plugin.inc), and the drawing kit it shares with the
    // shop, which is declared first so as to outlive the shop's pages.
    motorsport::ui::Stage stage;
    motorsport::hud::Dash hud;
    motorsport::perf::Timer perf_timer;
    motorsport::TrafficOff perf_traffic;
    bool perf_clear_traffic{};
    uint32_t perf_rows{};
    HudCar hud_car;
    bool hud_on{},hud_shown{},hud_loaded{},hud_away{};
    // The shop asked for the manual gearbox on or off.
    bool manual_asked{};
    // The controller (pad_plugin.inc): what it asks for this tick, and the
    // gearbox command not yet taken.
    motorsport::pad::Reader pad_reader;
    motorsport::pad::Commands pad;
    unsigned pad_keys{};
    unsigned contact_frames{};
    bool contact_recording{};
    std::optional<bool> water_natives;
    uint64_t contact_tick{},contact_report{};
    motorsport::contact::Feed<vise::NativeHandle> contacts;
    bool pad_on{};
    // The wheel (wheel_plugin.inc): the device, who it belongs to now, and what
    // it asked of the car last.
    motorsport::wheel::WheelPhysics wheel_physics;
    motorsport::wheel::WheelSteering wheel_steering;
    motorsport::telemetry_udp::Sender telemetry_udp;
    uint16_t telemetry_udp_port{};
    std::optional<motorsport::wheel::Device> wheel;
    motorsport::wheel::Pilot wheel_pilot;
    motorsport::wheel::Controls wheel_controls;
    motorsport::wheel::UiController wheel_ui_ctrl;
    motorsport::wheel::UiCommands wheel_ui;
    motorsport::wheel::KeyBridge wheel_keys;
    std::bitset<128> wheel_prev_buttons;
    int wheel_last_btn{},wheel_pending_paddle{};
    uint64_t wheel_pending_paddle_at{};
    bool wheel_open_shop{},wheel_paused{},wheel_reversing{},wheel_kbm{};
    size_t wheel_pad_actions{};
    motorsport::drivetrain::ExhaustPopController exhaust_pops;
    HudCar wheel_car;
    uint64_t wheel_model{};
    bool wheel_wheeled{},wheel_is_bike{};
    int wheel_lever{100},wheel_gear{-1};
    uint32_t wheel_shifts{},wheel_test_ticks{},wheel_test_turned{};
    float wheel_test_angle{},wheel_road_deg{};
    std::chrono::steady_clock::time_point wheel_reported{};
    int hud_key{'N'};
    float hud_width{1920.f},hud_scale{1.f},hud_heading{};
    vise::NativeHandle hud_heading_car{};
    uint64_t hud_cuts{},hud_brakings{},hud_max_us{},hud_sum_us{},hud_worst_us{},hud_draws{};
    std::chrono::steady_clock::time_point hud_ticked{},hud_checked{},hud_measured{},hud_saved{},hud_reported{};
    vise::Host host{};
    vise_handle_t tick{};
    bool registered{};
    bool map_validated{};
    Clock::time_point start{}, last_sample{}, last_probe{}, last_demand{}, last_profile{};
    std::filesystem::path csv, profile;
    uint64_t idle_ticks{}, demand_ticks{}, slow_ticks{}, resolver_max_us{}, tuning_max_us{}, manual_max_us{}, manual_ticks{}, demand_max_us{};
    motorsport::Telemetry telemetry{};
    bool tuning_previous{};
    bool stopping{};
    bool telemetry_failed{};
    std::optional<motorsport::ExperimentalTuning> experimental;
    std::optional<motorsport::HandlingMenu> menu;
    std::optional<motorsport::ManualTransmission> manual;
    std::optional<motorsport::DiffProbe> probe;
    std::optional<motorsport::EngineHook> engine;
    // The flywheel, clutch, shaft and rev range, and the reference's figures for the
    // first three (ref-drivetrain.txt).
    std::optional<motorsport::DrivetrainHook> drivetrain;
    motorsport::DrivetrainTable drivetrain_figures;
    // The reference's weight parts and ballast, and their figures (ref-weight.txt).
    std::optional<motorsport::WeightControl> weight;
    motorsport::WeightTable weight_figures;
    // The reference's two smaller suspension kits (ref-suspension.txt).
    motorsport::SuspensionKitTable suspension_figures;
    motorsport::WeightMenu weight_menu{};
    // The reference's downforce.
    std::optional<motorsport::Aero> aero;
    motorsport::AeroMenu aero_menu{};
    // The reference's centre differential on four wheel drive cars.
    std::optional<motorsport::CentreControl> centre;
    motorsport::CentreMenu centre_menu{};
    // The reference's traction control and stability management.
    std::optional<motorsport::DrivingAids> aids;
    bool test_engine_start{};
    // The car's figures on the garage's pages, and what they are worked out from.
    std::optional<motorsport::CarFacts> facts;
    uint64_t facts_model{};
    Clock::time_point facts_read{},figures_reported{};
    motorsport::FiguresPanel figures;
    motorsport::AidMenu aid_menu{};
    std::optional<motorsport::EngineAudio> audio;
    motorsport::EngineMenu engine_menu{};
    // The nitrous recorder: rows not yet written, and how many there have been.
    std::string nitrous_rows;
    uint32_t nitrous_count{};
    uint64_t nitrous_written{};
    // Every car and kit, listed once while the parts probe is on.
    motorsport::cars::CarList car_list;
    // The parts probe: the catalog once, then a car's parts when they change.
    bool parts_catalog{};
    motorsport::parts::CarParts parts_seen{};
    uint64_t parts_model{};
    std::string parts_figures;
    // The last fit or remove request taken, so each is done once.
    uint32_t parts_serial{};
    // The title's parts that go with ours: what the mod did on each car
    // (native-parts-v2.txt), when it last called the title, and what it said.
    motorsport::parts::PairBook pairs;
    bool pairs_ok{true};
    uint64_t pair_called{};
    std::string pair_status;
    // The parts of a kit in the slots a part is fitted to.
    uint32_t offers_kit{};
    std::vector<motorsport::parts::Item> offers;
    // Standouts: the car last looked at and its key in the garage, and each
    // catalog item's slot, read when first needed.
    vise::NativeHandle keyed_vehicle{};
    uint64_t keyed_model{},car_key{};
    // The car last driven, for the additive spent on leaving it.
    vise::NativeHandle driven_vehicle{};
    uint64_t driven_key{};
    std::map<uint32_t,uint32_t> item_slot;
    // The car last looked at: another one has its figures built afresh.
    vise::NativeHandle pair_vehicle{};
    // Whether the part moved to have the figures built again has moved once.
    bool rebuild_turned{};
    // The car and pairs whose figures should be built without the title's
    // effects, and those a build has been seen for.
    std::pair<uintptr_t,uint32_t> wanted_build{},built{};
    uint64_t wanted_seen{},wanted_at{};
    bool refreshed{};
    // The reference's part figures (ref-parts.txt); without them there are no engine parts.
    motorsport::PartTable part_figures;
    std::optional<motorsport::Differential> diff;
    motorsport::DiffMenu diffs{};
    std::optional<motorsport::Tyres> tyres;
    motorsport::TyreMenu tyre_menu{};
    std::optional<motorsport::Brakes> brakes;
    motorsport::BrakeMenu brake_menu{};
    std::optional<motorsport::Suspension> suspension;
    motorsport::SuspensionMenu suspension_menu{};
    std::filesystem::path menu_marker;
    // The gearbox settings page shares the overlay with the handling panel.
    motorsport::GearMenu gears{};
    bool overlay{};
    // What each car has and how it is set (garage.hpp), and its pages. The
    // five settings pages above are reached from them.
    motorsport::GarageBook garage;
    bool garage_ok{true};
    motorsport::GarageMenu garage_menu{};
    motorsport::GarageView garage_view{};
    uint64_t garage_file_version{},garage_reported{};
    std::filesystem::path dir;
    std::string token,garage_unread;
    // Money and GT Auto (docs/REFERENCE_SHOP.md): the reference's prices and each car's value
    // from their files, the player's money, and what the pages show of it.
    std::shared_ptr<const motorsport::money::Prices> prices;
    motorsport::money::CarValues car_values;
    motorsport::gtauto::Cash cash;
    bool money_on{},auto_on{},names_asked{};
    // The model last asked about, and whether it is a car.
    uint64_t kind_model{};
    bool kind_car{true};
    std::optional<motorsport::money::Balance> balance;
    Clock::time_point balance_read{},shop_said{},condition_read{},items_read{},offer_built{},looks_called{},preview_since{},shop_reported{};
    std::string shop_message;
    std::shared_ptr<const motorsport::gtauto::Offer> offer;
    int offer_tries{};
    std::optional<motorsport::gtauto::Condition> condition;
    // What the new shop's repair goes by, and every part on the car.
    std::optional<motorsport::gtauto::Damage> damage;
    std::vector<uint32_t> worn;
    std::map<std::pair<uint32_t,uint32_t>,bool> worn_known;
    motorsport::gtauto::Fitted on_car;
    // The car GT Auto works on: its handle, garage key, model and mod kit.
    vise::NativeHandle shop_vehicle{},looks_vehicle{};
    uint64_t shop_vehicle_key{},real_model{};
    uint32_t car_kit{},preview_wanted{},preview_with{};
    std::map<uint32_t,uint32_t> fitted_items,looks_tried;
    // A part on the car only to be looked at, what its slot held and every part
    // the car had.
    struct Preview {
        uint64_t model{};uint32_t slot{},before{},item{};motorsport::gtauto::Fitted was;
        // A paint type being looked at with a colour.
        uint32_t with_slot{},with_before{},with{};
    };
    std::optional<Preview> preview;
    // Parts being put back, then perhaps one more to fit.
    struct PutBack {vise::NativeHandle vehicle{};motorsport::gtauto::Fitted want;uint32_t then{},then_slot{};int tries{};uint32_t then_with{};};
    std::optional<PutBack> put_back;
    // A bought look whose effect on the other slots has not been read yet.
    struct Bought {uint64_t model{};uint32_t slot{};motorsport::gtauto::Fitted before;uint32_t with_slot{};};
    std::optional<Bought> bought;
    // The driving cameras, the car they last measured and its driver's head.
    motorsport::drive::Selector drive_keys;
    motorsport::drive::Camera drive_camera;
    motorsport::drive::Size drive_size{};
    Clock::time_point drive_head_tried{},drive_moved{};
    motorsport::drive::Lean drive_lean;
    motorsport::drive::SeatBook drive_seats;
    bool drive_seats_loaded{},drive_seats_dirty{};
    Clock::time_point drive_seats_saved{};
    bool drive_first_person{};
    // The title's image, and the heading our cameras last gave its map.
    uintptr_t map_image{};
    std::optional<int16_t> map_set;
    uint64_t drive_model{};
    vise::NativeHandle drive_head_car{};
    std::optional<vise::Vec3> drive_head;
    motorsport::facts::CarFacts car_facts;
    int car_class{-1};
    uintptr_t shop_component{},shop_image{};
    // The new shop (shop_ui.hpp), behind enable-experimental-shop-ui, with the
    // car it was last told of and the title's parts for it.
    std::optional<motorsport::shopui::ShopUi> shop;
    bool shop_on{},shop_key_down{},shop_seen_car{};
    vise::NativeHandle shop_seen_vehicle{};
    Clock::time_point shop_seen_at{},shop_parts_read{},shop_ui_reported{};
    std::shared_ptr<const std::vector<motorsport::shop::Part>> shop_parts;
    std::future<motorsport::shop::ShopData> shop_reading;
    // With the parts, and what is asked of the title while a page is up.
    std::shared_ptr<const motorsport::shop::Extras> shop_extras;
    std::set<uint32_t> shop_discounts,shop_worn;
    const motorsport::shop::Place14* shop_place{};
    // The car is in the title's own shop, and ours has been shown this visit.
    bool game_shop{},game_shop_shown{};
    std::optional<motorsport::shop::CardValues> shop_card;
    Clock::time_point game_shop_read{};
    int shop_layer{10},exit_frames{};
    Clock::time_point shop_asked{};
    uint32_t shop_parts_kit{},shop_reading_kit{};
    int shop_parts_tries{};
    // Maker and name by model (car-names.txt), and the car's.
    std::map<uint64_t,std::pair<std::string,std::string>> car_names;
    std::shared_ptr<const motorsport::swatches::Pictures> shop_finishes;
    uint64_t shop_named{};
    std::string shop_maker,shop_car_name;
    motorsport::money::Payment last_paid{};
    // Marker enable-shop-test: what a parked check asks for in place of keys.
    bool shop_test{};
    uint32_t test_serial{};
    // Shelf plus one and row being looked at, 0 0 for none.
    std::pair<unsigned,unsigned> test_peek{};
};
State state;
std::mutex guard;

std::filesystem::path own_path() {
    HMODULE module=nullptr;
    // The address is within this plugin; the module is not pinned.
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&state),&module)) return {};
    std::wstring path(32768,L'\0');
    const DWORD n=GetModuleFileNameW(module,path.data(),static_cast<DWORD>(path.size()));
    if (!n || n>=path.size()) return {};
    path.resize(n);
    return path;
}
void optional_field(std::ostream& out,const std::optional<double>& value) {
    if (value) out<<*value;
}
void write_row(const motorsport::TelemetryRow& row) {
    std::ostringstream out;out.imbue(std::locale::classic());
    const auto& r=row.reading;
    out<<std::fixed<<std::setprecision(6)<<row.session<<','<<row.seconds<<','<<row.tick_ms
       <<','<<std::hex<<r.vehicle.lo<<','<<r.vehicle.hi<<','<<r.model<<std::dec
       <<','<<r.speed_mps<<','<<r.speed_mps*3.6
       <<','<<r.velocity.x<<','<<r.velocity.y<<','<<r.velocity.z
       <<','<<r.forward.x<<','<<r.forward.y<<','<<r.forward.z<<',';
    optional_field(out,row.longitudinal_g);
    out<<',';
    optional_field(out,row.lateral_g_left);
    out<<',';
    optional_field(out,row.yaw_rad_s);
    out<<'\n';
    if(!motorsport::diagnostic_io::append(state.csv,out.str()))state.telemetry_failed=true;
}
uint64_t elapsed_us(Clock::time_point start) noexcept {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count());
}
void profile(Clock::time_point now,bool demand) {
    if(state.last_profile!=Clock::time_point{}&&now-state.last_profile<5s)return;
    state.last_profile=now;std::ostringstream s;
    s<<"pid="<<GetCurrentProcessId()<<"\nmode="<<(demand?"demand":"standby")<<"\nidle_ticks="<<state.idle_ticks
     <<"\ndemand_ticks="<<state.demand_ticks<<"\nslow_ticks="<<state.slow_ticks<<"\nresolver_max_us="<<state.resolver_max_us
     <<"\ntuning_max_us="<<state.tuning_max_us<<"\nmanual_max_us="<<state.manual_max_us<<"\nmanual_ticks="<<state.manual_ticks<<"\ndemand_max_us="<<state.demand_max_us<<'\n';
    (void)motorsport::diagnostic_io::replace(state.profile,s.str());
}
// Draws whatever the pages and the manual line hold now.
void publish() {
    if(!state.overlay)return;
    auto panel=state.menu?state.menu->panel():motorsport::MenuPanel{};
    if(state.manual){panel.manual=state.manual->hud();panel.manual.key=motorsport::manual_key_name();}
    // The dashboard says the gear, the stall and the rest in place of the old
    // corner panel; that one stays for when the dashboard cannot draw.
    if(state.hud_on&&state.stage.ready())panel.manual.active=panel.manual.arming=false;
    panel.gears=state.gears.panel();
    panel.diff=state.diffs.panel();
    panel.tyres=state.tyre_menu.panel();
    panel.brakes=state.brake_menu.panel();
    panel.suspension=state.suspension_menu.panel();
    panel.garage=state.garage_menu.panel();
    panel.engine=state.engine_menu.panel();
    panel.weight=state.weight_menu.panel();
    panel.aero=state.aero_menu.panel();
    panel.centre=state.centre_menu.panel();
    panel.aids=state.aid_menu.panel();
    panel.figures=state.figures;
    motorsport::publish_menu_panel(panel);
}
// figures-status.txt, once a second while the garage's pages show them.
void report_figures(Clock::time_point now,uint64_t model,const std::string& parts) {
    if(state.figures_reported!=Clock::time_point{}&&now-state.figures_reported<std::chrono::seconds(1))return;
    state.figures_reported=now;
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"schema=motorsport.figures.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<state.token<<"\nmodel="<<std::hex<<model<<std::dec
       <<"\npage="<<int(state.garage_menu.panel().page)<<"\nrow="<<state.garage_menu.panel().selected<<"\ncurve="<<(state.engine&&state.engine->stock_curve(model))
       <<"\nfacts="<<state.facts.has_value();
    if(const auto& f=state.facts){
        out<<"\nstock_mass="<<f->mass<<"\nresist="<<f->resist<<';'<<f->resist_speed<<';'<<f->resist_square<<"\ngrip="<<f->grip_front<<';'<<f->grip_rear
           <<"\ndriven="<<f->front_driven<<';'<<f->rear_driven<<"\ngears="<<(f->gears.count-f->gears.first)<<"\nfinal="<<f->gears.final_drive
           <<"\nradius="<<f->wheel_radius<<"\nlimit_rad="<<f->curve.limit;
    }
    const auto row=[&out](const char* name,const std::optional<motorsport::CarFigures>& c){
        if(c)out<<'\n'<<name<<"=points:"<<c->points<<" power_kw:"<<c->power_kw<<" torque_nm:"<<c->torque_nm<<" mass_kg:"<<c->mass_kg<<" top_mps:"<<c->top_mps;
    };
    row("now",state.figures.now);row("with",state.figures.with);
    out<<'\n'<<parts;
    (void)motorsport::diagnostic_io::replace(state.dir/"figures-status.txt",out.str());
}
// garage-status.txt, rewritten when the garage or its page changes.
void report_garage(bool force=false) {
    const auto& panel=state.garage_menu.panel();
    if(!force&&panel.revision==state.garage_reported)return;
    state.garage_reported=panel.revision;
    constexpr std::array<const char*,8> pages{"closed","hub","categories","parts","settings","system","auto_menu","auto_items"};
    const auto& view=state.garage_view;
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<"schema=motorsport.garage.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<state.token<<"\nfile_ok="<<state.garage_ok
       <<"\ncars="<<state.garage.size()<<"\nunread="<<state.garage_unread<<"\npage="<<pages[size_t(panel.page)]<<"\nrow="<<panel.selected
       <<"\nsystem="<<(state.garage_menu.system_page()?int(*state.garage_menu.system_page()):-1)
       <<"\nsystems="<<view.systems<<"\nmodel="<<std::hex<<view.model<<std::dec<<"\nparked="<<view.parked;
    const auto at=state.garage.find(view.model);
    const auto car=at!=state.garage.end()?at->second:motorsport::CarRecord{};
    out<<"\nsheet="<<motorsport::sheet_name(car.sheet);
    for(const auto& [label,bits]:{std::pair{"owned",car.owned},std::pair{"fitted",car.fitted}}){
        out<<'\n'<<label<<'=';
        for(size_t i=0;i<motorsport::catalog.size();++i)if(bits&motorsport::part_bit(i))out<<motorsport::catalog[i].id<<' ';
    }
    out<<'\n';
    (void)motorsport::diagnostic_io::replace(state.dir/"garage-status.txt",out.str());
}
// The controllers drive with what each car's sheet in use gives.
void use_garage() {
    const auto books=motorsport::books_in_use(state.garage,state.part_figures,state.drivetrain_figures,state.weight_figures,
                                              state.suspension_figures);
    if(state.manual)state.manual->use_gears(books.gears,books.close,state.garage_ok);
    if(state.diff)state.diff->use(books.diffs,state.garage_ok);
    if(state.tyres)state.tyres->use(books.tyres,state.garage_ok);
    if(state.brakes)state.brakes->use(books.brakes,state.garage_ok);
    if(state.suspension)state.suspension->use(books.suspension,state.garage_ok);
    if(state.engine)state.engine->use(books.engines,state.garage_ok);
    if(state.drivetrain)state.drivetrain->use(books.drivetrains,state.garage_ok);
    if(state.weight)state.weight->use(books.weights,state.garage_ok);
    if(state.aero)state.aero->use(books.aeros,state.garage_ok);
    if(state.centre)state.centre->use(books.centres,state.garage_ok);
    if(state.aids)state.aids->use(books.aids,state.garage_ok);
}
void save_garage() {
    // A file that could not be read is left as it is.
    if(state.garage_ok)(void)motorsport::diagnostic_io::replace(state.dir/motorsport::garage_file_name,motorsport::write_garage(state.garage));
    use_garage();
}
// Marker enable-parts-probe: one fit or remove of a game part on the player's
// parked car, as parts-test-request.txt asks; parts-test-status.txt answers.
void try_part(const motorsport::VehicleReading& driver) {
    namespace parts=motorsport::parts;namespace io=motorsport::diagnostic_io;
    const auto request=parts::read_part_request(io::parts_request(),state.token);
    if(!request||request->serial==state.parts_serial)return;
    state.parts_serial=request->serial;
    const char* result="refused-not-this-car";
    if(driver.model==request->model){
        if(!(driver.speed_mps>=0.f&&driver.speed_mps<=0.5f))result="refused-moving";
        else if(!parts::part_natives_available(state.host))result="refused-no-native";
        else result=(request->add?parts::fit_part(state.host,driver.vehicle,request->item):
                                  parts::remove_part(state.host,driver.vehicle,request->item))?"called":"call-failed";
    }
    (void)io::replace(state.dir/"parts-test-status.txt","serial="+std::to_string(request->serial)+"\nresult="+result+"\n");
}
// Read only: car-list-*.csv, a part of every car and kit each time.
void list_cars(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend) {
    namespace parts=motorsport::parts;namespace io=motorsport::diagnostic_io;
    if(state.car_list.done())return;
    const auto at=backend.observe_parts(driver.vehicle);
    if(!at)return;
    const auto read=[](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
    // The slots whose items are named: those with figures, and the aero ones.
    std::set<uint32_t> listed(parts::wanted_slots.begin(),parts::wanted_slots.end());
    listed.insert({0x8cb81681, 0x473ddc0c, 0xe646752c, 0xf6a0ea1c});
    state.car_list.step(read,at->image,listed,[](const char* name,const std::string& text,bool first){
        if(first)(void)io::replace(state.dir/name,text);
        else if(!text.empty())(void)io::append(state.dir/name,text);
    });
    (void)io::replace(state.dir/"car-list-status.txt",state.car_list.progress());
}
// Marker enable-nitrous-probe, read only: a row of nitrous-<token>.csv each
// tick on the player's car, and nitrous-status.txt twice a second.
constexpr uint32_t nitrous_row_limit=40000;
void write_nitrous() {
    namespace io=motorsport::diagnostic_io;
    if(!state.nitrous_rows.empty()&&io::append(state.dir/("nitrous-"+state.token+".csv"),state.nitrous_rows))
        state.nitrous_rows.clear();
}
void record_nitrous() {
    namespace nitrous=motorsport::nitrous;namespace io=motorsport::diagnostic_io;
    if(state.nitrous_count>=nitrous_row_limit)return;
    const auto driver=motorsport::VehicleResolver(state.host).read_driver_vehicle(false);
    auto* backend=state.manual->ready_backend();
    if(!driver||!backend)return;
    const auto car=backend->observe_manual_target(driver->vehicle);
    if(!car)return;
    const auto read=[](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
    nitrous::Sample sample{};
    if(!nitrous::read_sample(read,car->engine,sample))return;
    if(!state.nitrous_count&&!io::replace(state.dir/("nitrous-"+state.token+".csv"),nitrous::header()))return;
    const uint64_t ms=GetTickCount64();
    ++state.nitrous_count;
    state.nitrous_rows+=nitrous::row(ms,driver->model,driver->speed_mps,sample);
    if(ms-state.nitrous_written<500)return;
    state.nitrous_written=ms;
    write_nitrous();
    std::ostringstream status;status.imbue(std::locale::classic());
    status<<"token="<<state.token<<"\nrows="<<state.nitrous_count<<"\nmodel="<<std::hex<<driver->model<<std::dec
          <<"\nspeed_mps="<<driver->speed_mps<<"\nlevel="<<sample.level<<"\ncapacity="<<sample.capacity
          <<"\nactive="<<unsigned(sample.active)<<"\npower="<<sample.power<<"\nadded="<<sample.added<<'\n';
    (void)io::replace(state.dir/"nitrous-status.txt",status.str());
}
// Read only: parts-catalog.csv once, and parts-car-<model>.csv,
// parts-kit-<kit>.csv and parts-figures-<model>.csv as the car, its parts or
// its figures change.
void probe_parts(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend) {
    namespace parts=motorsport::parts;namespace io=motorsport::diagnostic_io;
    const auto at=backend.observe_parts(driver.vehicle);
    if(!at)return;
    const auto read=[](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
    parts::CarParts car{};
    const bool have_car=parts::read_car(read,at->component,car);
    if(!state.parts_catalog){
        size_t count{};uint32_t total{};std::set<uint32_t> named(car.effects.begin(),car.effects.end());
        auto text=parts::list_catalog(read,at->image,count,total,&named);
        state.parts_catalog=count?io::replace(state.dir/"parts-catalog.csv",std::move(text)):total!=0;
        (void)io::replace(state.dir/"parts-effects.csv",parts::list_effects(read,at->image,named));
        (void)io::replace(state.dir/"parts-status.txt","catalog_total="+std::to_string(total)+"\ncatalog_listed="+
            std::to_string(count)+"\neffect_sets_named="+std::to_string(named.size())+"\n");
    }
    if(!have_car)return;
    const bool other=state.parts_model!=driver.model;
    if(at->figures){
        auto text=parts::list_figures(read,at->figures);
        if(other||text!=state.parts_figures){
            std::ostringstream figures;figures<<"parts-figures-"<<std::hex<<driver.model<<".csv";
            if(io::replace(state.dir/figures.str(),text))state.parts_figures=std::move(text);
        }
    }
    if(!other&&car==state.parts_seen)return;
    if(other||car.kit!=state.parts_seen.kit){
        std::ostringstream kit;kit<<"parts-kit-"<<std::hex<<car.kit<<".csv";
        (void)io::replace(state.dir/kit.str(),parts::list_kit(read,at->image,car.kit));
    }
    std::ostringstream name;name<<"parts-car-"<<std::hex<<driver.model<<".csv";
    if(io::replace(state.dir/name.str(),parts::list_car(read,at->image,car))){state.parts_model=driver.model;state.parts_seen=car;}
}
// garage-v1.txt edited from outside.
void watch_garage() {
    std::string text;
    if(!motorsport::diagnostic_io::watched_changed(state.garage_file_version,text))return;
    if(text.empty()){state.garage.clear();state.garage_ok=true;}
    else if(auto parsed=motorsport::read_garage(text)){state.garage=std::move(*parsed);state.garage_ok=true;}
    else state.garage_ok=false;
    use_garage();report_garage(true);
}
motorsport::CarRecord car_record(uint64_t model) {
    const auto at=state.garage.find(model);
    return at!=state.garage.end()?at->second:motorsport::CarRecord{};
}
// The figures of the car the player sits in: as it is, and on a shop row as it
// would be with that part the other way.
void update_figures(const std::optional<motorsport::VehicleReading>& driver,Clock::time_point now,bool probe) {
    state.figures={};
    std::string listed;
    auto* backend=state.manual?state.manual->ready_backend():nullptr;
    if(!driver||!state.engine||!backend){state.facts.reset();return;}
    const auto* curve=state.engine->stock_curve(driver->model);
    if(!curve)state.facts.reset();
    else if(!state.facts||state.facts_model!=driver->model||now-state.facts_read>=std::chrono::seconds(1)){
        state.facts=motorsport::read_car_facts(*backend,*driver,*curve);state.facts_model=driver->model;state.facts_read=now;
    }
    if(state.facts){
        const auto figures=[](const motorsport::CarRecord& car){
            return motorsport::car_figures(*state.facts,car,state.part_figures,state.drivetrain_figures,state.weight_figures);
        };
        const auto car=car_record(driver->model);
        state.figures.now=figures(car);
        const auto& panel=state.garage_menu.panel();
        const auto categories=motorsport::shop_categories(panel.view.systems);
        if(panel.page==motorsport::GaragePage::parts&&panel.category<categories.size()){
            const auto parts=motorsport::category_parts(categories[panel.category],panel.view.systems);
            motorsport::GarageBook other{{driver->model,car}};
            if(!parts.empty()&&motorsport::toggle_part(other,driver->model,parts[std::min<size_t>(panel.selected,parts.size()-1)])){
                const auto found=other.find(driver->model);
                const auto with=figures(found!=other.end()?found->second:motorsport::CarRecord{});
                if(with&&!(with==state.figures.now))state.figures.with=with;
            }
        }
        // The new shop's row: with the part on, never without one that is.
        if(const auto part=state.shop?state.shop->part():std::nullopt;part&&!motorsport::part_on(car,*part)){
            motorsport::GarageBook other{{driver->model,car}};
            if(motorsport::toggle_part(other,driver->model,*part)){
                const auto with=figures(other[driver->model]);
                if(with&&!(with==state.figures.now))state.figures.with=with;
            }
        }
        if(probe&&state.figures.now){
            std::ostringstream out;out.imbue(std::locale::classic());
            for(size_t i=0;i<motorsport::catalog.size();++i){
                motorsport::GarageBook other{{driver->model,car}};
                if(!motorsport::toggle_part(other,driver->model,i))continue;
                const auto found=other.find(driver->model);
                const auto with=figures(found!=other.end()?found->second:motorsport::CarRecord{});
                if(with&&!(with==state.figures.now))
                    out<<"part "<<motorsport::catalog[i].id<<" points:"<<with->points<<" power_kw:"<<with->power_kw<<" torque_nm:"<<with->torque_nm
                       <<" mass_kg:"<<with->mass_kg<<" top_mps:"<<with->top_mps<<'\n';
            }
            listed=out.str();
        }
    }
    report_figures(now,driver->model,listed);
}
// The reference's additive lasts a race. Here it is spent when the player drives another
// car, told apart once its garage key is known.
void note_driven(const motorsport::VehicleReading& driver) {
    if(driver.vehicle.lo!=state.keyed_vehicle.lo||driver.vehicle.hi!=state.keyed_vehicle.hi)return;
    if(driver.vehicle.lo==state.driven_vehicle.lo&&driver.vehicle.hi==state.driven_vehicle.hi)return;
    const uint64_t before=state.driven_key;
    state.driven_vehicle=driver.vehicle;state.driven_key=driver.model;
    if(before&&before!=driver.model&&state.garage_ok&&motorsport::use_up_additive(state.garage,before))save_garage();
}
// The parts the mod itself put in place of others on the car kept under `key`:
// GT Auto's choices, the title's parts paired with ours, and one being tried.
std::vector<motorsport::standouts::Swap> swaps_of(uint64_t key) {
    std::vector<motorsport::standouts::Swap> out;
    if(const auto at=state.garage.find(key);at!=state.garage.end())
        for(const auto& [slot,look]:at->second.looks){
            out.push_back({look.item,look.own});
            for(const auto& [from,item]:look.was)if(item)out.push_back({look.item,item});
        }
    for(const auto& [at,record]:state.pairs)
        if(at.first==key&&record.added)out.push_back({record.added,record.original});
    if(state.preview&&state.preview->model==key)out.push_back({state.preview->item,state.preview->before});
    return out;
}
// The garage's key for the player's car: its model, or for a standout one of
// its own (standouts.hpp). A standout seen for the first time starts with what
// the model's record holds and the reference parts matching the ones it came with.
uint64_t car_of(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend) {
    namespace parts=motorsport::parts;namespace standouts=motorsport::standouts;namespace io=motorsport::diagnostic_io;
    if(driver.vehicle.lo==state.keyed_vehicle.lo&&driver.vehicle.hi==state.keyed_vehicle.hi&&driver.model==state.keyed_model)
        return state.car_key;
    const auto at=backend.observe_parts(driver.vehicle);
    if(!at)return driver.model;
    const auto read=[](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
    parts::CarParts car{};
    if(!parts::read_car(read,at->component,car)||car.records.empty())return driver.model;
    std::set<uint32_t> on_car;
    for(const uintptr_t record:car.records){
        uint32_t hash{};
        if(parts::get(read,record+0x20,hash))on_car.insert(hash);
    }
    if(state.item_slot.empty())state.item_slot=motorsport::cars::item_slots(read,at->image);
    const auto named=standouts::named_presets(read,at->image,driver.model);
    // A standout the mod has changed parts on is judged as it came, so it stays
    // the one its record is kept for.
    std::map<uint32_t,std::vector<standouts::Swap>> swapped;
    std::set<uint32_t> replaced;
    for(const auto& p:named){
        auto swaps=swaps_of(standouts::car_key(driver.model,p.hash));
        for(const auto& swap:swaps)if(swap.was)replaced.insert(swap.was);
        if(!swaps.empty())swapped.emplace(p.hash,std::move(swaps));
    }
    std::map<uint32_t,std::vector<uint32_t>> linked;
    if(!replaced.empty())
        for(const auto& part:parts::items_named(read,at->image,replaced,[](uint32_t){return true;}))
            linked.emplace(part.hash,standouts::linked_of(part));
    std::set<uint32_t> judged;
    const uint32_t found=standouts::match_judged(named,car.preset,[](uint32_t item){
        const auto at_slot=state.item_slot.find(item);
        return at_slot!=state.item_slot.end()?at_slot->second:0u;},
        [&](uint32_t preset)->const std::set<uint32_t>&{
            const auto at_swaps=swapped.find(preset);
            if(at_swaps==swapped.end())return on_car;
            judged=standouts::as_it_came(on_car,at_swaps->second,linked);
            return judged;
        });
    const uint64_t key=found?standouts::car_key(driver.model,found):driver.model;
    std::string granted;
    if(found&&state.garage_ok&&!state.garage.count(key)){
        std::set<uint32_t> hashes;
        for(const auto& p:named)if(p.hash==found)hashes.insert(p.items.begin(),p.items.end());
        std::vector<standouts::Came> came;
        for(const auto& part:parts::items_named(read,at->image,hashes,[](uint32_t){return true;})){
            const auto steps=parts::torque_steps(read,at->image,part);
            came.push_back({part.slot,steps.added,steps.percent});
        }
        // The record made on this car before it was kept apart stays with it.
        if(const auto kept=state.garage.find(driver.model);kept!=state.garage.end()&&state.garage.size()<motorsport::max_garage_cars)
            state.garage[key]=kept->second;
        // An engine part without the reference's figure would do nothing, so it waits;
        // the gearbox and suspension have no figure.
        for(const auto id:standouts::ref_parts(came))
            if(const auto part=motorsport::find_part(id);part&&
               (state.part_figures.count(id)||motorsport::catalog[*part].opens!=motorsport::System::engine)){
                const auto record=state.garage.find(key);
                if(record==state.garage.end()||!motorsport::part_on(record->second,*part))
                    if(motorsport::toggle_part(state.garage,key,*part)){granted+=id;granted+=' ';}
            }
        if(state.garage.count(key))save_garage();
    }
    state.keyed_vehicle=driver.vehicle;state.keyed_model=driver.model;state.car_key=key;
    std::ostringstream status;status.imbue(std::locale::classic());
    status<<"token="<<state.token<<"\nmodel="<<std::hex<<driver.model<<"\ncarried_preset="<<car.preset<<"\nstandout="<<found
          <<"\nkey="<<key<<std::dec<<"\nnamed_presets="<<named.size()<<"\ngranted="<<granted<<'\n';
    (void)io::replace(state.dir/"standout-status.txt",status.str());
    return key;
}
// The pairs our parts on a car call for, and each one's rank.
std::array<int,motorsport::part_pairs> ranks_on(const motorsport::CarRecord& car) {
    std::array<int,motorsport::part_pairs> ranks{};ranks.fill(-1);
    for(size_t i=0;i<motorsport::catalog.size();++i){
        // Without the reference's figures an engine part of ours does nothing, so the
        // title's stays. The gearbox has no figure.
        if(!(car.fitted&motorsport::part_bit(i))||(motorsport::catalog[i].opens==motorsport::System::engine&&
           !motorsport::catalog[i].nitrous_s&&!state.part_figures.count(motorsport::catalog[i].id)))continue;
        if(const auto pair=motorsport::parts::pair_of(motorsport::catalog[i].id))
            ranks[size_t(pair->pair)]=std::max(ranks[size_t(pair->pair)],pair->rank);
    }
    ranks[size_t(motorsport::PartPair::discs)]=ranks[size_t(motorsport::PartPair::calipers)];
    return ranks;
}
// The title's parts that go with ours (native_pairs.hpp), on the player's car:
// their effects are left out of its figures, and they are fitted and taken off
// only while it is parked.
void pair_parts(const motorsport::VehicleReading& driver,motorsport::TopSpeedBackend& backend) {
    namespace parts=motorsport::parts;namespace io=motorsport::diagnostic_io;
    using motorsport::PartPair;
    if(!state.pairs_ok)return;
    // The game may have built another car's figures without the mod, even one at
    // an address seen before.
    if(driver.vehicle.lo!=state.pair_vehicle.lo||driver.vehicle.hi!=state.pair_vehicle.hi){
        state.pair_vehicle=driver.vehicle;state.wanted_build={};state.built={};state.rebuild_turned=false;
    }
    auto ranks=ranks_on(car_record(driver.model));
    // A camber setting of ours is a part of the title's.
    const auto suspension=motorsport::in_use(car_record(driver.model)).suspension;
    const std::array<int,2> camber{suspension.custom?suspension.front.camber:0,suspension.custom?suspension.rear.camber:0};
    for(int axle=0;axle<2;++axle)
        if(camber[size_t(axle)])ranks[size_t(PartPair::camber_front)+size_t(axle)]=0;
    // The game's engine, turbo, intake and transmission parts are looks only,
    // whether ours is on or not. Its exhausts all add the same, so they are left
    // as they are. Its tyre compound goes while a grade of ours is on.
    const auto grades=motorsport::in_use(car_record(driver.model)).tyres;
    const uint32_t left_out=parts::left_out_pairs(motorsport::any_grade(grades)&&io::present(L"enable-experimental-tyres"),
        io::present(L"enable-experimental-aero"));
    const auto at=backend.observe_parts(driver.vehicle);
    if(!at)return;
    const auto read=[](uintptr_t address,void* out,size_t size){return motorsport::TopSpeedBackend::copy(address,out,size);};
    parts::CarParts car{};
    if(!parts::read_car(read,at->component,car))return;
    // From now on the car's figures are built without those parts' effects.
    if(!motorsport::EffectFilter::watch(at->image,at->component,left_out))return;
    const auto now=GetTickCount64();
    const std::pair<uintptr_t,uint32_t> build{at->component,left_out};
    if(build!=state.wanted_build){
        state.wanted_build=build;state.wanted_seen=motorsport::EffectFilter::seen();state.wanted_at=now;state.refreshed=false;
    }
    if(state.built!=state.wanted_build&&motorsport::EffectFilter::seen()>state.wanted_seen)state.built=state.wanted_build;

    // What the pairs' first slots hold, and the car's parts in the spare slots.
    std::array<uint32_t,motorsport::part_pairs> current{};
    std::array<uint32_t,parts::spare_slots.size()> spared{};
    std::array<uint32_t,parts::lent_slots.size()> lent{};
    bool affected=false,moved_on=false;
    // A pair just taken back needs the figures built again too.
    const uint32_t either=left_out|(state.built.first==at->component?state.built.second:0u);
    const auto moving=state.pairs.find({driver.model,parts::rebuild_key});
    const uint32_t moved=moving==state.pairs.end()?0u:moving->second.added?moving->second.added:moving->second.original;
    const auto is_linked=[](const parts::Item& part){
        return std::any_of(part.traits.begin(),part.traits.end(),[](const auto& t){return t.id==0x3a;});};
    parts::Item item{};
    for(const uintptr_t record:car.records){
        uint32_t hash{};uintptr_t meta{};uint32_t slot{};
        if(moved&&parts::get(read,record+0x20,hash)&&hash==moved)moved_on=true;
        if(!parts::get(read,record+0x10,meta)||!parts::get(read,meta+0x0c,slot))continue;
        // Nothing is fitted for the tyres, and nothing for nitrous unless ours
        // is or was on, so those can still be lent.
        const bool nitrous_ours=ranks[size_t(PartPair::nitrous)]>=0||state.pairs.count({driver.model,PartPair::nitrous});
        const bool paired=motorsport::slot_in(slot,motorsport::all_pairs&~motorsport::pair_bit(PartPair::tyres)&
                                                   ~(nitrous_ours?0u:motorsport::pair_bit(PartPair::nitrous)));
        const auto spare=std::find(parts::spare_slots.begin(),parts::spare_slots.end(),slot);
        const auto loan=std::find(parts::lent_slots.begin(),parts::lent_slots.end(),slot);
        if((!paired&&spare==parts::spare_slots.end()&&loan==parts::lent_slots.end())||
           !parts::read_item(read,at->image,record,item))continue;
        if(motorsport::slot_in(slot,either)&&
           std::any_of(item.traits.begin(),item.traits.end(),[](const auto& t){return parts::effect_named(t)!=0;}))affected=true;
        if(!paired){
            if(is_linked(item))continue;
            if(spare!=parts::spare_slots.end())spared[size_t(spare-parts::spare_slots.begin())]=item.hash;
            else lent[size_t(loan-parts::lent_slots.begin())]=item.hash;
            continue;
        }
        for(int p=0;p<motorsport::part_pairs;++p)
            if(slot==motorsport::pair_slots[size_t(p)][0])current[size_t(p)]=item.hash;
    }
    const auto kit_offers=[&](){
        if(state.offers_kit==car.kit)return;
        state.offers=parts::items_named(read,at->image,parts::kit_items(read,at->image,car.kit),[](uint32_t slot){
            return std::find(parts::spare_slots.begin(),parts::spare_slots.end(),slot)!=parts::spare_slots.end()||
                std::any_of(motorsport::pair_slots.begin(),motorsport::pair_slots.end(),
                            [slot](const auto& slots){return slots[0]==slot;});});
        state.offers_kit=car.kit;
    };
    const bool settled=!car.adding&&!car.removing;
    const bool parked=driver.speed_mps>=0.f&&driver.speed_mps<=0.5f;
    parts::PairCall call{};
    const auto save=[&](){(void)io::replace(state.dir/"native-parts-v2.txt",parts::write_pairs(state.pairs));};
    if(parked&&settled&&moved){
        // A part moved for a rebuild goes back before anything else.
        const auto next=parts::rebuild_step(moving->second,moved_on,state.rebuild_turned);
        if(next.done){state.pairs.erase({driver.model,parts::rebuild_key});save();}
        else call={next.fit,next.remove};
    }else if(parked&&settled){
        for(int p=0;p<motorsport::part_pairs&&!call.fit&&!call.remove;++p){
            const PartPair pair=PartPair(p);
            const bool on=ranks[size_t(p)]>=0;
            const auto found=state.pairs.find({driver.model,pair});
            std::optional<parts::PairRecord> kept;
            if(found!=state.pairs.end())kept=found->second;
            if(!on&&!kept)continue;
            parts::PairView view{current[size_t(p)],0,true};
            // A camber part can change while ours stays on, but only when the
            // call for it can be made at once.
            const bool camber_pair=parts::is_camber(pair);
            if(on&&camber_pair&&now-state.pair_called>1500){
                kit_offers();
                std::vector<std::pair<uint32_t,float>> angles;
                for(const auto& part:state.offers)
                    if(part.slot==motorsport::pair_slots[size_t(p)][0])angles.push_back({part.hash,parts::camber_of(part)});
                view.choice=parts::choose_camber(angles,
                    float(camber[pair==PartPair::camber_rear])*motorsport::camber_step_angle);
            }else if(on&&camber_pair&&!kept)continue;
            else if(on&&!camber_pair&&!kept&&(!view.current||parts::swaps(pair))){
                kit_offers();
                std::vector<parts::Offer> offered;
                for(const auto& part:state.offers){
                    if(part.slot!=motorsport::pair_slots[size_t(p)][0]||
                       (pair==PartPair::nitrous&&part.hash!=parts::basic_nitrous))continue;
                    // A transmission's effect is how much it takes off the upshift time.
                    const auto steps=parts::figure_steps(read,at->image,part,
                        pair==PartPair::gearbox?parts::upshift_figure:parts::torque_figure);
                    const float effect=pair==PartPair::gearbox?-steps.percent:
                        pair==PartPair::induction?steps.percent:steps.added;
                    offered.push_back({part.hash,effect,is_linked(part)});
                }
                // Nitrous changes no torque figure.
                view.choice=parts::choose_part(std::move(offered),ranks[size_t(p)],view.current,
                    !parts::swaps(pair)&&!parts::looks_only(pair)&&pair!=PartPair::nitrous);
            }
            auto next=kept;
            call=parts::pair_step(on,parts::swaps(pair),next,view);
            if(next!=kept){
                // Written before the call it leads to, so a part taken off is not forgotten.
                if(next)state.pairs[{driver.model,pair}]=*next;else state.pairs.erase({driver.model,pair});
                save();
            }
        }
        // No part of a pair changes, so nothing builds the figures again.
        if(!call.fit&&!call.remove&&state.built!=state.wanted_build&&now-state.wanted_at>1500){
            if(!affected)state.built=state.wanted_build;
            else if(!state.refreshed){
                kit_offers();
                parts::PairRecord move{};
                for(size_t i=0;i<parts::spare_slots.size()&&!move.added;++i)
                    if(!spared[i])for(const auto& part:state.offers)
                        if(part.slot==parts::spare_slots[i]&&!is_linked(part)){move.added=part.hash;break;}
                if(!move.added)move.original=spared[0]?spared[0]:spared[1]?spared[1]:lent[0]?lent[0]:lent[1];
                if(move.added||move.original){
                    state.refreshed=true;state.rebuild_turned=false;
                    state.pairs[{driver.model,parts::rebuild_key}]=move;save();
                }
            }
        }
    }
    // The title takes a moment; calls are not repeated at once.
    if((call.fit||call.remove)&&now-state.pair_called>1500&&parts::part_natives_available(state.host)){
        state.pair_called=now;
        if(call.fit)(void)parts::fit_part(state.host,driver.vehicle,call.fit);
        else (void)parts::remove_part(state.host,driver.vehicle,call.remove);
    }
    std::ostringstream status;status.imbue(std::locale::classic());
    status<<"token="<<state.token<<"\nhook="<<motorsport::EffectFilter::reason()<<"\nmodel="<<std::hex<<driver.model
          <<std::dec<<"\nleft_out="<<left_out<<"\nbuilt="<<(state.built==state.wanted_build)<<"\nrefreshed="<<state.refreshed
          <<"\nmoving="<<state.pairs.count({driver.model,parts::rebuild_key});
    for(int p=0;p<motorsport::part_pairs;++p){
        const auto found=state.pairs.find({driver.model,PartPair(p)});
        status<<'\n'<<parts::pair_names[size_t(p)]<<"=rank:"<<ranks[size_t(p)]<<std::hex<<" on:"<<current[size_t(p)];
        if(found!=state.pairs.end())status<<" added:"<<found->second.added<<" original:"<<found->second.original;
        status<<std::dec;
    }
    status<<'\n';
    if(auto text=status.str();text!=state.pair_status&&io::replace(state.dir/"native-parts-status.txt",text))state.pair_status=std::move(text);
}
// A page is locked while its car lacks the part.
bool locked(uint64_t model,motorsport::System system) {return model&&!motorsport::system_open(car_record(model),system);}
motorsport::GearView gear_view() {
    auto view=state.manual->gear_view();view.locked=locked(view.model,motorsport::System::gears);return view;
}
motorsport::DiffView diff_view() {
    auto view=state.diff->view();view.locked=locked(view.model,motorsport::System::differential);return view;
}
motorsport::TyreView tyre_view() {
    auto view=state.tyres->view();view.locked=locked(view.model,motorsport::System::tyres);
    view.owned=motorsport::owned_grades(car_record(view.model));return view;
}
motorsport::BrakeView brake_view() {
    auto view=state.brakes->view();view.locked=locked(view.model,motorsport::System::brakes);return view;
}
motorsport::AeroView aero_view() {
    auto view=state.aero->view();
    const auto car=car_record(view.model);
    view.setup=motorsport::in_use(car).aero;
    // The rows are locked while their parts are not on.
    const auto on=[&car](const char* id){const auto part=motorsport::find_part(id);return part&&(car.fitted&motorsport::part_bit(*part));};
    view.front_part=on("aero-front");view.rear_part=on("aero-wing");
    return view;
}
motorsport::CentreView centre_view() {
    auto view=state.centre->view();
    view.setup=motorsport::in_use(car_record(view.model)).centre;
    view.locked=locked(view.model,motorsport::System::centre);
    return view;
}
motorsport::AidView aid_view() {
    auto view=state.aids->view();
    view.setup=motorsport::in_use(car_record(view.model)).aids;
    view.traction=motorsport::diagnostic_io::present(L"enable-experimental-engine");
    view.stability=motorsport::diagnostic_io::present(L"enable-experimental-brakes");
    view.wearing=motorsport::diagnostic_io::present(L"enable-experimental-tyres");
    view.fuelling=view.tank_litres>0.f;
    return view;
}
motorsport::SuspensionView suspension_view() {
    auto view=state.suspension->view();view.locked=locked(view.model,motorsport::System::suspension);
    // The page shows the sheet's settings as the kit has them, not the sums the
    // physics is given.
    const auto car=car_record(view.model);
    view.kit=motorsport::suspension_kit(car,state.suspension_figures);
    const auto sheet=car.sheet>=0&&car.sheet<motorsport::sheet_count?car.sheets[size_t(car.sheet)].suspension:motorsport::SuspensionSetup{};
    view.setup=motorsport::on_kit(view.kit,sheet);
    return view;
}
motorsport::EngineView engine_view() {
    auto view=state.engine->view();
    const auto car=car_record(view.model);
    view.setup=motorsport::in_use(car).engine;
    const auto build=motorsport::engine_build(car,state.part_figures);
    view.torque=build.torque;view.forced=build.forced;
    for(size_t i=0;i<motorsport::catalog.size();++i){
        const auto& part=motorsport::catalog[i];
        if(part.opens!=motorsport::System::engine||!(car.fitted&motorsport::part_bit(i)))continue;
        if(part.nitrous_s)view.nitrous_s=part.nitrous_s;
        else if(part.additive)view.additive=part.additive;
        else ++view.parts;
    }
    return view;
}
motorsport::WeightView weight_view() {
    auto view=state.weight->view();
    const auto car=car_record(view.model);
    view.setup=motorsport::in_use(car).weight;
    view.build=motorsport::weight_build(car,state.weight_figures);
    view.mass=motorsport::weight_for(view.stock,view.build);
    for(size_t i=0;i<motorsport::catalog.size();++i)
        if(motorsport::catalog[i].opens==motorsport::System::weight&&(car.fitted&motorsport::part_bit(i)))++view.parts;
    return view;
}
#include "gt_auto_plugin.inc"
// A part bought, fitted or taken off, another sheet picked, or GT Auto's work.
void apply_garage(const motorsport::GarageChange& change,bool shop_rule=false) {
    using Kind=motorsport::GarageChange::Kind;
    if(change.kind!=Kind::part&&change.kind!=Kind::sheet){
        apply_auto(change,shop_rule);
        state.garage_view.car=car_record(change.model);
        report_garage(true);
        return;
    }
    if(change.kind==Kind::part&&size_t(change.value)<motorsport::catalog.size()&&!drives_a_car()&&
       !(car_record(change.model).owned&motorsport::part_bit(size_t(change.value)))){
        say("Tuning parts are sold for cars only");return;
    }
    // A part is paid for the first time it is bought for this car.
    int price=0;
    if(change.kind==Kind::part&&money_in_use()&&size_t(change.value)<motorsport::catalog.size()&&
       !(car_record(change.model).owned&motorsport::part_bit(size_t(change.value)))){
        price=motorsport::money::part_price(*state.prices,motorsport::catalog[size_t(change.value)].id,value_of_car()).value_or(0);
        if(!charge(price,shop_rule))return;
    }
    const bool changed=change.kind==Kind::part?
        motorsport::toggle_part(state.garage,change.model,size_t(change.value)):
        motorsport::select_sheet(state.garage,change.model,change.value);
    if(!changed){if(price)refund();return;}
    if(price)(void)motorsport::edit_car(state.garage,change.model,[&](motorsport::CarRecord& r){
        (void)motorsport::record_charge(r,std::string(motorsport::catalog[size_t(change.value)].id),price);});
    save_garage();
    // The page shows it at once.
    state.garage_view.car=car_record(change.model);
    report_garage(true);
}
// Marker enable-shop-test: "token=<run>\nserial=<n>\ndo=<command>\n" does what
// a key on a garage page would: "part <id>", "wash", "repair", "look <shelf>
// <row>", "peek <shelf plus one> <row>" or, for the new shop, "ui open", "ui
// close" or "ui key <action>". For parked checks only.
void shop_test_step(const motorsport::VehicleReading& driver) {
    using Kind=motorsport::GarageChange::Kind;
    std::istringstream in(motorsport::diagnostic_io::shop_request());in.imbue(std::locale::classic());
    std::string token,serial,command;
    if(!std::getline(in,token)||token!="token="+state.token||!std::getline(in,serial)||serial.rfind("serial=",0)!=0||
       !std::getline(in,command)||command.rfind("do=",0)!=0)return;
    uint32_t number{};
    const auto parsed=std::from_chars(serial.data()+7,serial.data()+serial.size(),number);
    if(parsed.ec!=std::errc{}||!number||number==state.test_serial)return;
    // Parked, and only once GT Auto's list for this car has been read.
    if(!(driver.speed_mps>=0.f&&driver.speed_mps<=0.5f)||(state.auto_on&&!state.offer))return;
    state.test_serial=number;
    std::istringstream words(command.substr(3));words.imbue(std::locale::classic());
    std::string what;words>>what;
    motorsport::GarageChange change{};change.model=driver.model;
    if(what=="part"){
        std::string id;words>>id;
        const auto part=motorsport::find_part(id);
        if(!part)return;
        change.kind=Kind::part;change.value=int(*part);
    }else if(what=="wash")change.kind=Kind::wash;
    else if(what=="repair")change.kind=Kind::repair;
    else if(what=="look"){change.kind=Kind::look;words>>change.value>>change.row;}
    else if(what=="ui"){
        std::string part;int action{};words>>part;
        if(!state.shop)return;
        if(part=="open")(void)state.shop->start();
        else if(part=="close")state.shop->close();
        else if(part=="key"&&words>>action&&action>0&&action<=int(motorsport::shopui::Action::camera))
            state.shop->press(motorsport::shopui::Action(action));
        state.shop_ui_reported={};
        return;
    }else if(what=="peek"){words>>state.test_peek.first>>state.test_peek.second;return;}
    else return;
    apply_garage(change);
}
// What the garage pages know of the car the player sits in.
void see_car(const std::optional<motorsport::VehicleReading>& driver,bool foreground,bool shown) {
    motorsport::GarageView view{};
    view.systems=state.garage_view.systems;view.file_ok=state.garage_ok;
    if(driver){
        view.available=true;view.model=driver->model;
        view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
        view.car=car_record(driver->model);
        // A part for four wheel drive only goes on a car with both ends driven.
        if(state.manual)if(auto* backend=state.manual->ready_backend())
            if(const auto driven=backend->observe_driven(driver->vehicle))view.four_wheel=driven->front&&driven->rear;
    }
    view.no_parts=driver&&!drives_a_car();
    if(money_in_use()){
        view.prices=state.prices;view.balance=state.balance.value_or(motorsport::money::Balance{});view.car_value=value_of_car();
    }
    // The new shop reads the car's parts itself and has no use for the lists.
    const bool listed=state.offer&&driver&&state.offer->model==driver->model;
    if(driver&&state.auto_on&&(listed||(state.shop&&state.shop->open()))){
        if(listed)view.offer=state.offer;
        view.fitted_items=state.fitted_items;
        // A part only being looked at is not what the car came with.
        if(state.preview)view.fitted_items[state.preview->slot]=state.preview->before;
        if(state.preview&&state.preview->with)view.fitted_items[state.preview->with_slot]=state.preview->with_before;
        if(state.condition){
            view.dirty=motorsport::gtauto::is_dirty(*state.condition);
            view.engine_hurt=motorsport::gtauto::engine_hurt(*state.condition);
            view.body_hurt=motorsport::gtauto::body_hurt(*state.condition);
        }
    }
    view.message=state.shop_message;
    state.garage_view=view;
    (void)state.garage_menu.update(motorsport::MenuKey::none,foreground,shown,view);
}
#include "shop_plugin.inc"
#include "pad_plugin.inc"
#include "drive_camera_plugin.inc"
#include "hud_plugin.inc"
#include "wheel_plugin.inc"
#include "wheel_snapshot.inc"
// The settings page the garage is on is the one of the five that shows.
void show_page(std::optional<motorsport::System> page) {
    using motorsport::System;
    const auto follow=[&page](auto& menu,System system){if(page==system)menu.open();else menu.close();};
    follow(state.gears,System::gears);follow(state.diffs,System::differential);follow(state.tyre_menu,System::tyres);
    follow(state.brake_menu,System::brakes);follow(state.suspension_menu,System::suspension);
    follow(state.engine_menu,System::engine);follow(state.weight_menu,System::weight);follow(state.aero_menu,System::aero);follow(state.centre_menu,System::centre);
    follow(state.aid_menu,System::aids);
}
// Dragging on the graph is followed on every tick, not at the sampling rate.
void graph_mouse() {
    if(!state.manual||!state.gears.panel().visible)return;
    const auto revision=state.gears.panel().revision;
    const auto change=state.gears.pointer(motorsport::poll_graph_pointer(),gear_view());
    if(change&&motorsport::set_gear_setting(state.garage,change->model,change->setup)){save_garage();state.gears.refresh(gear_view());}
    if(change||revision!=state.gears.panel().revision)publish();
}
void VISE_CALL on_tick(void*,double tick_seconds) {
    std::unique_lock lock(guard,std::try_to_lock);
    if (!lock.owns_lock()||state.stopping) return;
    try {
        namespace io=motorsport::diagnostic_io;
        using motorsport::MenuKey;using motorsport::System;
        sample_contacts();
        wheel_frame(Clock::now());
        pad_frame(Clock::now());
        if(state.manual)state.manual->frame();
        graph_mouse();
        const auto now=Clock::now();
        shop_frame(now);
        drive_camera_frame(now);
        hud_frame(now);
        if(state.last_sample!=Clock::time_point{}&&now-state.last_sample<100ms&&!state.pad_keys)return;
        state.last_sample=now;
        auto input=state.overlay?motorsport::poll_menu_input():motorsport::MenuInput{};
        // The new menu's switch counts as the gearbox's own key.
        if(std::exchange(state.manual_asked,false))input.manual_keys|=1u;
        input.manual_keys|=std::exchange(state.pad_keys,0u);
        motorsport::set_menu_clutch_key(state.manual?state.manual->clutch_key():0);
        const bool enabled=io::present(L"enable-diagnostics")&&!io::failed();
        watch_garage();
        const bool background=enabled&&io::present(L"enable-background-diagnostics");
        const bool menu_enabled=enabled&&io::present(L"enable-handling-menu");
        const bool gear_opt=enabled&&state.manual&&io::present(L"enable-experimental-manual")&&io::present(L"enable-manual-writes")&&!io::present(L"top-speed-cancel");
        const bool diff_opt=enabled&&state.diff&&io::present(L"enable-experimental-differential")&&!io::present(L"top-speed-cancel");
        const bool tyre_opt=enabled&&state.tyres&&io::present(L"enable-experimental-tyres")&&!io::present(L"top-speed-cancel");
        const bool brake_opt=enabled&&state.brakes&&io::present(L"enable-experimental-brakes")&&!io::present(L"top-speed-cancel");
        const bool suspension_opt=enabled&&state.suspension&&io::present(L"enable-experimental-suspension")&&!io::present(L"top-speed-cancel");
        const bool engine_opt=enabled&&state.engine&&!state.part_figures.empty()&&io::present(L"enable-experimental-engine")&&!io::present(L"top-speed-cancel");
        const bool drivetrain_opt=enabled&&state.drivetrain&&io::present(L"enable-experimental-drivetrain")&&!io::present(L"top-speed-cancel");
        const bool drivetrain_record=enabled&&state.drivetrain&&io::present(L"enable-drivetrain-probe")&&!io::present(L"top-speed-cancel");
        const bool weight_opt=enabled&&state.weight&&state.manual&&!state.weight_figures.empty()&&io::present(L"enable-experimental-weight")&&!io::present(L"top-speed-cancel");
        const bool weight_record=enabled&&state.weight&&state.manual&&io::present(L"enable-weight-probe")&&!io::present(L"top-speed-cancel");
        const bool aero_opt=enabled&&state.aero&&state.manual&&io::present(L"enable-experimental-aero")&&!io::present(L"top-speed-cancel");
        const bool aero_record=enabled&&state.aero&&state.manual&&io::present(L"enable-aero-probe")&&!io::present(L"top-speed-cancel");
        const bool centre_opt=enabled&&state.centre&&state.manual&&io::present(L"enable-experimental-centre")&&!io::present(L"top-speed-cancel");
        const bool centre_record=enabled&&state.centre&&state.manual&&io::present(L"enable-centre-probe")&&!io::present(L"top-speed-cancel");
        // The aids read the car at the calls the differential probe uses.
        const bool aids_opt=enabled&&state.aids&&state.manual&&io::present(L"enable-experimental-aids")&&!io::present(L"enable-diff-probe")&&!io::present(L"top-speed-cancel");
        // Money and GT Auto, each under its own marker.
        state.money_on=enabled&&io::present(L"enable-experimental-money")&&!io::present(L"top-speed-cancel");
        state.auto_on=enabled&&state.manual&&io::present(L"enable-experimental-gtauto")&&!io::present(L"top-speed-cancel");
        state.shop_test=enabled&&state.manual&&io::present(L"enable-shop-test")&&!io::present(L"top-speed-cancel");
        if(!state.shop_test)state.test_peek={};
        // The systems switched on, a bit each in System's order.
        const auto bit=[](bool on,System system){return on?1u<<unsigned(system):0u;};
        const unsigned systems=bit(gear_opt,System::gears)|bit(diff_opt,System::differential)|bit(tyre_opt,System::tyres)|
            bit(brake_opt,System::brakes)|bit(suspension_opt,System::suspension)|bit(engine_opt,System::engine)|
            bit(drivetrain_opt&&!state.drivetrain_figures.empty(),System::drivetrain)|bit(weight_opt,System::weight)|bit(aero_opt,System::aero)|bit(centre_opt,System::centre)|bit(aids_opt,System::aids)|
            (suspension_opt&&!state.suspension_figures.empty()?motorsport::kit_figures_bit:0u)|
            (state.auto_on?motorsport::gt_auto_bit:0u);
        // The new shop takes the setup key once it can be drawn; until then, and
        // without its marker, the key opens the pages below as before.
        state.shop_on=enabled&&systems&&state.manual&&io::present(L"enable-experimental-shop-ui")&&!io::present(L"top-speed-cancel");
        if(state.shop_on&&!state.shop)state.shop.emplace(state.host,motorsport::shopui::ShopUi::Keys{
            [](int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;},key_or_mouse_down},&state.stage);
        // Off: hooks out and the picture given back, so that the mod can be swapped.
        if(!state.shop_on&&state.shop){state.shop->shutdown();state.shop.reset();motorsport::set_shop_open(false);}
        const bool shop_open=state.shop&&state.shop->open();
        const auto shop_system=state.shop?state.shop->system():std::nullopt;
        if(state.shop&&state.shop->ready()&&input.key==MenuKey::gears&&!state.garage_menu.open())input.key=MenuKey::none;
        // The setup key opens and closes the garage; the handling panel's key closes it.
        const auto before=state.garage_menu.system_page();
        state.garage_view.systems=systems;state.garage_view.file_ok=state.garage_ok;
        if(!systems||!input.foreground||input.key==MenuKey::open)state.garage_menu.close();
        else {
            const bool was_open=state.garage_menu.open();
            const auto change=state.garage_menu.update(input.key,input.foreground,input.render_fresh,state.garage_view);
            if(change)apply_garage(*change);
            if(!was_open&&state.garage_menu.open()&&state.menu)state.menu->reset();
        }
        const auto page=state.garage_menu.system_page();
        show_page(page);
        // A key that opened or left a page is not that page's.
        const auto page_key=page&&page==before&&input.key!=MenuKey::gears&&input.key!=MenuKey::back?input.key:MenuKey::none;
        // The system a page of either menu is about: it is read from the car then.
        const auto shown=[&page,&shop_system](System system){return page==system||shop_system==system;};
        const bool gear_page=shown(System::gears),diff_page=shown(System::differential),tyre_page=shown(System::tyres);
        const bool brake_page=shown(System::brakes),suspension_page=shown(System::suspension),engine_page=shown(System::engine);
        const bool weight_page=shown(System::weight),aero_page=shown(System::aero),centre_page=shown(System::centre),aid_page=shown(System::aids);
        // While a garage page is up its keys are not the handling panel's.
        const bool setup_page=state.garage_menu.open()||shop_open;
        if(state.manual)state.manual->gear_page(gear_page);
        const bool menu_demand=state.menu&&menu_enabled&&input.foreground&&!setup_page&&(state.menu->panel().visible||input.key==MenuKey::open);
        const bool pending=state.experimental&&state.experimental->pending();
        const bool file_demand=enabled&&state.experimental&&!io::present(L"top-speed-cancel")&&
            ((io::present(L"top-speed-request.txt")&&state.experimental->file_trial_available())||
             (io::present(L"validation-request.txt")&&state.experimental->validation_available()));
        if(io::failed()&&state.experimental)state.experimental->request_abort();
        const bool tune_demand=background||menu_demand||pending||file_demand;
        const bool manual_opt=enabled&&state.manual&&io::present(L"enable-experimental-manual")&&!io::present(L"top-speed-cancel");
          const bool clutch_probe=state.manual&&state.manual->clutch_probe_demand(manual_opt&&io::present(L"enable-clutch-probe"));
        const bool manual_demand=manual_opt&&!tune_demand&&
              (clutch_probe||io::present(L"enable-manual-test")||io::present(L"enable-manual-road-test")||(input.foreground&&((input.manual_keys&1)||state.manual->wants_tick()))||(gear_opt&&state.manual->wants_gears()));
        if(!manual_demand&&state.manual)state.manual->idle();
        if(!tune_demand&&(state.tuning_previous||state.last_profile==Clock::time_point{})){
            if(state.experimental)state.experimental->standby();state.telemetry.reset();
        }
        state.tuning_previous=tune_demand;
        // Passive: it follows the player whether or not the game has focus.
        const bool probe_demand=state.probe&&enabled&&io::present(L"enable-diff-probe")&&!io::present(L"top-speed-cancel");
        if(state.probe&&!probe_demand)state.probe->stop();
        const bool engine_record=state.engine&&enabled&&io::present(L"enable-engine-probe")&&!io::present(L"top-speed-cancel");
        // The synth follows the engine: heard in place of the title's, or as a probe.
        const bool audio_aloud=io::present(L"enable-engine-audio");
        const bool audio_demand=state.audio&&state.engine&&state.manual&&enabled&&(audio_aloud||io::present(L"enable-engine-audio-probe"))&&!io::present(L"top-speed-cancel");
        if(state.audio&&!audio_demand)state.audio->idle();
        const bool aids_demand=aids_opt&&(aid_page||state.aids->wants_tick());
        if(state.aids&&!aids_demand)state.aids->idle();
        // The torque cut goes by the engine's calls and the braking by the
        // brakes', so each follows its system's switch.
        const bool traction=aids_demand&&state.engine&&io::present(L"enable-experimental-engine")&&state.aids->traction();
        const bool stability=aids_demand&&brake_opt&&state.aids->stability();
        const bool wearing=aids_demand&&tyre_opt&&state.aids->wearing();
        // The car's figures need its swept curve while the garage's own pages are up.
        // The probe works them out with no page up, and lists every part's effect.
        const bool figures_probe=enabled&&state.engine&&state.manual&&io::present(L"enable-figures-probe")&&!io::present(L"top-speed-cancel");
        const bool figures_demand=figures_probe||(enabled&&state.engine&&state.manual&&((state.garage_menu.open()&&!page)||shop_open)&&
                                  io::present(L"enable-experimental-figures")&&!io::present(L"top-speed-cancel"));
        const bool engine_demand=engine_record||audio_demand||traction||figures_demand||(engine_opt&&(engine_page||state.engine->wants_tick()));
        if(state.engine&&!engine_demand)state.engine->idle();
        // Like the gear ratios, a saved setup stays in use with or without focus.
        const bool diff_demand=diff_opt&&(diff_page||state.diff->wants_tick());
        if(state.diff&&!diff_demand)state.diff->idle();
        const bool tyre_demand=tyre_opt&&(tyre_page||state.tyres->wants_tick()||wearing);
        if(state.tyres&&!tyre_demand)state.tyres->idle();
        const bool brake_demand=stability||(brake_opt&&(brake_page||state.brakes->wants_tick()));
        if(state.brakes&&!brake_demand)state.brakes->idle();
        const bool suspension_demand=suspension_opt&&(suspension_page||state.suspension->wants_tick());
        if(state.suspension&&!suspension_demand)state.suspension->idle();
        const bool drivetrain_demand=drivetrain_record||(drivetrain_opt&&state.drivetrain->wants_tick());
        if(state.drivetrain&&!drivetrain_demand)state.drivetrain->idle();
        const bool weight_demand=weight_record||(weight_opt&&(weight_page||state.weight->wants_tick()));
        if(state.weight&&!weight_demand)state.weight->idle();
        const bool aero_demand=aero_record||(aero_opt&&(aero_page||state.aero->wants_tick()));
        if(state.aero&&!aero_demand)state.aero->idle();
        const bool centre_demand=centre_record||(centre_opt&&(centre_page||state.centre->wants_tick()));
        if(state.centre&&!centre_demand)state.centre->idle();
        const bool native_opt=engine_opt&&state.manual&&io::present(L"enable-experimental-native-parts");
        if(!native_opt){motorsport::EffectFilter::stop();state.wanted_build={};state.built={};}
        // Every car the player sits in has the game's power parts left out.
        const bool native_demand=native_opt;
        const bool parts_demand=enabled&&state.manual&&io::present(L"enable-parts-probe");
        if(!parts_demand){state.parts_catalog=false;state.parts_model=0;state.car_list={};}
        const bool nitrous_demand=enabled&&state.manual&&io::present(L"enable-nitrous-probe");
        if(!nitrous_demand)write_nitrous();
        // A chosen look is put back on its car, and a part only looked at taken off.
        const bool look_demand=state.auto_on&&(state.preview||state.put_back||state.bought||
            std::any_of(state.garage.begin(),state.garage.end(),[](const auto& car){return !car.second.looks.empty();}));
        const bool contacts=!state.map_validated&&enabled&&state.manual&&state.contact_frames<motorsport::contact::frame_limit&&
            io::present(L"enable-wheel-samples")&&!io::present(L"top-speed-cancel");
        const bool demand=contacts||state.shop_on||state.hud_on||state.pad_on||look_demand||state.shop_test||tune_demand||manual_demand||probe_demand||engine_demand||diff_demand||tyre_demand||brake_demand||suspension_demand||drivetrain_demand||weight_demand||aero_demand||centre_demand||setup_page||parts_demand||native_demand||nitrous_demand||aids_demand;
        const auto gear_input=[&input,page_key]{
            if(!state.manual)return;
            const auto change=state.gears.update(page_key,input.foreground,input.render_fresh,gear_view());
            if(change&&motorsport::set_gear_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto diff_input=[&input,page_key]{
            if(!state.diff)return;
            const auto change=state.diffs.update(page_key,input.foreground,input.render_fresh,diff_view());
            if(change&&motorsport::set_diff_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto tyre_input=[&input,page_key]{
            if(!state.tyres)return;
            const auto change=state.tyre_menu.update(page_key,input.foreground,input.render_fresh,tyre_view());
            if(change&&motorsport::set_tyre_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto brake_input=[&input,page_key]{
            if(!state.brakes)return;
            const auto change=state.brake_menu.update(page_key,input.foreground,input.render_fresh,brake_view());
            if(change&&motorsport::set_brake_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto engine_input=[&input,page_key]{
            if(!state.engine)return;
            const auto change=state.engine_menu.update(page_key,input.foreground,input.render_fresh,engine_view());
            if(change&&motorsport::set_engine_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto weight_input=[&input,page_key]{
            if(!state.weight)return;
            const auto change=state.weight_menu.update(page_key,input.foreground,input.render_fresh,weight_view());
            if(change&&motorsport::set_weight_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto aero_input=[&input,page_key]{
            if(!state.aero)return;
            const auto change=state.aero_menu.update(page_key,input.foreground,input.render_fresh,aero_view());
            if(change&&motorsport::set_aero_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto centre_input=[&input,page_key]{
            if(!state.centre)return;
            const auto change=state.centre_menu.update(page_key,input.foreground,input.render_fresh,centre_view());
            if(change&&motorsport::set_centre_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto aid_input=[&input,page_key]{
            if(!state.aids)return;
            const auto change=state.aid_menu.update(page_key,input.foreground,input.render_fresh,aid_view());
            if(change&&motorsport::set_aid_setting(state.garage,change->model,change->setup))save_garage();
        };
        const auto suspension_input=[&input,page_key]{
            if(!state.suspension)return;
            const auto change=state.suspension_menu.update(page_key,input.foreground,input.render_fresh,suspension_view());
            if(change&&motorsport::set_suspension_setting(state.garage,change->model,change->setup,
                   motorsport::suspension_kit(car_record(change->model),state.suspension_figures)))save_garage();
        };
        if(!demand){
            if(state.menu&&state.menu->panel().visible)state.menu->reset();
            publish();report_garage();
            ++state.idle_ticks;profile(now,false);return;
        }
        // Every tick, for the drain's sake; everything else keeps its own pace.
        if(nitrous_demand&&state.map_validated)record_nitrous();
        if(!background&&!pending&&!file_demand&&input.key==MenuKey::none&&!input.manual_keys&&
            state.last_demand!=Clock::time_point{}&&now-state.last_demand<(shop_open?100ms:250ms))return;
        state.last_demand=now;
        motorsport::VehicleResolver resolver(state.host);
        if(!state.map_validated){
            if(state.last_probe!=Clock::time_point{}&&now-state.last_probe<2s)return;
            state.last_probe=now;
            if(!resolver.native_map_matches())return;
            state.map_validated=true;state.host.log(VISE_LOG_INFO,"motorsport: read-only native map matched");
        }
        const auto begin=Clock::now();
        auto driver=resolver.read_driver_vehicle(background);
        const uint64_t model=driver?driver->model:0;
        // A menu over a moving car leaves it steerable.
        motorsport::set_menu_car_moving(driver&&driver->speed_mps>0.5f);
        // From here on a car is named by its garage key.
        if(driver&&state.manual)if(auto* backend=state.manual->ready_backend()){driver->model=car_of(*driver,*backend);note_driven(*driver);}
        state.resolver_max_us=std::max(state.resolver_max_us,elapsed_us(begin));
        state.real_model=model;
        if(driver&&state.manual&&(setup_page||look_demand||state.shop_test))if(auto* backend=state.manual->ready_backend()){
            shop_tick(*driver,*backend,now,input.render_fresh);
            if(state.shop_test)shop_test_step(*driver);
        }
        state.shop_seen_car=driver&&driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;state.shop_seen_at=now;
        state.shop_seen_vehicle=driver?driver->vehicle:vise::NativeHandle{};
        if(state.shop_on&&driver&&state.manual)if(auto* backend=state.manual->ready_backend()){
            name_shop_car();
            // Where the title's code is, before any page has asked: its shop is watched for.
            if(!state.shop_image)if(const auto at=backend->observe_parts(driver->vehicle))state.shop_image=at->image;
            if(!state.shop->ready())if(const auto at=backend->observe_parts(driver->vehicle))(void)state.shop->prepare(at->image,GetTickCount64());
        }
        report_shop_ui(now);
        report_shop(now);
        if(setup_page)see_car(driver,input.foreground,input.render_fresh);
        const auto tuning_start=Clock::now();
        if(tune_demand&&state.experimental)state.experimental->tick(now,driver);
        state.tuning_max_us=std::max(state.tuning_max_us,elapsed_us(tuning_start));
        if(manual_demand&&state.manual){const auto manual_start=Clock::now();state.manual->tick(driver,input.foreground,input.manual_keys,false);++state.manual_ticks;state.manual_max_us=std::max(state.manual_max_us,elapsed_us(manual_start));}
        if(probe_demand&&state.manual){
            motorsport::ProbeTarget target{};
            if(auto* backend=state.manual->ready_backend();backend&&driver){
                if(const auto wheels=backend->observe_wheels(driver->vehicle))
                    target={wheels->image,wheels->component,wheels->first_wheel,0};
                // The surest sign of the car: the gearbox the manual hook goes by.
                if(const auto gears=backend->observe_manual_target(driver->vehicle)){target.image=gears->image;target.gearbox=gears->gearbox;}
            }
            state.probe->tick(target,driver?driver->speed_mps:0.f,driver?driver->model:0);
        }
        // First: the engine and brake hooks take what it finds the car needs.
        if(aids_demand)state.aids->tick(driver,state.manual->ready_backend(),
                                        motorsport::in_use(car_record(driver?driver->model:0)).tyres,
                                        io::present(L"enable-test-fuel"));
        // For the tank checks: the engine an empty tank stopped, started again,
        // once each time the marker appears.
        if(const bool marked=io::present(L"enable-test-engine-start");marked!=state.test_engine_start){
            state.test_engine_start=marked;
            vise::NativeCall c;
            if(marked&&driver&&c.push_handle(driver->vehicle)&&c.push_bool(true)&&c.push_bool(true)&&c.push_bool(false))
                (void)state.host.invoke_native(vise::natives::VEHICLE::SET_VEHICLE_ENGINE_ON,c);
        }
        if(engine_demand)state.engine->tick(driver,state.manual?state.manual->ready_backend():nullptr,state.manual&&state.manual->hud().active,
                                            engine_record||figures_demand,engine_opt,audio_demand,traction);
        if(figures_demand)update_figures(driver,now,figures_probe);else {state.figures={};state.facts.reset();}
        if(audio_demand)state.audio->tick(driver,model,state.manual->ready_backend(),engine_opt?state.engine->forced():motorsport::Forced{},audio_aloud);
        if(diff_demand)state.diff->tick(driver,state.manual?state.manual->ready_backend():nullptr);
        if(tyre_demand)state.tyres->tick(driver,state.manual?state.manual->ready_backend():nullptr,wearing);
        if(brake_demand){
            // A tyre grade in use changes what reference sizes the brakes for.
            motorsport::TyreSetup grades{};
            if(state.tyres&&state.tyres->view().applied)grades=state.tyres->view().setup;
            state.brakes->tick(driver,state.manual?state.manual->ready_backend():nullptr,grades,stability);
        }
        if(suspension_demand)state.suspension->tick(driver,state.manual?state.manual->ready_backend():nullptr,
                                                    io::present(L"enable-experimental-alignment"));
        if(drivetrain_demand)state.drivetrain->tick(driver,state.manual?state.manual->ready_backend():nullptr,drivetrain_record,drivetrain_opt,engine_opt);
        // A car that has burnt fuel is that much lighter.
        if(state.weight&&state.aids)state.weight->lighten(state.aids->view().model,aids_demand?state.aids->burnt_kg():0);
        if(weight_demand)state.weight->tick(driver,state.manual->ready_backend(),weight_opt);
        if(aero_demand)state.aero->tick(driver,state.manual->ready_backend(),aero_record,aero_opt);
        if(centre_demand)state.centre->tick(driver,state.manual->ready_backend(),centre_opt);
        if(parts_demand&&driver)if(auto* backend=state.manual->ready_backend()){probe_parts(*driver,*backend);try_part(*driver);list_cars(*driver,*backend);}
        if(native_demand&&driver)if(auto* backend=state.manual->ready_backend())pair_parts(*driver,*backend);
        if(gear_page)gear_input();
        if(diff_page)diff_input();
        if(tyre_page)tyre_input();
        if(brake_page)brake_input();
        if(suspension_page)suspension_input();
        if(engine_page)engine_input();
        if(weight_page)weight_input();
        if(aero_page)aero_input();
        if(centre_page)centre_input();
        if(aid_page)aid_input();
        show_shop();
        report_garage();
        if(state.menu&&state.experimental&&tune_demand){
            const bool parked=driver&&driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            const auto cmd=state.menu->update(now,setup_page?MenuKey::none:input.key,input.foreground&&menu_enabled,input.render_fresh,parked,
                state.experimental->menu_view(now),input.rendered_revision);
            if(cmd.cancel)state.experimental->request_restore();
            if(cmd.cancel_validation)state.experimental->request_abort();
            if(cmd.rearm)state.experimental->rearm_menu(now,driver);
            if(cmd.save)state.experimental->save_menu_preset(now,driver,*cmd.save);
            if(cmd.request)state.experimental->start_menu_trial(now,driver,*cmd.request);

        }
        publish();
        if(background&&!state.telemetry_failed&&motorsport::diagnostic_io::present(L"enable-trace-logs")){
            const double seconds=std::chrono::duration<double>(now-state.start).count();
            const double tick_ms=std::isfinite(tick_seconds)&&tick_seconds>=0?tick_seconds*1000:0;
            if(const auto row=state.telemetry.ingest(seconds,tick_ms,driver))write_row(*row);
        }
        if(state.telemetry_failed&&state.experimental)state.experimental->request_abort();
        const auto us=elapsed_us(begin);++state.demand_ticks;if(us>16000)++state.slow_ticks;state.demand_max_us=std::max(state.demand_max_us,us);
        profile(now,true);
    } catch (...) {
        state.telemetry_failed=true;
        if(state.experimental)state.experimental->request_abort();
        state.host.log(VISE_LOG_WARN,"motorsport: diagnostic exception; logging disabled, trial cancel requested");
    }
}
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host,vise_plugin_info_v1* info) {
    const vise::Host api(host);
    if (const auto status=api.check(); status!=VISE_OK) return status;
    if (const auto status=vise::fill_info(info,"larp-motorsport","0.39.6","Motorsport reference-style manual gearbox, clutch, revs, and a garage with tuning parts and settings sheets");
        status!=VISE_OK) return status;
    try {
        const auto path=motorsport::plugin_install_path(own_path());
        if (path.empty()) return VISE_ERR_INTERNAL;
        const auto dir=path.parent_path()/"larp-motorsport";
        // Separate explicit opt-in; no callbacks or native calls by default.
        if (!std::filesystem::is_regular_file(dir/"enable-diagnostics")) {
            api.log(VISE_LOG_INFO,"motorsport: disabled (diagnostics not opted in)");
            return VISE_OK;
        }
        // Larp says where the title is in game-dir.txt and its file is hashed.
        // Another launcher keeps no such file: then the title is known by its
        // image in memory (header and code bytes at fixed places), which is
        // there before the loader starts plugins.
        if (!motorsport::verified_title_file(path)) {
            if (!motorsport::TopSpeedBackend::locate_image()) {
                const auto why="motorsport: title fingerprint mismatch; diagnostics disabled: "+
                    motorsport::TopSpeedBackend::image_report();
                api.log(VISE_LOG_WARN,why);
                return VISE_OK;
            }
            api.log(VISE_LOG_INFO,"motorsport: title recognised by its image in memory");
        }
        const auto run_id=std::chrono::system_clock::now().time_since_epoch().count();
        const auto filename=std::string("telemetry-")+std::to_string(GetCurrentProcessId())+
                            "-"+std::to_string(run_id)+".csv";
        {
            std::lock_guard lock(guard);
            state.host=api;
            state.stopping=false;
            state.telemetry_failed=false;
            state.map_validated=false;
            state.start=Clock::now();state.contact_frames=0;state.contact_recording=false;state.water_natives.reset();state.contacts={};state.contact_tick=state.contact_report=0;
            state.last_sample={};
            state.last_probe={};
            state.telemetry=motorsport::Telemetry{};
            state.tuning_previous=false;state.last_demand={};state.last_profile={};
            state.idle_ticks=state.demand_ticks=state.slow_ticks=state.resolver_max_us=state.tuning_max_us=state.manual_max_us=state.manual_ticks=state.demand_max_us=0;
            state.experimental.reset();
            state.menu.reset();
            state.gears={};state.overlay=false;
            state.diffs={};state.tyre_menu={};state.brake_menu={};state.suspension_menu={};
            state.garage={};state.garage_ok=true;state.garage_menu={};state.garage_view={};state.engine_menu={};state.weight_menu={};state.aero_menu={};state.centre_menu={};state.aid_menu={};
            state.car_list={};state.parts_catalog=false;state.parts_seen={};state.parts_model=0;state.parts_figures.clear();state.parts_serial=0;
            state.pairs.clear();state.pairs_ok=true;state.pair_called=0;state.pair_status.clear();
            state.offers_kit=0;state.offers.clear();state.wanted_build={};state.built={};state.wanted_seen=state.wanted_at=0;state.refreshed=false;
            state.rebuild_turned=false;state.pair_vehicle={};state.keyed_vehicle={};state.keyed_model=state.car_key=0;state.driven_vehicle={};state.driven_key=0;
            state.item_slot.clear();
            state.prices.reset();state.car_values={};state.money_on=state.auto_on=state.names_asked=false;state.balance.reset();
            state.offer.reset();state.condition.reset();state.damage.reset();state.worn.clear();state.worn_known.clear();state.on_car.clear();state.preview.reset();state.fitted_items.clear();state.looks_tried.clear();
            state.put_back.reset();state.bought.reset();state.shop_component=state.shop_image=0;
            state.hud={};state.perf_timer={};state.perf_traffic={};state.perf_clear_traffic=false;state.perf_rows=0;state.hud_car={};state.hud_on=state.hud_shown=state.hud_loaded=state.hud_away=false;
            state.wheel_keys.release_all();
            state.wheel_steering.idle();state.wheel_physics.idle();state.telemetry_udp.close();state.telemetry_udp_port=0;
            state.wheel.reset();state.wheel_pilot.reset();state.wheel_controls={};state.wheel_ui_ctrl.reset();state.wheel_ui={};
            state.wheel_prev_buttons.reset();state.wheel_last_btn=0;state.wheel_pending_paddle=0;state.wheel_pending_paddle_at=0;state.wheel_open_shop=false;state.wheel_paused=false;state.wheel_reversing=false;state.wheel_kbm=false;state.wheel_pad_actions=0;state.exhaust_pops.reset();state.wheel_car={};
            state.wheel_model=0;state.wheel_wheeled=false;state.wheel_is_bike=false;state.wheel_lever=100;state.wheel_gear=-1;state.wheel_shifts=state.wheel_test_ticks=state.wheel_test_turned=0;state.wheel_test_angle=state.wheel_road_deg=0.f;state.wheel_reported={};
            state.hud_heading_car={};state.hud_cuts=state.hud_brakings=state.hud_max_us=state.hud_sum_us=state.hud_worst_us=state.hud_draws=0;
            state.hud_ticked=state.hud_checked=state.hud_measured=state.hud_saved=state.hud_reported={};
            state.drive_keys={};state.drive_camera={};state.drive_lean={};state.drive_seats.clear();state.drive_seats_loaded=state.drive_seats_dirty=false;state.drive_seats_saved={};state.drive_first_person=false;state.drive_model=0;state.drive_head_car={};state.drive_head.reset();state.map_image=0;state.map_set.reset();
            state.shop_message.clear();state.shop_vehicle=state.looks_vehicle={};state.shop_vehicle_key=state.real_model=0;
            state.car_kit=state.preview_wanted=state.preview_with=0;state.offer_tries=0;
            state.shop.reset();state.shop_on=state.shop_key_down=state.shop_seen_car=false;state.shop_seen_vehicle={};
            state.shop_parts.reset();state.shop_parts_kit=state.shop_reading_kit=0;state.shop_extras.reset();state.shop_discounts.clear();state.shop_worn.clear();state.shop_place=nullptr;state.shop_asked={};state.game_shop=state.game_shop_shown=false;state.shop_card.reset();state.exit_frames=0;state.shop_parts_tries=0;state.last_paid={};
            state.car_names.clear();state.shop_finishes.reset();state.shop_named=0;state.shop_maker.clear();state.shop_car_name.clear();
            state.shop_seen_at=state.shop_parts_read=state.shop_ui_reported={};
            state.shop_test=false;state.test_serial=0;state.test_peek={};state.kind_model=0;state.kind_car=true;
            state.balance_read=state.shop_said=state.condition_read=state.items_read=state.offer_built=state.looks_called=
                state.preview_since=state.shop_reported={};
            state.part_figures.clear();state.drivetrain_figures.clear();state.weight_figures.clear();state.suspension_figures.clear();
            state.garage_file_version=0;state.garage_reported=0;state.garage_unread.clear();
            state.dir=dir;state.token=std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id);
            state.manual.emplace(api,dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            state.probe.emplace(dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            state.engine.emplace(dir,state.token);
            state.drivetrain.emplace(dir,state.token);
            state.weight.emplace(dir,state.token);
            state.aero.emplace(dir,state.token);
            state.centre.emplace(dir,state.token);
            state.aids.emplace(dir,state.token);
            state.audio.emplace(dir,state.token);
            motorsport::set_menu_sound_key(state.audio->key());
            state.diff.emplace(dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            state.tyres.emplace(dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            state.brakes.emplace(dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            state.suspension.emplace(dir,std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id));
            motorsport::clear_menu_panel();
            if (std::filesystem::is_regular_file(dir/"enable-experimental-top-speed")) {
                const auto token=std::to_string(GetCurrentProcessId())+"-"+std::to_string(run_id);
                state.experimental.emplace(api,dir,token);
                state.menu_marker=dir/"enable-handling-menu";
                if(std::filesystem::is_regular_file(state.menu_marker))state.menu.emplace();
                api.log(VISE_LOG_WARN,"motorsport: experimental top-speed readback opted in; explicit fresh request still required");
            }
            state.csv=dir/filename;state.profile=dir/"performance-status.txt";
            if(!motorsport::diagnostic_io::start(dir))return VISE_ERR_INTERNAL;
            if(!motorsport::diagnostic_io::replace(state.csv,"session,elapsed_s,tick_dt_ms,vehicle_lo_hex,vehicle_hi_hex,model_hex,speed_mps,speed_kmh,world_vx,world_vy,world_vz,forward_x,forward_y,forward_z,estimated_longitudinal_g,estimated_lateral_g_left,estimated_yaw_rad_s\n")){
                motorsport::diagnostic_io::stop();return VISE_ERR_INTERNAL;
            }
            // Reads files, so here rather than on a tick. Without a garage yet,
            // the setup files of before are taken over.
            if(const auto text=motorsport::read_setup_file(dir/"ref-parts.txt",motorsport::max_part_file)){
                if(auto figures=motorsport::read_part_figures(*text))state.part_figures=std::move(*figures);
                else api.log(VISE_LOG_WARN,"motorsport: ref-parts.txt cannot be read; no engine parts");
            }
            if(const auto text=motorsport::read_setup_file(dir/"ref-drivetrain.txt",motorsport::max_drivetrain_file)){
                if(auto figures=motorsport::read_drivetrain_figures(*text))state.drivetrain_figures=std::move(*figures);
                else api.log(VISE_LOG_WARN,"motorsport: ref-drivetrain.txt cannot be read; no drivetrain parts");
            }
            if(const auto text=motorsport::read_setup_file(dir/"ref-weight.txt",motorsport::max_weight_file)){
                if(auto figures=motorsport::read_weight_figures(*text))state.weight_figures=std::move(*figures);
                else api.log(VISE_LOG_WARN,"motorsport: ref-weight.txt cannot be read; no weight parts");
            }
            if(const auto text=motorsport::read_setup_file(dir/"ref-suspension.txt",motorsport::max_kit_file)){
                if(auto figures=motorsport::read_suspension_kits(*text))state.suspension_figures=std::move(*figures);
                else api.log(VISE_LOG_WARN,"motorsport: ref-suspension.txt cannot be read; only the full suspension kit");
            }
            if(const auto text=motorsport::read_setup_file(dir/"ref-prices.txt",motorsport::money::max_price_file)){
                if(auto prices=motorsport::money::read_prices(*text))
                    state.prices=std::make_shared<const motorsport::money::Prices>(std::move(*prices));
                else api.log(VISE_LOG_WARN,"motorsport: ref-prices.txt cannot be read; nothing costs money");
            }
            if(const auto text=motorsport::read_setup_file(dir/"car-values.txt",motorsport::money::max_value_file)){
                if(auto values=motorsport::money::read_car_values(*text))state.car_values=std::move(*values);
                else api.log(VISE_LOG_WARN,"motorsport: car-values.txt cannot be read; cars have no price");
            }
            if(const auto text=motorsport::read_setup_file(dir/"car-names.txt",motorsport::shopui::max_name_file))
                state.car_names=motorsport::shopui::read_car_names(*text);
            if(const auto text=motorsport::read_setup_file(dir/"finishes.txt",motorsport::swatches::max_list)){
                if(auto found=motorsport::swatches::read_pictures(*text))state.shop_finishes=std::make_shared<const motorsport::swatches::Pictures>(std::move(*found));
                else api.log(VISE_LOG_WARN,"motorsport: finishes.txt cannot be read; colours are drawn plain");
            }
            if(!state.cash.bind(api))api.log(VISE_LOG_WARN,"motorsport: the loader has no cash command; nothing costs money");
            if(const auto text=motorsport::read_setup_file(dir/"gtauto-preview.txt",16384))read_preview(*text);
            if(const auto text=motorsport::read_setup_file(dir/"native-parts-v2.txt",motorsport::parts::max_pairs_file)){
                if(auto pairs=motorsport::parts::read_pairs(*text))state.pairs=std::move(*pairs);
                else {state.pairs_ok=false;api.log(VISE_LOG_WARN,"motorsport: native-parts-v2.txt cannot be read; no game parts are fitted or removed");}
            }
            auto garage=motorsport::load_garage(dir);
            state.garage=std::move(garage.cars);state.garage_ok=garage.file_ok;state.garage_unread=garage.unread;
            if(garage.imported)save_garage();else use_garage();
            if(!garage.file_ok)api.log(VISE_LOG_WARN,"motorsport: garage-v1.txt cannot be read; nothing is saved over it");
            if(!garage.unread.empty())api.log(VISE_LOG_WARN,"motorsport: an old setup file could not be read; see garage-status.txt");
            report_garage(true);
        }
        if (const auto status=api.register_tick(&on_tick,nullptr,&state.tick); status!=VISE_OK) {
            std::lock_guard lock(guard);
            motorsport::diagnostic_io::stop();
            state.experimental.reset();
            state.menu.reset();
            return status;
        }
        state.registered=true;
        // The gearbox page needs the overlay whether or not the handling panel is opted in.
        state.overlay=motorsport::start_menu_overlay(dir);
        if(!state.overlay)api.log(VISE_LOG_WARN,"motorsport: host overlay client unavailable; editing remains blocked");
        api.log(VISE_LOG_INFO,"motorsport: standby; F8 or explicit diagnostic demand only");
        return VISE_OK;
    } catch (...) {
        return VISE_ERR_INTERNAL;
    }
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (state.host.get()!=host) return;
    {
        std::lock_guard lock(guard);
        if (state.experimental) state.experimental->shutdown_notice();
        if(state.shop)state.shop->shutdown();
        // The kit the dashboard shares with the shop, the map's heading and the metres not yet kept.
        state.perf_traffic.release(state.host);
        turn_map(false);
        state.stage.release();
        if(state.hud.travelled_changed)(void)motorsport::diagnostic_io::replace(state.dir/"odometer-v1.txt",motorsport::hud::write_travelled(state.hud.travelled));
        if(state.drive_seats_dirty)(void)motorsport::diagnostic_io::replace(state.dir/"seats-v1.txt",motorsport::drive::write_seat_book(state.drive_seats));
        motorsport::set_shop_open(false);
        if(state.probe)state.probe->stop();
        if(state.audio)state.audio->idle();
        if(state.drivetrain)state.drivetrain->idle();
        if(state.weight)state.weight->idle();
        if(state.aero)state.aero->idle();
        if(state.centre)state.centre->idle();
        if(state.aids)state.aids->idle();
        if(state.engine)state.engine->idle();
        motorsport::EffectFilter::stop();
        if(state.diff)state.diff->idle();
        if(state.tyres)state.tyres->idle();
        if(state.brakes)state.brakes->idle();
        if(state.suspension)state.suspension->idle();
        // Lets go of the wheel: no force stays on it.
        state.telemetry_udp.close();
        wheel_off();
        if(state.manual)state.manual->shutdown();
        state.stopping=true;
        motorsport::clear_menu_panel();
    }
    if (state.registered) {
        state.host.unregister_tick(state.tick);
        state.registered=false;
    }
    motorsport::stop_menu_overlay();
    std::lock_guard lock(guard);
    motorsport::diagnostic_io::stop();
    if(state.shop_reading.valid())state.shop_reading.wait();
    state.shop_reading={};
    state.shop.reset();
    state.telemetry.reset();
    state.experimental.reset();
    state.menu.reset();
    state.probe.reset();
    state.audio.reset();
    state.drivetrain.reset();
    state.weight.reset();
    state.aero.reset();
    state.centre.reset();
    state.aids.reset();
    state.engine.reset();
    state.diff.reset();
    state.tyres.reset();
    state.brakes.reset();
    state.suspension.reset();
    state.manual.reset();
    state.host=vise::Host{};
}




