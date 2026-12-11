# Desktop OpenGL renderer feasibility

Geometry Dash lists OpenGL 2.0 as a minimum requirement. On December 4 the 0.1.2.36 Series X report reached a window handle and recorded a game-engine read access violation before a frame. It contained no failed-context event or exact fault site. The research fixture draws a synthetic triangle to test graphics support independently of the game. [Steam system requirements](https://store.steampowered.com/app/322170/Geometry_Dash/)

## What the executable checks

The same C++ source creates a 16 × 16 EGL pbuffer, compiles and links vertex and fragment shaders, submits a vertex buffer, and compares 240 RGBA pixels with expected values. The diagonal edge is excluded because sample locations may vary. `mesa-gl` uses the desktop GL API and GLSL 1.10. `mesa-es` and `angle-warp` select the ES API and use GLSL ES 1.00. The ES checks also report whether the driver accepts a desktop shader. A permissive compiler cannot establish compatibility with the rest of desktop GL.

On Debian 13, both modes passed with Mesa 25.0.7 software rendering. Its ES context also accepted the fixture's single desktop vertex shader. To repeat on Linux, install EGL, OpenGL and GLES development headers, the EGL Mesa driver and the Mesa DRI software renderer. Run from the repository root.

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror toolchain/research/gd-gl/probe.cpp -lEGL -lOpenGL -o /tmp/nexia-gl-probe
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 /tmp/nexia-gl-probe mesa-gl
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 /tmp/nexia-gl-probe mesa-es
```

The Windows CI job builds the pinned vcpkg ANGLE sources with a release-only x64 Windows Store triplet, then requests a D3D11 WARP pbuffer in a desktop executable. Its output distinguishes source-build, initialization, shader, draw and readback failures. The Xbox package contains none of the fixture's code or dependencies. [Research workflow](../../../.github/workflows/nexia-gd-gl-proof.yml) · [Pinned ANGLE recipe](https://github.com/microsoft/vcpkg/blob/693ddcaf46f18fa9db0ace1ff4a1b764630fc626/ports/angle/portfile.cmake)

## Integration boundaries

- GLFW's Windows WGL implementation obtains an HDC, chooses and sets a pixel format, creates a current context and swaps that DC. Nexia supplies surrogate window handles and six `wgl*` probe exports. An EGL pbuffer does not implement those WGL and pixel-format contracts. [GLFW WGL implementation](https://github.com/glfw/glfw/blob/3.4/src/wgl_context.c) · [Nexia OpenGL probe](../../../corpus/shims/opengl32_stub.cpp)
- ANGLE’s UWP presentation backend accepts a WinRT CoreWindow or a SwapChainPanel. A candidate could instead experiment with a host-owned D3D11 texture using the EGL D3D texture extension. Either route needs to share Nexia's real graphics device, preserve its swapchain ownership and release resources on guest exit. A source-built fixture should verify a changing visible frame in the Xbox host before enabling this for a game. [ANGLE native window selection](https://github.com/google/angle/blob/d9fc4a372074b1079c193c422fc4a180e79b6636/src/libANGLE/renderer/d3d/d3d11/winrt/NativeWindow11WinRT.cpp) · [D3D texture interface](https://github.com/google/angle/blob/d9fc4a372074b1079c193c422fc4a180e79b6636/extensions/EGL_ANGLE_d3d_texture_client_buffer.txt)
- A desktop GL guest also needs a faithful GL entry-point, extension and shader implementation. ANGLE implements OpenGL ES. Mesa can supply desktop GL but its Windows WGL frontend expects native window-system integration. OSMesa was removed in Mesa 25.1. The deprecated Microsoft ANGLE NuGet is unsuitable as a shipping shortcut. [Mesa Windows WGL frontend](https://gitlab.freedesktop.org/mesa/mesa/-/tree/main/src/gallium/frontends/wgl) · [Mesa 25.1 changes](https://docs.mesa3d.org/relnotes/25.1.0.html) · [Microsoft ANGLE deprecation notice](https://github.com/microsoft/angle)

## CPU-only desktop GL through OSMesa

`osmesa_probe.cpp` creates a desktop GL compatibility context with the OSMesa API and supplies its own RGBA8 array. It requires a softpipe driver, compiles GLSL 1.10 shaders with desktop built-ins, draws a triangle through the legacy vertex API, waits for completion, then reads the original array. The Linux test passed with Debian Mesa 25.0.7 and `GALLIUM_DRIVER=softpipe`. The resulting synthetic 16 × 16 array also passed a separate x64 D3D11 row-flip, pitched upload, copy and readback test under Wine. This establishes the pixel transport contract independently of native windows. [D3D11 fixture](https://github.com/tjkeelan13-ctrl/Nexia-PC/tree/nexia/research-gd-presentation/toolchain/research/gd-gl)

The [Mesa 24.3.4 source-build workflow](../../../.github/workflows/nexia-osmesa-research.yml) checks the archive SHA-256 and enables only the software rasterizer. LLVM, llvmpipe, EGL, GLX, GBM and Vulkan are disabled. It exercises a native Linux process, a native desktop Windows process, and a separate build using the Windows Store SDK partition. The last job also development-registers a disposable UWP app to exercise the same shader and buffer test inside an app container. Check the result for each platform individually. [Qualification runs](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/workflows/nexia-osmesa-research.yml)

### Host qualification

| Isolated test | Observed result |
| --- | --- |
| Mesa 24.3.4, Linux x64 | Built the pinned source with softpipe and LLVM disabled. The desktop GL compatibility shader produced all 240 expected interior pixels. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240247679) |
| Mesa 24.3.4, native Windows x64 | The same shader produced the expected pixels. All 256 pixels survived upload to a typeless D3D11 guest-format texture, copy and mapped readback on the runner's adapter. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240247679) |
| ANGLE, x64 Windows Store build in a desktop process | The original GLES shader passed on D3D11 WARP with 240 expected pixels. This exercised the EGL/GLES interface. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47238792722) |
| Mesa 24.3.4, strict Windows Store SDK | Built the software renderer with the generic vertex converter, activated a Windows app-container executable and checked 240 shader pixels. [Windows Store test](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47248369102/job/144757359239) |
| Nexia WGL provider on x64 | Native Windows exercised context creation, texture sharing, per-thread ownership and a checked shader draw. The Windows GLFW 3.1.2 client negotiated a drawable and sent 703 exact pixels through the provider on both native Windows and Wine. [Native Windows tests](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/48715437396/job/149748811730) · [GLFW qualification](wgl/README.md) |
| Windows UWP CoreWindow, separate signed package | Installed and activated the signed package on hosted Windows. The test checked the shader and every source pixel of two changing WGL frames, and both CoreWindow presents returned success. [Install and presentation test](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/48715437396/job/149748811457) |

## Series X hardware result, December 11, 2026

The player supplied two photographs from the Series X Developer Mode qualification. The result screen says **Desktop OpenGL passed**, **D3D presenter: hardware**, and **Reported shader model: 6.0 or later**. The unobstructed TV image shows the expected green rectangle in the lower-left of a blue frame. This is user-reported console evidence for Mesa software rendering through WGL and presentation through the hardware D3D adapter. The player then selected **Run GPU test**. The dialog disappeared and only the original blue-and-green frame remained visible. No completion or error appeared on the TV. The optional compute outcome on that Xbox is unknown. Hardware-accelerated OpenGL, Geometry Dash startup and game frame times remain unverified. [Hardware test 1.0.13.1](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/nexia-gl-test-v1.0.13.1)

## Path to a Geometry Dash test

GLFW 3.1.2 resolves `wglShareLists` during initialization, even for a single window. The launcher's six-entry probe lacks that export and declines context creation. The prototype supplies context creation and sharing, 336 legacy GL imports, GL2 function lookup and a real pixel format for a registered guest window. The 0.1.2.36 Series X trace ended before a frame and did not identify the faulting call. NXP-GD-001 stays open. [GLFW WGL source](https://github.com/glfw/glfw/blob/3.1.2/src/wgl_context.c) · [Issue record](../../../KNOWN_ISSUES.md#nxp-gd-001)

The separate UWP hardware test exercises the packaged WGL provider, checks two changing 37 × 19 frames, and presents them through its own CoreWindow swapchain. It displays the device's result and the D3D adapter type and shader model. A source-built signed package must pass a fresh Windows install and activation before CI makes it downloadable. [Xbox test instructions](hardware/README.md) · [CI runs](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/workflows/nexia-osmesa-research.yml)

The launcher can run several games in the same process. To enable this renderer for one title safely, fixed imports and dynamically obtained GL functions need to follow that game's current context. Teardown must release the game's window, its callbacks and any current contexts before the next session. The live renderer must target the launcher's existing swapchain. [Module selection tests](routing/README.md) · [Presentation adapter](presentation/rgba_upload.h)

Softpipe renders on the CPU. The D3D presenter displays those pixels. For acceleration, Mesa's Gallium D3D12 driver is a candidate whose DXIL shaders must execute on the actual Xbox UWP graphics device. The probe records the standard device query. After saving the OpenGL result, the optional GPU test submits a small shader model 6.0 compute program to the same D3D device and checks the returned value. A pass qualifies that operation on the reported adapter. Earlier upstream Xbox experiments found that the reported shader model can differ from the device's execution capabilities. [Upstream hardware findings](../../../docs/writeups/first-pixels-first-games.md) Game assets, sustained frame times and a Geometry Dash title-screen draw still need console verification. [Mesa D3D12 driver](https://docs.mesa3d.org/drivers/d3d12.html)
