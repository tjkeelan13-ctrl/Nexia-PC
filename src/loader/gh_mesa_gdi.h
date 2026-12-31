// Loaded only in the experimental Steam profile. All other windows, screen
// DCs and non-GL guests keep using the existing USER32 and GDI paths.
#pragma once
#include "gh_mesa_guest.h"
static nexiagl::Guest g_glGuest;
static void WINAPI GhGlCurrent(HDC dc)
{
    if (g_glGuest.owns(dc)) GhRecordWindowMilestone(ghcollect::TraceEvent::GlCurrent);
}
static int WINAPI GhGlPresent(void* token, const unsigned char* data, size_t bytes, uint32_t width,
                             uint32_t height, uint32_t stride, NexiaGlRowOrigin origin)
{
    if (!g_glGuest.owns((HDC)token) || !g_guestSessionLive || !g_gfx.ready || g_gfx.guest12) return 0;
    nexiagl::Frame frame{data, bytes, width, height, stride, origin};
#ifdef GH_NEXIA_CRASH_COLLECTION_ENDPOINT
    if (g_gameSignals.enabled.load(std::memory_order_relaxed))
        g_gameSignals.glInput.fetch_or(g_glGuest.takeSpriteFlags(),std::memory_order_relaxed);
#endif
    return GfxPresent(1, &frame) == S_OK;
}

template<class Fn> static Fn GhGlGdi(const char* symbol)
{
    return reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), symbol));
}
static int WINAPI Bed_ChoosePixelFormat(HDC dc, const PIXELFORMATDESCRIPTOR* request)
{
    if (g_glGuest.owns(dc)) return g_glGuest.surface.choose(dc, request);
    static auto real = GhGlGdi<decltype(&Bed_ChoosePixelFormat)>("ChoosePixelFormat");
    return real ? real(dc, request) : 0;
}
static int WINAPI Bed_DescribePixelFormat(HDC dc, int index, UINT bytes, PIXELFORMATDESCRIPTOR* out)
{
    if (g_glGuest.owns(dc)) return g_glGuest.surface.describe(dc, index, bytes, out);
    static auto real = GhGlGdi<decltype(&Bed_DescribePixelFormat)>("DescribePixelFormat");
    return real ? real(dc, index, bytes, out) : 0;
}
static int WINAPI Bed_GetPixelFormat(HDC dc)
{
    if (g_glGuest.owns(dc)) return g_glGuest.surface.get(dc);
    static auto real = GhGlGdi<decltype(&Bed_GetPixelFormat)>("GetPixelFormat");
    return real ? real(dc) : 0;
}
static BOOL WINAPI Bed_SetPixelFormat(HDC dc, int index, const PIXELFORMATDESCRIPTOR* format)
{
    if (g_glGuest.owns(dc)) {
        if (!g_glGuest.surface.set(dc, index)) return FALSE;
        GhRecordWindowMilestone(ghcollect::TraceEvent::GlPixelFormat);
        return TRUE;
    }
    static auto real = GhGlGdi<decltype(&Bed_SetPixelFormat)>("SetPixelFormat");
    return real ? real(dc, index, format) : FALSE;
}
static BOOL WINAPI Bed_SwapBuffers(HDC dc)
{
    if (g_glGuest.owns(dc)) {
        if (!g_glGuest.surface.swap(dc)) return FALSE;
        GhRecordWindowMilestone(ghcollect::TraceEvent::GlSwap);
        return TRUE;
    }
    static auto real = GhGlGdi<decltype(&Bed_SwapBuffers)>("SwapBuffers");
    return real ? real(dc) : FALSE;
}
