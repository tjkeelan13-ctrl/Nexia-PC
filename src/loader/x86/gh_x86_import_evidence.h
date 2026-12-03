// Only fixed subsystem labels leave the console in a structured session report.
#pragma once

#include "../gh_session_outcome.h"

namespace ghx86 {
inline ghsession::Reason MissingImportReason(std::string_view module, std::string_view symbol)
{
    using enum ghsession::Reason;
    if (module.size() > 64) return NativeMissingImport;
    std::string dll(module);
    for (char& c : dll) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (dll == "msvcrt.dll" || dll == "ucrtbase.dll" || dll == "msvcr100.dll" || dll == "msvcr120.dll" ||
        dll == "msvcp140.dll" || dll == "vcruntime140.dll" || dll.starts_with("api-ms-win-crt-"))
        return NativeMissingCrt;
    if (dll == "opengl32.dll" || dll == "gdi32.dll" || dll == "d3d9.dll" || dll == "d3d11.dll" ||
        dll == "dxgi.dll" || dll == "ddraw.dll" || dll == "glu32.dll")
        return NativeMissingGraphics;
    if (dll == "dsound.dll" || dll == "xaudio2_9.dll" || dll == "openal32.dll" ||
        (dll == "winmm.dll" && (symbol.starts_with("wave") || symbol.starts_with("midi") ||
         symbol.starts_with("mixer") || symbol.starts_with("PlaySound"))))
        return NativeMissingAudio;
    if (dll == "hid.dll" || dll == "dinput.dll" || dll == "dinput8.dll" || dll == "xinput1_3.dll" ||
        dll == "xinput1_4.dll" || dll == "xinput9_1_0.dll" ||
        (dll == "winmm.dll" && symbol.starts_with("joy")) ||
        (dll == "user32.dll" && (symbol.find("RawInput") != std::string_view::npos ||
         symbol.starts_with("GetKeyboard") || symbol.starts_with("GetKeyState") || symbol.starts_with("GetAsyncKeyState"))))
        return NativeMissingInput;
    if (dll == "ws2_32.dll" || dll == "wsock32.dll" || dll == "winhttp.dll" || dll == "wininet.dll" ||
        dll == "iphlpapi.dll" || dll == "dnsapi.dll")
        return NativeMissingNetwork;
    if (dll == "steam_api.dll" || dll == "steamclient.dll") return NativeMissingSteam;
    if (dll == "kernel32.dll" || dll == "kernelbase.dll" || dll == "ntdll.dll" || dll == "user32.dll" ||
        dll == "shell32.dll" || dll == "advapi32.dll" || dll == "ole32.dll" || dll == "winmm.dll" ||
        dll.starts_with("api-ms-win-core-"))
        return NativeMissingSystem;
    return NativeMissingImport;
}

// A local detail for the failure screen. Reject paths, control characters and
// excessive names from the image. This text is never a field in session evidence.
inline std::string LocalImportLabel(std::string_view dll, std::string_view symbol)
{
    constexpr auto valid = [](std::string_view name) {
        if (name.empty() || name.size() > 80) return false;
        for (const char c : name)
            if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
                c != '_' && c != '.' && c != '#' && c != '@' && c != '?' && c != '-' && c != '$')
                return false;
        return true;
    };
    return valid(dll) && valid(symbol) ? std::string(dll) + "!" + std::string(symbol) : std::string();
}
} // namespace ghx86
