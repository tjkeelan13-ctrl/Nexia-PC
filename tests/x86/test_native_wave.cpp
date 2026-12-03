// Exercises the production waveOut beds with Windows events and a deterministic
// source voice. No audio endpoint, game files or Xbox are needed.
#define NOMINMAX
#include <windows.h>
#include <mmreg.h>
#include "x86/jit/gh_jit_stubs.h"
#include "x86/gh_x86_win.h"
#include "gh_session_outcome.h"
#include <cassert>
#include <mutex>
#include <thread>

struct IXAudio2VoiceCallback {
    virtual void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) noexcept = 0;
    virtual void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() noexcept = 0;
    virtual void STDMETHODCALLTYPE OnStreamEnd() noexcept = 0;
    virtual void STDMETHODCALLTYPE OnBufferStart(void*) noexcept = 0;
    virtual void STDMETHODCALLTYPE OnBufferEnd(void*) noexcept = 0;
    virtual void STDMETHODCALLTYPE OnLoopEnd(void*) noexcept = 0;
    virtual void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) noexcept = 0;
};
struct XAUDIO2_BUFFER { UINT32 AudioBytes{}; const BYTE* pAudioData{}; void* pContext{}; };
struct XAUDIO2_VOICE_STATE { uint64_t SamplesPlayed{}; };
struct IXAudio2SourceVoice {
    IXAudio2VoiceCallback* callback;
    XAUDIO2_BUFFER buffer{};
    bool destroyed = false;
    void Start(int) {}
    void Stop(int) {}
    void FlushSourceBuffers() {}
    void SetVolume(float) {}
    void GetState(XAUDIO2_VOICE_STATE*, int) {}
    HRESULT SubmitSourceBuffer(const XAUDIO2_BUFFER* input) { buffer = *input; return S_OK; }
    void finishBuffer()
    {
        if (!buffer.pContext) return;
        assert(buffer.AudioBytes == 4 && *buffer.pAudioData == 5);
        callback->OnBufferEnd(buffer.pContext);
        buffer = {};
    }
    void DestroyVoice()
    {
        assert(!destroyed);
        finishBuffer(); // deliver the final callback synchronously before returning
        destroyed = true;
    }
};
struct IXAudio2 {
    std::deque<IXAudio2SourceVoice> voices;
    HRESULT CreateSourceVoice(IXAudio2SourceVoice** out, WAVEFORMATEX*, int, float, IXAudio2VoiceCallback* cb,
                              void*, void*)
    {
        voices.push_back({cb});
        *out = &voices.back();
        return S_OK;
    }
};
namespace ghds { inline IXAudio2* Engine() { static IXAudio2 fixture; return &fixture; } }
namespace ghx86::native {
inline struct { std::recursive_mutex gil; HANDLE exit_event; ghsession::NativeExitSignal exitState; } S;
inline void put32(uint32_t at, uint32_t value) { std::memcpy((void*)(uintptr_t)at, &value, 4); }
inline void wndq_post(uint32_t, uint32_t, uint32_t, uint32_t, DWORD = 0) {}
}
#define GH_LAUNCHER
#define GH_X86_NBED GH_X86_BED
#include "x86/gh_x86_wave.h"

int main()
{
    using namespace ghx86::native;
    ghx86::Machine machine;
    RegisterWaveBeds(machine);
    auto call = [&](const char* name, const uint32_t* args) {
        const auto* bed = machine.registry.find("winmm.dll", name);
        assert(bed);
        return bed->invoke(machine, args);
    };
    // The x86 API takes 32-bit addresses. Request one page in guest address space.
    BYTE* page = nullptr;
    for (uintptr_t base = 0x20000000; !page && base < 0x40000000; base += 0x10000)
        page = static_cast<BYTE*>(VirtualAlloc(reinterpret_cast<void*>(base), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(page);
    const auto at = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(page));
    auto* format = reinterpret_cast<WAVEFORMATEX*>(page + 16);
    format->wFormatTag = WAVE_FORMAT_PCM;
    format->nChannels = 1;
    format->nSamplesPerSec = 8000;
    format->wBitsPerSample = 8;
    format->nBlockAlign = 1;
    auto* header = reinterpret_cast<WaveHdr32*>(page + 64);
    page[128] = 5;
    header->data = at + 128;
    header->length = 4;
    S.exit_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(S.exit_event);
    const uint32_t open[] = {at, 0, at + 16, 0, 0, 0};
    auto submit = [&] {
        assert(call("waveOutOpen", open) == kMmNoError);
        uint32_t args[] = {*reinterpret_cast<uint32_t*>(page), at + 64, sizeof(*header)};
        header->flags = 0;
        assert(call("waveOutPrepareHeader", args) == kMmNoError);
        assert(call("waveOutWrite", args) == kMmNoError);
        assert(call("waveOutClose", args) == kWaveStillPlaying);
        return args[0];
    };
    auto handle = submit();
    ghds::Engine()->voices.back().finishBuffer();
    assert((header->flags & kWhdrDone) && !(header->flags & kWhdrInQueue));
    assert(call("waveOutClose", &handle) == kMmNoError);
    assert(!wave_dev(handle) && ghds::Engine()->voices.back().destroyed);

    handle = submit();
    auto device = wave_dev(handle);
    device->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    assert(device->wake);
    std::jthread pump([&] { call("ghWaveOutPump", &handle); });
    const auto deadline = GetTickCount64() + 5000;
    while (device.use_count() < 3 && GetTickCount64() < deadline) Sleep(1);
    assert(device.use_count() == 3); // registry, fixture, waiting pump
    S.exitState.Request(ghsession::NativeEnd::RuntimeFailure, 0);
    SetEvent(S.exit_event);
    StopSessionWaveVoices();
    pump.join();
    assert(ghds::Engine()->voices.back().destroyed && !wave_dev(handle));
    assert(header->flags & kWhdrInQueue); // late callback didn't write guest state
    assert(device.use_count() == 1);
    device.reset();
    assert(call("waveOutOpen", open) == kMmNoDriver);
    S.exitState.Reset();
    ResetEvent(S.exit_event);
    assert(call("waveOutOpen", open) == kMmNoError);
    assert(call("waveOutClose", reinterpret_cast<uint32_t*>(page)) == kMmNoError);
    CloseHandle(S.exit_event);
    assert(VirtualFree(page, 0, MEM_RELEASE));
    puts("native wave buffer ownership, concurrent pump shutdown and next session passed");
}
