# Offscreen RGBA upload for the Nexia guest target

A caller-owned 16 × 16 RGBA8 image from the desktop OpenGL shader probe survived a full Windows D3D11 upload, texture copy and readback. All 256 pixels matched on the software-rendered Wine host, including alpha and row order. The fixture also generates an asymmetric four-channel pattern when run without an input file.

From an x64 Visual Studio developer prompt:

```bat
cl /nologo /std:c++20 /EHsc toolchain\research\gd-gl\d3d11_upload_probe.cpp /link d3d11.lib
d3d11_upload_probe.exe
d3d11_upload_probe.exe frame-16x16.rgba
```

Run the desktop OSMesa shader fixture as `probe frame-16x16.rgba` to produce its image. The native Windows qualification runs both fixtures in sequence. The optional file holds 1,024 raw RGBA8 bytes in GL bottom-row-first order. The shader frame used in the first combined host run had SHA-256 `ac5b1d2dba2c7bf463e138db384bb978c7fbc7114cdb25147464e8843ebe33e1`. The probe flips rows once, includes deliberate row padding in the source pitch and compares each returned pixel through the D3D readback pitch.

## Path to a console frame

- The loader preloads its packaged guest OpenGL DLL in `src/loader/guest_loader.cpp` at `FindGuestSupportDll(L"opengl32.dll")`. The current `corpus/shims/opengl32_stub.cpp` declines WGL context creation. `Bed_GetDC` can return a synthetic screen DC. A working WGL frontend needs explicit drawable and current-context ownership for this DC and a route for the guest's GDI `SwapBuffers`.
- The loader already owns the CoreWindow swapchain. Search for `CreateSwapChainForCoreWindow(scq` and `CreateGuestRT` in `guest_loader.cpp`. Its ordinary D3D11 guest render target has the swapchain dimensions and the `R8G8B8A8_TYPELESS` format. The physical output uses `R8G8B8A8_UNORM`.
- A future real renderer can pass completed frames through a versioned loader callback carrying width, height, byte length, stride, row origin and an explicit buffer lifetime. Validate the frame and current session before touching the immediate context. For equal dimensions, upload within the D3D11 branch of `GfxPresent` before its existing `CopyResource(cur[0], g_gfx.guestRT.get())`. Preserve the lock order `g_swapDance` then `g_d11Mutex`. The existing overlay, release, flush and swapchain Present follow. Differing dimensions require explicit aspect-correct scaling.
- The host probe exercises the upload and format-compatible copy on ordinary D3D11 textures. Xbox still needs the actual context backend, its WGL/GDI integration, a D3D11-on-12/CoreWindow presentation test and a game launch test.
