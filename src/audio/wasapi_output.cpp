#include "wasapi_output.hpp"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <wrl/client.h>
#include <algorithm>
#include <memory>

namespace motorsport::audio {
using Microsoft::WRL::ComPtr;

bool WasapiOutput::open(Source& source) {
    if (worker_.joinable()) return false;
    quit_ = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if (!quit_) return false;
    packets = 0;
    error = 0;
    try {
        worker_ = std::thread([this,&source] {
            auto result = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            if (FAILED(result)) { error = result; return; }
            for (DWORD wait = 250; WaitForSingleObject(quit_,0) == WAIT_TIMEOUT;
                 wait = std::min(4000ul,wait*2)) {
                result = stream(source);
                hz = 0;
                error = result;
                if (SUCCEEDED(result) || WaitForSingleObject(quit_,wait) != WAIT_TIMEOUT) break;
            }
            CoUninitialize();
        });
    } catch (...) {
        CloseHandle(quit_);
        quit_ = nullptr;
        return false;
    }
    return true;
}

void WasapiOutput::stop() noexcept {
    if (!worker_.joinable()) return;
    SetEvent(quit_);
    worker_.join();
    CloseHandle(quit_);
    quit_ = nullptr;
}

#define TRY_AUDIO(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) return hr_; } while (false)
long WasapiOutput::stream(Source& source) noexcept {
    std::unique_ptr<void,decltype(&CloseHandle)> ready(
        CreateEventW(nullptr,FALSE,FALSE,nullptr),CloseHandle);
    if (!ready) return HRESULT_FROM_WIN32(GetLastError());
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    TRY_AUDIO(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices)));
    TRY_AUDIO(devices->GetDefaultAudioEndpoint(eRender,eConsole,&device));
    TRY_AUDIO(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
                              reinterpret_cast<void**>(client.GetAddressOf())));
    WAVEFORMATEX* fmt{};
    TRY_AUDIO(client->GetMixFormat(&fmt));
    std::unique_ptr<WAVEFORMATEX,decltype(&CoTaskMemFree)> format(fmt,CoTaskMemFree);
    bool floating = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        floating = ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT &&
                   (ext->dwChannelMask == 0 || ext->dwChannelMask == KSAUDIO_SPEAKER_STEREO);
    }
    if (!floating || fmt->nChannels != 2 || fmt->wBitsPerSample != 32 || fmt->nBlockAlign != 8 ||
        (fmt->nSamplesPerSec != 44100 && fmt->nSamplesPerSec != 48000))
        return AUDCLNT_E_UNSUPPORTED_FORMAT;
    TRY_AUDIO(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                 0,0,fmt,nullptr));
    TRY_AUDIO(client->SetEventHandle(ready.get()));
    TRY_AUDIO(client->GetService(IID_PPV_ARGS(&render)));
    UINT32 capacity{};
    TRY_AUDIO(client->GetBufferSize(&capacity));
    if (!source.start(static_cast<int>(fmt->nSamplesPerSec))) return E_INVALIDARG;
    BYTE* bytes{};
    TRY_AUDIO(render->GetBuffer(capacity,&bytes));
    TRY_AUDIO(render->ReleaseBuffer(capacity,AUDCLNT_BUFFERFLAGS_SILENT));
    TRY_AUDIO(client->Start());
    error = 0;
    hz = static_cast<int>(fmt->nSamplesPerSec);
    HANDLE handles[] = {quit_,ready.get()};
    for (;;) {
        const DWORD event = WaitForMultipleObjects(2,handles,FALSE,1500);
        if (event == WAIT_OBJECT_0) return client->Stop();
        if (event != WAIT_OBJECT_0+1) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        UINT32 used{};
        TRY_AUDIO(client->GetCurrentPadding(&used));
        if (used > capacity) return E_UNEXPECTED;
        const UINT32 frames = capacity-used;
        if (!frames) continue;
        TRY_AUDIO(render->GetBuffer(frames,&bytes));
        auto samples = std::span(reinterpret_cast<float*>(bytes),2ull*frames);
        while (!samples.empty()) {
            auto slice = samples.first(std::min<size_t>(samples.size(),1024));
            source.fill(slice);
            samples = samples.subspan(slice.size());
        }
        TRY_AUDIO(render->ReleaseBuffer(frames,0));
        ++packets;
    }
}
#undef TRY_AUDIO
} // namespace motorsport::audio
