// Expected behaviour comes from docs/REFERENCE_IMPLEMENTATION_PLAN.md step 2 (parts
// unlock settings, three sheets, old setups taken over) and the file format
// described in src/garage.hpp, not from the code under test.
#include "host_overlay_client.hpp"
#include "garage_menu.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <sstream>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
constexpr uint64_t car_a=0x48ae8b3ad2bcf538ULL,car_b=0x1234;
size_t part(const char* id){const auto p=find_part(id);require(p.has_value(),id);return *p;}
GearSetup gears(float final_drive=1.721f){GearSetup u{};u.gears=3;u.final_drive=final_drive;u.ratio={2.76f,1.56f,1.f};return u;}
DiffSetup diff(int accel=60){DiffSetup d{};d.rear={true,10,accel,20};return d;}
SuspensionSetup suspension(){SuspensionSetup s{};s.custom=true;s.front.roll=2;s.rear.roll=2;return s;}

void catalog_checks(){
    std::set<std::string_view> ids;std::set<int> grades;std::set<System> opened;
    for(const auto& p:catalog){
        require(!p.id.empty()&&p.id.find(' ')==std::string_view::npos&&ids.insert(p.id).second,"ids are single words, each once");
        require(!p.name.empty()&&!p.category.empty()&&p.effect.size()<=60&&p.price==0,"named, described, free");
        opened.insert(p.opens);
        require((p.opens==System::tyres)==(p.grade!=0),"only tyres have a grade");
        if(p.grade){require(grades.insert(p.grade).second&&p.name==std::string_view(tyre_grade_table[size_t(p.grade)].name),"Reference grade names");}
    }
    require(grades.size()==11&&opened.size()==size_t(system_count)-1&&!opened.count(System::aids),
            "all eleven grades, and a part for every system but the driving options, which need none");
}
void part_checks(){
    GarageBook cars;
    require(!set_gear_setting(cars,car_a,gears())&&!set_diff_setting(cars,car_a,diff())&&
            !set_suspension_setting(cars,car_a,suspension())&&!set_brake_setting(cars,car_a,{true,5,5})&&
            !set_tyre_setting(cars,car_a,{9,9}),"nothing can be set on a car without parts");
    require(cars.empty(),"and nothing is recorded");

    require(toggle_part(cars,car_a,part("gearbox-full"))&&part_on(cars[car_a],part("gearbox-full")),"fit the transmission");
    require(set_gear_setting(cars,car_a,gears()),"its setting is open");
    require(!set_diff_setting(cars,car_a,diff()),"others are not");
    require(books_in_use(cars).gears.at(car_a)==gears(),"and is what the car drives with");

    require(toggle_part(cars,car_a,part("gearbox-full"))&&!part_on(cars[car_a],part("gearbox-full")),"take it off");
    require(cars[car_a].owned&part_bit(part("gearbox-full")),"still owned");
    require(books_in_use(cars).gears.empty(),"the car has its own gearing");
    require(!set_gear_setting(cars,car_a,gears(3.f)),"locked again");
    require(toggle_part(cars,car_a,part("gearbox-full"))&&books_in_use(cars).gears.at(car_a)==gears(),"what was set comes back with the part");

    require(toggle_part(cars,car_a,part("lsd"))&&set_diff_setting(cars,car_a,diff()),"differential");
    require(toggle_part(cars,car_a,part("suspension-full"))&&set_suspension_setting(cars,car_a,suspension()),"suspension");
    require(toggle_part(cars,car_a,part("brake-balance"))&&set_brake_setting(cars,car_a,{true,7,3}),"brakes");
    const auto books=books_in_use(cars);
    require(books.diffs.at(car_a)==diff()&&books.suspension.at(car_a)==suspension()&&books.brakes.at(car_a)==BrakeSetup{true,7,3},"all in use");
    require(!books.tyres.count(car_a),"no tyres bought");
    require(set_brake_setting(cars,car_a,{false,5,5})&&!books_in_use(cars).brakes.count(car_a),"the car's own brakes again");
    require(!books_in_use(cars).gears.count(car_b),"one car's parts are not another's");
}
void tyre_part_checks(){
    GarageBook cars;
    require(toggle_part(cars,car_a,part("tyre-racing-soft")),"buy Racing Soft");
    require(cars[car_a].sheets[0].tyres==TyreSetup{9,9}&&part_on(cars[car_a],part("tyre-racing-soft")),"on both axles");
    require(owned_grades(cars[car_a])==(1u<<9),"one grade owned");
    require(!set_tyre_setting(cars,car_a,{9,5})&&set_tyre_setting(cars,car_a,{9,0}),"only owned grades, or the car's own");
    require(!part_on(cars[car_a],part("tyre-racing-soft")),"on one axle only is not on the car");
    require(toggle_part(cars,car_a,part("tyre-sports-hard"))&&cars[car_a].sheets[0].tyres==TyreSetup{4,4},"buying another puts it on");
    require(toggle_part(cars,car_a,part("tyre-racing-soft"))&&cars[car_a].sheets[0].tyres==TyreSetup{9,9},"an owned one goes back on");
    require(toggle_part(cars,car_a,part("tyre-racing-soft"))&&cars[car_a].sheets[0].tyres==TyreSetup{},"and comes off");
    require(set_tyre_setting(cars,car_a,{4,9}),"different grades front and rear");
    require(books_in_use(cars).tyres.at(car_a)==TyreSetup{4,9},"in use");
}
void engine_part_checks(){
    GarageBook cars;
    const PartTable figures{{"air-sports",{103,103,103,0,0,0}},{"air-racing",{104,104,104,0,0,0}},{"na-stage-1",{104,104,104,100,100,100}}};
    require(toggle_part(cars,car_a,part("air-sports"))&&toggle_part(cars,car_a,part("na-stage-1")),"fit two");
    require(toggle_part(cars,car_a,part("air-racing"))&&!part_on(cars[car_a],part("air-sports"))&&part_on(cars[car_a],part("air-racing")),
            "one air filter at a time");
    require(part_on(cars[car_a],part("na-stage-1"))&&(cars[car_a].owned&part_bit(part("air-sports"))),"others stay, and the first stays owned");
    auto build=books_in_use(cars,figures).engines.at(car_a);
    require(std::abs(build.torque.high-1.04f*1.04f)<0.0001f&&build.limiter==100,"the parts' figures multiplied");
    require(books_in_use(cars).engines.empty(),"without figures the parts change nothing");
    require(set_engine_setting(cars,car_a,{90})&&books_in_use(cars,figures).engines.at(car_a).limiter==90,"the limiter");
    require(!set_engine_setting(cars,car_a,{40}),"not below 50%");
    select_sheet(cars,car_a,1);
    require(books_in_use(cars,figures).engines.at(car_a).limiter==100,"parts stay on across sheets; the limiter is the sheet's");
    require(set_engine_setting(cars,car_b,{75}),"the limiter needs no part");
    require(books_in_use(cars,figures).engines.at(car_b).limiter==75,"and works alone");
    const auto text=write_garage(cars);
    require(text.find("A engine 90\n")!=std::string::npos&&read_garage(text)==cars,"the limiter is saved by sheet");
    // One forced induction at a time, beside the other parts.
    PartTable forced=figures;forced["turbo-low"]={102,132,120,0,0,0,7,{{{7,39,115},{}}}};forced["supercharger"]={110,135,129,0,0,0,0,{}};
    toggle_part(cars,car_a,part("turbo-low"));
    require(books_in_use(cars,forced).engines.at(car_a).forced.fitted&&part_on(cars[car_a],part("air-racing")),"a turbo beside the air filter");
    toggle_part(cars,car_a,part("supercharger"));
    require(!part_on(cars[car_a],part("turbo-low"))&&books_in_use(cars,forced).engines.at(car_a).forced.charger,"a supercharger replaces it");
    toggle_part(cars,car_a,part("supercharger"));
    require(!books_in_use(cars,forced).engines.at(car_a).forced.fitted,"and comes off");
}
// Plan step 7: the reference's one clutch and one flywheel at a time, the carbon shaft,
// and the revs its engine parts move (its parts' figures add up).
void drivetrain_checks(){
    GarageBook cars;
    const DrivetrainTable figures{{"clutch-single",{97,104,98,100,100}},{"clutch-twin",{94,109,96,100,133}},
        {"flywheel-racing",{80,109,94,100,100}},{"propshaft-carbon",{100,104,92,80,100}}};
    require(toggle_part(cars,car_a,part("clutch-single"))&&toggle_part(cars,car_a,part("clutch-twin")),"two clutches bought");
    require(!part_on(cars[car_a],part("clutch-single"))&&part_on(cars[car_a],part("clutch-twin")),"one clutch at a time");
    require(toggle_part(cars,car_a,part("flywheel-racing"))&&toggle_part(cars,car_a,part("propshaft-carbon"))&&
            part_on(cars[car_a],part("clutch-twin"))&&part_on(cars[car_a],part("flywheel-racing")),"each beside the others");
    const auto build=books_in_use(cars,{},figures).drivetrains.at(car_a);
    require(std::abs(build.engine-0.94f*0.80f)<0.0001f&&std::abs(build.shaft-0.80f)<0.0001f&&
            std::abs(build.capacity-1.33f)<0.0001f,"the parts' figures multiplied");
    require(books_in_use(cars).drivetrains.empty(),"without figures the parts change nothing");
    // The engine parts' rev figures, with no drivetrain part.
    const PartTable engine{{"exhaust-racing",{104,104,104,300,300,300}},{"cat-racing",{103,103,103,200,200,200}},
        {"air-sports",{103,103,103,0,0,0}}};
    require(toggle_part(cars,car_b,part("exhaust-racing"))&&toggle_part(cars,car_b,part("cat-racing"))&&
            toggle_part(cars,car_b,part("air-sports")),"three engine parts");
    const auto revs=books_in_use(cars,engine,figures).drivetrains.at(car_b);
    require(revs.rev_rpm==500&&revs.curve_rpm==500&&revs.engine==1.f&&revs.capacity==1.f,"their revs add up, nothing else");
    require(toggle_part(cars,car_b,part("exhaust-racing"))&&books_in_use(cars,engine,figures).drivetrains.at(car_b).rev_rpm==200,
            "and come off with the part");

    const auto systems=(1u<<system_count)-1;
    const auto rows=category_parts("Drivetrain",systems);
    require(rows.size()==9&&catalog[rows.front()].id=="clutch-single"&&catalog[rows.back()].id=="centre-diff","Reference drivetrain shelf");
    require(category_parts("Drivetrain",1u<<unsigned(System::differential)).size()==1,"without its switch, the differential alone");
    require(settings_systems(systems).size()==size_t(system_count)-1,"no settings page for these parts");
    const auto text=write_garage(cars);
    require(read_garage(text)==cars,"and saved by name");
}
// Plan step 6: the reference's tanks of 5 to 120 s at +30%, the three additives at +5,
// +10 and +20% until the car changes; 30 s to refill is the title's own.
void nitrous_checks(){
    GarageBook cars;
    require(toggle_part(cars,car_a,part("nitro-10")),"a tank, with no figures table");
    require(books_in_use(cars).engines.at(car_a).nitrous_s==10,"ten seconds");
    require(toggle_part(cars,car_a,part("nitro-120"))&&!part_on(cars[car_a],part("nitro-10"))&&
            books_in_use(cars).engines.at(car_a).nitrous_s==120,"one tank at a time");
    require(toggle_part(cars,car_a,part("additive-1"))&&toggle_part(cars,car_a,part("additive-3"))&&
            !part_on(cars[car_a],part("additive-1"))&&part_on(cars[car_a],part("nitro-120")),"one additive, beside the tank");
    const auto build=books_in_use(cars).engines.at(car_a);
    require(std::abs(build.additive-1.2f)<0.0001f&&std::abs(torque_scale(build,300.f,100.f,600.f)-1.2f)<0.0001f,"+20% everywhere on the curve");
    require(!use_up_additive(cars,car_b)&&use_up_additive(cars,car_a)&&!part_on(cars[car_a],part("additive-3"))&&
            part_on(cars[car_a],part("nitro-120")),"the additive is spent, the tank stays");
    require(!use_up_additive(cars,car_a),"only once");

    // The title's part adds 0.45: the reference's 30% takes its place.
    require(std::abs(1.45f*nitrous_scale(0.45f)-1.3f)<0.0001f&&std::abs(nitrous_scale(0.f)-1.3f)<0.0001f,"+30% in all");
    float level=1.f;
    for(int i=0;i<600;++i)level=nitrous_burn(level,1.f,20,1.f/60.f);
    require(std::abs(level-0.5f)<0.001f,"half of a 20 s tank after 10 s");
    for(int i=0;i<700;++i)level=nitrous_burn(level,1.f,20,1.f/60.f);
    require(level==0.f,"and empty, not below");
    require(nitrous_burn(0.5f,1.f,0,0.1f)==0.5f&&nitrous_burn(0.5f,1.f,20,5.f)==0.5f,"no tank or no step changes nothing");

    const auto with_engine=shop_categories(1u<<unsigned(System::engine));
    require(with_engine.size()==6&&with_engine[4]=="Nitrous"&&with_engine[5]=="Additives","their own shop categories");
    // Twelve with every system on: the categories page scrolls.
    MenuPanel all{};all.garage.visible=true;all.garage.page=GaragePage::categories;
    all.garage.view.available=all.garage.view.parked=true;all.garage.view.model=5;all.garage.view.systems=(1u<<system_count)-1;
    for(const unsigned row:{0u,unsigned(shop_categories((1u<<system_count)-1).size())-1u}){
        all.garage.selected=row;const auto page=encode_host_panel(all);
        require(std::count(page.begin(),page.end(),'\n')<14&&page.find("\nS")!=std::string::npos,"the categories fit the host's 14 rows");
    }
    MenuPanel p{};p.engine.visible=true;auto& e=p.engine.view;e.available=true;e.parked=true;e.model=5;
    e.nitrous_s=60;e.additive=10;e.tank=true;e.applied=true;e.stock_hp=400.f;e.fitted_hp=440.f;e.forced.fitted=true;e.parts=2;
    const auto wire=encode_host_panel(p);
    require(wire.find("DNitrous: 60 s, +30% power; full again in 30 s")!=std::string::npos&&
            wire.find("DAdditive: +10% power until you drive another car")!=std::string::npos&&
            std::count(wire.begin(),wire.end(),'\n')<14,"the engine page says both");
    e.tank=false;require(encode_host_panel(p).find("WNitrous: waiting; some cars take none")!=std::string::npos,"a car without a tank");
}
// Plan step 12: the reference's three suspension kits, one at a time; the smaller two are
// sold only with their figures, and stand the car on the reference's change.
void kit_part_checks(){
    GarageBook cars;
    const auto kits=read_suspension_kits("motorsport-ref-suspension-v1\n"
        "sports -25 151 151 107 110 109 106 0 0 100 100 100 100 0\n"
        "height -25 151 151 107 110 109 106 -10 35 85 115 93 108 5\n");
    require(kits.has_value(),"figures");
    const unsigned systems=(1u<<system_count)-1;
    require(category_parts("Suspension",systems).size()==1&&category_parts("Suspension",systems|kit_figures_bit).size()==3,
            "the smaller kits only with the reference's figures");
    require(toggle_part(cars,car_a,part("suspension-full"))&&set_suspension_setting(cars,car_a,suspension()),"the full kit's settings");
    require(toggle_part(cars,car_a,part("suspension-sports"))&&!part_on(cars[car_a],part("suspension-full")),"one kit at a time");
    auto books=books_in_use(cars,{},{},{},*kits);
    require(books.suspension.at(car_a).front.height==-25&&books.suspension.at(car_a).front.spring==151&&books.suspension.at(car_a).front.roll==0,
            "Reference sports suspension, not the sheet's bars");
    require(books_in_use(cars).suspension.empty(),"without figures it changes nothing");
    require(in_use(cars[car_a]).suspension==SuspensionSetup{},"nothing of the sheet is in use");
    require(toggle_part(cars,car_a,part("suspension-height")),"the height-adjustable kit");
    auto setup=on_kit(suspension_kit(cars[car_a],*kits),cars[car_a].sheets[0].suspension);setup.custom=true;setup.front.height=35;
    require(set_suspension_setting(cars,car_a,setup,suspension_kit(cars[car_a],*kits))&&
            books_in_use(cars,{},{},{},*kits).suspension.at(car_a).front.height==10,"35 above the kit's own 25 lower");
    require(toggle_part(cars,car_a,part("suspension-full"))&&books_in_use(cars,{},{},{},*kits).suspension.at(car_a).front.roll==2,
            "the full kit's bars are still there");
    const auto text=write_garage(cars);
    require(read_garage(text)==cars,"saved by name");
}
void sheet_checks(){
    GarageBook cars;
    toggle_part(cars,car_a,part("gearbox-full"));toggle_part(cars,car_a,part("tyre-racing-soft"));
    set_gear_setting(cars,car_a,gears(1.721f));
    require(select_sheet(cars,car_a,1)&&cars[car_a].sheet==1,"sheet B");
    require(books_in_use(cars).gears.empty()&&books_in_use(cars).tyres.empty(),"B starts as the car's own");
    set_gear_setting(cars,car_a,gears(4.589f));set_tyre_setting(cars,car_a,{9,0});
    require(books_in_use(cars).gears.at(car_a)==gears(4.589f)&&books_in_use(cars).tyres.at(car_a)==TyreSetup{9,0},"B in use");
    select_sheet(cars,car_a,0);
    require(books_in_use(cars).gears.at(car_a)==gears(1.721f)&&books_in_use(cars).tyres.at(car_a)==TyreSetup{9,9},"A unchanged");
    select_sheet(cars,car_a,2);require(books_in_use(cars).gears.empty(),"C untouched");
    require(!select_sheet(cars,car_a,3)&&!select_sheet(cars,car_a,-1)&&!select_sheet(cars,car_a,2),"three sheets, and no change is none");
    GarageBook other;
    require(select_sheet(other,car_b,1)&&other.at(car_b).sheet==1,"a car without parts keeps the sheet picked");
    require(select_sheet(other,car_b,0)&&other.empty(),"and nothing once back on A");
}
GarageBook sample(){
    GarageBook cars;
    toggle_part(cars,car_a,part("gearbox-full"));toggle_part(cars,car_a,part("tyre-racing-soft"));
    toggle_part(cars,car_a,part("suspension-full"));toggle_part(cars,car_a,part("lsd"));toggle_part(cars,car_a,part("brake-balance"));
    set_gear_setting(cars,car_a,gears());set_suspension_setting(cars,car_a,suspension());
    select_sheet(cars,car_a,1);set_diff_setting(cars,car_a,diff());set_brake_setting(cars,car_a,{true,7,3});
    toggle_part(cars,car_b,part("lsd"));toggle_part(cars,car_b,part("lsd"));
    return cars;
}
void file_checks(){
    const auto cars=sample();
    const auto text=write_garage(cars);
    const auto parsed=read_garage(text);
    require(parsed.has_value()&&*parsed==cars,"round trip");
    const std::string expected=
        "motorsport-garage-v1\n"
        "car 1234 A\n"
        "owned lsd\n"
        "car 48ae8b3ad2bcf538 B\n"
        "owned gearbox-full lsd suspension-full brake-balance tyre-racing-soft\n"
        "fitted gearbox-full lsd suspension-full brake-balance\n"
        "A gears 1.721 2.76 1.56 1\n"
        "A tyres 9 9\n"
        "A suspension 0 100 5 5 2 0 100 5 5 2\n"
        "B diff 0 10 40 20 1 10 60 20\n"
        "B brakes 7 3\n";
    require(text==expected,"the documented format");
    require(read_garage("motorsport-garage-v1\r\n")==GarageBook{},"an empty garage");
    for(const char* bad:{
        "","motorsport-gears-v1\n",
        "motorsport-garage-v1\nowned lsd\n",                       // no car yet
        "motorsport-garage-v1\ncar 0 A\n",                         // no model
        "motorsport-garage-v1\ncar 12 D\n",                        // no such sheet
        "motorsport-garage-v1\ncar 12\n",
        "motorsport-garage-v1\ncar 12 A\ncar 12 A\n",              // twice
        "motorsport-garage-v1\ncar 12 A\nowned turbo\n",           // unknown part
        "motorsport-garage-v1\ncar 12 A\nowned lsd lsd\n",
        "motorsport-garage-v1\ncar 12 A\nowned lsd\nowned lsd\n",
        "motorsport-garage-v1\ncar 12 A\nfitted lsd\n",            // fitted but not owned
        "motorsport-garage-v1\ncar 12 A\nD gears 3 2 1\n",
        "motorsport-garage-v1\ncar 12 A\nA nitrous 1\n",
        "motorsport-garage-v1\ncar 12 A\nA gears 3 1 2\n",         // gears out of order
        "motorsport-garage-v1\ncar 12 A\nA tyres 12 1\n",
        "motorsport-garage-v1\ncar 12 A\nA tyres 1 1\nA tyres 2 2\n",
        "motorsport-garage-v1\ncar 12 A\nA brakes 11 1\n",
        "motorsport-garage-v1\ncar 12 A\nA suspension 0 300 5 5 4 0 100 5 5 4\n",
        "motorsport-garage-v1\ncar 12 A\nA diff 0 10 40 20 0 10 40\n"})
        require(!read_garage(bad),"a damaged garage is refused whole");
    require(!read_garage("motorsport-garage-v1\n"+std::string(max_garage_file,'\n')),"too large");
    // A full garage fits the file.
    GarageBook full;
    for(uint64_t model=1;model<=max_garage_cars;++model){
        auto car=cars.at(car_a);car.sheets[1]=car.sheets[2]=car.sheets[0];
        full[0x1000000000000000ULL+model]=car;
    }
    require(write_garage(full).size()<=max_garage_file&&read_garage(write_garage(full))==full,"256 cars with every sheet set");
    require(!toggle_part(full,7,part("lsd"))&&full.size()==max_garage_cars,"no car past the limit");
}
void put(const std::filesystem::path& file,const std::string& text){std::ofstream(file,std::ios::binary|std::ios::trunc)<<text;}
std::string take(const std::filesystem::path& file){std::ifstream in(file,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});}
void import_checks(){
    const auto dir=std::filesystem::current_path()/"garage-test";
    std::filesystem::remove_all(dir);std::filesystem::create_directories(dir);
    // As the mod of v0.18.0 left them on this PC.
    const std::string gear_file="motorsport-gears-v1\n48ae8b3ad2bcf538 1.721 2.76 1.56 1\n",
        tyre_file="motorsport-tyres-v1\n48ae8b3ad2bcf538 9 6\n",
        suspension_file="motorsport-suspension-v1\n48ae8b3ad2bcf538 0 100 5 5 2 0 100 5 5 2\n",
        diff_file="motorsport-diff-v1\n1234 0 10 40 20 1 10 60 20\n",
        brake_file="motorsport-brakes-v1\n1234 7 3\n";
    put(dir/"gears-v1.txt",gear_file);put(dir/"tyres-v1.txt",tyre_file);put(dir/"suspension-v1.txt",suspension_file);
    put(dir/"diff-v1.txt",diff_file);put(dir/"brakes-v1.txt",brake_file);

    const auto first=load_garage(dir);
    require(first.imported&&first.file_ok&&first.unread.empty()&&first.cars.size()==2,"taken over");
    const auto books=books_in_use(first.cars);
    require(books.gears.at(car_a)==gears()&&books.tyres.at(car_a)==TyreSetup{9,6}&&books.suspension.at(car_a)==suspension(),
            "the first car drives as before");
    require(books.diffs.at(car_b)==diff()&&books.brakes.at(car_b)==BrakeSetup{true,7,3},"and the second");
    const auto& a=first.cars.at(car_a);
    require(a.sheet==0&&part_on(a,part("gearbox-full"))&&part_on(a,part("suspension-full"))&&
            owned_grades(a)==((1u<<9)|(1u<<6))&&!part_on(a,part("lsd")),"with the parts each setup needs");
    require(take(dir/"gears-v1.txt")==gear_file&&take(dir/"tyres-v1.txt")==tyre_file,"the old files stay as they were");

    // With a garage file the old ones are not looked at again.
    auto changed=first.cars;select_sheet(changed,car_a,1);
    put(dir/"garage-v1.txt",write_garage(changed));
    put(dir/"gears-v1.txt","motorsport-gears-v1\n48ae8b3ad2bcf538 4.589 2.76 1.56 1\n");
    const auto second=load_garage(dir);
    require(!second.imported&&second.file_ok&&second.cars==changed,"the garage file is what counts");

    put(dir/"garage-v1.txt","motorsport-garage-v1\ncar 12 Z\n");
    const auto damaged=load_garage(dir);
    require(!damaged.imported&&!damaged.file_ok&&damaged.cars.empty(),"a damaged garage is not replaced by an import");

    std::filesystem::remove(dir/"garage-v1.txt");
    put(dir/"tyres-v1.txt","not a tyre file\n");
    const auto partial=load_garage(dir);
    require(partial.imported&&partial.unread=="tyres-v1.txt"&&books_in_use(partial.cars).gears.count(car_a)&&
            books_in_use(partial.cars).tyres.empty(),"an unreadable old file is named and the rest taken over");

    std::filesystem::remove_all(dir);std::filesystem::create_directories(dir);
    const auto none=load_garage(dir);
    require(none.imported&&none.file_ok&&none.cars.empty(),"nothing to take over: an empty garage is written");
    std::filesystem::remove_all(dir);
}
struct Driver {
    GarageMenu menu;GarageBook cars;GarageView view{};
    Driver(){view.available=true;view.parked=true;view.model=car_a;view.systems=31;}
    // One key, then the change it asks for, as the plugin applies it.
    bool press(MenuKey key,bool shown=true){
        view.car=cars.count(view.model)?cars.at(view.model):CarRecord{};
        const auto change=menu.update(key,true,shown,view);
        if(!change)return false;
        require(change->model==view.model,"the change names the car");
        const bool done=change->kind==GarageChange::Kind::part?toggle_part(cars,change->model,size_t(change->value))
                                                             :select_sheet(cars,change->model,change->value);
        view.car=cars.count(view.model)?cars.at(view.model):CarRecord{};
        menu.update(MenuKey::none,true,shown,view);
        return done;
    }
    GaragePage page() const {return menu.panel().page;}
    unsigned row() const {return menu.panel().selected;}
};
void menu_checks(){
    Driver d;
    require(!d.press(MenuKey::accept)&&!d.menu.open(),"closed");
    d.press(MenuKey::gears);require(d.page()==GaragePage::hub&&d.row()==0&&d.menu.panel().visible,"the setup key opens the hub");
    require(d.menu.panel().revision>=garage_revisions&&d.menu.panel().revision<suspension_revisions,"revisions of its own");
    d.press(MenuKey::accept);require(d.page()==GaragePage::categories,"Tuning Shop");
    d.press(MenuKey::accept);require(d.page()==GaragePage::parts&&d.menu.panel().category==0,"Transmission");
    d.view.parked=false;require(!d.press(MenuKey::accept)&&d.cars.empty(),"nothing fitted while moving");
    d.view.parked=true;require(!d.press(MenuKey::accept,false),"nor before the page is on screen");
    require(d.press(MenuKey::accept)&&part_on(d.cars[car_a],part("gearbox-full")),"fitted");
    require(d.press(MenuKey::accept)&&!part_on(d.cars[car_a],part("gearbox-full")),"taken off");
    d.press(MenuKey::back);require(d.page()==GaragePage::categories&&d.row()==0,"back to the categories");
    for(int i=0;i<4;++i)d.press(MenuKey::next);
    d.press(MenuKey::accept);require(d.page()==GaragePage::parts&&d.menu.panel().category==4,"Tyres");
    d.press(MenuKey::previous);require(d.row()==10,"the list wraps to Racing Super Soft");
    require(d.press(MenuKey::accept)&&d.cars[car_a].sheets[0].tyres==TyreSetup{11,11},"Racing Super Soft bought and on");
    d.press(MenuKey::back);require(d.page()==GaragePage::categories&&d.row()==4,"the category left is picked");
    d.press(MenuKey::back);require(d.page()==GaragePage::hub&&d.row()==0,"back to the hub");

    d.press(MenuKey::next);d.press(MenuKey::next);require(d.row()==2,"the sheet row");
    require(!d.press(MenuKey::left)&&d.press(MenuKey::right)&&d.cars[car_a].sheet==1,"A to B, none before A");
    d.view.parked=false;require(!d.press(MenuKey::right),"not while moving");
    d.view.parked=true;require(d.press(MenuKey::right)&&!d.press(MenuKey::right)&&d.cars[car_a].sheet==2,"C is the last");
    d.press(MenuKey::left);d.press(MenuKey::left);require(d.cars[car_a].sheet==0,"back to A");

    d.press(MenuKey::previous);require(d.row()==1,"Car Settings");
    d.press(MenuKey::accept);require(d.page()==GaragePage::settings&&d.row()==0&&!d.menu.system_page(),"the list");
    require(d.press(MenuKey::right)&&d.cars[car_a].sheet==1,"the sheet switches here too");
    d.press(MenuKey::left);
    d.press(MenuKey::next);d.press(MenuKey::next);d.press(MenuKey::next);
    d.press(MenuKey::accept);
    require(d.menu.system_page()==System::tyres&&!d.menu.panel().visible,"the tyre page is up, not the garage's");
    require(!d.press(MenuKey::right)&&!d.press(MenuKey::accept)&&d.cars[car_a].sheet==0,"its keys are not the garage's");
    d.press(MenuKey::back);require(d.page()==GaragePage::settings&&d.row()==3,"back to the row left");
    d.press(MenuKey::back);require(d.page()==GaragePage::hub&&d.row()==1,"and to the hub");
    d.press(MenuKey::back);require(!d.menu.open(),"Backspace closes");

    d.press(MenuKey::gears);d.press(MenuKey::accept);d.press(MenuKey::gears);require(!d.menu.open(),"the setup key closes from anywhere");
    d.press(MenuKey::gears);d.menu.update(MenuKey::none,false,true,d.view);require(!d.menu.open(),"losing focus closes");
    d.press(MenuKey::gears);d.press(MenuKey::accept);
    d.view.model=car_b;d.press(MenuKey::none);require(d.page()==GaragePage::hub,"another car starts at the hub");
    d.view.available=false;d.view.model=0;d.press(MenuKey::accept);require(d.page()==GaragePage::hub,"no car: nothing to open");
    d.press(MenuKey::gears);
    d.view.systems=0;d.press(MenuKey::gears);require(!d.menu.open(),"nothing switched on: nothing to open");

    // Only what is switched on is offered.
    require(shop_categories(1u<<unsigned(System::tyres))==std::vector<std::string_view>{"Tyres"},"tyres alone");
    require(shop_categories(31)==std::vector<std::string_view>{"Transmission","Drivetrain","Suspension","Brakes","Tyres"},"the shop's order");
    require(settings_systems((1u<<unsigned(System::brakes))|(1u<<unsigned(System::gears)))==std::vector<System>{System::gears,System::brakes},
            "the settings list");
}
void locked_menu_checks(){
    // Every settings page refuses its keys while its part is missing.
    GearView g{};g.available=true;g.parked=true;g.locked=true;g.model=5;g.stock={4,1,2.8681f,{-2.8f,2.76f,1.56f,1.f}};
    GearMenu gm;gm.open();require(gm.panel().visible&&!gm.update(MenuKey::right,true,true,g),"gearbox");
    g.locked=false;require(gm.update(MenuKey::right,true,true,g).has_value(),"open with the part");
    DiffView d{};d.available=true;d.parked=true;d.locked=true;d.model=5;d.rear_driven=true;
    DiffMenu dm;dm.open();require(!dm.update(MenuKey::right,true,true,d),"differential");
    TyreView t{};t.available=true;t.parked=true;t.locked=true;t.model=5;
    TyreMenu tm;tm.open();require(!tm.update(MenuKey::right,true,true,t),"tyres");
    BrakeView b{};b.available=true;b.parked=true;b.locked=true;b.model=5;
    BrakeMenu bm;bm.open();require(!bm.update(MenuKey::right,true,true,b),"brakes");
    SuspensionView s{};s.available=true;s.parked=true;s.locked=true;s.model=5;
    SuspensionMenu sm;sm.open();require(!sm.update(MenuKey::right,true,true,s),"suspension");

    // The tyre page steps only through the grades owned.
    t.locked=false;t.owned=(1u<<4)|(1u<<9);
    auto change=tm.update(MenuKey::right,true,true,t);require(change&&change->setup==TyreSetup{4,4},"the first one owned");
    t.setup=change->setup;change=tm.update(MenuKey::right,true,true,t);require(change&&change->setup==TyreSetup{9,9},"then the next");
    t.setup=change->setup;require(!tm.update(MenuKey::right,true,true,t),"nothing further");
    change=tm.update(MenuKey::left,true,true,t);require(change&&change->setup==TyreSetup{4,4},"and back");
    t.setup=change->setup;change=tm.update(MenuKey::left,true,true,t);require(change&&change->setup==TyreSetup{},"to the car's own");
}
std::vector<std::string> wire(const MenuPanel& p){
    const auto text=encode_host_panel(p);
    require(text.size()<=2048,"the host takes 2048 bytes");
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);
    require(!out.empty()&&out.size()<=14,"the host takes 14 rows");
    for(const auto& line:out){
        require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        for(const char c:line)require(c>=32&&c<127,"printable");
    }
    return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
size_t picked(const std::vector<std::string>& all){size_t n=0;for(const auto& line:all)n+=line[0]=='S';return n;}
void panel_checks(){
    Driver d;d.press(MenuKey::gears);
    MenuPanel p{};
    const auto draw=[&]{p.garage=d.menu.panel();return wire(p);};
    auto all=draw();
    require(all[0]=="HMOTORSPORT / GARAGE"&&has(all,"STuning Shop")&&has(all,"TCar Settings")&&has(all,"TSettings sheet   < A >")&&picked(all)==1,"hub");
    d.press(MenuKey::accept);all=draw();
    require(all[0]=="HMOTORSPORT / TUNING SHOP"&&has(all,"STransmission     0 of 2 fitted")&&has(all,"TTyres            0 of 11 owned")&&picked(all)==1,"categories");
    for(int i=0;i<4;++i)d.press(MenuKey::next);
    d.press(MenuKey::accept);
    for(int i=0;i<11;++i){
        all=draw();require(all[0]=="HTUNING SHOP / TYRES"&&picked(all)==1,"every tyre row, one picked");
        d.press(MenuKey::next);
    }
    d.press(MenuKey::accept);all=draw();
    require(has(all,"SComfort Hard                        on the car")&&has(all,"DGrip 1.00 cornering, 95% of it braking and driving"),"bought");
    d.press(MenuKey::back);d.press(MenuKey::back);d.press(MenuKey::next);d.press(MenuKey::accept);all=draw();
    require(all[0]=="HMOTORSPORT / CAR SETTINGS"&&has(all,"SSettings sheet   < A >")&&has(all,"TTransmission  locked: Fully Customisable Transmission")&&
            has(all,"TDifferential  locked: Customisable LSD")&&has(all,"TTyres         Comfort Hard")&&
            has(all,"TBrakes        locked: Brake Balance Controller")&&has(all,"TSuspension    locked: a suspension kit"),"settings list");
    {
        Driver every;every.view.systems=(1u<<system_count)-1;
        every.press(MenuKey::gears);every.press(MenuKey::next);every.press(MenuKey::accept);
        MenuPanel list{};list.garage=every.menu.panel();
        require(has(wire(list),"T4WD split     locked: a centre differential"),"and no row is cut off");
    }
    d.view.parked=false;d.press(MenuKey::none);require(has(draw(),"WPark to change"),"moving");
    d.view.parked=true;d.view.file_ok=false;d.press(MenuKey::none);require(has(draw(),"Wgarage-v1.txt is unreadable; changes are not saved"),"unreadable");
    d.view.available=false;d.press(MenuKey::none);require(has(draw(),"DWaiting for the car you are driving"),"no car");

    // The settings pages without their part.
    p={};p.gears.visible=true;p.gears.view.available=true;p.gears.view.locked=true;p.gears.view.model=5;
    p.gears.view.stock={11,1,4.656f,{-3.5f,4.6f,4.2f,3.8f,3.4f,3.f,2.6f,2.2f,1.8f,1.4f,1.f}};
    all=wire(p);require(has(all,"WLocked: fit the Customisable Transmission in the shop")&&picked(all)==0,"gearbox, ten gears");
    p={};p.diff.visible=true;p.diff.view.available=true;p.diff.view.locked=true;
    all=wire(p);require(has(all,"DInitial torque       locked")&&picked(all)==0,"differential");
    p={};p.tyres.visible=true;p.tyres.view.available=true;p.tyres.view.locked=true;
    require(has(wire(p),"WLocked: buy tyres in the shop"),"tyres");
    p={};p.brakes.visible=true;p.brakes.view.available=true;p.brakes.view.locked=true;
    require(has(wire(p),"DFront balance        locked"),"brakes");
    p={};p.suspension.visible=true;p.suspension.view.available=true;p.suspension.view.locked=true;
    require(has(wire(p),"DAnti-roll bar        locked"),"suspension");
    p={};p.engine.visible=true;auto& e=p.engine.view;e.available=true;e.parked=true;e.model=5;e.parts=3;e.applied=true;
    e.torque={1.1f,0.f,1.1f};e.setup.limiter=95;e.stock_hp=404.f;e.fitted_hp=444.f;
    auto engine=wire(p);
    require(engine[0]=="HMOTORSPORT / ENGINE"&&has(engine,"TYour engine is in use")&&has(engine,"SPower limiter    < 95% >")&&
            has(engine,"D3 engine parts: torque x 1.100")&&has(engine,"DPeak power: 444 hp, the car's own 404 hp")&&picked(engine)==1,"engine page");
    // Owned grades only is said when not all are.
    p={};p.tyres.visible=true;auto& t=p.tyres.view;t.available=true;t.parked=true;t.own_front=2.75f;t.own_rear=2.6f;t.owned=1u<<9;
    require(has(wire(p),"DOnly tyres you own: buy others in the shop"),"tyres owned");
}
}
int main(){
    catalog_checks();part_checks();tyre_part_checks();engine_part_checks();drivetrain_checks();nitrous_checks();kit_part_checks();sheet_checks();file_checks();import_checks();menu_checks();locked_menu_checks();panel_checks();
    std::cout<<"Garage tests passed: parts unlock settings, sheets switch, garage file and takeover of old setups, shop and settings pages.\n";
}
