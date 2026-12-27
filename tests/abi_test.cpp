#include "build_gate.hpp"
#include <vise.h>
#include <windows.h>
#include <filesystem>
#include <iostream>

namespace {
int calls=0;
void VISE_CALL log(void*,vise_log_level_t,vise_str_view_t) {}
vise_status_t VISE_CALL tick(void*,vise_tick_fn,void*,vise_handle_t*) {
    ++calls; return VISE_ERR_INTERNAL;
}
vise_status_t VISE_CALL native(void*,uint64_t,vise_native_ctx_v1*) {
    ++calls; return VISE_ERR_INTERNAL;
}
}
int wmain(int argc,wchar_t** argv) {
    if (argc!=3) return 2;
    if (!motorsport::verified_title_file(argv[2])) {
        std::cerr<<"Exact installed title fingerprint failed.\n"; return 1;
    }
    const std::filesystem::path installed=argv[2];
    const auto shadow=installed.parent_path()/L".vise-hot"/L"larp-motorsport.17.12345.asi";
    if(motorsport::plugin_install_path(installed)!=installed||
       motorsport::plugin_install_path(shadow)!=installed||
       !motorsport::verified_title_file(shadow)) {
        std::cerr<<"VISE native reload path normalization failed.\n"; return 1;
    }
    const auto unrelated=shadow.parent_path()/L"other-plugin.17.12345.asi";
    const auto malformed=shadow.parent_path()/L"larp-motorsport.bad.12345.asi";
    if(motorsport::plugin_install_path(unrelated)!=unrelated||
       motorsport::plugin_install_path(malformed)!=malformed) {
        std::cerr<<"Unrelated shadow path normalization incorrectly accepted.\n"; return 1;
    }
    if (motorsport::verified_title_file(L"X:\\not-the-install\\bin\\plugins\\test.asi")) {
        std::cerr<<"Unexpected missing-title acceptance.\n"; return 1;
    }
    // A build directory deliberately has no opt-in marker and is not installed.
    const std::filesystem::path plugin=std::filesystem::absolute(argv[1]);
    if (std::filesystem::exists(plugin.parent_path()/"larp-motorsport"/"enable-diagnostics")) {
        std::cerr<<"Refusing ABI smoke test with diagnostics marker present.\n"; return 2;
    }
    const HMODULE module=LoadLibraryW(plugin.c_str());
    if (!module) { std::cerr<<"LoadLibrary error "<<GetLastError()<<'\n'; return 1; }
    const auto init=reinterpret_cast<vise_plugin_entry_fn>(GetProcAddress(module,"vise_plugin_init"));
    const auto shutdown=reinterpret_cast<vise_plugin_shutdown_fn>(GetProcAddress(module,"vise_plugin_shutdown"));
    if (!init || !shutdown) return 1;
    vise_host_api_v1 host{};
    host.size=sizeof(host); host.abi_major=1; host.abi_minor=1;
    host.log=log; host.register_tick=tick; host.invoke_native=native;
    vise_plugin_info_v1 info{};
    info.size=sizeof(info);
    const auto status=init(&host,&info);
    if (status!=VISE_OK || calls || info.abi_major!=1 || info.abi_minor!=1) return 1;
    shutdown(&host);
    FreeLibrary(module);
    if (calls) return 1;
    std::cout<<"ASI exports, default-off init, zero native/tick calls and title SHA-256 gate passed.\n";
}
