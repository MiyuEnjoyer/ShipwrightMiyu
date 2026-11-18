#include "CustomSfx.h"

#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/archive/ArchiveManager.h>
#include <spdlog/spdlog.h>

// The dr_libs implementations are compiled in soh/resource/importer/AudioSampleFactory.cpp,
// so only the declarations are needed here.
#include <dr_wav.h>
#include <dr_mp3.h>
#include <dr_flac.h>
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace CustomSfx {
namespace {

// The game's audio engine always renders at 32 kHz (see OTRGlobals.cpp: InitAudio / OTRAudio_Thread)
constexpr uint32_t OUTPUT_SAMPLE_RATE = 32000;
constexpr size_t MAX_VOICES = 16;

struct Clip {
    std::vector<int16_t> stereo; // interleaved L/R at OUTPUT_SAMPLE_RATE
    size_t numFrames = 0;
};

struct Voice {
    std::shared_ptr<const Clip> clip;
    size_t position = 0; // in frames
    float volume = 1.0f;
};

// Decoded clips, keyed by path. A null entry means the file failed to load (so we don't retry or re-log every time).
std::mutex sCacheMutex;
std::unordered_map<std::string, std::shared_ptr<const Clip>> sCache;

// Handed from the game thread to the audio thread
std::mutex sPendingMutex;
std::vector<Voice> sPendingVoices;
bool sStopRequested = false;

// Only touched by the audio thread
std::vector<Voice> sActiveVoices;
std::vector<int32_t> sMixBuffer;

// MARK: - Decoding

struct OggMemory {
    const char* data;
    size_t size;
    size_t pos;
};

size_t OggRead(void* out, size_t size, size_t count, void* src) {
    OggMemory* mem = static_cast<OggMemory*>(src);
    size_t bytes = std::min(size * count, mem->size - mem->pos);
    memcpy(out, mem->data + mem->pos, bytes);
    mem->pos += bytes;
    return size == 0 ? 0 : bytes / size;
}

int OggSeek(void* src, ogg_int64_t offset, int whence) {
    OggMemory* mem = static_cast<OggMemory*>(src);
    int64_t newPos;
    switch (whence) {
        case SEEK_SET:
            newPos = offset;
            break;
        case SEEK_CUR:
            newPos = (int64_t)mem->pos + offset;
            break;
        case SEEK_END:
            newPos = (int64_t)mem->size + offset;
            break;
        default:
            return -1;
    }
    if (newPos < 0 || newPos > (int64_t)mem->size) {
        return -1;
    }
    mem->pos = (size_t)newPos;
    return 0;
}

int OggClose(void*) {
    return 0;
}

long OggTell(void* src) {
    return (long)static_cast<OggMemory*>(src)->pos;
}

bool DecodeOgg(const std::vector<char>& data, std::vector<int16_t>& pcm, uint32_t& channels, uint32_t& sampleRate) {
    OggMemory mem = { data.data(), data.size(), 0 };
    const ov_callbacks callbacks = { OggRead, OggSeek, OggClose, OggTell };

    OggVorbis_File vf;
    if (ov_open_callbacks(&mem, &vf, nullptr, 0, callbacks) != 0) {
        return false; // not Ogg Vorbis (Opus isn't supported here)
    }

    vorbis_info* info = ov_info(&vf, -1);
    channels = info->channels;
    sampleRate = info->rate;

    std::vector<char> bytes;
    char chunk[4096];
    int bitStream = 0;
    long read;
    while ((read = ov_read(&vf, chunk, sizeof(chunk), 0, 2, 1, &bitStream)) > 0) {
        bytes.insert(bytes.end(), chunk, chunk + read);
    }
    ov_clear(&vf);

    pcm.resize(bytes.size() / sizeof(int16_t));
    memcpy(pcm.data(), bytes.data(), pcm.size() * sizeof(int16_t));
    return true;
}

// Decodes to interleaved s16 at the file's own rate and channel count
bool Decode(const std::string& path, const std::vector<char>& data, std::vector<int16_t>& pcm, uint32_t& channels,
            uint32_t& sampleRate) {
    std::string ext = path.substr(path.find_last_of('.') + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });

    unsigned int ch = 0;
    unsigned int rate = 0;
    uint64_t frames = 0;

    if (ext == "ogg") {
        return DecodeOgg(data, pcm, channels, sampleRate);
    }

    if (ext == "mp3") {
        drmp3_config config;
        drmp3_uint64 frameCount = 0;
        drmp3_int16* out =
            drmp3_open_memory_and_read_pcm_frames_s16(data.data(), data.size(), &config, &frameCount, nullptr);
        if (out == nullptr) {
            return false;
        }
        ch = config.channels;
        rate = config.sampleRate;
        frames = frameCount;
        pcm.assign(out, out + frames * ch);
        drmp3_free(out, nullptr);
    } else if (ext == "wav") {
        drwav_uint64 frameCount = 0;
        drwav_int16* out =
            drwav_open_memory_and_read_pcm_frames_s16(data.data(), data.size(), &ch, &rate, &frameCount, nullptr);
        if (out == nullptr) {
            return false;
        }
        frames = frameCount;
        pcm.assign(out, out + frames * ch);
        drwav_free(out, nullptr);
    } else if (ext == "flac") {
        drflac_uint64 frameCount = 0;
        drflac_int16* out =
            drflac_open_memory_and_read_pcm_frames_s16(data.data(), data.size(), &ch, &rate, &frameCount, nullptr);
        if (out == nullptr) {
            return false;
        }
        frames = frameCount;
        pcm.assign(out, out + frames * ch);
        drflac_free(out, nullptr);
    } else {
        return false;
    }

    channels = ch;
    sampleRate = rate;
    return true;
}

// Converts to stereo at the output rate (linear interpolation; plenty for short sound effects)
std::shared_ptr<Clip> ToOutputFormat(const std::vector<int16_t>& pcm, uint32_t channels, uint32_t sampleRate) {
    auto clip = std::make_shared<Clip>();
    if (channels == 0 || sampleRate == 0) {
        return clip;
    }

    // Skip near-silent padding at the start (mp3 encoders add ~50ms) so sounds fire immediately
    constexpr int SILENCE_THRESHOLD = 64;
    const size_t totalFrames = pcm.size() / channels;
    size_t firstFrame = 0;
    while (firstFrame < totalFrames) {
        bool silent = true;
        for (uint32_t c = 0; c < channels; c++) {
            if (std::abs((int)pcm[firstFrame * channels + c]) > SILENCE_THRESHOLD) {
                silent = false;
                break;
            }
        }
        if (!silent) {
            break;
        }
        firstFrame++;
    }

    const int16_t* src = pcm.data() + firstFrame * channels;
    const size_t inFrames = totalFrames - firstFrame;
    if (inFrames == 0) {
        return clip;
    }

    const double step = (double)sampleRate / OUTPUT_SAMPLE_RATE;
    const size_t outFrames = (size_t)(inFrames / step);
    clip->numFrames = outFrames;
    clip->stereo.resize(outFrames * 2);

    for (size_t i = 0; i < outFrames; i++) {
        const double srcPos = i * step;
        const size_t i0 = std::min((size_t)srcPos, inFrames - 1);
        const size_t i1 = std::min(i0 + 1, inFrames - 1);
        const float frac = (float)(srcPos - (double)i0);

        for (uint32_t c = 0; c < 2; c++) {
            const uint32_t srcChannel = std::min(c, channels - 1); // mono goes to both sides
            const float s0 = src[i0 * channels + srcChannel];
            const float s1 = src[i1 * channels + srcChannel];
            clip->stereo[i * 2 + c] = (int16_t)(s0 + (s1 - s0) * frac);
        }
    }

    return clip;
}

std::shared_ptr<const Clip> GetClip(const std::string& path) {
    std::lock_guard<std::mutex> lock(sCacheMutex);

    auto it = sCache.find(path);
    if (it != sCache.end()) {
        return it->second;
    }

    std::shared_ptr<const Clip> result = nullptr;

    auto file = Ship::Context::GetInstance()->GetResourceManager()->GetArchiveManager()->LoadFile(path);
    if (file == nullptr || file->Buffer == nullptr || file->Buffer->empty()) {
        SPDLOG_ERROR("[CustomSfx] Couldn't find {} in any loaded archive", path);
    } else {
        std::vector<int16_t> pcm;
        uint32_t channels = 0;
        uint32_t sampleRate = 0;
        if (!Decode(path, *file->Buffer, pcm, channels, sampleRate)) {
            SPDLOG_ERROR("[CustomSfx] Couldn't decode {} (supported: wav, mp3, flac, ogg vorbis)", path);
        } else {
            auto clip = ToOutputFormat(pcm, channels, sampleRate);
            if (clip->numFrames > 0) {
                result = clip;
            } else {
                SPDLOG_ERROR("[CustomSfx] {} decoded to no audio", path);
            }
        }
    }

    sCache[path] = result;
    return result;
}

} // namespace

// MARK: - Public API

bool Play(const std::string& path, float volume) {
    std::shared_ptr<const Clip> clip = GetClip(path);
    if (clip == nullptr) {
        return false;
    }

    if (volume <= 0.0f) {
        return true; // muted, but the sound itself is fine
    }

    std::lock_guard<std::mutex> lock(sPendingMutex);
    sPendingVoices.push_back({ clip, 0, volume });
    return true;
}

void StopAll() {
    std::lock_guard<std::mutex> lock(sPendingMutex);
    sPendingVoices.clear();
    sStopRequested = true;
}

void MixIntoGameAudio(int16_t* samples, size_t numFrames) {
    {
        std::lock_guard<std::mutex> lock(sPendingMutex);
        if (sStopRequested) {
            sActiveVoices.clear();
            sStopRequested = false;
        }
        for (Voice& voice : sPendingVoices) {
            sActiveVoices.push_back(std::move(voice));
        }
        sPendingVoices.clear();
    }

    if (sActiveVoices.empty() || samples == nullptr || numFrames == 0) {
        return;
    }

    // If someone spams sounds, drop the oldest ones
    if (sActiveVoices.size() > MAX_VOICES) {
        sActiveVoices.erase(sActiveVoices.begin(), sActiveVoices.end() - MAX_VOICES);
    }

    const size_t numSamples = numFrames * 2;
    sMixBuffer.assign(samples, samples + numSamples);

    for (Voice& voice : sActiveVoices) {
        const Clip& clip = *voice.clip;
        const size_t framesToMix = std::min(numFrames, clip.numFrames - voice.position);
        const int16_t* src = clip.stereo.data() + voice.position * 2;

        for (size_t i = 0; i < framesToMix * 2; i++) {
            sMixBuffer[i] += (int32_t)(src[i] * voice.volume);
        }
        voice.position += framesToMix;
    }

    for (size_t i = 0; i < numSamples; i++) {
        samples[i] = (int16_t)std::clamp(sMixBuffer[i], (int32_t)INT16_MIN, (int32_t)INT16_MAX);
    }

    sActiveVoices.erase(std::remove_if(sActiveVoices.begin(), sActiveVoices.end(),
                                       [](const Voice& v) { return v.position >= v.clip->numFrames; }),
                        sActiveVoices.end());
}

} // namespace CustomSfx
