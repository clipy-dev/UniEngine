#include "uni/audio/audio.h"
#include "uni/core/log.h"
#include "uni/core/types.h"
#include "uni/core/vfs.h"
#include "uni/platform/platform.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>

#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

namespace uni {
namespace {

constexpr float kStreamThresholdSec = 10.0f;
constexpr int kStreamChunk = 4096;  // 每次串流解碼的影格數

struct SoundData {
    // PCM（已解碼）
    std::vector<int16_t> pcm;  // 交錯
    int channels = 1;
    int rate = 44100;
    size_t frames = 0;
    // 串流（OGG 原始位元組）
    std::vector<uint8_t> ogg;
    bool streaming = false;
};

uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

bool decodeWav(const std::vector<uint8_t>& b, SoundData& out) {
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) return false;
    int format = 0, channels = 0, rate = 0, bits = 0;
    const uint8_t* data = nullptr;
    size_t dataSize = 0;
    for (size_t p = 12; p + 8 <= b.size();) {
        const uint32_t size = rd32(&b[p + 4]);
        const uint8_t* c = &b[p + 8];
        if (p + 8 + size > b.size()) break;
        if (!std::memcmp(&b[p], "fmt ", 4) && size >= 16) {
            format = rd16(c);
            channels = rd16(c + 2);
            rate = static_cast<int>(rd32(c + 4));
            bits = rd16(c + 14);
            if (format == 0xFFFE && size >= 26) format = rd16(c + 24);  // WAVE_FORMAT_EXTENSIBLE
        } else if (!std::memcmp(&b[p], "data", 4)) {
            data = c;
            dataSize = size;
        }
        p += 8 + size + (size & 1);
    }
    if (!data || channels <= 0 || rate <= 0 || (format != 1 && format != 3)) return false;
    const int bytesPer = bits / 8;
    const size_t frames = dataSize / (bytesPer * channels);
    out.channels = std::min(channels, 2);
    out.rate = rate;
    out.frames = frames;
    out.pcm.resize(frames * out.channels);
    for (size_t f = 0; f < frames; ++f)
        for (int ch = 0; ch < out.channels; ++ch) {
            const uint8_t* s = data + (f * channels + ch) * bytesPer;
            float v = 0;
            if (format == 3 && bits == 32) { float fv; std::memcpy(&fv, s, 4); v = fv; }
            else if (bits == 8) v = (s[0] - 128) / 128.0f;
            else if (bits == 16) v = static_cast<int16_t>(rd16(s)) / 32768.0f;
            else if (bits == 24) v = static_cast<int32_t>((s[0] << 8) | (s[1] << 16) | (uint32_t(s[2]) << 24)) / 2147483648.0f;
            else if (bits == 32) v = static_cast<int32_t>(rd32(s)) / 2147483648.0f;
            out.pcm[f * out.channels + ch] = static_cast<int16_t>(clamp(v, -1.0f, 1.0f) * 32767.0f);
        }
    return true;
}

bool decodeOgg(std::vector<uint8_t>& b, SoundData& out) {
    int err = 0;
    stb_vorbis* v = stb_vorbis_open_memory(b.data(), static_cast<int>(b.size()), &err, nullptr);
    if (!v) return false;
    const stb_vorbis_info info = stb_vorbis_get_info(v);
    const unsigned frames = stb_vorbis_stream_length_in_samples(v);
    out.channels = std::min(info.channels, 2);
    out.rate = static_cast<int>(info.sample_rate);
    out.frames = frames;
    if (frames > info.sample_rate * kStreamThresholdSec) {
        stb_vorbis_close(v);
        out.streaming = true;
        out.ogg = std::move(b);
        return true;
    }
    out.pcm.resize(static_cast<size_t>(frames) * out.channels);
    const int got = stb_vorbis_get_samples_short_interleaved(v, out.channels, out.pcm.data(), static_cast<int>(out.pcm.size()));
    out.frames = static_cast<size_t>(std::max(got, 0));
    out.pcm.resize(out.frames * out.channels);
    stb_vorbis_close(v);
    return true;
}

struct VoiceState {
    Voice id = 0;
    std::shared_ptr<SoundData> sound;
    double pos = 0.0;  // 來源影格位置
    float volume = 1, pan = 0, pitch = 1;
    bool loop = false;
    Bus bus = Bus::Sfx;
    bool done = false;
    // 串流
    stb_vorbis* vorbis = nullptr;
    std::vector<int16_t> buf;  // stereo
    size_t bufStart = 0;       // buf[0] 對應的來源影格
    size_t bufFrames = 0;
    bool eof = false;

    ~VoiceState() {
        if (vorbis) stb_vorbis_close(vorbis);
    }

    // 取得來源影格（stereo float）；超出範圍回傳 false
    bool frame(size_t i, float& l, float& r) {
        const SoundData& s = *sound;
        if (!s.streaming) {
            if (i >= s.frames) return false;
            const int16_t* p = &s.pcm[i * s.channels];
            l = p[0] / 32768.0f;
            r = (s.channels == 2 ? p[1] : p[0]) / 32768.0f;
            return true;
        }
        while (i >= bufStart + bufFrames) {
            if (eof) return false;
            refill();
        }
        if (i < bufStart) return false;
        const int16_t* p = &buf[(i - bufStart) * 2];
        l = p[0] / 32768.0f;
        r = p[1] / 32768.0f;
        return true;
    }

    void refill() {
        if (!vorbis) {
            int err = 0;
            vorbis = stb_vorbis_open_memory(sound->ogg.data(), static_cast<int>(sound->ogg.size()), &err, nullptr);
            if (!vorbis) { eof = true; return; }
        }
        // 保留最後一個影格，給線性插值用
        size_t keep = bufFrames > 0 ? 1 : 0;
        std::vector<int16_t> tail;
        if (keep) tail.assign(buf.end() - 2, buf.end());
        buf.resize((keep + kStreamChunk) * 2);
        if (keep) std::copy(tail.begin(), tail.end(), buf.begin());
        const int got = stb_vorbis_get_samples_short_interleaved(vorbis, 2, buf.data() + keep * 2, kStreamChunk * 2);
        bufStart = bufStart + bufFrames - keep;
        bufFrames = keep + static_cast<size_t>(std::max(got, 0));
        if (got <= 0) eof = true;
    }

    void rewind() {
        pos = 0.0;
        if (sound->streaming) {
            if (vorbis) stb_vorbis_seek_start(vorbis);
            buf.clear();
            bufStart = bufFrames = 0;
            eof = false;
        }
    }
};

} // namespace

struct Audio::Impl {
    mutable std::mutex mutex;
    std::vector<std::shared_ptr<SoundData>> sounds;  // id = index + 1
    std::vector<std::unique_ptr<VoiceState>> voices;
    Voice nextVoice = 1;
    float master = 1.0f;
    float busVol[static_cast<int>(Bus::Count)] = {1.0f, 1.0f};
    std::atomic<bool> paused{false};
    std::atomic<int> rate{48000};
    bool running = false;

    VoiceState* find(Voice v) {
        for (auto& x : voices)
            if (x->id == v) return x.get();
        return nullptr;
    }
};

static void audioCallback(void* user, float* out, int frames) { static_cast<Audio*>(user)->mix(out, frames); }

Audio::Audio() : impl_(std::make_unique<Impl>()) {}
Audio::~Audio() { shutdown(); }

bool Audio::start() {
    if (impl_->running) return true;
    int rate = 48000;
    if (!platform::audioOpen(audioCallback, this, rate)) {
        UNI_WARN("Audio device unavailable, sound disabled");
        return false;
    }
    impl_->rate = rate;
    impl_->running = true;
    UNI_INFO("Audio started at %d Hz", rate);
    return true;
}

void Audio::shutdown() {
    if (!impl_->running) return;
    platform::audioClose();
    impl_->running = false;
    std::lock_guard lock(impl_->mutex);
    impl_->voices.clear();
}

bool Audio::running() const { return impl_->running; }
int Audio::sampleRate() const { return impl_->rate; }
void Audio::setPaused(bool p) { impl_->paused = p; }

int Audio::activeVoices() const {
    std::lock_guard lock(impl_->mutex);
    return static_cast<int>(impl_->voices.size());
}

Sound Audio::loadFromMemory(std::vector<uint8_t> bytes) {
    auto sd = std::make_shared<SoundData>();
    bool ok = false;
    if (bytes.size() >= 4 && !std::memcmp(bytes.data(), "RIFF", 4)) ok = decodeWav(bytes, *sd);
    else if (bytes.size() >= 4 && !std::memcmp(bytes.data(), "OggS", 4)) ok = decodeOgg(bytes, *sd);
    if (!ok) {
        UNI_ERROR("Unsupported or broken audio data (WAV / OGG Vorbis only)");
        return {};
    }
    std::lock_guard lock(impl_->mutex);
    for (size_t i = 0; i < impl_->sounds.size(); ++i)
        if (!impl_->sounds[i]) {
            impl_->sounds[i] = sd;
            return Sound{static_cast<uint32_t>(i + 1)};
        }
    impl_->sounds.push_back(sd);
    return Sound{static_cast<uint32_t>(impl_->sounds.size())};
}

Sound Audio::load(std::string_view path) {
    std::vector<uint8_t> bytes;
    if (!vfs::read(path, bytes)) return {};
    Sound s = loadFromMemory(std::move(bytes));
    if (!s.valid()) UNI_ERROR("  while loading %s", std::string(path).c_str());
    return s;
}

void Audio::unload(Sound& s) {
    std::lock_guard lock(impl_->mutex);
    if (s.id && s.id <= impl_->sounds.size()) impl_->sounds[s.id - 1].reset();  // 播放中的 voice 仍持有資料
    s = {};
}

float Audio::duration(Sound s) const {
    std::lock_guard lock(impl_->mutex);
    if (!s.id || s.id > impl_->sounds.size() || !impl_->sounds[s.id - 1]) return 0.0f;
    auto& d = *impl_->sounds[s.id - 1];
    return static_cast<float>(d.frames) / d.rate;
}

Voice Audio::play(Sound s, const PlayOptions& o) {
    std::lock_guard lock(impl_->mutex);
    if (!s.id || s.id > impl_->sounds.size() || !impl_->sounds[s.id - 1]) return 0;
    if (impl_->voices.size() >= 64) impl_->voices.erase(impl_->voices.begin());  // 最多 64 個同時發聲
    auto v = std::make_unique<VoiceState>();
    v->id = impl_->nextVoice++;
    if (impl_->nextVoice == 0) impl_->nextVoice = 1;
    v->sound = impl_->sounds[s.id - 1];
    v->volume = o.volume;
    v->pan = clamp(o.pan, -1.0f, 1.0f);
    v->pitch = std::max(o.pitch, 0.01f);
    v->loop = o.loop;
    v->bus = o.bus;
    Voice id = v->id;
    impl_->voices.push_back(std::move(v));
    return id;
}

void Audio::stop(Voice id) {
    std::lock_guard lock(impl_->mutex);
    auto& vs = impl_->voices;
    vs.erase(std::remove_if(vs.begin(), vs.end(), [id](auto& v) { return v->id == id; }), vs.end());
}

void Audio::stopAll() {
    std::lock_guard lock(impl_->mutex);
    impl_->voices.clear();
}

bool Audio::isPlaying(Voice id) const {
    std::lock_guard lock(impl_->mutex);
    for (auto& v : impl_->voices)
        if (v->id == id && !v->done) return true;
    return false;
}

void Audio::setVolume(Voice id, float vol) {
    std::lock_guard lock(impl_->mutex);
    if (auto* v = impl_->find(id)) v->volume = vol;
}

void Audio::setPitch(Voice id, float p) {
    std::lock_guard lock(impl_->mutex);
    if (auto* v = impl_->find(id)) v->pitch = std::max(p, 0.01f);
}

void Audio::setMasterVolume(float v) { std::lock_guard lock(impl_->mutex); impl_->master = std::max(0.0f, v); }
float Audio::masterVolume() const { std::lock_guard lock(impl_->mutex); return impl_->master; }
void Audio::setBusVolume(Bus b, float v) { std::lock_guard lock(impl_->mutex); impl_->busVol[static_cast<int>(b)] = std::max(0.0f, v); }

void Audio::mix(float* out, int frames) {
    std::memset(out, 0, sizeof(float) * 2 * static_cast<size_t>(frames));
    if (impl_->paused) return;
    std::lock_guard lock(impl_->mutex);
    const double outRate = impl_->rate;

    for (auto& vp : impl_->voices) {
        VoiceState& v = *vp;
        if (v.done) continue;
        const SoundData& s = *v.sound;
        const double step = v.pitch * s.rate / outRate;
        const float gain = v.volume * impl_->master * impl_->busVol[static_cast<int>(v.bus)];
        const float gl = gain * std::min(1.0f, 1.0f - v.pan), gr = gain * std::min(1.0f, 1.0f + v.pan);

        for (int f = 0; f < frames; ++f) {
            const size_t i = static_cast<size_t>(v.pos);
            float l0, r0, l1, r1;
            if (!v.frame(i, l0, r0)) {
                if (v.loop && s.frames > 0) {
                    v.rewind();
                    if (!v.frame(0, l0, r0)) { v.done = true; break; }
                } else {
                    v.done = true;
                    break;
                }
            }
            if (!v.frame(static_cast<size_t>(v.pos) + 1, l1, r1)) { l1 = l0; r1 = r0; }
            const float t = static_cast<float>(v.pos - std::floor(v.pos));
            out[f * 2] += (l0 + (l1 - l0) * t) * gl;
            out[f * 2 + 1] += (r0 + (r1 - r0) * t) * gr;
            v.pos += step;
        }
    }
    auto& vs = impl_->voices;
    vs.erase(std::remove_if(vs.begin(), vs.end(), [](auto& v) { return v->done; }), vs.end());

    // 柔和限幅，避免多個聲音疊加時爆音
    for (int i = 0; i < frames * 2; ++i) {
        float x = out[i];
        out[i] = x > 1.0f || x < -1.0f ? std::tanh(x) : x;
    }
}

} // namespace uni
