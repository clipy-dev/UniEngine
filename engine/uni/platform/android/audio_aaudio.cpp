// UniEngine Android 音訊輸出：AAudio（API 26+），低延遲 float32 stereo
#include "uni/platform/platform.h"

#include <aaudio/AAudio.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

namespace {

std::mutex g_mutex;
AAudioStream* g_stream = nullptr;
uni::platform::AudioCallback g_cb = nullptr;
void* g_user = nullptr;
std::atomic<bool> g_closing{false};

aaudio_data_callback_result_t dataCallback(AAudioStream* stream, void*, void* audioData, int32_t numFrames) {
    if (AAudioStream_getChannelCount(stream) == 2) {
        g_cb(g_user, static_cast<float*>(audioData), numFrames);
    } else {
        std::memset(audioData, 0, sizeof(float) * numFrames * AAudioStream_getChannelCount(stream));
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

bool openStream(int& rate);

void errorCallback(AAudioStream*, void*, aaudio_result_t error) {
    // 裝置變更（例如拔掉耳機）：不能在回呼中關閉，改在另一條執行緒重開
    if (error != AAUDIO_ERROR_DISCONNECTED || g_closing) return;
    std::thread([] {
        std::lock_guard lock(g_mutex);
        if (g_closing) return;
        if (g_stream) {
            AAudioStream_requestStop(g_stream);
            AAudioStream_close(g_stream);
            g_stream = nullptr;
        }
        int rate = 0;
        openStream(rate);
    }).detach();
}

bool openStream(int& rate) {
    AAudioStreamBuilder* b = nullptr;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setSampleRate(b, 48000);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(b, dataCallback, nullptr);
    AAudioStreamBuilder_setErrorCallback(b, errorCallback, nullptr);
    AAudioStream* s = nullptr;
    const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK || !s) {
        UNI_ERROR("AAudio open failed: %s", AAudio_convertResultToText(r));
        return false;
    }
    rate = AAudioStream_getSampleRate(s);
    g_stream = s;
    AAudioStream_requestStart(s);
    return true;
}

} // namespace

namespace uni::platform {

bool audioOpen(AudioCallback cb, void* user, int& outSampleRate) {
    std::lock_guard lock(g_mutex);
    g_cb = cb;
    g_user = user;
    g_closing = false;
    // 混音器以第一次開啟的取樣率為準；重開時要求相同取樣率（AAudio 會自行轉換）
    return openStream(outSampleRate);
}

void audioClose() {
    g_closing = true;
    std::lock_guard lock(g_mutex);
    if (g_stream) {
        AAudioStream_requestStop(g_stream);
        AAudioStream_close(g_stream);
        g_stream = nullptr;
    }
}

} // namespace uni::platform
