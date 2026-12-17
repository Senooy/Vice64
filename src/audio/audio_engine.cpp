#include "audio_engine.h"

#include "../core/config.h"
#include "../core/log.h"

#include <cmath>
#include <cstring>

namespace v64::audio {

AudioEngine::~AudioEngine() {
    shutdown();
}

bool AudioEngine::init(HMODULE sm64Lib, const uint8_t* romData, std::recursive_mutex& sm64Lock, bool openDevice) {
    if (initialized_.load(std::memory_order_acquire)) return true;
    if (!sm64Lib || !romData) return false;

    sm64Lock_ = &sm64Lock;
    pfnInit_ = reinterpret_cast<PFN_AudioInit>(GetProcAddress(sm64Lib, "sm64_audio_init"));
    pfnTick_ = reinterpret_cast<PFN_AudioTick>(GetProcAddress(sm64Lib, "sm64_audio_tick"));
    pfnPlayGlobal_ = reinterpret_cast<PFN_PlaySoundGlobal>(GetProcAddress(sm64Lib, "sm64_play_sound_global"));
    pfnSetVol_ = reinterpret_cast<PFN_SetSoundVolume>(GetProcAddress(sm64Lib, "sm64_set_sound_volume"));

    if (!pfnInit_ || !pfnTick_) {
        logf("audio: sm64.dll missing audio exports");
        return false;
    }

    {
        std::lock_guard<std::recursive_mutex> lock(*sm64Lock_);
        pfnInit_(romData);
        const float vol = config().audioVol.load(std::memory_order_relaxed);
        if (pfnSetVol_) {
            pfnSetVol_(vol);
        }
        appliedVol_ = vol;
    }
    initialized_.store(true, std::memory_order_release);

    if (!openDevice) {
        return true;
    }

    wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!wakeEvent_) return false;

    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = 32000;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = 32000 * 4;

    const MMRESULT mr = waveOutOpen(
        &hWave_, WAVE_MAPPER, &wf,
        reinterpret_cast<DWORD_PTR>(wakeEvent_), 0, CALLBACK_EVENT);
    if (mr != MMSYSERR_NOERROR) {
        logf("audio: waveOutOpen failed mmr=%u", static_cast<unsigned>(mr));
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
        return false;
    }

    for (int i = 0; i < BUF_COUNT; ++i) {
        hdrs_[i] = WAVEHDR{};
        hdrs_[i].lpData = reinterpret_cast<LPSTR>(pcm_[i]);
        hdrs_[i].dwBufferLength = sizeof(pcm_[i]);
        if (waveOutPrepareHeader(hWave_, &hdrs_[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
            prepared_[i] = true;
            inUse_[i] = false;
        }
    }

    stopping_.store(false, std::memory_order_release);
    thread_ = CreateThread(nullptr, 0, &AudioEngine::threadProc, this, 0, nullptr);
    logf("audio: SM64 32kHz stereo waveOut ready vol=%.2f", appliedVol_);
    return thread_ != nullptr;
}

void AudioEngine::setActive(bool on) {
    const bool prev = playing_.exchange(on, std::memory_order_acq_rel);
    if (on && !prev && wakeEvent_) {
        SetEvent(wakeEvent_);
    }
}

void AudioEngine::setMuted(bool m) {
    muted_.store(m, std::memory_order_relaxed);
}

void AudioEngine::playGlobal(uint32_t soundBits) {
    if (!initialized_.load(std::memory_order_acquire) || !pfnPlayGlobal_ || !sm64Lock_ ||
        muted_.load(std::memory_order_relaxed)) {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(*sm64Lock_);
    pfnPlayGlobal_(static_cast<int32_t>(soundBits));
}

uint32_t AudioEngine::playDialogueVoice(uint32_t seed) {
    if (muted_.load(std::memory_order_relaxed)) return 0u;
    const uint32_t snd = dialogueBag_.next(DIALOGUE_VOICES, seed);
    playGlobal(snd);
    return snd;
}

uint32_t AudioEngine::playCombatVoice(uint32_t seed) {
    if (muted_.load(std::memory_order_relaxed)) return 0u;
    const uint32_t snd = combatBag_.next(COMBAT_VOICES, seed);
    playGlobal(snd);
    return snd;
}

uint32_t AudioEngine::tickAudio(uint32_t queued, uint32_t desired, int16_t* out) {
    if (!initialized_.load(std::memory_order_acquire) || !pfnTick_ || !sm64Lock_ || !out) {
        return 0u;
    }
    std::lock_guard<std::recursive_mutex> lock(*sm64Lock_);
    return pfnTick_(queued, desired, out);
}

void AudioEngine::applyVolumeIfChanged() {
    if (!initialized_.load(std::memory_order_acquire) || !pfnSetVol_ || !sm64Lock_) return;
    const float vol = muted_.load(std::memory_order_relaxed)
                          ? 0.0f
                          : config().audioVol.load(std::memory_order_relaxed);
    if (std::fabs(vol - appliedVol_) > 0.005f) {
        std::lock_guard<std::recursive_mutex> lock(*sm64Lock_);
        pfnSetVol_(vol);
        appliedVol_ = vol;
    }
}

void AudioEngine::shutdown() {
    stopping_.store(true, std::memory_order_release);
    playing_.store(false, std::memory_order_release);
    if (wakeEvent_) {
        SetEvent(wakeEvent_);
    }
    if (thread_) {
        WaitForSingleObject(thread_, 1500);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (hWave_) {
        waveOutReset(hWave_);
        for (int i = 0; i < BUF_COUNT; ++i) {
            if (prepared_[i]) {
                waveOutUnprepareHeader(hWave_, &hdrs_[i], sizeof(WAVEHDR));
                prepared_[i] = false;
            }
            inUse_[i] = false;
        }
        waveOutClose(hWave_);
        hWave_ = nullptr;
    }
    if (wakeEvent_) {
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
}

DWORD WINAPI AudioEngine::threadProc(LPVOID arg) {
    static_cast<AudioEngine*>(arg)->run();
    return 0;
}

void AudioEngine::run() {
    while (!stopping_.load(std::memory_order_acquire)) {
        if (!playing_.load(std::memory_order_acquire)) {
            WaitForSingleObject(wakeEvent_, 25);
            continue;
        }
        applyVolumeIfChanged();

        int inFlight = 0;
        int freeIdx = -1;
        for (int i = 0; i < BUF_COUNT; ++i) {
            if (!prepared_[i]) continue;
            if (inUse_[i] && (hdrs_[i].dwFlags & WHDR_DONE)) {
                inUse_[i] = false;
            }
            if (inUse_[i]) {
                ++inFlight;
            } else if (freeIdx < 0) {
                freeIdx = i;
            }
        }

        // Keep 3 buffers (~100 ms) queued for rock-solid crackle-free playback with low latency.
        if (freeIdx >= 0 && inFlight < 3) {
            const uint32_t queuedFrames = static_cast<uint32_t>(inFlight * 1088);
            uint32_t numSamples = 0;
            {
                std::lock_guard<std::recursive_mutex> lock(*sm64Lock_);
                numSamples = pfnTick_(queuedFrames, 2200, pcm_[freeIdx]);
            }
            if (numSamples > 0 && numSamples <= 544) {
                if (muted_.load(std::memory_order_relaxed)) {
                    std::memset(pcm_[freeIdx], 0, numSamples * 2 * 4);
                }
                hdrs_[freeIdx].dwBufferLength = numSamples * 2 * 4;
                hdrs_[freeIdx].dwFlags &= ~WHDR_DONE;
                if (waveOutWrite(hWave_, &hdrs_[freeIdx], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
                    inUse_[freeIdx] = true;
                    continue;
                }
            }
        }
        WaitForSingleObject(wakeEvent_, 12);
    }
}

} // namespace v64::audio
