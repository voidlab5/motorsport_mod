// The controller's buttons for the driving keys.
#include "pad_drive.hpp"
#include <cstdlib>
#include <iostream>
#include <span>
using namespace motorsport::pad;
static void require(bool ok,const char* what){if(!ok){std::cerr<<"failed: "<<what<<'\n';std::exit(1);}}

// A pad in use at the wheel, a tick each 16 ms.
struct Drive {
    Reader reader;
    uint64_t now{1000};
    bool manual{true},listening{true},key{};
    Commands tick(Buttons is={},uint64_t after=16) {
        now+=after;
        return reader.read(is,listening,key,manual,now);
    }
    Commands rest() {return tick({.moving=true});}
};

static void shifting() {
    Drive d;d.rest();
    auto c=d.tick({.b=true});require(c.manual_keys==2,"B shifts up");
    require(d.tick({.b=true}).manual_keys==0,"a button held is one shift");
    d.tick();require(d.tick({.x=true}).manual_keys==4,"X shifts down");
    d.tick();d.manual=false;
    c=d.tick({.b=true});
    require(c.manual_keys==0&&!c.block_gearbox,"with manual off B is the title's");
    d.tick();require(d.tick({.x=true}).manual_keys==0,"and so is X");
    d.manual=true;d.tick();require(d.tick().block_gearbox,"manual on: the title's actions on those buttons are off");
    d.tick();require(d.tick({.rs=true,.b=true}).manual_keys==0,"no shift with the right stick held");
}

static void clutch() {
    Drive d;d.rest();
    require(d.tick({.lb=true}).clutch,"LB is the clutch at once");
    require(!d.tick().clutch,"and let go at once");
    d.manual=false;
    require(!d.tick({.lb=true}).clutch,"no clutch with manual off");
}

static void toggles() {
    Drive d;d.manual=false;d.rest();
    require(d.tick({.up=true}).manual_keys==0,"d-pad up alone is the title's");
    d.tick();d.tick({.rs=true});
    auto c=d.tick({.rs=true,.up=true});
    require(c.manual_keys==1&&c.block_layer,"with the right stick held it switches manual");
    require(d.tick({.rs=true,.up=true}).manual_keys==0,"once");
    d.tick();
    c=d.tick({.rs=true,.right=true});require(c.camera,"right: the driving camera");
    require(d.tick({.right=true}).camera,"held while the button is, whatever the stick does");
    require(!d.tick().camera,"then let go");
    c=d.tick({.rs=true,.left=true});require(c.dashboard&&!c.units,"left: the dashboard");
    d.tick();
    require(d.tick({.rs=true,.down=true}).units,"down: the units");
    d.tick();
    require(!d.tick({.down=true}).units&&!d.tick({.rs=true,.down=true}).units,"down alone is the title's, and stays so");
    d.tick();
    require(!d.tick({.right=true}).camera,"right alone is the title's");
    require(!d.tick({.rs=true,.right=true}).camera,"however long it is held");
}

static void keyboard() {
    Drive d;
    require(!d.tick().block_gearbox,"nothing is taken before the pad is used");
    d.key=true;
    auto c=d.tick({.b=true});
    require(c.manual_keys==0&&!c.block_gearbox,"a key that the launcher makes B is no shift");
    d.key=false;
    c=d.tick({.b=true},Reader::key_grace_ms/2);
    require(c.manual_keys==0&&!c.block_gearbox,"nor when its button lags behind it");
    d.tick();c=d.tick();require(!c.block_gearbox,"after a key the title's actions stay on");
    c=d.tick({.moving=true},Reader::key_grace_ms);require(c.block_gearbox,"until the pad is used again");
    require(d.tick({.b=true}).manual_keys==2,"and then it shifts");
    d.key=true;require(!d.tick().block_gearbox,"a key gives the actions back at once");
}

static void menus() {
    Drive d;d.rest();
    d.listening=false;
    auto c=d.tick({.rs=true,.b=true,.up=true});
    require(c.manual_keys==0&&!c.block_gearbox&&!c.block_layer,"a menu has the pad to itself");
    d.listening=true;
    require(d.tick({.b=true}).manual_keys==0,"the B that closed it is not a shift");
    d.tick();require(d.tick({.b=true}).manual_keys==2,"the next one is");
    d.reader.deaf();
    require(d.tick({.x=true}).manual_keys==0,"nothing held while unreadable counts as pressed");
}

// A switched-off action reads as not held, so a button read from one would die.
static void actions() {
    const std::span<const uint32_t> read[]{read_lb,read_rs,read_b,read_x,read_up,read_down,read_left,read_right};
    for(const auto button:read)for(const uint32_t action:button){
        for(const uint32_t off:gearbox_off)require(action!=off,"nothing read is switched off with manual on");
        for(const uint32_t off:layer_off)require(action!=off,"nor with the right stick held");
    }
}

int main() {
    shifting();clutch();toggles();keyboard();menus();actions();
    std::cout<<"pad: passed\n";
}
