#pragma once
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace uni {

struct Sound {
    uint32_t id = 0;
    bool valid() const { return id != 0; }
};

using Voice = uint32_t;  // 0 = 無效

enum class Bus : uint8_t { Sfx = 0, Music = 1, Count };

struct PlayOptions {
    float volume = 1.0f;
    float pan = 0.0f;    // -1 左 ~ 1 右
    float pitch = 1.0f;  // 播放速度
    bool loop = false;
    Bus bus = Bus::Sfx;
};

// 軟體混音器。WAV（PCM 8/16/24/32、float）與 OGG Vorbis；
// 長的 OGG（> 10 秒）會串流解碼，不會整首放進記憶體。
// 輸出後端：Windows WASAPI / Android AAudio（在平台層）。
class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    Sound load(std::string_view vfsPath);
    Sound loadFromMemory(std::vector<uint8_t> bytes);
    void unload(Sound& s);
    float duration(Sound s) const;  // 秒

    Voice play(Sound s, const PlayOptions& opt = {});
    void stop(Voice v);
    void stopAll();
    bool isPlaying(Voice v) const;
    void setVolume(Voice v, float volume);
    void setPitch(Voice v, float pitch);

    void setMasterVolume(float v);
    void setBusVolume(Bus b, float v);
    float masterVolume() const;

    // ---- 引擎 / 平台 ----
    bool start();          // 開啟音訊裝置
    void shutdown();
    bool running() const;
    void setPaused(bool paused);
    int sampleRate() const;
    void mix(float* out, int frames);  // stereo 交錯，於音訊執行緒呼叫
    int activeVoices() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace uni
