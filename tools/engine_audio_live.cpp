#include "engine_audio_audition.hpp"
#include "audio/car_engines.hpp"
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>

using motorsport::audio::bench::Audition;
using motorsport::audio::WasapiOutput;

namespace {
Audition player;
using motorsport::audio::engines;
WasapiOutput audio;

// The game cars with this engine, as many as fit on a line.
std::wstring cars(unsigned engine) {
    std::wstring line;
    int more = 0;
    for (const auto& c : motorsport::audio::car_engines) {
        if (c.engine != engine) continue;
        if (line.size() > 66 || !*c.car) { ++more; continue; }
        if (!line.empty()) line += L", ";
        for (const char* ch=c.car; *ch; ++ch) line += static_cast<wchar_t>(*ch);
    }
    if (more) line += L"  +" + std::to_wstring(more);
    return line;
}

void paint(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd,&ps);
    RECT client{};
    GetClientRect(hwnd,&client);
    HDC canvas = CreateCompatibleDC(dc);
    HBITMAP image = CreateCompatibleBitmap(dc,client.right,client.bottom);
    auto old = SelectObject(canvas,image);
    auto rect = [&](int x, int y, int w, int h, COLORREF color) {
        RECT box{x,y,x+w,y+h};
        SetDCBrushColor(canvas,color);
        FillRect(canvas,&box,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    };
    rect(0,0,client.right,client.bottom,RGB(20,23,26));
    SetBkMode(canvas,TRANSPARENT);
    constexpr COLORREF white = RGB(245,247,248), grey = RGB(171,182,193), green = RGB(115,236,179);
    auto label = [&](int x,int y,const wchar_t* text,int size,COLORREF color) {
        HFONT font = CreateFontW(-size,0,0,0,size >= 24 ? FW_BOLD : FW_NORMAL,0,0,0,
                                 DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        auto prev = SelectObject(canvas,font);
        SetTextColor(canvas,color);
        TextOutW(canvas,x,y,text,static_cast<int>(std::wcslen(text)));
        SelectObject(canvas,prev);
        DeleteObject(font);
    };
    const unsigned keys = player.buttons.load(), rpm = player.rpm.load();
    wchar_t text[120]{};
    label(26,20,L"MOTORSPORT     /     LIVE ENGINE AUDIO",15,green);
    const unsigned selected = player.selection.load();
    const auto& preset = engines[selected];
    swprintf_s(text,L"%hs",preset.name);
    label(26,46,text,26,white);
    label(26,80,cars(selected).c_str(),14,grey);
    swprintf_s(text,L"Tailpipe    %.2f m",preset.tail_m[0]+.1*player.extension_dm.load());
    label(407,20,text,15,green);
    swprintf_s(text,L"%u RPM",rpm);
    label(24,100,text,48,white);
    const long error = audio.error;
    if (error) swprintf_s(text,L"Audio error 0x%08lX   /   Retrying",static_cast<unsigned long>(error));
    else if (!audio.hz) swprintf_s(text,L"Opening audio device...");
    else if (!(keys & Audition::focus) || keys & Audition::mute) swprintf_s(text,L"Muted");
    else if (keys & Audition::stopped) swprintf_s(text,L"Engine off");
    else swprintf_s(text,L"%d Hz    /    %u%% volume",audio.hz.load(),player.level.load());
    label(285,124,text,16,grey);
    // Sixty bars up to just past this engine's redline.
    for (int i=0; i<60; ++i) {
        const float at = preset.redline*static_cast<float>(i)/57.f;
        rect(27+9*i,166,7,23,at < static_cast<float>(rpm) ?
            (at > .91f*preset.redline ? RGB(255,132,90) : green) : RGB(49,56,63));
    }
    const wchar_t* rooms[] = {L"field",L"street",L"tunnel"};
    label(26,206,L"W    Hold to rev          Q / E    Previous / next engine",17,white);
    label(26,236,L"Space    Cut power          S    Stop / restart          R    Hold cruising speed",17,white);
    auto toggle = [&](int x, const wchar_t* name, unsigned key) {
        label(x,268,name,17,keys & key ? green : grey);
    };
    toggle(26,L"G    In gear",Audition::in_gear);
    toggle(150,L"X    Straight pipe",Audition::straight);
    toggle(318,L"C    Cabin",Audition::cabin);
    swprintf_s(text,L"T    Echo: %s",rooms[std::min(player.room.load(),2u)]);
    label(434,268,text,17,green);
    label(26,300,L"Left / right    Tailpipe     Up / down    Volume     M    Mute     Esc    Close",17,white);
    BitBlt(dc,0,0,client.right,client.bottom,canvas,0,0,SRCCOPY);
    SelectObject(canvas,old);
    DeleteObject(image);
    DeleteDC(canvas);
    EndPaint(hwnd,&ps);
}

LRESULT CALLBACK window(HWND hwnd,UINT message,WPARAM key,LPARAM data) {
    switch (message) {
    case WM_SETFOCUS: player.buttons |= Audition::focus; return 0;
    case WM_KILLFOCUS: player.blur(); return 0;
    case WM_KEYUP:
        if (key == 'W') player.buttons &= ~Audition::gas;
        if (key == 'R') player.buttons &= ~Audition::hold;
        if (key == VK_SPACE) player.buttons &= ~Audition::cut;
        return 0;
    case WM_KEYDOWN:
        if (key == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
        if (key == 'W') player.buttons |= Audition::gas;
        if (key == 'R') player.buttons |= Audition::hold;
        if (key == VK_SPACE) player.buttons |= Audition::cut;
        if (key == 'Q' || key == 'E') {
            player.extension_dm = 0;
            player.selection = (player.selection + (key == 'E' ? 1u : Audition::count-1u)) % Audition::count;
        }
        if (key == VK_LEFT && player.extension_dm > -9) --player.extension_dm;
        if (key == VK_RIGHT && player.extension_dm < 11) ++player.extension_dm;
        if (key == VK_UP && player.level < 100) player.level += 5;
        if (key == VK_DOWN && player.level >= 5) player.level -= 5;
        if (!(data & (1ll<<30))) {
            if (key == 'M') player.buttons ^= Audition::mute;
            if (key == 'S') player.buttons ^= Audition::stopped;
            if (key == 'G') player.buttons ^= Audition::in_gear;
            if (key == 'X') player.buttons ^= Audition::straight;
            if (key == 'C') player.buttons ^= Audition::cabin;
            if (key == 'T') player.room = (player.room+1)%3;
        }
        return 0;
    case WM_TIMER: InvalidateRect(hwnd,nullptr,FALSE); return 0;
    case WM_PAINT: paint(hwnd); return 0;
    case WM_DESTROY: player.buttons = 0; PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,message,key,data);
}

// Exercise the real render path without emitting audible samples or opening a window.
int silent_test() {
    for (int cycle=0; cycle<3; ++cycle) {
        if (!audio.open(player)) return 1;
        for (int i=0; i<200 && audio.packets < 20 && !audio.error; ++i) Sleep(10);
        const auto hr = audio.error.load();
        const auto hz = audio.hz.load();
        const auto packets = audio.packets.load();
        audio.stop();
        audio.stop();
        if (hr || packets < 20 || !hz || audio.hz) return hr ? static_cast<int>(hr) : 2;
    }
    return 0;
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR cmd,int show) {
    // Launchers may pad the argument with spaces.
    if (std::wcsstr(cmd,L"--silent-test")) return silent_test();
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = L"MotorsportAudioAudition";
    cls.lpfnWndProc = window;
    cls.hCursor = LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&cls)) return 1;
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect{0,0,594,350};
    AdjustWindowRect(&rect,style,FALSE);
    auto hwnd = CreateWindowW(cls.lpszClassName,L"Motorsport   /   Standalone audition",style,
                              CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,
                              nullptr,nullptr,instance,nullptr);
    if (!hwnd || !audio.open(player)) return 1;
    SetTimer(hwnd,1,33,nullptr);
    ShowWindow(hwnd,show);
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Sleep(45);
    audio.stop();
    return 0;
}
