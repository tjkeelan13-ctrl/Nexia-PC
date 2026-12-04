// Compile GLFW's pinned upstream WGL implementation with the five GDI call
// sites routed to the test drawable. Its format selection and WGL calls are real.
#include <windows.h>
HDC  WINAPI ProbeGetDC(HWND);
int  WINAPI ProbeReleaseDC(HWND, HDC);
int  WINAPI ProbeDescribePixelFormat(HDC, int, UINT, LPPIXELFORMATDESCRIPTOR);
BOOL WINAPI ProbeSetPixelFormat(HDC, int, const PIXELFORMATDESCRIPTOR*);
BOOL WINAPI ProbeSwapBuffers(HDC);
#ifdef NEXIA_MESA_CLIENT
HMODULE WINAPI ProbeLoadOpenGL(LPCWSTR);
#define LoadLibraryW ProbeLoadOpenGL
#endif
#define GetDC ProbeGetDC
#define ReleaseDC ProbeReleaseDC
#define DescribePixelFormat ProbeDescribePixelFormat
#define SetPixelFormat ProbeSetPixelFormat
#define SwapBuffers ProbeSwapBuffers
#include "wgl_context.c"
