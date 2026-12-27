#include "diagnostic_io.hpp"
#include <cassert>
#include <windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
namespace io=motorsport::diagnostic_io;
int main(){
    const auto dir=std::filesystem::current_path()/"io-test";
    std::filesystem::create_directories(dir);
    const auto marker=dir/"enable-background-diagnostics",status=dir/"status.txt",csv=dir/"sample.csv";
    const auto garage=dir/io::watched_name;
    std::filesystem::remove(marker);std::filesystem::remove(status);std::filesystem::remove(csv);std::filesystem::remove(garage);
    std::ofstream(marker).close();
    std::ofstream(garage,std::ios::binary)<<"from outside\n";
    if(!io::start(dir))return 1;
    for(int i=0;i<30&&!io::present(L"enable-background-diagnostics");++i)std::this_thread::sleep_for(100ms);
    const bool present=io::present(L"enable-background-diagnostics");
    // The garage file: an outside change is reported once, the mod's own is not.
    uint64_t version=0;std::string text;
    const auto reported=[&]{
        for(int i=0;i<30;++i){if(io::watched_changed(version,text))return true;std::this_thread::sleep_for(100ms);}
        return false;
    };
    if(!reported()||text!="from outside\n")return 5;
    if(!io::replace(garage,"our own\n"))return 6;
    std::this_thread::sleep_for(500ms);
    if(io::watched_changed(version,text))return 7;
    std::this_thread::sleep_for(50ms);
    std::ofstream(garage,std::ios::binary|std::ios::trunc)<<"edited by hand\n";
    if(!reported()||text!="edited by hand\n")return 8;
    // A garage larger than any setup file of before is still taken in whole;
    // one past the limit comes back as something no reader accepts.
    // Swapped in whole, so the scan never sees half of it.
    const auto swap_in=[&](const std::string& data){
        std::this_thread::sleep_for(50ms);
        const auto stage=dir/"garage.stage";
        std::ofstream(stage,std::ios::binary|std::ios::trunc)<<data;
        std::filesystem::rename(stage,garage);
    };
    swap_in(std::string(100000,'x'));
    if(!reported()||text!=std::string(100000,'x'))return 10;
    swap_in(std::string(io::watched_limit+1,'x'));
    if(!reported()||text!="?")return 11;
    std::filesystem::remove(garage);
    if(!reported()||!text.empty())return 9;
    // A reader holding the old file without delete sharing delays the swap;
    // it must not fault the writer.
    std::ofstream(status)<<"old\n";
    const HANDLE reader=CreateFileW(status.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(reader==INVALID_HANDLE_VALUE||!io::replace(status,"held\n"))return 3;
    std::this_thread::sleep_for(60ms);
    CloseHandle(reader);
    std::this_thread::sleep_for(100ms);
    if(io::failed())return 4;
    bool ok=io::replace(status,"first\n")&&io::replace(status,"latest\n")&&io::replace(csv,"header\n")&&io::append(csv,"one\n")&&io::append(csv,"two\n");
    std::filesystem::remove(marker);
    for(int i=0;i<30&&io::present(L"enable-background-diagnostics");++i)std::this_thread::sleep_for(100ms);
    const bool absent=!io::present(L"enable-background-diagnostics");
    io::stop();
    auto read=[](auto p){std::ifstream in(p,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
    if(!present||!absent||!ok||io::failed()||read(status)!="latest\n"||read(csv)!="header\none\ntwo\n"||!io::present(L"top-speed-cancel"))return 2;
    std::filesystem::remove(status);std::filesystem::remove(csv);std::filesystem::remove(dir);
    std::cout<<"Async I/O tests passed: marker scan, removal, watched file, bounded queue, ordered writes, stop and stale fail-closed.\n";
}
