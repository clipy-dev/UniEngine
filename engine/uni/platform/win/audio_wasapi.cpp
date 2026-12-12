// UniEngine Windows 音訊輸出：WASAPI shared mode，事件驅動，float32 stereo
#include "uni/platform/platform.h"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <atomic>
#include <thread>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

namespace {

// 自行定義 GUID，不必連結 uuid / ksuser
const GUID kCLSID_MMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const GUID kIID_IMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const GUID kIID_IAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const GUID kIID_IAudioRenderClient = {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
const GUID kSubtypeFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

constexpr int kRate = 48000;

std::atomic<bool> g_quit{false};
std::thread g_thread;
uni::platform::AudioCallback g_cb = nullptr;
void* g_user = nullptr;

template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

// 開啟預設輸出裝置並持續播放，直到 g_quit；裝置拔除時回傳 false 讓外層重試
bool runDevice(HANDLE event) {
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    bool ok = false;

    do {
        if (FAILED(CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, kIID_IMMDeviceEnumerator,
                                    reinterpret_cast<void**>(&enumerator)))) break;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) break;
        if (FAILED(device->Activate(kIID_IAudioClient, CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client)))) break;

        WAVEFORMATEXTENSIBLE fmt{};
        fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        fmt.Format.nChannels = 2;
        fmt.Format.nSamplesPerSec = kRate;
        fmt.Format.wBitsPerSample = 32;
        fmt.Format.nBlockAlign = 8;
        fmt.Format.nAvgBytesPerSec = kRate * 8;
        fmt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        fmt.Samples.wValidBitsPerSample = 32;
        fmt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        fmt.SubFormat = kSubtypeFloat;

        const REFERENCE_TIME bufferDuration = 400000;  // 40ms
        if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                      AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                          AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                      bufferDuration, 0, reinterpret_cast<WAVEFORMATEX*>(&fmt), nullptr))) break;
        if (FAILED(client->SetEventHandle(event))) break;
        UINT32 bufferFrames = 0;
        client->GetBufferSize(&bufferFrames);
        if (FAILED(client->GetService(kIID_IAudioRenderClient, reinterpret_cast<void**>(&render)))) break;
        if (FAILED(client->Start())) break;
        ok = true;

        while (!g_quit) {
            WaitForSingleObject(event, 100);
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) { ok = false; break; }  // 裝置被拔除
            const UINT32 avail = bufferFrames - padding;
            if (avail == 0) continue;
            BYTE* data = nullptr;
            if (FAILED(render->GetBuffer(avail, &data))) { ok = false; break; }
            g_cb(g_user, reinterpret_cast<float*>(data), static_cast<int>(avail));
            render->ReleaseBuffer(avail, 0);
        }
        client->Stop();
    } while (false);

    release(render);
    release(client);
    release(device);
    release(enumerator);
    return ok;
}

void audioThread() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    while (!g_quit) {
        runDevice(event);
        // 沒有裝置或裝置變更：稍後重試（例如插上耳機）
        for (int i = 0; i < 10 && !g_quit; ++i) Sleep(100);
    }
    CloseHandle(event);
    CoUninitialize();
}

} // namespace

namespace uni::platform {

bool audioOpen(AudioCallback cb, void* user, int& outSampleRate) {
    g_cb = cb;
    g_user = user;
    g_quit = false;
    g_thread = std::thread(audioThread);
    outSampleRate = kRate;  // AUTOCONVERTPCM：系統負責轉換成裝置格式
    return true;
}

void audioClose() {
    g_quit = true;
    if (g_thread.joinable()) g_thread.join();
}

} // namespace uni::platform
