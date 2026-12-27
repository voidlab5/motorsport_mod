// This program exports none of the host's overlay functions, as a Larp without
// the patch and other runtimes do not. The key reader must stay up there, or
// F2, ; and ' do nothing.
#include "menu_overlay.hpp"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    const auto dir=std::filesystem::temp_directory_path()/("motorsport-menu-keys-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(dir);
    if(!motorsport::start_menu_overlay(dir)){std::cerr<<"The key reader did not start.\n";return 1;}
    std::string reason;
    for(int tries=0;tries<500&&reason.empty();++tries){
        Sleep(10);
        std::ifstream in(dir/"menu-status.txt");
        for(std::string line;std::getline(in,line);)if(line.starts_with("reason="))reason=line.substr(7);
    }
    const auto input=motorsport::poll_menu_input();
    motorsport::stop_menu_overlay();
    std::error_code ignored;std::filesystem::remove_all(dir,ignored);
    if(reason!="keys-only: missing-host-overlay-v1"){std::cerr<<"Unexpected reason: "<<reason<<'\n';return 1;}
    // No window of this program is in front, so no key may come through.
    if(input.foreground||input.manual_keys||input.key!=motorsport::MenuKey::none){std::cerr<<"A key came through without a game window.\n";return 1;}
    std::cout<<"Key reader stays up without the host overlay.\n";
}
