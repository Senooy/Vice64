#pragma once
#include "audio/audio_engine.h"
#include "game/game_types.h"

namespace v64::game {

// Subtitle-safe Mario dialogue voice swapper.
// Throttled to every 4 ticks when idle (not speaking and not pending cut) to save audio natives.
struct VoiceSwap {
    bool wasSpeaking = false;
    bool speechPendingCut = false;
    bool speechCutAmbientOnly = false;
    ULONGLONG speechStartMs = 0;
    ULONGLONG lastVoiceSwapMs = 0;
    ULONGLONG waveUntilMs = 0;
    uint32_t pollTick = 0;

    void update(const Inv& inv, H h, audio::AudioEngine& audio, bool& hasPrevPose,
                ULONGLONG now, bool canWave);
    void reset();
};

} // namespace v64::game
