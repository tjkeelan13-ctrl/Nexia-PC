// Host-to-provider C ABI, for an x64 guest whose selected pixel format has
// a real 8-bit RGBA back buffer. One registration per selected, live drawable.
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
#define NEXIA_GL_CALL __stdcall
#else
#define NEXIA_GL_CALL
#endif
#if defined(_WIN32) && defined(NEXIA_GL_PROVIDER_BUILD)
#define NEXIA_GL_API __declspec(dllexport)
#else
#define NEXIA_GL_API
#endif
#ifdef __cplusplus
extern "C" {
#endif
enum NexiaGlRowOrigin { NEXIA_GL_TOP_DOWN = 0, NEXIA_GL_BOTTOM_UP = 1 };
// Bytes stay valid for this synchronous call. Return nonzero after presentation.
typedef int (NEXIA_GL_CALL *NexiaGlPresent)(void* user, const unsigned char* rgba,
    size_t byte_count, uint32_t width, uint32_t height, uint32_t row_bytes,
    enum NexiaGlRowOrigin origin);

NEXIA_GL_API int NEXIA_GL_CALL NexiaGlRegisterDrawable(void* dc, uint32_t width, uint32_t height,
    NexiaGlPresent present, void* user);
NEXIA_GL_API int NEXIA_GL_CALL NexiaGlUnregisterDrawable(void* dc);
NEXIA_GL_API int NEXIA_GL_CALL NexiaGlSwapBuffers(void* dc);
#ifdef __cplusplus
}
#endif
