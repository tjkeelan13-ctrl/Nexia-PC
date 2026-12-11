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

## Fixed OpenGL imports on x64

Some Windows games import OpenGL 1.0 and 1.1 functions before creating a context. GLFW 3.1.2 also falls back to looking up functions by name on its loaded OpenGL32 DLL if the WGL resolver declines. The experimental provider can forward these calls directly into the same Mesa dispatch table its WGL contexts use. The existing packaged capability-probe DLL is separate. [GLFW lookup](https://github.com/glfw/glfw/blob/3.1.2/src/wgl_context.c#L689-L696)

Run `python core_exports.py MESA_SOURCE opengl32.def` with the Mesa 24.3.4 source already checksum-verified by `build_softpipe.py`. The generator checks that Mesa's OSMesa Windows export list supplies every one of the 336 functions defined by versions 1.0 and 1.1 of its bundled Khronos registry. It takes the original Windows ordinals from Mesa's desktop GL module definition. Each generated GL export forwards by name to `osmesa.dll`. Seven WGL exports reference the corresponding `NexiaWgl*` implementations linked into the provider. The generator omits private Mesa functions, unrelated WGL entry points and GL extensions. The guest loader must resolve both DLLs from the selected package.

The desktop qualification `python test_core_exports.py MESA_SOURCE WINDOWS_APP_DIRECTORY` builds an x64 client using MSVC. It loads an exact copy of the produced provider DLL under a test-only basename alongside the source-built `osmesa.dll`, so Windows cannot substitute its system OpenGL library. Before creating a context, the client checks that each exported name and canonical ordinal resolve to the same provider function and that Mesa exports each required name. It then creates a real desktop GL 2.0 compatibility context and uses statically imported GL functions to draw separate green and blue pixels, read them back, and inspect the OSMesa backing array. This test exercises the core import ABI independently from WGL context creation and Xbox presentation.

## Offscreen Mesa provider

The second client loads the research provider DLL by full path, uses the same GLFW source and supplies a per-window GDI drawable. The host registers its surface with the provider only when the game selects the supported pixel format. Closing a DC lease preserves the window’s selected format until teardown. The submit callback checks a two-color, asymmetric 37 × 19 frame. A first window attempt without a drawable must fail. This fixture checks the Windows client ABI and CPU pixel delivery. Xbox presentation and game startup are separate checks.

With a built provider and its matching `osmesa.dll` in the same directory, supply the full path to the provider at configure time.

```powershell
cmake -S toolchain/research/gd-gl/wgl -B build/wgl -A x64 -DNEXIA_MESA_PROVIDER=C:/nexia/test/opengl32.dll
cmake --build build/wgl --config Release --target mesa_glfw_client
ctest --test-dir build/wgl -C Release -R glfw_uses_nexia_mesa --output-on-failure
```
