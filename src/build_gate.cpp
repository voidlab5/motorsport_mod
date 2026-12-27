#include "build_gate.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <algorithm>
#include <fstream>
#include <vector>

namespace motorsport {
namespace {
constexpr std::array<unsigned char,32> expected{
    0xe9,0x50,0x20,0xb2,0xfa,0x4a,0x72,0x1d,0xb3,0xdf,0x59,0xfd,0xec,0xf7,0x56,0x21,
    0x73,0x0a,0xc5,0x59,0xd8,0x83,0x52,0x52,0xf6,0xc3,0xb6,0x58,0xd5,0xa0,0x89,0x93};
struct Algorithm {
    BCRYPT_ALG_HANDLE h{};
    ~Algorithm() { if (h) BCryptCloseAlgorithmProvider(h,0); }
};
struct Hash {
    BCRYPT_HASH_HANDLE h{};
    ~Hash() { if (h) BCryptDestroyHash(h); }
};
}
std::filesystem::path plugin_install_path(const std::filesystem::path& module_path) {
    const auto parent=module_path.parent_path();
    if(parent.filename()!=L".vise-hot"||module_path.extension()!=L".asi")
        return module_path;
    const auto stem=module_path.stem();
    const auto generation_stem=stem.stem();
    const auto numeric_suffix=[](const std::filesystem::path& suffix) {
        const auto value=suffix.native();
        return value.size()>1&&value.front()==L'.'&&
            std::all_of(value.begin()+1,value.end(),[](wchar_t c){return c>=L'0'&&c<=L'9';});
    };
    if(generation_stem.stem()!=L"larp-motorsport"||
       !numeric_suffix(generation_stem.extension())||!numeric_suffix(stem.extension()))
        return module_path;
    return parent.parent_path()/L"larp-motorsport.asi";
}
bool verified_title_file(const std::filesystem::path& plugin_path) noexcept {
    try {
        // Expected install: Larp/bin/plugins/larp-motorsport.asi.
        const auto larp=plugin_install_path(plugin_path).parent_path().parent_path().parent_path();
        std::ifstream config(larp/"game-dir.txt",std::ios::binary);
        std::string dir;
        if (!std::getline(config,dir)) return false;
        if (dir.starts_with("\xef\xbb\xbf")) dir.erase(0,3);
        if (!dir.empty() && dir.back()=='\r') dir.pop_back();
        const auto title=std::filesystem::path(std::u8string(dir.begin(),dir.end()))/"game_scarlett_master.exe";
        if (!title.is_absolute() || std::filesystem::file_size(title)!=120181760) return false;
        std::ifstream file(title,std::ios::binary);
        if (!file) return false;
        Algorithm alg;
        if (BCryptOpenAlgorithmProvider(&alg.h,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) return false;
        DWORD size{}, written{};
        if (BCryptGetProperty(alg.h,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),
                              sizeof(size),&written,0)<0 || written!=sizeof(size)) return false;
        std::vector<unsigned char> object(size), chunk(1024*1024);
        Hash hash;
        if (BCryptCreateHash(alg.h,&hash.h,object.data(),size,nullptr,0,0)<0) return false;
        uint64_t total{};
        while (file.read(reinterpret_cast<char*>(chunk.data()),static_cast<std::streamsize>(chunk.size())) || file.gcount()) {
            const auto n=static_cast<ULONG>(file.gcount());
            if (BCryptHashData(hash.h,chunk.data(),n,0)<0) return false;
            total+=n;
        }
        if (!file.eof() || total!=120181760) return false;
        std::array<unsigned char,32> digest{};
        return BCryptFinishHash(hash.h,digest.data(),static_cast<ULONG>(digest.size()),0)>=0 && digest==expected;
    } catch (...) { return false; }
}
}

