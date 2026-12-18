#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

#include <atomic>
#include <cstdint>
#include <mutex>

#include "shuffle_bag.h"

// Authentic Super Mario 64 N64 audio synthesis directly from the verified ROM via sm64.dll,
// streamed to Windows default audio output (32000 Hz 16-bit stereo PCM via waveOut).

namespace v64::audio {

inline constexpr uint32_t SOUND_ACTION_HIT              = 0x0444C081u;
inline constexpr uint32_t SOUND_MARIO_HOOHOO            = 0x24038081u;
inline constexpr uint32_t SOUND_MARIO_YAHOO             = 0x24048081u;
inline constexpr uint32_t SOUND_MARIO_HRMM              = 0x24068081u;
inline constexpr uint32_t SOUND_MARIO_WHOA              = 0x2408C081u;
inline constexpr uint32_t SOUND_MARIO_OOOF              = 0x240B8081u;
inline constexpr uint32_t SOUND_MARIO_HERE_WE_GO        = 0x240C8081u;
inline constexpr uint32_t SOUND_MARIO_WAAAOOOW          = 0x2410C081u;
inline constexpr uint32_t SOUND_MARIO_HAHA              = 0x24118081u;
inline constexpr uint32_t SOUND_MARIO_MAMA_MIA          = 0x24208081u;
inline constexpr uint32_t SOUND_MARIO_YAHOO_WAHA_YIPPEE = 0x242B8081u;
inline constexpr uint32_t SOUND_MARIO_DOH               = 0x24308081u;
inline constexpr uint32_t SOUND_MARIO_HELLO             = 0x2432FF81u;
inline constexpr uint32_t SOUND_MARIO_SO_LONGA_BOWSER   = 0x24368081u;
inline constexpr uint32_t SOUND_GENERAL_POUND_ROCK      = 0x30560081u;
inline constexpr uint32_t SOUND_OBJ_BOWSER_SPINNING     = 0x50070081u;
inline constexpr uint32_t SOUND_OBJ_STOMPED             = 0x50308081u;

inline constexpr uint32_t DIALOGUE_VOICES[9] = {
    SOUND_MARIO_HELLO,
    SOUND_MARIO_HERE_WE_GO,
    SOUND_MARIO_HAHA,
    SOUND_MARIO_MAMA_MIA,
    SOUND_MARIO_WHOA,
    SOUND_MARIO_YAHOO_WAHA_YIPPEE,
    SOUND_MARIO_DOH,
    SOUND_MARIO_HOOHOO,
    SOUND_MARIO_SO_LONGA_BOWSER,
};

inline constexpr uint32_t COMBAT_VOICES[4] = {
    SOUND_MARIO_YAHOO,
    SOUND_MARIO_HERE_WE_GO,
    SOUND_MARIO_HOOHOO,
    SOUND_MARIO_HAHA,
};

using PFN_AudioInit = void (*)(const uint8_t*);
using PFN_AudioTick = uint32_t (*)(uint32_t, uint32_t, int16_t*);
using PFN_PlaySoundGlobal = void (*)(int32_t);
using PFN_SetSoundVolume = void (*)(float);

class AudioEngine {
public:
    static constexpr int BUF_COUNT = 6;
    static constexpr int MAX_FRAMES_PER_TICK = 544 * 2; // 2 sub-buffers of up to 544 stereo frames

    AudioEngine() = default;
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool init(HMODULE sm64Lib, const uint8_t* romData, std::recursive_mutex& sm64Lock, bool openDevice = true);
    void setActive(bool on);
    void setMuted(bool m);
    void playGlobal(uint32_t soundBits);
    uint32_t playDialogueVoice(uint32_t seed);
    uint32_t playCombatVoice(uint32_t seed);
    void shutdown();

    PFN_AudioTick pfnTick() const noexcept { return pfnTick_; }
    uint32_t tickAudio(uint32_t queued, uint32_t desired, int16_t* out);

private:
    void applyVolumeIfChanged();
    void run();
    static DWORD WINAPI threadProc(LPVOID arg);

    std::recursive_mutex* sm64Lock_ = nullptr;
    PFN_AudioInit pfnInit_ = nullptr;
    PFN_AudioTick pfnTick_ = nullptr;
    PFN_PlaySoundGlobal pfnPlayGlobal_ = nullptr;
    PFN_SetSoundVolume pfnSetVol_ = nullptr;

    HWAVEOUT hWave_ = nullptr;
    HANDLE wakeEvent_ = nullptr;
    HANDLE thread_ = nullptr;
    WAVEHDR hdrs_[BUF_COUNT]{};
    int16_t pcm_[BUF_COUNT][MAX_FRAMES_PER_TICK * 2]{};
    bool prepared_[BUF_COUNT]{};
    bool inUse_[BUF_COUNT]{};

    std::atomic<bool> initialized_{false};
    std::atomic<bool> playing_{false};
    std::atomic<bool> muted_{false};
    std::atomic<bool> stopping_{false};
    float appliedVol_ = -1.0f;

    ShuffleBag<9> dialogueBag_{0x9E3779B9u};
    ShuffleBag<4> combatBag_{0x517CC1B7u};
};

} // namespace v64::audio
