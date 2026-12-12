// The picker owns these voices. Audio-device creation and playback never run
// on its render loop or change the guest's DirectSound engine.
#pragma once
#include "gh_dashboard_sound.h"

#ifdef GH_NEXIA_CONSOLE_THEME
#include "gh_audio_endpoint_win.h"

namespace ghdashsound {
class Player {
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    std::array<IXAudio2SourceVoice*, 4> voices{};
    PlaybackDeadlines deadlines;
    ULONGLONG retryAt = 0;
    bool dormant = false;
    const std::array<Clip, 4> clips{Render(Cue::Focus), Render(Cue::Select),
                                    Render(Cue::Back), Render(Cue::Tab)};
    void Reset() {
        for (auto& voice : voices) if (voice) { voice->DestroyVoice(); voice = nullptr; }
        if (master) { master->DestroyVoice(); master = nullptr; }
        if (engine) { engine->Release(); engine = nullptr; }
        deadlines = {};
    }
    bool Ready(ULONGLONG now) {
        if (dormant) return false;
        if (engine && deadlines.Stalled(now, [&](unsigned i) {
            XAUDIO2_VOICE_STATE state{};
            voices[i]->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            return state.BuffersQueued != 0;
        })) {
            // Check whether this engine ever ran. Some backends cannot safely
            // destroy an uninitialized mixer after reporting creation success.
            bool played = false;
            for (auto* voice : voices) if (voice) {
                XAUDIO2_VOICE_STATE state{};
                voice->GetState(&state);
                played |= state.SamplesPlayed != 0;
            }
            engine->StopEngine();
            if (!played) { dormant = true; return false; }
            Reset(); // Drop the old cues; only the new input can make a sound.
        }
        if (engine) return true;
        if (now < retryAt) return false;
        retryAt = now + 5000; // At most one creation attempt per cooldown.
        if (ghaudioendpoint::Unavailable()) return false;
        using Create = HRESULT (WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
        const auto module = ghds::XAudioModule();
        const auto create = module ? reinterpret_cast<Create>(GetProcAddress(module, "XAudio2Create")) : nullptr;
        if (!create || FAILED(create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) ||
            FAILED(engine->CreateMasteringVoice(&master, XAUDIO2_DEFAULT_CHANNELS,
                XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects))) {
            Reset();
            return false;
        }
        return true;
    }
public:
    void Play(Cue cue) {
        const auto now = GetTickCount64();
        if (!Ready(now)) return;
        const auto index = static_cast<unsigned>(cue);
        const auto& clip = clips[index];
        auto& voice = voices[index];
        if (!voice) {
            WAVEFORMATEX pcm{WAVE_FORMAT_PCM, 1, Rate, 2 * Rate, 2, 16, 0};
            if (FAILED(engine->CreateSourceVoice(&voice, &pcm, XAUDIO2_VOICE_NOPITCH)) ||
                FAILED(voice->Start())) { Reset(); return; }
        }
        XAUDIO2_VOICE_STATE state{};
        voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (state.BuffersQueued) return;
        XAUDIO2_BUFFER b{};
        b.Flags = XAUDIO2_END_OF_STREAM;
        b.AudioBytes = clip.count * sizeof(int16_t);
        b.pAudioData = reinterpret_cast<const BYTE*>(clip.samples.data());
        if (FAILED(voice->SubmitSourceBuffer(&b))) Reset();
        else deadlines.Submitted(cue, now);
    }
};
static std::mutex cueMutex;
static Mailbox cues;
static bool scheduled = false;
static void CALLBACK Drain(PTP_CALLBACK_INSTANCE, void*) noexcept
{
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    static Player player;
    for (;;) {
        Cue cue;
        {
            std::lock_guard lock(cueMutex);
            if (!cues.Take(cue)) { scheduled = false; break; }
        }
        player.Play(cue);
    }
    if (SUCCEEDED(co)) CoUninitialize();
}
} // namespace ghdashsound
#endif

static void LuiDashboardSound(ghdashsound::Cue cue)
{
#ifdef GH_NEXIA_CONSOLE_THEME
    if (!g_ghThemeSettings.dashboardSounds) return;
    std::lock_guard lock(ghdashsound::cueMutex);
    ghdashsound::cues.Post(cue);
    if (!ghdashsound::scheduled) {
        ghdashsound::scheduled = TrySubmitThreadpoolCallback(ghdashsound::Drain, nullptr, nullptr) != FALSE;
        if (!ghdashsound::scheduled) ghdashsound::cues.pending = false;
    }
#else
    (void)cue;
#endif
}
