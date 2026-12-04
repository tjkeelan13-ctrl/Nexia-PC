# GLFW window DC and pixel-format qualification

This standalone Windows desktop executable builds GLFW 3.1.2 from its pinned source archive. It routes five GDI call sites in the upstream WGL translation unit to a test drawable. GLFW performs its own format selection, context creation, GL version check and buffer swap. The adapter acquires a DC from a separate provider-owned window. It forwards the original format requests and presentation to that provider for the duration of the lease.

Run from a Windows developer shell with CMake, a C++17 compiler, the Windows SDK and a desktop session supporting double-buffered desktop OpenGL 2.0.

```powershell
cmake -S toolchain/research/gd-gl/wgl -B build/wgl
cmake --build build/wgl --config Release
ctest --test-dir build/wgl -C Release --output-on-failure
```

CMake verifies the SHA-256 of the GLFW 3.1.2 archive. For offline builds, set `FETCHCONTENT_SOURCE_DIR_GLFW312` to an extracted copy of the verified archive. GLFW's zlib/libpng license and notices remain in the upstream source.

| Case | Required result |
| --- | --- |
| Missing backing window | GLFW returns `GLFW_PLATFORM_ERROR` before querying formats. |
| Backing DC with zero formats | GLFW returns `GLFW_API_UNAVAILABLE` and releases the DC. |
| Descriptors marked generic software only | GLFW enumerates the descriptors and rejects them before setting a format. |
| Native window DC | The driver sets the format GLFW selects, a desktop GL context becomes current, and two independently colored pixels read back correctly before an explicit swap. |
| Foreign or released DC | The adapter rejects a screen DC, an expired lease and release by a different guest window. |

In the v0.1.2.36 loader, `Bed_CreateWindowExW` can return a surrogate window. `Bed_GetDC` falls back to a shared GDI font/screen DC. `ShimTable` routes `GetDC` and `ReleaseDC`. The guest DLL import redirections in `PatchModuleForGuest` include `CreateWindowExW` and omit both DC functions. GLFW needs an eligible RGBA window format on a drawable DC before calling `wglCreateContext`. A crash report lacking that call's marker leaves both earlier stages unconfirmed. [GLFW 3.1.2 WGL source](https://github.com/glfw/glfw/blob/3.1.2/src/wgl_context.c)

The probe runs separately from MSIX builds. On Series X, the equivalent path requires a graphics provider, presentation to the console surface and consistent handling for guest executables and DLLs. Geometry Dash's faulting call and Series X WGL support remain unverified.
