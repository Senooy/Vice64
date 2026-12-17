#include "game/voice_swap.h"

#include "core/config.h"
#include "core/log.h"

namespace v64::game {

void VoiceSwap::update(const Inv& inv, H h, audio::AudioEngine& audio, bool& hasPrevPose,
                       ULONGLONG now, bool canWave) {
    // Throttle speech polling to every 4 ticks when idle and not waiting to cut speech
    if (!wasSpeaking && !speechPendingCut && ((pollTick++ & 3u) != 0u)) {
        return;
    }

    const bool ambSpeaking = inv.call<bool>(N::AUDIO::IS_AMBIENT_SPEECH_PLAYING, h);
    const bool scrSpeaking = inv.call<bool>(N::AUDIO::IS_SCRIPTED_SPEECH_PLAYING, h);
    const bool anySpeaking = ambSpeaking || scrSpeaking || inv.call<bool>(N::AUDIO::IS_ANY_SPEECH_PLAYING, h);
    const uint32_t ctx = anySpeaking ? inv.call<uint32_t>(N::AUDIO::_GET_PLAYING_SPEECH_CONTEXT, h) : 0u;

    // Only trigger on a genuinely new speech burst (not mid-sentence context churn!), with a relaxed 4.5s cooldown!
    const bool newBurst = anySpeaking && !wasSpeaking;
    auto& cfg = v64::config();
    if (newBurst && now > lastVoiceSwapMs + 4500) {
        const uint32_t snd = audio.playDialogueVoice(ctx ^ (uint32_t)now);
        speechStartMs = now;
        lastVoiceSwapMs = now;
        const int vc = cfg.voiceCut.load(std::memory_order_relaxed);
        // voice_cut=0 (default): NEVER cut GTA VI speech -> 100% of GTA VI subtitles appear & remain visible!
        // voice_cut=1 (ambient): ONLY trim unsubtitled ambient barks, NEVER scripted/story/L2 dialogue!
        // voice_cut=2 (all): legacy cut after voice_delay ms.
        if (vc == 2 || (vc == 1 && ambSpeaking && !scrSpeaking)) {
            speechPendingCut = true;
            speechCutAmbientOnly = (vc == 1);
        } else {
            speechPendingCut = false;
        }
        if (canWave) {
            waveUntilMs = now + 750;
            hasPrevPose = false;
        }
        v64::logf("voice swap: ctx=0x%08x amb=%d scr=%d vc=%d -> snd=0x%08x",
                  ctx, (int)ambSpeaking, (int)scrSpeaking, vc, snd);
    }

    if (speechPendingCut &&
        now >= speechStartMs + (ULONGLONG)cfg.voiceDelayMs.load(std::memory_order_relaxed)) {
        const int vc = cfg.voiceCut.load(std::memory_order_relaxed);
        if (vc == 1 && speechCutAmbientOnly) {
            inv.call<void>(N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, h, 0);
        } else if (vc == 2) {
            inv.call<void>(N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, h, 0);
            inv.call<void>(N::AUDIO::STOP_CURRENT_PLAYING_SPEECH, h, 0);
        }
        speechPendingCut = false;
    }

    wasSpeaking = anySpeaking;
}

void VoiceSwap::reset() {
    wasSpeaking = false;
    speechPendingCut = false;
    speechCutAmbientOnly = false;
    speechStartMs = 0;
    lastVoiceSwapMs = 0;
    waveUntilMs = 0;
    pollTick = 0;
}

} // namespace v64::game
