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

### Qualification results, December 4, 2026

| Isolated test | Observed result |
| --- | --- |
| Mesa 24.3.4, Linux x64 | Built the pinned source with softpipe and LLVM disabled. The desktop GL compatibility shader produced all 240 expected interior pixels. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240247679) |
| Mesa 24.3.4, native Windows x64 | The same shader produced the expected pixels. All 256 pixels survived upload to a typeless D3D11 guest-format texture, copy and mapped readback on the runner's adapter. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240247679) |
| ANGLE, x64 Windows Store build in a desktop process | The original GLES shader passed on D3D11 WARP with 240 expected pixels. This exercised the EGL/GLES interface. [Run](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47238792722) |
| Mesa 24.3.4, strict Windows Store SDK | Failed compiling Mesa's optional desktop error-dialog controls at `SEM_FAILCRITICALERRORS` in `src/util/u_debug.c` after Meson successfully configured. A subsequent run failed applying the partition guard to the upstream tarball. CRLF patch failure was reproduced locally, the workflow checkout now pins patch files to LF, and further UWP compiler or activation results remain outstanding. [Source failure](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240247679) · [Guard qualification](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/runs/47240863189) |

The [GLFW 3.1.2 drawable fixture](wgl/README.md) separately tested what the Windows guest library requires before a context can exist. A provider-owned native DC under Wine/Xvfb negotiated a real pixel format, drew two checked pixels and swapped. Negative controls exercised a missing drawable, zero formats, exclusively generic software descriptors, and stale or mismatched DC leases. Mesa’s offscreen context and Nexia's surrogate DC have yet to be joined by a working provider.

An Xbox WGL provider still needs per-DC pixel format state, per-thread current context rules, safe resizing and teardown, a frame copy into Nexia's existing graphics path, and a hardware timing budget. The shader probe intentionally excludes game binaries and guest assets. Its fixed-size offscreen workload cannot estimate gameplay speed.
