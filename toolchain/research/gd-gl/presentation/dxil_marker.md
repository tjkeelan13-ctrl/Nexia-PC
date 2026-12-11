# Optional native DXIL execution test

The marker uses the documented D3D12 API and a single source-built SM 6.0 compute shader. It binds one four-byte output on the presenter's existing direct queue, dispatches a single thread, copies the result to a readback buffer and compares its value with `0x4e58474c`. Record the reported D3D adapter type alongside the result. A software adapter pass verifies that software driver. A hardware run provides evidence for attempting a Mesa D3D12 backend on the same device. A full graphics pipeline and Mesa's generated shaders need their own verification.

From a current x64 Windows SDK/MSVC developer shell, with this folder as the working directory and a fresh `out` directory:

```powershell
dxc -T cs_6_0 -E main -force-rootsig-ver rootsig_1_0 -Fh out/dxil_marker_bytes.h -Vn nexiaDxilMarker dxil_marker.hlsl
cl /nologo /std:c++17 /EHsc /Iout dxil_marker_check.cpp /Fe:out/dxil_marker_check.exe /link d3d12.lib dxgi.lib
./out/dxil_marker_check.exe
```

Include the generated header after the Windows types. The isolated Xbox test may call `nexiagl::CheckDxilMarker(device, queue, nexiaDxilMarker, sizeof nexiaDxilMarker)` on explicit request after persisting the main OpenGL result. The one-second fence wait bounds GPU readback. A timeout or failed queue signal retains one incomplete batch on that queue until teardown and prevents further submissions through the helper. Driver calls such as pipeline compilation are synchronous. Keep this check outside the launcher and any game frame loop. The helper needs no DXC runtime or downloaded shaders on the console.

The desktop test checks invalid input and two successive dispatches with complete resource release. A deliberately blocked queue also times out, declines a duplicate submission, and completes after the gate opens. It ran as an x64 Windows executable under Wine, using VKD3D-Proton 2.14.1 and Mesa 25.0.7 lavapipe. The native Windows Store API partition also compiled the helper. Device Portal installation and execution on a Series X require separate qualification.
