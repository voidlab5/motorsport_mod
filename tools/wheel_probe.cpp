// Lists wheels and their HID interfaces, and follows one for a while. Read only:
// nothing is sent to the device and no effect is played.
//
//   wheel_probe               list devices and interfaces
//   wheel_probe 30            then print every change for 30 seconds
//   wheel_probe learn [file]  ask for each control in turn and write wheel.txt
//
// Listing and printing send nothing to the device. `learn` ends by offering to
// move the wheel once, gently, to find which way its motor pushes.
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <conio.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "user32.lib")

namespace {
std::vector<GUID> found;

BOOL CALLBACK on_device(const DIDEVICEINSTANCEW* d, void*) {
    const DWORD id = d->guidProduct.Data1;
    std::wprintf(L"device %zu: %ls  vid=%04lx pid=%04lx type=0x%lx\n", found.size(), d->tszProductName,
                 id & 0xffff, id >> 16, d->dwDevType);
    found.push_back(d->guidInstance);
    return DIENUM_CONTINUE;
}
BOOL CALLBACK on_effect(const DIEFFECTINFOW* e, void*) {
    std::wprintf(L"    effect: %ls\n", e->tszName);
    return DIENUM_CONTINUE;
}
// Which member of DIJOYSTATE2 an axis is read from.
const wchar_t* axis_member(const GUID& type) {
    if (type == GUID_XAxis) return L"lX";
    if (type == GUID_YAxis) return L"lY";
    if (type == GUID_ZAxis) return L"lZ";
    if (type == GUID_RxAxis) return L"lRx";
    if (type == GUID_RyAxis) return L"lRy";
    if (type == GUID_RzAxis) return L"lRz";
    if (type == GUID_Slider) return L"rglSlider";
    return L"?";
}
BOOL CALLBACK on_object(const DIDEVICEOBJECTINSTANCEW* o, void*) {
    if (o->dwType & DIDFT_AXIS)
        std::wprintf(L"    axis %ls: %ls, hid %04x:%04x%ls\n", axis_member(o->guidType), o->tszName,
                     o->wUsagePage, o->wUsage, (o->dwFlags & DIDOI_FFACTUATOR) ? L" (force)" : L"");
    return DIENUM_CONTINUE;
}
void list_hid() {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA at{sizeof(at)};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &at); ++i) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &at, nullptr, 0, &need, nullptr);
        std::vector<char> raw(need);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(raw.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &at, detail, need, nullptr, nullptr)) continue;
        // No access rights: enough to ask what it is, and never blocks a driver.
        HANDLE h = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES a{sizeof(a)};
        PHIDP_PREPARSED_DATA data = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetAttributes(h, &a) && a.VendorID == 0x046d && HidD_GetPreparsedData(h, &data)) {
            if (HidP_GetCaps(data, &caps) == HIDP_STATUS_SUCCESS && wcsstr(detail->DevicePath, L"c266"))
                std::wprintf(L"hid: pid=%04x usage=%04x:%04x in=%u out=%u feature=%u\n    %ls\n", a.ProductID,
                             caps.UsagePage, caps.Usage, caps.InputReportByteLength, caps.OutputReportByteLength,
                             caps.FeatureReportByteLength, detail->DevicePath);
            HidD_FreePreparsedData(data);
        }
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
}

// ---- learn: wheel.txt for any wheel ----

struct Live {
    IDirectInputDevice8W* d{};
    bool read(DIJOYSTATE2& s) {
        d->Poll();
        if (SUCCEEDED(d->GetDeviceState(sizeof(s), &s))) return true;
        d->Acquire();
        d->Poll();
        return SUCCEEDED(d->GetDeviceState(sizeof(s), &s));
    }
};
const char* const names[8]{"x", "y", "z", "rx", "ry", "rz", "slider0", "slider1"};
void axes_of(const DIJOYSTATE2& s, LONG (&out)[8]) {
    const LONG v[8]{s.lX, s.lY, s.lZ, s.lRx, s.lRy, s.lRz, s.rglSlider[0], s.rglSlider[1]};
    for (int i = 0; i < 8; ++i) out[i] = v[i];
}
// True when Enter skips the step.
bool skipped() {
    while (_kbhit())
        if (_getch() == '\r') return true;
    return false;
}
// Waits until one axis has moved far from where it rested. Returns it, or -1.
int ask_axis(Live& live, const char* what, int not_this, bool& went_down) {
    std::printf("%s  (Enter to skip)\n", what);
    DIJOYSTATE2 s{};
    Sleep(600);
    if (!live.read(s)) return -1;
    LONG rest[8];
    axes_of(s, rest);
    for (;;) {
        Sleep(10);
        if (skipped()) return -1;
        if (!live.read(s)) continue;
        LONG now[8];
        axes_of(s, now);
        for (int i = 0; i < 8; ++i) {
            if (i == not_this || std::abs(now[i] - rest[i]) < 24000) continue;
            went_down = now[i] < rest[i];
            std::printf("  %s. Let it go back.\n", names[i]);
            Sleep(1500);
            return i;
        }
    }
}
// Waits for a button to go down. Returns its number from 1, or 0.
int ask_button(Live& live, const char* what) {
    std::printf("%s  (Enter to skip)\n", what);
    DIJOYSTATE2 before{}, s{};
    Sleep(400);
    if (!live.read(before)) return 0;
    for (;;) {
        Sleep(10);
        if (skipped()) return 0;
        if (!live.read(s)) continue;
        for (int b = 0; b < 128; ++b) {
            if ((s.rgbButtons[b] & 0x80) && !(before.rgbButtons[b] & 0x80)) {
                std::printf("  button %d\n", b + 1);
                return b + 1;
            }
            before.rgbButtons[b] = s.rgbButtons[b];
        }
    }
}
// Pushes gently for a third of a second and sees which way the wheel went.
// Returns wheel.txt's ffb_sign, or 0 when it cannot tell.
int which_way(IDirectInput8W* di, const GUID& id, HWND window) {
    IDirectInputDevice8W* d = nullptr;
    if (FAILED(di->CreateDevice(id, &d, nullptr))) return 0;
    int sign = 0;
    d->SetDataFormat(&c_dfDIJoystick2);
    d->SetCooperativeLevel(window, DISCL_EXCLUSIVE | DISCL_BACKGROUND);
    IDirectInputEffect* effect = nullptr;
    if (SUCCEEDED(d->Acquire())) {
        DWORD axis = DIJOFS_X;
        LONG direction = 0;
        // Negative is what the mod sends to push right with ffb_sign 1.
        DICONSTANTFORCE force{-DI_FFNOMINALMAX / 4};
        DIEFFECT e{};
        e.dwSize = sizeof(e);
        e.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
        e.dwDuration = 300000;
        e.dwGain = DI_FFNOMINALMAX;
        e.dwTriggerButton = DIEB_NOTRIGGER;
        e.cAxes = 1;
        e.rgdwAxes = &axis;
        e.rglDirection = &direction;
        e.cbTypeSpecificParams = sizeof(force);
        e.lpvTypeSpecificParams = &force;
        DIJOYSTATE2 before{}, after{};
        d->Poll();
        d->GetDeviceState(sizeof(before), &before);
        if (SUCCEEDED(d->CreateEffect(GUID_ConstantForce, &e, &effect, nullptr)) && SUCCEEDED(effect->Start(1, 0))) {
            Sleep(350);
            d->Poll();
            d->GetDeviceState(sizeof(after), &after);
            if (std::abs(after.lX - before.lX) > 600) sign = after.lX > before.lX ? 1 : -1;
        }
        if (effect) { effect->Stop(); effect->Release(); }
        d->Unacquire();
    }
    d->Release();
    return sign;
}
int learn(IDirectInput8W* di, const GUID& id, DWORD product, const wchar_t* path) {
    HWND window = CreateWindowExW(0, L"STATIC", L"wheel_probe", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
    IDirectInputDevice8W* d = nullptr;
    if (!window || FAILED(di->CreateDevice(id, &d, nullptr))) return 1;
    d->SetDataFormat(&c_dfDIJoystick2);
    d->SetCooperativeLevel(window, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
    d->Acquire();
    Live live{d};
    std::puts("Press every pedal to the floor once and let go. Then let go of the wheel and press Enter.");
    while (!skipped()) Sleep(20);

    bool down = false;
    const int steer = ask_axis(live, "Turn the wheel right, a quarter turn or more.", -1, down);
    if (steer < 0) { std::puts("Nothing written: the steering is needed."); d->Release(); return 1; }
    if (down) std::puts("  This wheel counts downwards to the right, which the mod does not handle. Tell the author.");
    std::string text = "# Written by wheel_probe learn. Buttons count from 1.\n";
    char line[96];
    std::snprintf(line, sizeof(line), "device=%04lx:%04lx\nsteer=%s\n", product & 0xffff, product >> 16, names[steer]);
    text += line;
    const char* pedals[3]{"throttle", "brake", "clutch"};
    for (const char* pedal : pedals) {
        std::snprintf(line, sizeof(line), "Press the %s pedal to the floor.", pedal);
        const int axis = ask_axis(live, line, steer, down);
        std::snprintf(line, sizeof(line), "%s=%s%s\n", pedal, axis < 0 ? "none" : names[axis], axis >= 0 && down ? " inverted" : "");
        text += line;
    }
    const auto button = [&](const char* key, const char* what) {
        const int b = ask_button(live, what);
        if (b) std::snprintf(line, sizeof(line), "%s=%d\n", key, b);
        else std::snprintf(line, sizeof(line), "%s=none\n", key);
        text += line;
    };
    button("up", "Pull the right paddle (gear up).");
    button("down", "Pull the left paddle (gear down).");
    std::string gears = "gears=";
    const char* ordinal[6]{"1st", "2nd", "3rd", "4th", "5th", "6th"};
    for (const char* gear : ordinal) {
        std::snprintf(line, sizeof(line), "H-shifter: move into %s.", gear);
        const int b = ask_button(live, line);
        gears += b ? std::to_string(b) : std::string("none");
        gears += " ";
    }
    text += gears + "\n";
    button("reverse", "H-shifter: move into reverse.");
    button("manual", "Press the button that should switch manual on and off.");
    button("handbrake", "Press the handbrake button.");
    d->Unacquire();
    d->Release();

    std::puts("Last, force feedback. The wheel will turn gently by itself: keep hands clear.\nPress y to let it, or Enter to skip.");
    int key = _getch();
    if (key == 'y' || key == 'Y') {
        Sleep(1000);
        if (const int sign = which_way(di, id, window)) {
            std::snprintf(line, sizeof(line), "ffb_sign=%d\n", sign);
            text += line;
            std::printf("  ffb_sign=%d\n", sign);
        } else std::puts("  It did not move, so the direction is not known.");
    }
    text += "# turn=540      degrees of the wheel for full lock\n# ffb=30        force, percent\n# trueforce=40  vibration, percent\n# cylinders=8   for the engine's vibration\n";
    DestroyWindow(window);
    FILE* out = nullptr;
    if (_wfopen_s(&out, path, L"wb") || !out) { std::wprintf(L"Cannot write %ls\n", path); return 1; }
    fwrite(text.data(), 1, text.size(), out);
    fclose(out);
    std::wprintf(L"Written to %ls\n", path);
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    IDirectInput8W* di = nullptr;
    if (FAILED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                  reinterpret_cast<void**>(&di), nullptr))) return 1;
    di->EnumDevices(DI8DEVCLASS_GAMECTRL, on_device, nullptr, DIEDFL_ATTACHEDONLY);
    list_hid();
    if (argc > 1 && std::wstring(argv[1]) == L"learn") {
        // The first wheel, else the first controller there is.
        for (size_t i = 0; i < found.size(); ++i) {
            IDirectInputDevice8W* d = nullptr;
            if (FAILED(di->CreateDevice(found[i], &d, nullptr))) continue;
            DIDEVICEINSTANCEW info{sizeof(info)};
            d->GetDeviceInfo(&info);
            d->Release();
            if ((info.dwDevType & 0xff) == DI8DEVTYPE_DRIVING || i + 1 == found.size()) {
                const int result = learn(di, found[i], info.guidProduct.Data1, argc > 2 ? argv[2] : L"wheel.txt");
                di->Release();
                return result;
            }
        }
        std::puts("No wheel found.");
        di->Release();
        return 1;
    }
    IDirectInputDevice8W* wheel = nullptr;
    for (const auto& id : found) {
        IDirectInputDevice8W* d = nullptr;
        if (FAILED(di->CreateDevice(id, &d, nullptr))) continue;
        DIDEVCAPS caps{sizeof(caps)};
        d->GetCapabilities(&caps);
        std::printf("  axes=%lu buttons=%lu povs=%lu force=%d\n", caps.dwAxes, caps.dwButtons, caps.dwPOVs,
                    (caps.dwFlags & DIDC_FORCEFEEDBACK) ? 1 : 0);
        // The offsets below are then those of DIJOYSTATE2.
        d->SetDataFormat(&c_dfDIJoystick2);
        d->EnumObjects(on_object, nullptr, DIDFT_AXIS);
        if (caps.dwFlags & DIDC_FORCEFEEDBACK) d->EnumEffects(on_effect, nullptr, DIEFT_ALL);
        if (!wheel) wheel = d; else d->Release();
    }
    const int seconds = argc > 1 ? _wtoi(argv[1]) : 0;
    if (wheel && seconds > 0) {
        wheel->SetCooperativeLevel(GetDesktopWindow(), DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
        wheel->Acquire();
        DIJOYSTATE2 last{};
        bool first = true;
        const ULONGLONG end = GetTickCount64() + ULONGLONG(seconds) * 1000;
        while (GetTickCount64() < end) {
            DIJOYSTATE2 s{};
            wheel->Poll();
            if (FAILED(wheel->GetDeviceState(sizeof(s), &s))) { wheel->Acquire(); Sleep(20); continue; }
            const LONG now[8]{s.lX, s.lY, s.lZ, s.lRx, s.lRy, s.lRz, s.rglSlider[0], s.rglSlider[1]};
            const LONG was[8]{last.lX, last.lY, last.lZ, last.lRx, last.lRy, last.lRz, last.rglSlider[0], last.rglSlider[1]};
            for (int i = 0; i < 8; ++i)
                if (first || std::abs(now[i] - was[i]) > 3000) std::printf("t=%llu axis %s=%ld\n", GetTickCount64(), names[i], now[i]);
            for (int b = 0; b < 128; ++b)
                if ((s.rgbButtons[b] & 0x80) != (last.rgbButtons[b] & 0x80))
                    std::printf("t=%llu button %d %s\n", GetTickCount64(), b, (s.rgbButtons[b] & 0x80) ? "down" : "up");
            if (first || s.rgdwPOV[0] != last.rgdwPOV[0]) std::printf("t=%llu pov=%ld\n", GetTickCount64(), long(s.rgdwPOV[0]));
            // Keep the old axis value until it has moved far enough to print.
            DIJOYSTATE2 keep = s;
            if (!first) {
                LONG* k[8]{&keep.lX, &keep.lY, &keep.lZ, &keep.lRx, &keep.lRy, &keep.lRz, &keep.rglSlider[0], &keep.rglSlider[1]};
                for (int i = 0; i < 8; ++i)
                    if (std::abs(now[i] - was[i]) <= 3000) *k[i] = was[i];
            }
            last = keep;
            first = false;
            std::fflush(stdout);
            Sleep(10);
        }
        wheel->Unacquire();
    }
    if (wheel) wheel->Release();
    di->Release();
    return 0;
}
