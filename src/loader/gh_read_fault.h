#pragma once
#include "gh_session_outcome.h"

namespace ghentry {

// Only exact, known basenames are classified. Unknown modules produce no identifying text.
inline ghsession::Reason ReadComponent(std::wstring_view path) noexcept
{
    using ghsession::Reason;
    const auto slash = path.find_last_of(L"/\\");
    const auto name = slash == path.npos ? path : path.substr(slash + 1);
    const auto is = [name](std::wstring_view expected) {
        if (name.size() != expected.size()) return false;
        for (size_t i = 0; i < name.size(); ++i) {
            const auto c = name[i];
            if ((c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c) != expected[i]) return false;
        }
        return true;
    };
    if (is(L"opengl32.dll") || is(L"glew32.dll") || is(L"libglesv2.dll") ||
        is(L"d3d11.dll") || is(L"d3d12.dll") || is(L"dxgi.dll")) return Reason::ReadGraphicsLibrary;
    if (is(L"fmod.dll") || is(L"fmodstudio.dll") || is(L"xaudio2_9.dll") ||
        is(L"dsound.dll") || is(L"ghwmm.dll")) return Reason::ReadAudioLibrary;
    if (is(L"libcocos2d.dll") || is(L"unityplayer.dll")) return Reason::ReadGameEngine;
    if (is(L"steam_api64.dll") || is(L"steamclient64.dll")) return Reason::ReadSteamLibrary;
    if (is(L"ntdll.dll") || is(L"kernelbase.dll") || is(L"ucrtbase.dll") ||
        is(L"vcruntime140.dll") || is(L"msvcp140.dll")) return Reason::ReadSystemLibrary;
    return Reason::AccessRead;
}
} // namespace ghentry
